/**
 * @file Core/system/SystemState.cpp
 * @brief Pure headless System state machine implementation.
 */

#include "SystemState.hpp"
#include "UiClock.hpp"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "SystemConfig.h"
#include "UI_build_stamp.h"
#include "pal/caps.hpp"
#include "pal/display.hpp"
#include "pal/fs.hpp"
#include "pal/os.hpp"
#include "pal/power.hpp"
#include "pal/sysinfo.hpp"
#include "timestamp.h"

namespace flint::sys {

namespace {

inline constexpr auto kContrast = flint::pal::display::kSpec.contrast;

int ci_str_cmp(const char *a, const char *b) {
    if (a == nullptr) return (b == nullptr) ? 0 : -1;
    if (b == nullptr) return 1;
    while (*a != '\0' && *b != '\0') {
        const int ca = tolower(static_cast<unsigned char>(*a));
        const int cb = tolower(static_cast<unsigned char>(*b));
        if (ca != cb) return ca - cb;
        ++a;
        ++b;
    }
    return tolower(static_cast<unsigned char>(*a)) - tolower(static_cast<unsigned char>(*b));
}

void normalize_term_path(const char *arg, char *out, size_t max_len) {
    if (out == nullptr || max_len < 2U) return;
    if (arg == nullptr || arg[0] == '\0') {
        out[0] = '/';
        out[1] = '\0';
        return;
    }
    size_t pos = 0U;
    if (arg[0] != '/') {
        out[pos++] = '/';
    }
    size_t alen = strlen(arg);
    if (pos + alen >= max_len) {
        alen = (max_len - 1U) - pos;
    }
    memcpy(out + pos, arg, alen);
    pos += alen;
    while (pos > 1U && out[pos - 1U] == '/') {
        --pos;
    }
    out[pos] = '\0';
}

struct TermWriter {
    const TermOutput &out;

    void puts(const char *s) const {
        if (out.puts != nullptr && s != nullptr) {
            out.puts(out.ctx, s);
        }
    }

    void clear() const {
        if (out.clear != nullptr) {
            out.clear(out.ctx);
        }
    }

    void printf(const char *fmt, ...) const {
        if (out.puts == nullptr || fmt == nullptr) return;
        char buf[160];
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);
        buf[sizeof(buf) - 1U] = '\0';
        out.puts(out.ctx, buf);
    }
};

uint32_t current_batt_dv() {
    if constexpr (!flint::pal::caps().has_battery) {
        return 0U;
    } else {
        const auto batt = flint::pal::power::battery_status();
        return batt.external_power ? 0U : (batt.mv / 100U);
    }
}

}  // namespace

SystemState::~SystemState() {
    free_file_manager();
}

void SystemState::set_viewport(const ViewportMetrics &m) {
    viewport_.files_visible_rows = (m.files_visible_rows > 0U) ? m.files_visible_rows : 1U;
    viewport_.settings_visible_rows = (m.settings_visible_rows > 0U) ? m.settings_visible_rows : 1U;
    viewport_.viewer_cols = (m.viewer_cols > 0U) ? m.viewer_cols : 1U;
    viewport_.viewer_visible_lines = (m.viewer_visible_lines > 0U) ? m.viewer_visible_lines : 1U;
    viewport_.viewer_truncated_lines = (m.viewer_truncated_lines > 0U) ? m.viewer_truncated_lines : 1U;
    fm_ensure_visible();
    set_ensure_visible();
}

void SystemState::apply_boot_config() {
    last_activity_ms_ = flint::pal::os::ticks_ms();

    if constexpr (flint::pal::caps().has_contrast) {
        flint::pal::display::set_contrast(static_cast<uint32_t>(config_get_contrast()));
    }
    if constexpr (flint::pal::display::kFormat == flint::pal::PixelFormat::Rgb565) {
        flint::pal::display::set_grayscale(config_get_grayscale());
    }
    if constexpr (flint::pal::caps().has_power_save) {
        flint::pal::power::set_power_policy(
            flint::pal::power::policy_from_config_char(config_get_power_save()));
    }
    if constexpr (flint::pal::caps().has_usb_charge) {
        flint::pal::power::set_usb_charge(config_get_enable_charge());
    } else {
        flint::pal::power::set_usb_charge(false);
    }
    if constexpr (flint::pal::caps().has_swap) {
        if (config_get_enable_mem_swap()) {
            flint::pal::sysinfo::set_swap_enabled(true);
        }
    }
}

bool SystemState::should_auto_start_calc(bool skip_requested) const {
    return (config_get_auto_start() == AUTO_START_CALC) && !skip_requested;
}

void SystemState::notify_user_activity() {
    last_activity_ms_ = flint::pal::os::ticks_ms();
    if constexpr (flint::pal::caps().has_dvfs) {
        flint::pal::power::perf_pulse_interactive();
    }
}

bool SystemState::check_auto_power_off(bool *woke_from_standby) {
    if (woke_from_standby != nullptr) {
        *woke_from_standby = false;
    }
    if constexpr (!flint::pal::caps().has_battery) {
        return false;
    } else {
        const auto batt = flint::pal::power::battery_status();
        /* Low-battery protection: board-reported low_battery on battery for a
           real 15 s of elapsed time (not a count of UI callbacks). */
        if (batt.low_battery && !batt.external_power) {
            const uint32_t now = flint::pal::os::ticks_ms();
            if (!low_batt_tracking_) {
                low_batt_tracking_ = true;
                low_batt_since_ms_ = now;
            } else if (now - low_batt_since_ms_ >= 15000U) {
                return true;
            }
        } else {
            low_batt_tracking_ = false;
        }

        /* Idle timeout: full power-off on battery, display-off standby on external power */
        const uint32_t mins = static_cast<uint32_t>(config_get_auto_off_min());
        if (mins > 0U) {
            const uint32_t idle_ms = flint::pal::os::ticks_ms() - last_activity_ms_;
            if (idle_ms >= mins * 60000U) {
                if (!batt.external_power) {
                    return true;
                }
                config_flush_if_dirty();
                (void)flint::pal::fs::sync_storage();
                if (flint::pal::power::standby()) {
                    if (woke_from_standby != nullptr) {
                        *woke_from_standby = true;
                    }
                    notify_user_activity();
                    low_batt_tracking_ = false;
                }
            }
        }
        return false;
    }
}

ShutdownStatus SystemState::try_sync_and_power_off(void (*before_power_off)()) {
    config_flush_if_dirty();
    if (flint::pal::fs::sync_storage() != flint::pal::fs::Status::Ok) {
        notify_user_activity();
        low_batt_tracking_ = false;
        return ShutdownStatus::SyncFailed;
    }
    if (before_power_off != nullptr) {
        before_power_off();
    } else {
        flint::pal::os::sleep_ms(250);
    }
    if (!flint::pal::power::power_off()) {
        // Failed cut: treat as user activity so auto-off does not immediately
        // re-open the failure dialog on the next tick.
        notify_user_activity();
        low_batt_tracking_ = false;
        return ShutdownStatus::PowerOffFailed;
    }
    if (flint::pal::power::should_quit()) {
        return ShutdownStatus::Quit;
    }
    /* Returned after waking from external-power display-off standby. */
    notify_user_activity();
    low_batt_tracking_ = false;
    return ShutdownStatus::WokeFromStandby;
}

