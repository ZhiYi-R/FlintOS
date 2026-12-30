/**
 * @file Core/system/SystemState.hpp
 * @brief Pure headless System state machine driven by semantic commands.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "services/AppHandoff.hpp"

namespace flint::sys {

enum class Page : uint8_t {
    Apps = 0,
    Files = 1,
    Term = 2,
    Sys = 3,
    Set = 4,
    Info = 5,
    Count = 6,
};

enum class SettingRow : uint8_t {
    Language = 0,
    Power,
    Contrast,
    Theme,
    AutoOff,
    MemSwap,
    AutoStart,
    Clock,
    UsbCharge,
    Count,
};

enum class InputContext : uint8_t {
    Apps = 0,
    Files,
    FileViewer,
    Term,
    Sys,
    Set,
    SetClockEdit,
    Info,
};

enum DirtyFlag : uint8_t {
    kDirtyNone = 0x00U,
    kDirtyTopBar = 0x01U,
    kDirtyContent = 0x02U,
    kDirtySoftkey = 0x04U,
    kDirtyFull = 0x07U,
};

enum class SideEffect : uint8_t {
    None = 0,
    LaunchCalc,
    LaunchSurface3D,
    LaunchEe,
    LaunchSolver,
    LaunchMatrix,
    LaunchProb,
    LaunchRef,
    RequestShutdown,
    RequestReboot,
    ConfirmDelete,
    TermClearInput,
    TermBackspace,
    TermInsertText,
    TermRecallHistory,
};

enum class FmNotice : uint8_t {
    None = 0,
    Oom,
    ReadErr,
    PathLong,
    DeleteErr,
};

enum class ViewerError : uint8_t {
    None = 0,
    ReadErr,
    Oom,
};

enum class ShutdownStatus : uint8_t {
    Quit = 0,
    WokeFromStandby,
    SyncFailed,
    PowerOffFailed,
};

struct ViewportMetrics {
    uint16_t files_visible_rows = 5U;
    uint16_t settings_visible_rows = 5U;
    uint16_t viewer_cols = 40U;
    uint16_t viewer_visible_lines = 11U;
    uint16_t viewer_truncated_lines = 10U;
};

struct FmEntry {
    char *name;
    uint32_t size;
    bool is_dir;
};

struct DeleteTarget {
    const char *name = nullptr;
    bool is_dir = false;
};

struct TermOutput {
    void *ctx = nullptr;
    void (*puts)(void *ctx, const char *s) = nullptr;
    void (*clear)(void *ctx) = nullptr;
};

enum class SysCmdKind : uint8_t {
    None = 0,
    GoHome,
    Back,
    SwitchPage,
    LaunchCalc,
    LaunchSurface3D,
    LaunchApp,
    RequestShutdown,
    NavUp,
    NavDown,
    NavLeft,
    NavRight,
    PageUp,
    PageDown,
    Activate,
    HomeResetFocus,
    FilesGoParent,
    FilesDeleteRequest,
    ViewerTop,
    SettingsAdjustPrev,
    SettingsAdjustNext,
    ClockDec,
    ClockInc,
    ClockPrevField,
    ClockNextField,
    ClockDone,
    TermHistoryPrev,
    TermHistoryNext,
    TermClearInput,
    TermBackspace,
    TermInsertText,
};

struct SysCommand {
    SysCmdKind kind = SysCmdKind::None;
    Page target_page = Page::Apps;
    flint::services::handoff::AppId target_app = flint::services::handoff::AppId::None;
    const char *text = nullptr;

    static constexpr SysCommand simple(SysCmdKind k) noexcept {
        return SysCommand{k, Page::Apps, flint::services::handoff::AppId::None, nullptr};
    }

    static constexpr SysCommand switch_page(Page p) noexcept {
        return SysCommand{SysCmdKind::SwitchPage, p, flint::services::handoff::AppId::None, nullptr};
    }

    static constexpr SysCommand launch_app(flint::services::handoff::AppId app) noexcept {
        return SysCommand{SysCmdKind::LaunchApp, Page::Apps, app, nullptr};
    }

    static constexpr SysCommand term_text(const char *t) noexcept {
        return SysCommand{SysCmdKind::TermInsertText, Page::Apps, flint::services::handoff::AppId::None, t};
    }
};

struct StepResult {
    uint8_t dirty = kDirtyNone;
    SideEffect effect = SideEffect::None;
    bool clear_modifiers = false;
    const char *text_payload = nullptr;
};

class SystemState {
public:
    static constexpr int kHomeAppCols = 4;
    static constexpr int kHomeAppRows = 2;
    static constexpr int kHomeAppCount = 8;
    static constexpr uint32_t kFmPathMax = 2048U;
    static constexpr uint32_t kFmMaxEntries = 256U;
    static constexpr uint32_t kFmNameArenaBytes = 4096U;
    static constexpr uint32_t kViewerMaxBytes = 4096U;
    static constexpr int kTermHistMax = 4;
    static constexpr size_t kTermHistLineBytes = 80U;

    SystemState() noexcept = default;
    ~SystemState();

    SystemState(const SystemState &) = delete;
    SystemState &operator=(const SystemState &) = delete;

    void set_viewport(const ViewportMetrics &m);
    const ViewportMetrics &viewport() const noexcept { return viewport_; }

    void apply_boot_config();
    bool should_auto_start_calc(bool skip_requested) const;

    void notify_user_activity();
    bool check_auto_power_off(bool *woke_from_standby = nullptr);
    ShutdownStatus try_sync_and_power_off(void (*before_power_off)() = nullptr);
    void execute_reboot();

    void sync_1hz_baseline(uint32_t rtc_sec, bool session_clock = false);
    StepResult tick_1hz(uint32_t now_ms, uint32_t rtc_sec, bool *woke_from_standby = nullptr,
                        bool session_clock = false);
    uint8_t on_force_refresh();

    InputContext input_context() const noexcept;
    void switch_page(Page new_page);
    void prepare_launch_calc();
    void on_return_from_surface();
    void on_return_from_app();
    bool set_home_sel(int idx) noexcept;
    StepResult dispatch(const SysCommand &cmd);

    bool has_pending_delete() const noexcept { return delete_pending_; }
    DeleteTarget pending_delete_target() const noexcept;
    uint8_t cancel_delete();
    uint8_t commit_delete();

    SideEffect exec_term_command(const char *cmdline, const TermOutput &out);

    /* Pure formatting and clock helpers */
    static void format_human_size(uint32_t bytes, char *out, size_t max_len);
    static void format_time_hms(char *out, size_t max_len);
    static void format_time_hm(char *out, size_t max_len);
    static void adjust_clock_field(int field, int delta);

    /* Read-only ViewModel getters */
    Page page() const noexcept { return page_; }
    Page last_desktop_page() const noexcept { return last_desktop_page_; }
    int home_sel() const noexcept { return home_sel_; }
    int set_sel() const noexcept { return set_sel_; }
    int set_scroll() const noexcept { return set_scroll_; }
    bool clock_edit_mode() const noexcept { return clock_edit_mode_; }
    int clock_edit_field() const noexcept { return clock_edit_field_; }
    bool swap_reboot_notice_active(uint32_t now_ms) const noexcept;

    uint32_t sys_disk_total_kb() const noexcept { return sys_disk_total_kb_; }
    uint32_t sys_disk_used_kb() const noexcept { return sys_disk_used_kb_; }
    bool sys_disk_valid() const noexcept { return sys_disk_valid_; }

    const char *fm_path() const noexcept { return (fm_path_buf_ != nullptr) ? fm_path_buf_ : "/"; }
    FmNotice fm_notice() const noexcept { return fm_notice_; }
    const FmEntry *fm_entries() const noexcept { return fm_entries_; }
    uint32_t fm_count() const noexcept { return fm_count_; }
    uint32_t fm_sel() const noexcept { return fm_sel_; }
    uint32_t fm_scroll() const noexcept { return fm_scroll_; }

    bool viewer_active() const noexcept { return viewer_active_; }
    const char *viewer_buf() const noexcept { return viewer_buf_; }
    uint32_t viewer_len() const noexcept { return viewer_len_; }
    uint32_t viewer_file_size() const noexcept { return viewer_file_size_; }
    const uint16_t *viewer_line_ofs() const noexcept { return viewer_line_ofs_; }
    uint32_t viewer_line_count() const noexcept { return viewer_line_count_; }
    uint32_t viewer_top() const noexcept { return viewer_top_; }
    uint32_t viewer_visible_lines() const noexcept;
    const char *viewer_name() const noexcept { return viewer_name_; }
    ViewerError viewer_error() const noexcept { return viewer_error_; }

    int term_hist_count() const noexcept { return term_hist_count_; }