void SystemState::execute_reboot() {
    config_flush_if_dirty();
    (void)flint::pal::fs::sync_storage();
    flint::pal::os::sleep_ms(150);
    flint::pal::power::reboot();
}

namespace {
// Top-bar dirty key: displayed minute-of-day plus a session-clock marker so
// entering/leaving RTC fallback also repaints the bar.
uint32_t hm_dirty_key(uint32_t rtc_sec, bool session_clock) {
    return ((rtc_sec / 60U) % 1440U) | (session_clock ? 0x80000000U : 0U);
}
}  // namespace

void SystemState::sync_1hz_baseline(uint32_t rtc_sec, bool session_clock) {
    last_hm_ = hm_dirty_key(rtc_sec, session_clock);
    last_batt_dv_ = current_batt_dv();
}

StepResult SystemState::tick_1hz(uint32_t now_ms, uint32_t rtc_sec, bool *woke_from_standby,
                                 bool session_clock) {
    StepResult res{};
    if (check_auto_power_off(woke_from_standby)) {
        res.effect = SideEffect::RequestShutdown;
        return res;
    }

    const uint32_t cur_key = hm_dirty_key(rtc_sec, session_clock);
    const uint32_t cur_dv = current_batt_dv();
    if (cur_key != last_hm_ || cur_dv != last_batt_dv_) {
        last_hm_ = cur_key;
        last_batt_dv_ = cur_dv;
        res.dirty |= kDirtyTopBar;
    }

    const int clock_row = static_cast<int>(SettingRow::Clock);
    const int set_vis = static_cast<int>(viewport_.settings_visible_rows);
    const bool set_clock_vis = (page_ == Page::Set && clock_row >= set_scroll_ &&
                                clock_row < set_scroll_ + set_vis);
    const bool swap_expired = (page_ == Page::Set && swap_reboot_notice_until_ != 0U &&
                               static_cast<int32_t>(now_ms - swap_reboot_notice_until_) >= 0);
    if (swap_expired) {
        swap_reboot_notice_until_ = 0U;
    }

    if (page_ == Page::Sys || set_clock_vis || swap_expired) {
        res.dirty |= kDirtyContent;
    }
    return res;
}

uint8_t SystemState::on_force_refresh() {
    if (page_ == Page::Sys) {
        refresh_disk();
    }
    return kDirtyFull;
}

InputContext SystemState::input_context() const noexcept {
    if (page_ == Page::Files && viewer_active_) {
        return InputContext::FileViewer;
    }
    if (page_ == Page::Set && clock_edit_mode_) {
        return InputContext::SetClockEdit;
    }
    switch (page_) {
    case Page::Apps:  return InputContext::Apps;
    case Page::Files: return InputContext::Files;
    case Page::Term:  return InputContext::Term;
    case Page::Sys:   return InputContext::Sys;
    case Page::Set:   return InputContext::Set;
    case Page::Info:
    default:          return InputContext::Info;
    }
}

void SystemState::switch_page(Page new_page) {
    if (static_cast<uint8_t>(new_page) >= static_cast<uint8_t>(Page::Count)) {
        return;
    }

    if (page_ == Page::Files && new_page != Page::Files) {
        free_file_manager();
    }
    if (page_ == Page::Set && new_page != Page::Set) {
        clock_edit_mode_ = false;
        config_flush_if_dirty();
    }
    if (page_ != Page::Apps) {
        last_desktop_page_ = page_;
    }
    page_ = new_page;

    if (page_ == Page::Files) {
        open_file_manager();
    } else if (page_ == Page::Sys) {
        refresh_disk();
    } else if (page_ == Page::Set) {
        set_ensure_visible();
    }
}

void SystemState::prepare_launch_calc() {
    home_sel_ = 0;
    switch_page(Page::Apps);
    config_flush_if_dirty();
}

void SystemState::on_return_from_surface() {
    on_return_from_app();
}

void SystemState::on_return_from_app() {
    home_sel_ = 0;
}

bool SystemState::set_home_sel(int idx) noexcept {
    if (idx < 0 || idx >= kHomeAppCount || idx == home_sel_) return false;
    home_sel_ = idx;
    return true;
}

bool SystemState::move_home_focus(SysCmdKind kind) {
    const int before = home_sel_;
    switch (kind) {
    case SysCmdKind::NavRight:
        if ((home_sel_ % kHomeAppCols) != (kHomeAppCols - 1) && home_sel_ + 1 < kHomeAppCount) {
            ++home_sel_;
        }
        break;
    case SysCmdKind::NavLeft:
        if ((home_sel_ % kHomeAppCols) != 0) {
            --home_sel_;
        }
        break;
    case SysCmdKind::NavUp:
        if (home_sel_ >= kHomeAppCols) {
            home_sel_ -= kHomeAppCols;
        }
        break;
    case SysCmdKind::NavDown:
        if (home_sel_ + kHomeAppCols < kHomeAppCount) {
            home_sel_ += kHomeAppCols;
        }
        break;
    case SysCmdKind::HomeResetFocus:
        home_sel_ = 0;
        break;
    default:
        break;
    }
    return before != home_sel_;
}

namespace {
SideEffect effect_for_app(flint::services::handoff::AppId app) noexcept {
    using flint::services::handoff::AppId;
    switch (app) {
    case AppId::Calc:      return SideEffect::LaunchCalc;
    case AppId::Surface3D: return SideEffect::LaunchSurface3D;
    case AppId::Ee:        return SideEffect::LaunchEe;
    case AppId::Solver:    return SideEffect::LaunchSolver;
    case AppId::Matrix:    return SideEffect::LaunchMatrix;
    case AppId::Prob:      return SideEffect::LaunchProb;
    case AppId::Ref:       return SideEffect::LaunchRef;
    case AppId::None:
    default:               return SideEffect::None;
    }
}
}  // namespace

StepResult SystemState::dispatch(const SysCommand &cmd) {
    StepResult res{};
    switch (cmd.kind) {
    case SysCmdKind::None:
        return res;
    case SysCmdKind::RequestShutdown:
        res.effect = SideEffect::RequestShutdown;
        return res;
    case SysCmdKind::LaunchCalc:
        res.effect = SideEffect::LaunchCalc;
        res.clear_modifiers = true;
        return res;
    case SysCmdKind::LaunchSurface3D:
        res.effect = SideEffect::LaunchSurface3D;
        res.clear_modifiers = true;
        return res;
    case SysCmdKind::LaunchApp:
        res.effect = effect_for_app(cmd.target_app);
        res.clear_modifiers = (res.effect != SideEffect::None);
        return res;
    case SysCmdKind::GoHome:
        home_sel_ = 0;
        switch_page(Page::Apps);
        res.dirty = kDirtyFull;
        res.clear_modifiers = true;
        return res;
    case SysCmdKind::SwitchPage:
        switch_page(cmd.target_page);
        res.dirty = kDirtyFull;
        res.clear_modifiers = true;
        return res;
    case SysCmdKind::HomeResetFocus:
        if (move_home_focus(cmd.kind)) {
            res.dirty = kDirtyContent;
        }
        return res;
    case SysCmdKind::Back:
        res.clear_modifiers = true;
        if (page_ == Page::Files && viewer_active_) {
            close_file_viewer();
            res.dirty = kDirtyFull;
            return res;
        }
        if (page_ == Page::Set && clock_edit_mode_) {
            clock_edit_mode_ = false;
            res.dirty = kDirtyContent | kDirtySoftkey;
            return res;
        }
        if (page_ == Page::Files && fm_go_parent()) {
            res.dirty = kDirtyFull;
            return res;
        }
        switch_page((page_ == Page::Apps) ? last_desktop_page_ : Page::Apps);
        res.dirty = kDirtyFull;
        return res;
    default:
        break;
    }

    switch (input_context()) {
    case InputContext::FileViewer: {
        const uint32_t vis_lines = viewer_visible_lines();
        const uint32_t max_top = (viewer_line_count_ > vis_lines)
                                     ? (viewer_line_count_ - vis_lines) : 0U;
        switch (cmd.kind) {
        case SysCmdKind::NavUp:
            if (viewer_top_ > 0U) {
                --viewer_top_;
                res.dirty = kDirtyContent;
            }
            break;
        case SysCmdKind::NavDown:
            if (viewer_top_ < max_top) {
                ++viewer_top_;
                res.dirty = kDirtyContent;
            }
            break;
        case SysCmdKind::ViewerTop:
            if (viewer_top_ != 0U) {
                viewer_top_ = 0U;
                res.dirty = kDirtyContent;
            }
            break;
        case SysCmdKind::PageUp: {
            const uint32_t step = (vis_lines > 1U) ? (vis_lines - 1U) : 1U;
            const uint32_t next_top = (viewer_top_ > step) ? (viewer_top_ - step) : 0U;
            if (next_top != viewer_top_) {
                viewer_top_ = next_top;
                res.dirty = kDirtyContent;
            }
            break;
        }
        case SysCmdKind::PageDown: {
            const uint32_t step = (vis_lines > 1U) ? (vis_lines - 1U) : 1U;
            uint32_t next_top = viewer_top_ + step;
            if (next_top > max_top) next_top = max_top;
            if (next_top != viewer_top_) {
                viewer_top_ = next_top;
                res.dirty = kDirtyContent;
            }
            break;
        }
        default:
            break;
        }
        return res;
    }

    case InputContext::SetClockEdit:
        switch (cmd.kind) {
        case SysCmdKind::ClockDec:
            adjust_clock_field(clock_edit_field_, -1);
            res.dirty = kDirtyTopBar | kDirtyContent;
            break;
        case SysCmdKind::ClockInc:
            adjust_clock_field(clock_edit_field_, +1);
            res.dirty = kDirtyTopBar | kDirtyContent;
            break;
        case SysCmdKind::ClockPrevField:
            clock_edit_field_ = (clock_edit_field_ + 2) % 3;
            res.dirty = kDirtyContent;
            break;
        case SysCmdKind::ClockNextField:
            clock_edit_field_ = (clock_edit_field_ + 1) % 3;
            res.dirty = kDirtyContent;
            break;
        case SysCmdKind::ClockDone:
            clock_edit_mode_ = false;
            res.dirty = kDirtyContent | kDirtySoftkey;
            break;
        default:
            break;
        }
        return res;

    case InputContext::Apps:
        switch (cmd.kind) {
        case SysCmdKind::NavRight:
        case SysCmdKind::NavLeft:
        case SysCmdKind::NavUp:
        case SysCmdKind::NavDown:
            if (move_home_focus(cmd.kind)) {
                res.dirty = kDirtyContent;
            }
            break;
        case SysCmdKind::Activate:
            res.clear_modifiers = true;
            switch (home_sel_) {
            case 0: res.effect = SideEffect::LaunchCalc; break;
            case 1: res.effect = SideEffect::LaunchSurface3D; break;
            case 2: res.effect = SideEffect::LaunchEe; break;
            case 3: res.effect = SideEffect::LaunchSolver; break;
            case 4: res.effect = SideEffect::LaunchMatrix; break;
            case 5: res.effect = SideEffect::LaunchProb; break;
            case 6: res.effect = SideEffect::LaunchRef; break;
            case 7:
                switch_page(Page::Files);
                res.dirty = kDirtyFull;
                break;
            default:
                break;
            }
            break;
        default:
            break;
        }
        return res;

    case InputContext::Files: {
        const uint32_t vis_rows = viewport_.files_visible_rows;
        switch (cmd.kind) {
        case SysCmdKind::NavUp:
            if (fm_count_ > 0U && fm_sel_ > 0U) {
                --fm_sel_;
                fm_ensure_visible();
                res.dirty = kDirtyContent;
            }
            break;
        case SysCmdKind::NavDown:
            if (fm_count_ > 0U && fm_sel_ + 1U < fm_count_) {
                ++fm_sel_;
                fm_ensure_visible();
                res.dirty = kDirtyContent;
            }
            break;
        case SysCmdKind::PageUp:
            if (fm_count_ > 0U && fm_sel_ > 0U) {
                fm_sel_ = (fm_sel_ > vis_rows) ? (fm_sel_ - vis_rows) : 0U;
                fm_ensure_visible();
                res.dirty = kDirtyContent;
            }
            break;
        case SysCmdKind::PageDown:
            if (fm_count_ > 0U && fm_sel_ + 1U < fm_count_) {
                fm_sel_ += vis_rows;
                if (fm_sel_ >= fm_count_) fm_sel_ = fm_count_ - 1U;
                fm_ensure_visible();
                res.dirty = kDirtyContent;
            }
            break;
        case SysCmdKind::FilesGoParent:
            if (fm_go_parent()) {
                res.dirty = kDirtyFull;
            }
            break;
        case SysCmdKind::Activate:
            res.dirty = fm_activate_selected();
            break;
        case SysCmdKind::FilesDeleteRequest:
            return fm_request_delete();
        default:
            break;
        }
        return res;
    }

    case InputContext::Term:
        switch (cmd.kind) {
        case SysCmdKind::TermHistoryPrev:
            if (term_hist_count_ > 0) {
                if (term_hist_pos_ < 0) term_hist_pos_ = term_hist_count_ - 1;
                else if (term_hist_pos_ > 0) --term_hist_pos_;
                res.effect = SideEffect::TermRecallHistory;
                res.text_payload = (term_hist_pos_ >= 0 && term_hist_pos_ < term_hist_count_)
                                       ? term_hist_[term_hist_pos_] : nullptr;
            }
            break;
        case SysCmdKind::TermHistoryNext:
            if (term_hist_count_ > 0) {
                if (term_hist_pos_ >= 0 && term_hist_pos_ + 1 < term_hist_count_) ++term_hist_pos_;
                else term_hist_pos_ = -1;
                res.effect = SideEffect::TermRecallHistory;
                res.text_payload = (term_hist_pos_ >= 0 && term_hist_pos_ < term_hist_count_)
                                       ? term_hist_[term_hist_pos_] : nullptr;
            }
            break;
        case SysCmdKind::TermClearInput:
            res.effect = SideEffect::TermClearInput;
            break;
        case SysCmdKind::TermBackspace:
            res.effect = SideEffect::TermBackspace;
            break;
        case SysCmdKind::TermInsertText:
            if (cmd.text != nullptr) {
                res.effect = SideEffect::TermInsertText;
                res.text_payload = cmd.text;
            }
            break;
        default:
            break;
        }
        return res;

    case InputContext::Sys:
        if (cmd.kind == SysCmdKind::Activate) {
            refresh_disk();
            res.dirty = kDirtyContent;
        }
        return res;

    case InputContext::Set:
        switch (cmd.kind) {
        case SysCmdKind::NavUp:
            if (set_sel_ > 0) {
                --set_sel_;
                set_ensure_visible();
                res.dirty = kDirtyContent;
            }
            break;
        case SysCmdKind::NavDown:
            if (set_sel_ + 1 < static_cast<int>(SettingRow::Count)) {
                ++set_sel_;
                set_ensure_visible();
                res.dirty = kDirtyContent;
            }
            break;
        case SysCmdKind::SettingsAdjustNext:
        case SysCmdKind::Activate:
            res.dirty = adjust_setting(+1);
            break;
        case SysCmdKind::SettingsAdjustPrev:
            res.dirty = adjust_setting(-1);
            break;
        default:
            break;
        }
        return res;

    case InputContext::Info:
    default:
        return res;
    }
}