private:
    void refresh_disk();
    void free_dir_entries();
    void close_file_viewer();
    void free_file_manager();
    void sort_dir_entries();
    void refresh_dir();
    void open_file_manager();
    uint32_t viewer_advance_line(uint32_t pos) const;
    bool viewer_build_line_index();
    void open_file_viewer(const char *full_path, const char *display_name);
    void fm_ensure_visible();
    bool fm_go_parent();
    bool fm_append_path(const char *name, size_t path_len, bool directory);
    uint8_t fm_activate_selected();
    StepResult fm_request_delete();
    void set_ensure_visible();
    uint8_t adjust_setting(int dir);
    bool move_home_focus(SysCmdKind kind);
    void record_term_history(const char *cmdline);

    ViewportMetrics viewport_{};

    Page page_ = Page::Apps;
    Page last_desktop_page_ = Page::Info;
    int home_sel_ = 0;
    int set_sel_ = 0;
    int set_scroll_ = 0;
    bool clock_edit_mode_ = false;
    int clock_edit_field_ = 0;
    uint32_t swap_reboot_notice_until_ = 0U;

    uint32_t last_activity_ms_ = 0U;
    bool low_batt_tracking_ = false;
    uint32_t low_batt_since_ms_ = 0U;
    uint32_t last_hm_ = 0U;
    uint32_t last_batt_dv_ = 0U;

    char term_hist_[kTermHistMax][kTermHistLineBytes]{};
    int term_hist_count_ = 0;
    int term_hist_pos_ = -1;

    uint32_t sys_disk_total_kb_ = 0U;
    uint32_t sys_disk_used_kb_ = 0U;
    bool sys_disk_valid_ = false;

    char *fm_path_buf_ = nullptr;
    FmNotice fm_notice_ = FmNotice::None;
    FmEntry *fm_entries_ = nullptr;
    char *fm_name_arena_ = nullptr;
    uint32_t fm_count_ = 0U;
    uint32_t fm_sel_ = 0U;
    uint32_t fm_scroll_ = 0U;

    bool delete_pending_ = false;
    size_t delete_saved_path_len_ = 0U;
    DeleteTarget delete_target_{};

    bool viewer_active_ = false;
    char *viewer_buf_ = nullptr;
    uint32_t viewer_len_ = 0U;
    uint32_t viewer_file_size_ = 0U;
    uint16_t *viewer_line_ofs_ = nullptr;
    uint32_t viewer_line_count_ = 0U;
    uint32_t viewer_top_ = 0U;
    char viewer_name_[64]{};
    ViewerError viewer_error_ = ViewerError::None;
};

}  // namespace flint::sys