DeleteTarget SystemState::pending_delete_target() const noexcept {
    if (!delete_pending_) {
        return {};
    }
    return delete_target_;
}

uint8_t SystemState::cancel_delete() {
    if (!delete_pending_) {
        return kDirtyNone;
    }
    if (fm_path_buf_ != nullptr) {
        fm_path_buf_[delete_saved_path_len_] = '\0';
    }
    delete_pending_ = false;
    delete_saved_path_len_ = 0U;
    delete_target_ = {};
    return kDirtyFull;
}

uint8_t SystemState::commit_delete() {
    if (!delete_pending_ || fm_path_buf_ == nullptr) {
        delete_pending_ = false;
        delete_saved_path_len_ = 0U;
        delete_target_ = {};
        return kDirtyNone;
    }
    const bool is_dir = delete_target_.is_dir;
    const size_t saved_len = delete_saved_path_len_;
    delete_pending_ = false;
    delete_saved_path_len_ = 0U;
    delete_target_ = {};

    const flint::pal::fs::Status res = is_dir
        ? flint::pal::fs::remove_recursive(fm_path_buf_)
        : flint::pal::fs::remove(fm_path_buf_);
    fm_path_buf_[saved_len] = '\0';
    sys_disk_valid_ = false;

    const uint32_t old_sel = fm_sel_;
    refresh_dir();
    fm_sel_ = old_sel;
    fm_ensure_visible();
    if (res != flint::pal::fs::Status::Ok && fm_notice_ == FmNotice::None) {
        fm_notice_ = FmNotice::DeleteErr;
    }
    return kDirtyFull;
}

void SystemState::record_term_history(const char *cmdline) {
    if (term_hist_count_ == 0 || strcmp(term_hist_[term_hist_count_ - 1], cmdline) != 0) {
        if (term_hist_count_ >= kTermHistMax) {
            memmove(&term_hist_[0], &term_hist_[1], (kTermHistMax - 1) * sizeof(term_hist_[0]));
            term_hist_count_ = kTermHistMax - 1;
        }
        strncpy(term_hist_[term_hist_count_], cmdline, sizeof(term_hist_[0]) - 1U);
        term_hist_[term_hist_count_][sizeof(term_hist_[0]) - 1U] = '\0';
        ++term_hist_count_;
    }
    term_hist_pos_ = -1;
}

SideEffect SystemState::exec_term_command(const char *cmdline, const TermOutput &out) {
    if (cmdline == nullptr) return SideEffect::None;

    while (*cmdline == ' ' || *cmdline == '\t') ++cmdline;
    if (*cmdline == '\0') return SideEffect::None;

    record_term_history(cmdline);

    char cmd[24];
    size_t clen = 0U;
    while (cmdline[clen] != '\0' && cmdline[clen] != ' ' && cmdline[clen] != '\t' &&
           clen + 1U < sizeof(cmd)) {
        cmd[clen] = cmdline[clen];
        ++clen;
    }
    cmd[clen] = '\0';

    const char *arg = cmdline + clen;
    while (*arg == ' ' || *arg == '\t') ++arg;
    char argbuf[64];
    size_t alen = strlen(arg);
    while (alen > 0U && (arg[alen - 1U] == ' ' || arg[alen - 1U] == '\t')) --alen;
    if (alen >= sizeof(argbuf)) alen = sizeof(argbuf) - 1U;
    memcpy(argbuf, arg, alen);
    argbuf[alen] = '\0';

    TermWriter sh{out};

    if (strcmp(cmd, "off") == 0) {
        sh.puts("Syncing & powering off...\n");
        return SideEffect::RequestShutdown;
    }
    if (strcmp(cmd, "reboot") == 0) {
        sh.puts("Syncing & rebooting...\n");
        return SideEffect::RequestReboot;
    }

    if (strcmp(cmd, "help") == 0) {
        sh.puts("help clear ver free sys ps df\n"
                "ls [dir]  cat <file>  rm <path>\n"
                "sync  reboot  off\n");
    } else if (strcmp(cmd, "ps") == 0) {
        flint::pal::os::print_task_stats();
        sh.printf("Tasks: %lu (stats -> UART)\n",
                  static_cast<unsigned long>(flint::pal::os::task_count()));
    } else if (strcmp(cmd, "clear") == 0) {
        sh.clear();
    } else if (strcmp(cmd, "ver") == 0) {
        sh.printf("FlintOS %s\n%s\n", BUILD_STAMP, _TIMEZ_);
    } else if (strcmp(cmd, "free") == 0) {
        flint::pal::sysinfo::MemStats mem{};
        flint::pal::sysinfo::get_mem_stats(mem);
        sh.printf("RAM:  %lu/%lu KB\n",
                  static_cast<unsigned long>(mem.heap_used_bytes / 1024U),
                  static_cast<unsigned long>(mem.heap_total_bytes / 1024U));
        if constexpr (flint::pal::caps().has_zram) {
            const uint32_t ztot_kb = mem.zram_total_bytes / 1024U;
            const uint32_t zused_kb = mem.zram_used_bytes / 1024U;
            sh.printf("ZRAM: %lu/%lu KB (%.2f)\n",
                      static_cast<unsigned long>(zused_kb),
                      static_cast<unsigned long>(ztot_kb),
                      static_cast<double>(mem.zram_comp_rate));
        } else {
            sh.puts("ZRAM: N/A\n");
        }
        if constexpr (flint::pal::caps().has_swap) {
            char hbuf[24];
            if (flint::pal::sysinfo::format_heap_detail(hbuf, sizeof(hbuf)) > 0U) {
                sh.printf("Heap: %s swap:%s\n", hbuf, mem.swap_enabled ? "on" : "off");
            } else {
                sh.printf("Swap: %s\n", mem.swap_enabled ? "on" : "off");
            }
        } else {
            sh.printf("Platform: %s\n", flint::pal::caps().platform_name);
        }
    } else if (strcmp(cmd, "sys") == 0) {
        const char *ps_str = "N/A";
        if constexpr (flint::pal::caps().has_power_save) {
            const char ps = config_get_power_save();
            ps_str = (ps == 'S') ? "Auto" : ((ps == 'L') ? "Eco" : "Max");
        }
        char hms[12];
        format_time_hms(hms, sizeof(hms));
        if constexpr (flint::pal::caps().has_dvfs) {
            const uint32_t mhz = flint::pal::power::cpu_freq_mhz();
            const auto st = flint::pal::power::perf_status();
            char detail[24];
            detail[0] = '\0';
            flint::pal::power::format_perf_detail(detail, sizeof(detail));
            sh.printf("CPU: %lu MHz (P%u/%u %u%%)\n",
                      static_cast<unsigned long>(mhz),
                      static_cast<unsigned>(st.level),
                      static_cast<unsigned>(st.max_level),
                      static_cast<unsigned>(st.busy_pct));
            if (detail[0] != '\0') {
                sh.printf("Pwr: %s (%s)\n", ps_str, detail);
            } else {
                sh.printf("Pwr: %s\n", ps_str);
            }
        } else {
            const uint32_t mhz = flint::pal::power::cpu_freq_mhz();
            if (mhz > 0U) {
                sh.printf("CPU: %lu MHz  Pwr: %s\n",
                          static_cast<unsigned long>(mhz), ps_str);
            } else {
                sh.printf("CPU: %s  Pwr: %s\n",
                          flint::pal::caps().platform_name, ps_str);
            }
        }

        char temp_s[12];
        if constexpr (flint::pal::caps().has_temp_sensor) {
            snprintf(temp_s, sizeof(temp_s), "%ld C",
                     static_cast<long>(flint::pal::power::core_temp_c()));
        } else {
            snprintf(temp_s, sizeof(temp_s), "N/A");
        }
        char batt_s[16];
        if constexpr (!flint::pal::caps().has_battery) {
            snprintf(batt_s, sizeof(batt_s), "N/A");
        } else {
            const auto batt = flint::pal::power::battery_status();
            if (batt.external_power) {
                snprintf(batt_s, sizeof(batt_s), "USB");
            } else {
                snprintf(batt_s, sizeof(batt_s), "%lu mV",
                         static_cast<unsigned long>(batt.mv));
            }
        }
        sh.printf("Temp: %s  Batt: %s\n", temp_s, batt_s);
        sh.printf("Time: %s\n", hms);
    } else if (strcmp(cmd, "df") == 0) {
        if (!flint::pal::fs::is_mounted()) {
            sh.puts("FS not mounted\n");
        } else {
            flint::pal::fs::SpaceInfo info{};
            if (flint::pal::fs::get_space(info) == flint::pal::fs::Status::Ok) {
                const uint32_t used = (info.total_kb >= info.free_kb)
                                          ? (info.total_kb - info.free_kb) : 0U;
                sh.printf("Used: %lu/%lu KB (%lu free)\n",
                          static_cast<unsigned long>(used),
                          static_cast<unsigned long>(info.total_kb),
                          static_cast<unsigned long>(info.free_kb));
            } else {
                sh.puts("df failed\n");
            }
        }
    } else if (strcmp(cmd, "ls") == 0) {
        if (!flint::pal::fs::is_mounted()) {
            sh.puts("FS not mounted\n");
        } else {
            char lpath[80];
            normalize_term_path(argbuf, lpath, sizeof(lpath));
            flint::pal::fs::Dir dir{};
            auto *fno = static_cast<flint::pal::fs::Entry *>(malloc(sizeof(flint::pal::fs::Entry)));
            if (fno == nullptr) {
                sh.puts("OOM\n");
            } else if (flint::pal::fs::opendir(dir, lpath) != flint::pal::fs::Status::Ok) {
                sh.printf("ls: cannot open %s\n", lpath);
            } else {
                uint32_t n = 0U;
                bool has_entry = false;
                while (flint::pal::fs::readdir(dir, *fno, &has_entry) == flint::pal::fs::Status::Ok &&
                       has_entry && fno->name[0] != '\0') {
                    if (fno->is_dir) {
                        sh.printf("[D] %.36s\n", fno->name);
                    } else {
                        char sz[12];
                        format_human_size(fno->size, sz, sizeof(sz));
                        sh.printf("    %-28.28s %7s\n", fno->name, sz);
                    }
                    ++n;
                    if (n >= 64U) {
                        sh.puts("... (truncated)\n");
                        break;
                    }
                }
                if (n == 0U) {
                    sh.puts("(empty)\n");
                }
                (void)flint::pal::fs::closedir(dir);
            }
            free(fno);
        }
    } else if (strcmp(cmd, "cat") == 0) {
        if (argbuf[0] == '\0') {
            sh.puts("usage: cat <path>\n");
        } else if (!flint::pal::fs::is_mounted()) {
            sh.puts("FS not mounted\n");
        } else {
            char fpath[80];
            normalize_term_path(argbuf, fpath, sizeof(fpath));
            flint::pal::fs::File fp{};
            auto *buf = static_cast<char *>(malloc(513U));
            if (buf == nullptr) {
                sh.puts("OOM\n");
            } else if (flint::pal::fs::open(fp, fpath, flint::pal::fs::OpenMode::Read) !=
                       flint::pal::fs::Status::Ok) {
                sh.printf("cat: cannot open %s\n", fpath);
            } else {
                uint32_t br = 0U;
                const auto fr = flint::pal::fs::read(fp, buf, 512U, &br);
                const uint32_t fsz = flint::pal::fs::size(fp);
                (void)flint::pal::fs::close(fp);
                if (fr == flint::pal::fs::Status::Ok) {
                    for (uint32_t i = 0U; i < br; ++i) {
                        const unsigned char ch = static_cast<unsigned char>(buf[i]);
                        if (ch == '\t') buf[i] = ' ';
                        else if (ch != '\n' && ch != '\r' && (ch < 0x20U || ch > 0x7EU)) buf[i] = '.';
                    }
                    buf[br] = '\0';
                    sh.puts(buf);
                    if (br == 0U || buf[br - 1U] != '\n') {
                        sh.puts("\n");
                    }
                    if (fsz > 512U) {
                        sh.printf("... (%lu bytes total)\n", static_cast<unsigned long>(fsz));
                    }
                } else {
                    sh.puts("cat: read error\n");
                }
            }
            free(buf);
        }
    } else if (strcmp(cmd, "rm") == 0) {
        if (argbuf[0] == '\0') {
            sh.puts("usage: rm <path>\n");
        } else if (!flint::pal::fs::is_mounted()) {
            sh.puts("FS not mounted\n");
        } else {
            auto *pbuf = static_cast<char *>(malloc(kFmPathMax));
            if (pbuf == nullptr) {
                sh.puts("OOM\n");
            } else {
                normalize_term_path(argbuf, pbuf, kFmPathMax);
                if (strcmp(pbuf, "/") == 0 || strcmp(pbuf, "/.") == 0 || strcmp(pbuf, "/..") == 0) {
                    sh.puts("rm: refused\n");
                } else {
                    const auto fr = flint::pal::fs::remove_recursive(pbuf);
                    if (fr == flint::pal::fs::Status::Ok) {
                        sys_disk_valid_ = false;
                        sh.puts("OK\n");
                    } else {
                        sh.printf("rm: err %d\n", static_cast<int>(fr));
                    }
                }
                free(pbuf);
            }
        }
    } else if (strcmp(cmd, "sync") == 0) {
        config_save();
        if (flint::pal::fs::sync_storage() == flint::pal::fs::Status::Ok) {
            sh.puts("Sync OK\n");
        } else {
            sh.puts("Sync FAILED\n");
        }
    } else {
        sh.printf("Unknown: %s (try 'help')\n", cmd);
    }

    return SideEffect::None;
}

void SystemState::format_human_size(uint32_t bytes, char *out, size_t max_len) {
    if (bytes < 1024U) {
        snprintf(out, max_len, "%luB", static_cast<unsigned long>(bytes));
    } else if (bytes < 1024U * 1024U) {
        const uint32_t kb = bytes / 1024U;
        if (kb < 100U) {
            const uint32_t tenth = ((bytes % 1024U) * 10U) / 1024U;
            snprintf(out, max_len, "%lu.%luK",
                     static_cast<unsigned long>(kb), static_cast<unsigned long>(tenth));
        } else {
            snprintf(out, max_len, "%luK", static_cast<unsigned long>(kb));
        }
    } else {
        const uint32_t mb = bytes / (1024U * 1024U);
        const uint32_t tenth = ((bytes % (1024U * 1024U)) * 10U) / (1024U * 1024U);
        snprintf(out, max_len, "%lu.%luM",
                 static_cast<unsigned long>(mb), static_cast<unsigned long>(tenth));
    }
}

void SystemState::format_time_hms(char *out, size_t max_len) {
    const auto shown = sample_ui_clock();
    const uint32_t sec = shown.seconds;
    snprintf(out, max_len, "%s%02lu:%02lu:%02lu", shown.session ? "~" : "",
             static_cast<unsigned long>((sec / 3600U) % 24U),
             static_cast<unsigned long>((sec / 60U) % 60U),
             static_cast<unsigned long>(sec % 60U));
}

void SystemState::format_time_hm(char *out, size_t max_len) {
    const auto shown = sample_ui_clock();
    const uint32_t sec = shown.seconds;
    snprintf(out, max_len, "%s%02lu:%02lu", shown.session ? "~" : "",
             static_cast<unsigned long>((sec / 3600U) % 24U),
             static_cast<unsigned long>((sec / 60U) % 60U));
}

void SystemState::adjust_clock_field(int field, int delta) {
    // One sample for both display fields and the write decision: the session
    // clock may be showing time the RTC cannot represent right now.
    const uint32_t now = flint::pal::os::ticks_ms();
    const uint32_t raw = flint::pal::power::rtc_get_sec();
    const auto shown = ui_clock().sample(now, raw);
    const uint32_t sec = shown.seconds;
    int hh = static_cast<int>((sec / 3600U) % 24U);
    int mm = static_cast<int>((sec / 60U) % 60U);
    int ss = static_cast<int>(sec % 60U);

    if (field == 0) {
        hh = (hh + delta + 24) % 24;
    } else if (field == 1) {
        mm = (mm + delta + 60) % 60;
    } else {
        ss = (ss + delta + 60) % 60;
    }

    const uint32_t new_time_of_day = static_cast<uint32_t>(hh) * 3600U +
                                     static_cast<uint32_t>(mm) * 60U +
                                     static_cast<uint32_t>(ss);
    if (shown.session) {
        // RTC unavailable/stale: move only the session anchor, never write
        // a bogus epoch back into the hardware clock.
        ui_clock().set_session(now, new_time_of_day);
        return;
    }
    if (raw == UINT32_MAX) {
        return;
    }
    const uint64_t days64 = static_cast<uint64_t>(raw / 86400U);
    const uint64_t new_sec64 = days64 * 86400U + new_time_of_day;
    // UINT32_MAX is the RTC-invalid sentinel, never a writable value.
    if (new_sec64 < UINT32_MAX) {
        flint::pal::power::rtc_set_sec(static_cast<uint32_t>(new_sec64));
    }
}

bool SystemState::swap_reboot_notice_active(uint32_t now_ms) const noexcept {
    return swap_reboot_notice_until_ != 0U &&
           static_cast<int32_t>(swap_reboot_notice_until_ - now_ms) > 0;
}

uint32_t SystemState::viewer_visible_lines() const noexcept {
    const uint16_t vis = (viewer_file_size_ > kViewerMaxBytes)
                             ? viewport_.viewer_truncated_lines
                             : viewport_.viewer_visible_lines;
    return (vis > 0U) ? static_cast<uint32_t>(vis) : 1U;
}

void SystemState::refresh_disk() {
    flint::pal::fs::SpaceInfo info{};
    if (flint::pal::fs::get_space(info) == flint::pal::fs::Status::Ok) {
        sys_disk_total_kb_ = info.total_kb;
        sys_disk_used_kb_ = (info.total_kb >= info.free_kb) ? (info.total_kb - info.free_kb) : 0U;
        sys_disk_valid_ = true;
    } else {
        sys_disk_total_kb_ = 0U;
        sys_disk_used_kb_ = 0U;
        sys_disk_valid_ = false;
    }
}

void SystemState::free_dir_entries() {
    free(fm_entries_);
    fm_entries_ = nullptr;
    free(fm_name_arena_);
    fm_name_arena_ = nullptr;
    fm_count_ = 0U;
    fm_sel_ = 0U;
    fm_scroll_ = 0U;
}

void SystemState::close_file_viewer() {
    viewer_active_ = false;
    viewer_error_ = ViewerError::None;
    free(viewer_buf_);
    viewer_buf_ = nullptr;
    free(viewer_line_ofs_);
    viewer_line_ofs_ = nullptr;
    viewer_len_ = 0U;
    viewer_file_size_ = 0U;
    viewer_line_count_ = 0U;
    viewer_top_ = 0U;
    viewer_name_[0] = '\0';
}

void SystemState::free_file_manager() {
    close_file_viewer();
    free_dir_entries();
    free(fm_path_buf_);
    fm_path_buf_ = nullptr;
    fm_notice_ = FmNotice::None;
    delete_pending_ = false;
    delete_saved_path_len_ = 0U;
    delete_target_ = {};
}

void SystemState::sort_dir_entries() {
    for (uint32_t i = 1U; i < fm_count_; ++i) {
        const FmEntry key = fm_entries_[i];
        uint32_t j = i;
        while (j > 0U) {
            const FmEntry &prev = fm_entries_[j - 1U];
            bool swap_needed = false;
            if (key.is_dir != prev.is_dir) {
                swap_needed = key.is_dir;
            } else if (ci_str_cmp(key.name, prev.name) < 0) {
                swap_needed = true;
            }
            if (!swap_needed) break;
            fm_entries_[j] = fm_entries_[j - 1U];
            --j;
        }
        fm_entries_[j] = key;
    }
}

void SystemState::refresh_dir() {
    free_dir_entries();
    fm_notice_ = FmNotice::None;
    if (fm_path_buf_ == nullptr || !flint::pal::fs::is_mounted()) {
        return;
    }

    auto *fno = static_cast<flint::pal::fs::Entry *>(malloc(sizeof(flint::pal::fs::Entry)));
    fm_entries_ = static_cast<FmEntry *>(malloc(kFmMaxEntries * sizeof(FmEntry)));
    fm_name_arena_ = static_cast<char *>(malloc(kFmNameArenaBytes));
    if (fno == nullptr || fm_entries_ == nullptr || fm_name_arena_ == nullptr) {
        free(fno);
        free_dir_entries();
        fm_notice_ = FmNotice::Oom;
        return;
    }

    size_t arena_pos = 0U;
    flint::pal::fs::Dir dir{};
    flint::pal::fs::Status res = flint::pal::fs::opendir(dir, fm_path_buf_);
    if (res == flint::pal::fs::Status::Ok) {
        while (fm_count_ < kFmMaxEntries) {
            bool has_entry = false;
            res = flint::pal::fs::readdir(dir, *fno, &has_entry);
            if (res != flint::pal::fs::Status::Ok || !has_entry || fno->name[0] == '\0') {
                break;
            }
            const size_t nlen = strlen(fno->name);
            if (arena_pos + nlen + 1U > kFmNameArenaBytes) {
                break;
            }
            char *name = fm_name_arena_ + arena_pos;
            memcpy(name, fno->name, nlen + 1U);
            arena_pos += nlen + 1U;
            fm_entries_[fm_count_++] = {name, fno->size, fno->is_dir};
        }
        const auto close_res = flint::pal::fs::closedir(dir);
        if (res == flint::pal::fs::Status::Ok) {
            res = close_res;
        }
    }
    if (res != flint::pal::fs::Status::Ok) {
        fm_notice_ = FmNotice::ReadErr;
    }

    free(fno);
    if (fm_count_ == 0U) {
        free_dir_entries();
    } else {
        sort_dir_entries();
    }
}

void SystemState::open_file_manager() {
    free_file_manager();
    fm_path_buf_ = static_cast<char *>(malloc(kFmPathMax));
    if (fm_path_buf_ == nullptr) {
        fm_notice_ = FmNotice::Oom;
        return;
    }
    fm_path_buf_[0] = '/';
    fm_path_buf_[1] = '\0';
    refresh_dir();
}

uint32_t SystemState::viewer_advance_line(uint32_t pos) const {
    const uint32_t max_cols = viewport_.viewer_cols;
    uint32_t col = 0U;
    while (pos < viewer_len_) {
        const unsigned char ch = static_cast<unsigned char>(viewer_buf_[pos]);
        if (ch == '\r') {
            ++pos;
            if (pos < viewer_len_ && viewer_buf_[pos] == '\n') {
                ++pos;
            }
            break;
        }
        if (ch == '\n') {
            ++pos;
            break;
        }
        if (col > 0U && col >= max_cols) {
            break;
        }
        ++pos;
        ++col;
    }
    return pos;
}

bool SystemState::viewer_build_line_index() {
    uint32_t lines = 0U;
    uint32_t pos = 0U;
    while (pos < viewer_len_) {
        ++lines;
        pos = viewer_advance_line(pos);
    }

    viewer_line_ofs_ = static_cast<uint16_t *>(malloc((lines + 1U) * sizeof(uint16_t)));
    if (viewer_line_ofs_ == nullptr) {
        return false;
    }

    uint32_t idx = 0U;
    pos = 0U;
    while (pos < viewer_len_ && idx < lines) {
        viewer_line_ofs_[idx++] = static_cast<uint16_t>(pos);
        pos = viewer_advance_line(pos);
    }
    viewer_line_ofs_[idx] = static_cast<uint16_t>(viewer_len_);
    viewer_line_count_ = idx;
    return true;
}

void SystemState::open_file_viewer(const char *full_path, const char *display_name) {
    close_file_viewer();
    viewer_active_ = true;

    if (display_name != nullptr) {
        strncpy(viewer_name_, display_name, sizeof(viewer_name_) - 1U);
        viewer_name_[sizeof(viewer_name_) - 1U] = '\0';
    }

    flint::pal::fs::File fp{};
    uint32_t bytes_read = 0U;
    flint::pal::fs::Status res = flint::pal::fs::open(fp, full_path, flint::pal::fs::OpenMode::Read);
    if (res == flint::pal::fs::Status::Ok) {
        viewer_file_size_ = flint::pal::fs::size(fp);
        const uint32_t to_read = (viewer_file_size_ > kViewerMaxBytes)
                                     ? kViewerMaxBytes : viewer_file_size_;
        if (to_read > 0U) {
            viewer_buf_ = static_cast<char *>(malloc(to_read + 1U));
            res = (viewer_buf_ != nullptr)
                      ? flint::pal::fs::read(fp, viewer_buf_, to_read, &bytes_read)
                      : flint::pal::fs::Status::IoError;
        }
        const auto close_res = flint::pal::fs::close(fp);
        if (res == flint::pal::fs::Status::Ok) {
            res = close_res;
        }
    }

    if (res != flint::pal::fs::Status::Ok) {
        free(viewer_buf_);
        viewer_buf_ = nullptr;
        viewer_error_ = ViewerError::ReadErr;
        return;
    }
    if (bytes_read == 0U) {
        free(viewer_buf_);
        viewer_buf_ = nullptr;
        return;
    }

    viewer_len_ = bytes_read;
    viewer_buf_[viewer_len_] = '\0';
    if (!viewer_build_line_index()) {
        free(viewer_buf_);
        viewer_buf_ = nullptr;
        viewer_len_ = 0U;
        viewer_error_ = ViewerError::Oom;
    }
}

void SystemState::fm_ensure_visible() {
    if (fm_count_ == 0U) {
        fm_sel_ = 0U;
        fm_scroll_ = 0U;
        return;
    }
    if (fm_sel_ >= fm_count_) {
        fm_sel_ = fm_count_ - 1U;
    }
    const uint32_t vis = viewport_.files_visible_rows;
    if (fm_sel_ < fm_scroll_) {
        fm_scroll_ = fm_sel_;
    } else if (fm_sel_ >= fm_scroll_ + vis) {
        fm_scroll_ = fm_sel_ - vis + 1U;
    }
    if (fm_count_ > vis) {
        const uint32_t max_sc = fm_count_ - vis;
        if (fm_scroll_ > max_sc) fm_scroll_ = max_sc;
    } else {
        fm_scroll_ = 0U;
    }
}

bool SystemState::fm_go_parent() {
    if (fm_path_buf_ == nullptr || fm_path_buf_[1] == '\0') {
        return false;
    }
    fm_path_buf_[strlen(fm_path_buf_) - 1U] = '\0';
    strrchr(fm_path_buf_, '/')[1] = '\0';
    refresh_dir();
    return true;
}

bool SystemState::fm_append_path(const char *name, size_t path_len, bool directory) {
    const size_t name_len = strlen(name);
    if (name_len + (directory ? 2U : 1U) > kFmPathMax - path_len) {
        fm_notice_ = FmNotice::PathLong;
        return false;
    }
    memcpy(fm_path_buf_ + path_len, name, name_len);
    path_len += name_len;
    if (directory) {
        fm_path_buf_[path_len++] = '/';
    }
    fm_path_buf_[path_len] = '\0';
    return true;
}

uint8_t SystemState::fm_activate_selected() {
    if (fm_count_ == 0U && fm_notice_ != FmNotice::None) {
        if (fm_path_buf_ == nullptr) {
            open_file_manager();
        } else {
            refresh_dir();
        }
        return kDirtyFull;
    }
    if (fm_count_ == 0U || fm_entries_ == nullptr || fm_sel_ >= fm_count_ || fm_path_buf_ == nullptr) {
        return kDirtyNone;
    }
    const FmEntry &entry = fm_entries_[fm_sel_];
    if (entry.name == nullptr || entry.name[0] == '\0') {
        return kDirtyNone;
    }

    const size_t path_len = strlen(fm_path_buf_);
    if (!fm_append_path(entry.name, path_len, entry.is_dir)) {
        return kDirtyContent;
    }
    if (entry.is_dir) {
        refresh_dir();
    } else {
        fm_notice_ = FmNotice::None;
        open_file_viewer(fm_path_buf_, entry.name);
        fm_path_buf_[path_len] = '\0';
    }
    return kDirtyFull;
}

StepResult SystemState::fm_request_delete() {
    StepResult res{};
    res.clear_modifiers = true;
    if (fm_count_ == 0U || fm_entries_ == nullptr || fm_sel_ >= fm_count_ || fm_path_buf_ == nullptr) {
        return res;
    }
    const FmEntry &entry = fm_entries_[fm_sel_];
    if (entry.name == nullptr || entry.name[0] == '\0' ||
        strcmp(entry.name, ".") == 0 || strcmp(entry.name, "..") == 0) {
        return res;
    }

    const size_t path_len = strlen(fm_path_buf_);
    if (!fm_append_path(entry.name, path_len, false)) {
        res.dirty = kDirtyContent;
        return res;
    }
    delete_pending_ = true;
    delete_saved_path_len_ = path_len;
    delete_target_ = {entry.name, entry.is_dir};
    res.effect = SideEffect::ConfirmDelete;
    return res;
}

void SystemState::set_ensure_visible() {
    constexpr int kCount = static_cast<int>(SettingRow::Count);
    const int vis = static_cast<int>(viewport_.settings_visible_rows);
    if (set_sel_ < 0) set_sel_ = 0;
    if (set_sel_ >= kCount) set_sel_ = kCount - 1;
    if (set_sel_ < set_scroll_) set_scroll_ = set_sel_;
    if (set_sel_ >= set_scroll_ + vis) set_scroll_ = set_sel_ - vis + 1;
    const int max_sc = (kCount > vis) ? (kCount - vis) : 0;
    if (set_scroll_ < 0) set_scroll_ = 0;
    if (set_scroll_ > max_sc) set_scroll_ = max_sc;
}

uint8_t SystemState::adjust_setting(int dir) {
    switch (static_cast<SettingRow>(set_sel_)) {
    case SettingRow::Language: {
        const int cur = config_get_language();
        config_set_language((cur == LANG_CHINESE) ? LANG_ENGLISH : LANG_CHINESE);
        return kDirtyFull;
    }
    case SettingRow::Power: {
        if constexpr (!flint::pal::caps().has_power_save) {
            return kDirtyNone;
        } else {
            const char ps = config_get_power_save();
            const char next_ps = (dir >= 0)
                                     ? ((ps == ' ') ? 'S' : ((ps == 'S') ? 'L' : ' '))
                                     : ((ps == ' ') ? 'L' : ((ps == 'L') ? 'S' : ' '));
            config_set_power_save(next_ps);
            flint::pal::power::set_power_policy(
                flint::pal::power::policy_from_config_char(next_ps));
            return kDirtyFull;
        }
    }
    case SettingRow::Contrast: {
        if constexpr (!flint::pal::caps().has_contrast) {
            return kDirtyNone;
        } else {
            const int cur = config_get_contrast();
            const int next = kContrast.clamp(cur + (dir >= 0 ? kContrast.step : -kContrast.step));
            config_set_contrast(next);
            flint::pal::display::set_contrast(static_cast<uint32_t>(next));
            return kDirtyContent;
        }
    }
    case SettingRow::Theme: {
        if constexpr (flint::pal::display::kFormat == flint::pal::PixelFormat::Rgb565) {
            const bool next = !config_get_grayscale();
            config_set_grayscale(next);
            flint::pal::display::set_grayscale(next);
            return kDirtyFull;
        } else {
            return kDirtyNone;
        }
    }
    case SettingRow::AutoOff: {
        if constexpr (!flint::pal::caps().has_battery) {
            return kDirtyNone;
        } else {
            static constexpr uint8_t kAutoOffSteps[4] = {0, 5, 10, 15};
            const uint8_t cur = static_cast<uint8_t>(config_get_auto_off_min());
            int idx = 0;
            for (int i = 0; i < 4; ++i) {
                if (kAutoOffSteps[i] == cur) {
                    idx = i;
                    break;
                }
            }
            idx = (dir >= 0) ? ((idx + 1) & 3) : ((idx + 3) & 3);
            config_set_auto_off_min(kAutoOffSteps[idx]);
            return kDirtyContent;
        }
    }
    case SettingRow::MemSwap: {
        if constexpr (!flint::pal::caps().has_swap) {
            return kDirtyNone;
        } else {
            flint::pal::sysinfo::MemStats mem{};
            flint::pal::sysinfo::get_mem_stats(mem);
            if (!mem.swap_enabled) {
                flint::pal::sysinfo::set_swap_enabled(true);
                config_set_enable_mem_swap(true);
                swap_reboot_notice_until_ = 0U;
            } else if (mem.swap_active) {
                config_set_enable_mem_swap(false);
                swap_reboot_notice_until_ = flint::pal::os::ticks_ms() + 2500U;
            } else {
                flint::pal::sysinfo::set_swap_enabled(false);
                config_set_enable_mem_swap(false);
                swap_reboot_notice_until_ = 0U;
            }
            return kDirtyFull;
        }
    }
    case SettingRow::AutoStart: {
        const int am = config_get_auto_start();
        config_set_auto_start((am == AUTO_START_CALC) ? AUTO_START_OFF : AUTO_START_CALC);
        return kDirtyContent;
    }
    case SettingRow::Clock: {
        if constexpr (!flint::pal::caps().has_rtc_write) {
            return kDirtyNone;
        } else {
            clock_edit_mode_ = true;
            clock_edit_field_ = 0;
            return kDirtyContent | kDirtySoftkey;
        }
    }
    case SettingRow::UsbCharge: {
        if constexpr (flint::pal::caps().has_usb_charge) {
            const bool next = !config_get_enable_charge();
            config_set_enable_charge(next);
            flint::pal::power::set_usb_charge(next);
            return kDirtyFull;
        } else {
            flint::pal::power::set_usb_charge(false);
            return kDirtyNone;
        }
    }
    default:
        return kDirtyNone;
    }
}

}  // namespace flint::sys
