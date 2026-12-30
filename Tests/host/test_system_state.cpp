#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "SystemConfig.h"
#include "input/InputHelpers.hpp"
#include "pal/caps.hpp"
#include "pal/display.hpp"
#include "pal/fs.hpp"
#include "pal/input.hpp"
#include "pal/os.hpp"
#include "pal/power.hpp"
#include "pal/sysinfo.hpp"
#include "system/SystemState.hpp"
#include "system/UiClock.hpp"

// Controllable in-memory fake PAL for headless SystemState verification.
namespace fake {

struct VfsNode {
    bool is_dir = false;
    std::string data;
};

struct OpenFile {
    std::string path;
    bool writable = false;
    uint32_t pos = 0U;
};

struct OpenDir {
    std::vector<flint::pal::fs::Entry> entries;
    size_t idx = 0U;
};

std::map<std::string, VfsNode> g_vfs;
bool g_fs_mounted = true;
flint::pal::fs::Status g_sync_status = flint::pal::fs::Status::Ok;
flint::pal::fs::Status g_remove_status = flint::pal::fs::Status::Ok;
uint32_t g_total_kb = 10240U;
uint32_t g_free_kb = 6144U;

uint32_t g_ticks_ms = 1000U;
uint32_t g_rtc_sec = 12U * 3600U + 34U * 60U + 56U;
flint::pal::power::BatteryStatus g_batt{4100U, false, false};
flint::pal::power::PowerPolicy g_policy = flint::pal::power::PowerPolicy::Auto;
bool g_usb_charge = true;
int g_usb_charge_calls = 0;
uint32_t g_contrast = 62U;
int g_contrast_calls = 0;
bool g_grayscale = false;
int g_dvfs_pulses = 0;
bool g_standby_result = true;
int g_standby_calls = 0;
int g_power_off_calls = 0;
bool g_power_off_result = true;
int g_reboot_calls = 0;
bool g_should_quit = true;

flint::pal::sysinfo::MemStats g_mem{64U * 1024U, 256U * 1024U, 16U * 1024U, 128U * 1024U, 2.5f, false, false};

std::array<uint8_t, flint::pal::display::kFramebufferBytes> g_fb{};

std::string norm_path(const char *p) {
    if (!p || !*p) return "/";
    std::string s(p);
    while (s.size() > 1U && s.back() == '/') s.pop_back();
    if (s[0] != '/') s.insert(s.begin(), '/');
    return s;
}

std::string parent_of(const std::string &p) {
    if (p == "/") return "/";
    auto pos = p.rfind('/');
    if (pos == std::string::npos || pos == 0U) return "/";
    return p.substr(0U, pos);
}

std::string base_of(const std::string &p) {
    auto pos = p.rfind('/');
    return (pos == std::string::npos) ? p : p.substr(pos + 1U);
}

void reset() {
    g_vfs.clear();
    g_vfs["/"] = {true, {}};
    g_fs_mounted = true;
    g_sync_status = flint::pal::fs::Status::Ok;
    g_remove_status = flint::pal::fs::Status::Ok;
    g_total_kb = 10240U;
    g_free_kb = 6144U;
    g_ticks_ms = 1000U;
    g_rtc_sec = 12U * 3600U + 34U * 60U + 56U;
    g_batt = {4100U, false, false};
    g_policy = flint::pal::power::PowerPolicy::Auto;
    g_usb_charge = true;
    g_usb_charge_calls = 0;
    g_contrast = 62U;
    g_contrast_calls = 0;
    g_grayscale = false;
    g_dvfs_pulses = 0;
    g_standby_result = true;
    g_standby_calls = 0;
    g_power_off_calls = 0;
    g_power_off_result = true;
    g_reboot_calls = 0;
    g_should_quit = true;
    g_mem = {64U * 1024U, 256U * 1024U, 16U * 1024U, 128U * 1024U, 2.5f, false, false};
    config_reset_to_default();
}

}  // namespace fake

namespace flint::pal {

namespace display {
uint8_t *framebuffer() { return fake::g_fb.data(); }
void flush_rect(const uint8_t *, uint32_t, uint32_t, uint32_t, uint32_t) {}
void set_contrast(uint32_t contrast) {
    fake::g_contrast = contrast;
    ++fake::g_contrast_calls;
}
void set_grayscale(bool enabled) {
    fake::g_grayscale = enabled;
}
void set_indicators(IndicatorState) {}
}  // namespace display

namespace input {
bool pop_event(KeyEvent &) { return false; }
bool is_key_down(Key) { return false; }
void drain() {}
}  // namespace input

namespace os {
uint32_t ticks_ms() { return fake::g_ticks_ms; }
void sleep_ms(uint32_t ms) { fake::g_ticks_ms += ms; }
void yield_tick() {}
void enter_critical() {}
void exit_critical() {}
bool sem_init(BinarySem &sem, SemSlot) {
    static int token = 1;
    sem.handle = &token;
    return true;
}
void sem_destroy(BinarySem &sem) { sem.handle = nullptr; }
void sem_give(BinarySem &) {}
bool sem_take(BinarySem &) { return true; }
bool start_cas_worker(void (*)(void *), void *) { return false; }
void join_cas_worker() {}
void cas_worker_finish() {}
void *try_borrow_cas_scratch(size_t) { return nullptr; }
void release_cas_scratch() {}
uint32_t task_count() { return 3U; }
void print_task_stats() {}
void check_ui_suspend_point() {}
}  // namespace os

namespace fs {
bool is_mounted() { return fake::g_fs_mounted; }
Status mount() { return fake::g_fs_mounted ? Status::Ok : Status::NoFilesystem; }
Status format() { return Status::Ok; }
Status sync_storage() { return fake::g_sync_status; }

Status open(File &f, const char *path, OpenMode mode) {
    f.handle = nullptr;
    if (!fake::g_fs_mounted) return Status::NoFilesystem;
    const std::string p = fake::norm_path(path);
    if (mode == OpenMode::Read) {
        auto it = fake::g_vfs.find(p);
        if (it == fake::g_vfs.end() || it->second.is_dir) return Status::NoFile;
        f.handle = new fake::OpenFile{p, false, 0U};
        return Status::Ok;
    }
    const std::string par = fake::parent_of(p);
    auto pit = fake::g_vfs.find(par);
    if (pit == fake::g_vfs.end() || !pit->second.is_dir) return Status::NoFile;
    fake::g_vfs[p] = {false, {}};
    f.handle = new fake::OpenFile{p, true, 0U};
    return Status::Ok;
}

Status read(File &f, void *buf, uint32_t len, uint32_t *out_read) {
    if (out_read) *out_read = 0U;
    if (!f.handle) return Status::Invalid;
    auto *of = static_cast<fake::OpenFile *>(f.handle);
    auto it = fake::g_vfs.find(of->path);
    if (it == fake::g_vfs.end()) return Status::NoFile;
    const std::string &d = it->second.data;
    if (of->pos >= d.size()) return Status::Ok;
    const uint32_t n = std::min<uint32_t>(len, static_cast<uint32_t>(d.size() - of->pos));
    memcpy(buf, d.data() + of->pos, n);
    of->pos += n;
    if (out_read) *out_read = n;
    return Status::Ok;
}

Status write(File &f, const void *buf, uint32_t len, uint32_t *out_written) {
    if (out_written) *out_written = 0U;
    if (!f.handle) return Status::Invalid;
    auto *of = static_cast<fake::OpenFile *>(f.handle);
    if (!of->writable) return Status::Denied;
    std::string &d = fake::g_vfs[of->path].data;
    if (of->pos + len > d.size()) d.resize(of->pos + len);
    memcpy(d.data() + of->pos, buf, len);
    of->pos += len;
    if (out_written) *out_written = len;
    return Status::Ok;
}

Status seek(File &f, uint32_t offset) {
    if (!f.handle) return Status::Invalid;
    static_cast<fake::OpenFile *>(f.handle)->pos = offset;
    return Status::Ok;
}

uint32_t size(const File &f) {
    if (!f.handle) return 0U;
    auto *of = static_cast<fake::OpenFile *>(f.handle);
    auto it = fake::g_vfs.find(of->path);
    return (it != fake::g_vfs.end()) ? static_cast<uint32_t>(it->second.data.size()) : 0U;
}

Status sync(File &) { return fake::g_sync_status; }

Status close(File &f) {
    delete static_cast<fake::OpenFile *>(f.handle);
    f.handle = nullptr;
    return Status::Ok;
}

bool exists(const char *path) {
    return fake::g_vfs.count(fake::norm_path(path)) > 0U;
}

Status remove(const char *path) {
    if (fake::g_remove_status != Status::Ok) return fake::g_remove_status;
    const std::string p = fake::norm_path(path);
    auto it = fake::g_vfs.find(p);
    if (it == fake::g_vfs.end()) return Status::NoFile;
    if (it->second.is_dir) return Status::Denied;
    fake::g_vfs.erase(it);
    return Status::Ok;
}

Status remove_recursive(const char *path) {
    if (fake::g_remove_status != Status::Ok) return fake::g_remove_status;
    const std::string p = fake::norm_path(path);
    if (fake::g_vfs.count(p) == 0U) return Status::NoFile;
    const std::string prefix = (p == "/") ? "/" : (p + "/");
    for (auto it = fake::g_vfs.begin(); it != fake::g_vfs.end();) {
        if (it->first == p || it->first.rfind(prefix, 0U) == 0U) {
            it = fake::g_vfs.erase(it);
        } else {
            ++it;
        }
    }
    return Status::Ok;
}

Status mkdir(const char *path) {
    fake::g_vfs[fake::norm_path(path)] = {true, {}};
    return Status::Ok;
}

Status opendir(Dir &d, const char *path) {
    d.handle = nullptr;
    if (!fake::g_fs_mounted) return Status::NoFilesystem;
    const std::string p = fake::norm_path(path);
    auto it = fake::g_vfs.find(p);
    if (it == fake::g_vfs.end() || !it->second.is_dir) return Status::NoFile;
    auto *od = new fake::OpenDir{};
    for (const auto &kv : fake::g_vfs) {
        if (kv.first == "/") continue;
        if (fake::parent_of(kv.first) == p) {
            Entry e{};
            const std::string name = fake::base_of(kv.first);
            strncpy(e.name, name.c_str(), sizeof(e.name) - 1U);
            e.is_dir = kv.second.is_dir;
            e.size = kv.second.is_dir ? 0U : static_cast<uint32_t>(kv.second.data.size());
            od->entries.push_back(e);
        }
    }
    d.handle = od;
    return Status::Ok;
}

Status readdir(Dir &d, Entry &out, bool *has_entry) {
    if (has_entry) *has_entry = false;
    if (!d.handle) return Status::Invalid;
    auto *od = static_cast<fake::OpenDir *>(d.handle);
    if (od->idx >= od->entries.size()) return Status::Ok;
    out = od->entries[od->idx++];
    if (has_entry) *has_entry = true;
    return Status::Ok;
}

Status closedir(Dir &d) {
    delete static_cast<fake::OpenDir *>(d.handle);
    d.handle = nullptr;
    return Status::Ok;
}

Status get_space(SpaceInfo &out) {
    if (!fake::g_fs_mounted) return Status::NoFilesystem;
    out = {fake::g_total_kb, fake::g_free_kb};
    return Status::Ok;
}
}  // namespace fs

namespace power {
BatteryStatus battery_status() { return fake::g_batt; }
uint32_t cpu_freq_mhz() { return 262U; }
int32_t core_temp_c() { return 37; }
uint32_t rtc_get_sec() { return fake::g_rtc_sec; }
void rtc_set_sec(uint32_t sec) { fake::g_rtc_sec = sec; }
void set_power_policy(PowerPolicy policy) { fake::g_policy = policy; }
void set_usb_charge(bool enable) {
    fake::g_usb_charge = enable;
    ++fake::g_usb_charge_calls;
}
void perf_hint_acquire(PerfHint) {}
void perf_hint_release(PerfHint) {}
void perf_pulse_interactive() { ++fake::g_dvfs_pulses; }
PerfStatus perf_status() { return {2U, 3U, 45U}; }
size_t format_perf_detail(char *buf, size_t buf_size) {
    if (buf && buf_size > 0U) {
        return static_cast<size_t>(snprintf(buf, buf_size, "BO:0"));
    }
    return 0U;
}
void reboot() { ++fake::g_reboot_calls; }
bool power_off() {
    ++fake::g_power_off_calls;
    return fake::g_power_off_result;
}
bool standby() {
    ++fake::g_standby_calls;
    return fake::g_standby_result;
}
bool should_quit() { return fake::g_should_quit; }
}  // namespace power

namespace sysinfo {
void get_mem_stats(MemStats &out) { out = fake::g_mem; }
void set_swap_enabled(bool enable) { fake::g_mem.swap_enabled = enable; }
size_t format_heap_detail(char *buf, size_t buf_size) {
    if (buf && buf_size > 0U) {
        return static_cast<size_t>(snprintf(buf, buf_size, "48K+16K"));
    }
    return 0U;
}
CasSlabRegion get_cas_slab() { return {nullptr, nullptr, nullptr, nullptr}; }
void poll_events() {}
}  // namespace sysinfo

}  // namespace flint::pal

using flint::input::AlphaMode;
using flint::input::KeyRepeater;
using flint::input::ShiftMode;
using flint::input::StickyModifier;
using namespace flint::sys;

static void test_input_helpers() {
    StickyModifier mod;
    assert(!mod.any());
    mod.toggle_primary_shift();
    assert(mod.shift() == ShiftMode::Primary && mod.has_shift());
    mod.toggle_secondary_shift();
    assert(mod.shift() == ShiftMode::Secondary);
    assert(mod.consume_shift());
    assert(!mod.consume_shift());

    mod.cycle_alpha();
    assert(mod.alpha() == AlphaMode::Lower);
    mod.cycle_alpha();
    assert(mod.alpha() == AlphaMode::Upper);
    mod.cycle_alpha();
    assert(mod.alpha() == AlphaMode::None);

    mod.toggle_primary_shift();
    mod.cycle_alpha();
    assert(mod.clear_all());
    assert(!mod.any() && !mod.clear_all());

    // KeyRepeater including 32-bit wraparound
    KeyRepeater<int, -1> rep(260U, 55U);
    assert(!rep.active());
    rep.press(7, 0xFFFFFF80U);
    assert(rep.active() && rep.held() == 7);
    assert(!rep.poll(0xFFFFFF80U + 259U, true));
    assert(rep.poll(0xFFFFFF80U + 260U, true));
    assert(!rep.poll(0xFFFFFF80U + 300U, true));
    assert(rep.poll(0xFFFFFF80U + 315U, true));
    rep.release(99);
    assert(rep.active());
    rep.release(7);
    assert(!rep.active());
    rep.press(3, 100U);
    assert(!rep.poll(500U, false));
    assert(!rep.active());
}

static void test_desktop_navigation() {
    fake::reset();
    SystemState sys;
    assert(sys.page() == Page::Apps);
    assert(sys.home_sel() == 0);
    assert(sys.should_auto_start_calc(false));
    assert(!sys.should_auto_start_calc(true));

    // Move across 4x2 EE CAS grid and launch Apps / Files
    auto r = sys.dispatch(SysCommand::simple(SysCmdKind::NavRight));
    assert(r.dirty == kDirtyContent && sys.home_sel() == 1);
    r = sys.dispatch(SysCommand::simple(SysCmdKind::Activate));
    assert(r.effect == SideEffect::LaunchSurface3D && r.clear_modifiers);

    r = sys.dispatch(SysCommand::simple(SysCmdKind::NavRight));
    assert(r.dirty == kDirtyContent && sys.home_sel() == 2);
    r = sys.dispatch(SysCommand::simple(SysCmdKind::Activate));
    assert(r.effect == SideEffect::LaunchEe);

    r = sys.dispatch(SysCommand::simple(SysCmdKind::NavRight));
    assert(r.dirty == kDirtyContent && sys.home_sel() == 3);
    r = sys.dispatch(SysCommand::simple(SysCmdKind::Activate));
    assert(r.effect == SideEffect::LaunchSolver);

    // Move down to row 1: 3 -> 7 (Files)
    r = sys.dispatch(SysCommand::simple(SysCmdKind::NavDown));
    assert(r.dirty == kDirtyContent && sys.home_sel() == 7);
    r = sys.dispatch(SysCommand::simple(SysCmdKind::Activate));
    assert(r.dirty == kDirtyFull && r.clear_modifiers && sys.page() == Page::Files);

    // Direct page switch to Sys & Back toggle
    r = sys.dispatch(SysCommand::switch_page(Page::Sys));
    assert(r.dirty == kDirtyFull && sys.page() == Page::Sys);
    assert(sys.sys_disk_valid() && sys.sys_disk_total_kb() == 10240U);

    // Back toggles Apps <-> last_desktop_page
    r = sys.dispatch(SysCommand::simple(SysCmdKind::Back));
    assert(r.dirty == kDirtyFull && sys.page() == Page::Apps);
    assert(sys.last_desktop_page() == Page::Sys);
    r = sys.dispatch(SysCommand::simple(SysCmdKind::Back));
    assert(r.dirty == kDirtyFull && sys.page() == Page::Sys);

    // GoHome resets focus to 0 (Calc)
    r = sys.dispatch(SysCommand::simple(SysCmdKind::GoHome));
    assert(r.dirty == kDirtyFull && sys.page() == Page::Apps && sys.home_sel() == 0);
    r = sys.dispatch(SysCommand::simple(SysCmdKind::Activate));
    assert(r.effect == SideEffect::LaunchCalc);

    // Row 1 apps: Matrix(4), Prob(5), Ref(6)
    sys.dispatch(SysCommand::simple(SysCmdKind::NavDown));
    assert(sys.home_sel() == 4);
    assert(sys.dispatch(SysCommand::simple(SysCmdKind::Activate)).effect == SideEffect::LaunchMatrix);
    sys.dispatch(SysCommand::simple(SysCmdKind::NavRight));
    assert(sys.home_sel() == 5);
    assert(sys.dispatch(SysCommand::simple(SysCmdKind::Activate)).effect == SideEffect::LaunchProb);
    sys.dispatch(SysCommand::simple(SysCmdKind::NavRight));
    assert(sys.home_sel() == 6);
    assert(sys.dispatch(SysCommand::simple(SysCmdKind::Activate)).effect == SideEffect::LaunchRef);

    // Direct LaunchApp command
    r = sys.dispatch(SysCommand::launch_app(flint::services::handoff::AppId::Ee));
    assert(r.effect == SideEffect::LaunchEe && r.clear_modifiers);

    sys.on_return_from_surface();
    assert(sys.home_sel() == 0);

    // HomeResetFocus dirty check
    assert(sys.dispatch(SysCommand::simple(SysCmdKind::HomeResetFocus)).dirty == kDirtyNone);
    sys.dispatch(SysCommand::simple(SysCmdKind::NavRight));
    assert(sys.dispatch(SysCommand::simple(SysCmdKind::HomeResetFocus)).dirty == kDirtyContent);
    assert(sys.home_sel() == 0);
}

static void test_settings_and_clock() {
    fake::reset();
    SystemState sys;
    sys.apply_boot_config();
    assert(!fake::g_usb_charge && fake::g_usb_charge_calls == 1);
    assert(fake::g_contrast == 62U);

    sys.dispatch(SysCommand::switch_page(Page::Set));
    assert(sys.input_context() == InputContext::Set);

    // Language toggle -> kDirtyFull
    const int orig_lang = config_get_language();
    auto r = sys.dispatch(SysCommand::simple(SysCmdKind::SettingsAdjustNext));
    assert(r.dirty == kDirtyFull && config_get_language() != orig_lang);

    // Power policy cycle -> kDirtyFull
    sys.dispatch(SysCommand::simple(SysCmdKind::NavDown));
    assert(sys.set_sel() == static_cast<int>(SettingRow::Power));
    r = sys.dispatch(SysCommand::simple(SysCmdKind::SettingsAdjustNext));
    assert(r.dirty == kDirtyFull && config_get_power_save() == 'L');
    assert(fake::g_policy == flint::pal::power::PowerPolicy::Eco);
    r = sys.dispatch(SysCommand::simple(SysCmdKind::SettingsAdjustPrev));
    assert(r.dirty == kDirtyFull && config_get_power_save() == 'S');

    // Contrast clamp -> kDirtyContent
    sys.dispatch(SysCommand::simple(SysCmdKind::NavDown));
    assert(sys.set_sel() == static_cast<int>(SettingRow::Contrast));
    config_set_contrast(110);
    r = sys.dispatch(SysCommand::simple(SysCmdKind::SettingsAdjustNext));
    assert(r.dirty == kDirtyContent && config_get_contrast() == 110);
    r = sys.dispatch(SysCommand::simple(SysCmdKind::SettingsAdjustPrev));
    assert(r.dirty == kDirtyContent && config_get_contrast() == 105 && fake::g_contrast == 105U);

    // Theme (no-op on non-RGB565 host fake, config persistence round-trips)
    sys.dispatch(SysCommand::simple(SysCmdKind::NavDown));
    assert(sys.set_sel() == static_cast<int>(SettingRow::Theme));
    r = sys.dispatch(SysCommand::simple(SysCmdKind::SettingsAdjustNext));
    assert(r.dirty == kDirtyNone && !fake::g_grayscale);
    config_set_grayscale(true);
    config_save();
    config_reset_to_default();
    assert(!config_get_grayscale());
    config_load();
    assert(config_get_grayscale());
    config_set_grayscale(false);
    config_save();

    // AutoOff cycle {0, 5, 10, 15}
    sys.dispatch(SysCommand::simple(SysCmdKind::NavDown));
    assert(sys.set_sel() == static_cast<int>(SettingRow::AutoOff));
    assert(config_get_auto_off_min() == 10);
    assert(sys.dispatch(SysCommand::simple(SysCmdKind::SettingsAdjustNext)).dirty == kDirtyContent);
    assert(config_get_auto_off_min() == 15);
    sys.dispatch(SysCommand::simple(SysCmdKind::SettingsAdjustNext));
    assert(config_get_auto_off_min() == 0);

    // MemSwap active -> sets reboot notice expiring after 2500 ms
    sys.dispatch(SysCommand::simple(SysCmdKind::NavDown));
    assert(sys.set_sel() == static_cast<int>(SettingRow::MemSwap));
    fake::g_mem.swap_enabled = true;
    fake::g_mem.swap_active = true;
    fake::g_ticks_ms = 5000U;
    r = sys.dispatch(SysCommand::simple(SysCmdKind::Activate));
    assert(r.dirty == kDirtyFull && !config_get_enable_mem_swap());
    assert(sys.swap_reboot_notice_active(5500U));
    assert(!sys.swap_reboot_notice_active(7600U));
    r = sys.tick_1hz(7600U, fake::g_rtc_sec);
    assert((r.dirty & kDirtyContent) != 0U);
    assert(!sys.swap_reboot_notice_active(7600U));

    // AutoStart toggle
    sys.dispatch(SysCommand::simple(SysCmdKind::NavDown));
    assert(sys.set_sel() == static_cast<int>(SettingRow::AutoStart));
    assert(sys.dispatch(SysCommand::simple(SysCmdKind::Activate)).dirty == kDirtyContent);
    assert(config_get_auto_start() == AUTO_START_OFF);

    // Clock edit enter / adjust / field wrap / done
    sys.dispatch(SysCommand::simple(SysCmdKind::NavDown));
    assert(sys.set_sel() == static_cast<int>(SettingRow::Clock));
    r = sys.dispatch(SysCommand::simple(SysCmdKind::Activate));
    assert(r.dirty == (kDirtyContent | kDirtySoftkey));
    assert(sys.input_context() == InputContext::SetClockEdit);
    const uint32_t rtc0 = fake::g_rtc_sec;
    r = sys.dispatch(SysCommand::simple(SysCmdKind::ClockInc));
    assert(r.dirty == (kDirtyTopBar | kDirtyContent) && fake::g_rtc_sec == rtc0 + 3600U);
    sys.dispatch(SysCommand::simple(SysCmdKind::ClockPrevField));
    assert(sys.clock_edit_field() == 2);
    sys.dispatch(SysCommand::simple(SysCmdKind::ClockDec));
    assert(fake::g_rtc_sec == rtc0 + 3600U - 1U);
    r = sys.dispatch(SysCommand::simple(SysCmdKind::ClockDone));
    assert(r.dirty == (kDirtyContent | kDirtySoftkey) && !sys.clock_edit_mode());

    // USB Charge locked off (has_usb_charge == false)
    sys.dispatch(SysCommand::simple(SysCmdKind::NavDown));
    assert(sys.set_sel() == static_cast<int>(SettingRow::UsbCharge));
    fake::g_usb_charge = true;
    r = sys.dispatch(SysCommand::simple(SysCmdKind::Activate));
    assert(r.dirty == kDirtyNone && !fake::g_usb_charge);
}

static void test_file_manager_and_viewer() {
    fake::reset();
    fake::g_vfs["/zeta"] = {true, {}};
    fake::g_vfs["/alpha"] = {true, {}};
    fake::g_vfs["/alpha/note.txt"] = {false, "01234567890123456789012345\nline2\nline3\n"};
    std::string big(5000U, 'A');
    for (size_t i = 39U; i < big.size(); i += 40U) big[i] = '\n';
    fake::g_vfs["/big.txt"] = {false, big};
    fake::g_vfs["/b.txt"] = {false, "hi"};
    fake::g_vfs["/A.txt"] = {false, "hi"};

    SystemState sys;
    sys.set_viewport(ViewportMetrics{
        .files_visible_rows = 3U,
        .settings_visible_rows = 4U,
        .viewer_cols = 10U,
        .viewer_visible_lines = 4U,
        .viewer_truncated_lines = 3U,
    });
    sys.dispatch(SysCommand::switch_page(Page::Files));
    assert(sys.fm_count() == 5U);
    // Dirs first, case-insensitive
    assert(std::string(sys.fm_entries()[0].name) == "alpha" && sys.fm_entries()[0].is_dir);
    assert(std::string(sys.fm_entries()[1].name) == "zeta" && sys.fm_entries()[1].is_dir);
    assert(std::string(sys.fm_entries()[2].name) == "A.txt" && !sys.fm_entries()[2].is_dir);
    assert(std::string(sys.fm_entries()[3].name) == "b.txt" && !sys.fm_entries()[3].is_dir);
    assert(std::string(sys.fm_entries()[4].name) == "big.txt" && !sys.fm_entries()[4].is_dir);

    // PageDown scrolls with custom 3-row viewport
    sys.dispatch(SysCommand::simple(SysCmdKind::PageDown));
    assert(sys.fm_sel() == 3U && sys.fm_scroll() == 1U);
    sys.dispatch(SysCommand::simple(SysCmdKind::NavDown));
    assert(sys.fm_sel() == 4U && sys.fm_scroll() == 2U);

    // Open truncated >4KB file
    auto r = sys.dispatch(SysCommand::simple(SysCmdKind::Activate));
    assert(r.dirty == kDirtyFull && sys.input_context() == InputContext::FileViewer);
    assert(sys.viewer_file_size() == 5000U);
    assert(sys.viewer_len() == SystemState::kViewerMaxBytes);
    assert(sys.viewer_visible_lines() == 3U);
    r = sys.dispatch(SysCommand::simple(SysCmdKind::PageDown));
    assert(r.dirty == kDirtyContent && sys.viewer_top() == 2U);
    r = sys.dispatch(SysCommand::simple(SysCmdKind::ViewerTop));
    assert(r.dirty == kDirtyContent && sys.viewer_top() == 0U);
    r = sys.dispatch(SysCommand::simple(SysCmdKind::Back));
    assert(r.dirty == kDirtyFull && sys.input_context() == InputContext::Files);

    // Enter /alpha and open note.txt wrapped at viewer_cols == 10
    sys.dispatch(SysCommand::simple(SysCmdKind::PageUp));
    sys.dispatch(SysCommand::simple(SysCmdKind::PageUp));
    assert(sys.fm_sel() == 0U);
    sys.dispatch(SysCommand::simple(SysCmdKind::Activate));
    assert(std::string(sys.fm_path()) == "/alpha/");
    assert(sys.fm_count() == 1U);
    sys.dispatch(SysCommand::simple(SysCmdKind::Activate));
    assert(sys.input_context() == InputContext::FileViewer);
    // "01234567890123456789012345\n" -> 3 wrapped lines + "line2\n" + "line3\n" = 5 lines
    assert(sys.viewer_line_count() == 5U);
    assert(sys.viewer_visible_lines() == 4U);
    assert(sys.dispatch(SysCommand::simple(SysCmdKind::NavDown)).dirty == kDirtyContent);
    assert(sys.viewer_top() == 1U);
    assert(sys.dispatch(SysCommand::simple(SysCmdKind::NavDown)).dirty == kDirtyNone);
    sys.dispatch(SysCommand::simple(SysCmdKind::Back));

    // Back from /alpha/ returns to /
    assert(sys.dispatch(SysCommand::simple(SysCmdKind::Back)).dirty == kDirtyFull);
    assert(std::string(sys.fm_path()) == "/");

    // Two-phase delete: cancel then commit then error
    sys.dispatch(SysCommand::simple(SysCmdKind::NavDown));  // zeta
    sys.dispatch(SysCommand::simple(SysCmdKind::NavDown));  // A.txt
    r = sys.dispatch(SysCommand::simple(SysCmdKind::FilesDeleteRequest));
    assert(r.effect == SideEffect::ConfirmDelete && sys.has_pending_delete());
    assert(std::string(sys.pending_delete_target().name) == "A.txt");
    assert(sys.cancel_delete() == kDirtyFull && !sys.has_pending_delete());
    assert(fake::g_vfs.count("/A.txt") == 1U);

    r = sys.dispatch(SysCommand::simple(SysCmdKind::FilesDeleteRequest));
    assert(r.effect == SideEffect::ConfirmDelete);
    assert(sys.commit_delete() == kDirtyFull && fake::g_vfs.count("/A.txt") == 0U);

    // Delete error surfaces FmNotice::DeleteErr
    fake::g_remove_status = flint::pal::fs::Status::IoError;
    r = sys.dispatch(SysCommand::simple(SysCmdKind::FilesDeleteRequest));
    assert(r.effect == SideEffect::ConfirmDelete);
    assert(sys.commit_delete() == kDirtyFull);
    assert(sys.fm_notice() == FmNotice::DeleteErr);
}

static void test_terminal_and_history() {
    fake::reset();
    fake::g_vfs["/hello.txt"] = {false, "world"};
    fake::g_vfs["/dir1"] = {true, {}};

    SystemState sys;
    sys.dispatch(SysCommand::switch_page(Page::Term));

    struct Buf {
        std::string text;
        int clears = 0;
    } buf;
    TermOutput out{
        &buf,
        [](void *ctx, const char *s) { static_cast<Buf *>(ctx)->text += s; },
        [](void *ctx) { static_cast<Buf *>(ctx)->clears++; },
    };

    auto run = [&](const char *cmd) {
        buf.text.clear();
        return sys.exec_term_command(cmd, out);
    };

    assert(run("help") == SideEffect::None && buf.text.find("reboot") != std::string::npos);
    assert(run("ver") == SideEffect::None && buf.text.find("FlintOS") != std::string::npos);
    assert(run("free") == SideEffect::None && buf.text.find("ZRAM:") != std::string::npos &&
           buf.text.find("48K+16K") != std::string::npos);
    assert(run("sys") == SideEffect::None && buf.text.find("CPU:") != std::string::npos &&
           buf.text.find("BO:0") != std::string::npos);
    assert(run("df") == SideEffect::None && buf.text.find("10240 KB") != std::string::npos);
    assert(run("ls") == SideEffect::None && buf.text.find("[D] dir1") != std::string::npos &&
           buf.text.find("hello.txt") != std::string::npos);
    assert(run("cat hello.txt") == SideEffect::None && buf.text == "world\n");
    assert(run("rm /hello.txt") == SideEffect::None && buf.text == "OK\n");
    assert(fake::g_vfs.count("/hello.txt") == 0U);
    assert(run("rm /") == SideEffect::None && buf.text.find("refused") != std::string::npos);
    assert(run("sync") == SideEffect::None && buf.text.find("Sync OK") != std::string::npos);
    assert(run("clear") == SideEffect::None && buf.clears == 1);
    assert(run("nope") == SideEffect::None && buf.text.find("Unknown:") != std::string::npos);
    assert(run("off") == SideEffect::RequestShutdown);
    assert(run("reboot") == SideEffect::RequestReboot);

    // 4-entry deduped history (last 4 commands: clear, nope, off, reboot)
    run("reboot");  // duplicate ignored
    assert(sys.term_hist_count() == SystemState::kTermHistMax);
    auto r = sys.dispatch(SysCommand::simple(SysCmdKind::TermHistoryPrev));
    assert(r.effect == SideEffect::TermRecallHistory && std::string(r.text_payload) == "reboot");
    r = sys.dispatch(SysCommand::simple(SysCmdKind::TermHistoryPrev));
    assert(std::string(r.text_payload) == "off");
    r = sys.dispatch(SysCommand::simple(SysCmdKind::TermHistoryNext));
    assert(std::string(r.text_payload) == "reboot");
    r = sys.dispatch(SysCommand::simple(SysCmdKind::TermHistoryNext));
    assert(r.effect == SideEffect::TermRecallHistory && r.text_payload == nullptr);
}

static void test_power_and_standby() {
    fake::reset();
    SystemState sys;
    sys.notify_user_activity();
    sys.sync_1hz_baseline(fake::g_rtc_sec);
    assert(fake::g_dvfs_pulses == 1);

    // Same minute & voltage -> no topbar dirty
    auto r = sys.tick_1hz(fake::g_ticks_ms + 1000U, fake::g_rtc_sec + 1U);
    assert((r.dirty & kDirtyTopBar) == 0U && r.effect == SideEffect::None);

    // Minute rollover -> topbar dirty
    r = sys.tick_1hz(fake::g_ticks_ms + 2000U, fake::g_rtc_sec + 60U);
    assert((r.dirty & kDirtyTopBar) != 0U);

    // 15 s of elapsed OS time with sustained low battery -> shutdown request
    fake::g_batt = {2100U, false, true};
    assert(!sys.check_auto_power_off());
    fake::g_ticks_ms += 14999U;
    assert(!sys.check_auto_power_off());
    ++fake::g_ticks_ms;
    assert(sys.check_auto_power_off());
    fake::g_batt.low_battery = false;
    assert(!sys.check_auto_power_off());

    // Battery idle timeout -> full shutdown
    fake::g_batt = {4100U, false, false};
    fake::g_ticks_ms = 1000U + 10U * 60000U;
    assert(sys.check_auto_power_off());

    // External USB 5V idle timeout -> in-place standby wake resets activity
    fake::g_batt = {0U, true, false};
    bool woke = false;
    assert(!sys.check_auto_power_off(&woke));
    assert(woke && fake::g_standby_calls == 1);

    // try_sync_and_power_off: SyncFailed clears low-batt/idle tracking so auto-off
    // does not immediately re-enter the failure modal on the next tick.
    fake::g_batt = {2100U, false, true};
    assert(!sys.check_auto_power_off());
    fake::g_ticks_ms += 15000U;
    assert(sys.check_auto_power_off());
    fake::g_sync_status = flint::pal::fs::Status::IoError;
    assert(sys.try_sync_and_power_off() == ShutdownStatus::SyncFailed);
    assert(!sys.check_auto_power_off());
    fake::g_batt = {4100U, false, false};
    fake::g_sync_status = flint::pal::fs::Status::Ok;
    fake::g_should_quit = false;
    // Failed cut counts as activity: with the fake clock pushed past the idle
    // threshold, auto-off must NOT immediately re-request shutdown.
    fake::g_batt = {1150U, false, false};
    fake::g_ticks_ms += 10U * 60000U;
    fake::g_power_off_result = false;
    assert(sys.try_sync_and_power_off() == ShutdownStatus::PowerOffFailed);
    assert(fake::g_power_off_calls == 1);
    assert(!sys.check_auto_power_off());
    fake::g_power_off_result = true;
    assert(sys.try_sync_and_power_off() == ShutdownStatus::WokeFromStandby);
    assert(fake::g_power_off_calls == 2);
    fake::g_should_quit = true;
    assert(sys.try_sync_and_power_off() == ShutdownStatus::Quit);
    assert(fake::g_power_off_calls == 3);

    sys.execute_reboot();
    assert(fake::g_reboot_calls == 1);
}

static void test_ui_clock() {
    // 1. Frozen from boot: a single unchanging boot sample cannot establish wall
    //    time, so after 3.5 s the clock falls back to monotonic session uptime.
    {
        UiClock clk;
        auto r = clk.sample(UINT32_MAX - 2000u, 86399u);
        assert(!r.session && r.seconds == 86399u);
        r = clk.sample(1599u, 86399u);
        assert(r.session && r.seconds == 1u);
        r = clk.sample(2599u, 86399u);
        assert(r.session && r.seconds == 2u);
        clk.set_session(2599u, 3600u);
        r = clk.sample(3599u, UINT32_MAX);
        assert(r.session && r.seconds == 3601u);
        // A fresh valid RTC read re-locks the display clock immediately.
        r = clk.sample(3699u, 42u);
        assert(!r.session && r.seconds == 42u);
    }

    // 2. Working-then-stalled RTC with re-lock and second stall.
    {
        UiClock clk;
        auto r = clk.sample(1000u, 86398u);
        assert(!r.session && r.seconds == 86398u);
        r = clk.sample(2000u, 86399u);
        assert(!r.session && r.seconds == 86399u);
        r = clk.sample(5600u, 86399u);
        assert(r.session && r.seconds == 2u);
        r = clk.sample(6600u, 86399u);
        assert(r.session && r.seconds == 3u);
        r = clk.sample(7000u, 10u);
        assert(!r.session && r.seconds == 10u);
        // Second stall after re-lock continues from the new anchor (10 + 4 = 14).
        r = clk.sample(11000u, 10u);
        assert(r.session && r.seconds == 14u);
    }

    // 3. Invalid RTC at boot (UINT32_MAX) falls back immediately to session uptime.
    {
        UiClock clk;
        auto r = clk.sample(5000u, UINT32_MAX);
        assert(r.session && r.seconds == 5u);
        r = clk.sample(7500u, UINT32_MAX);
        assert(r.session && r.seconds == 7u);
        r = clk.sample(8000u, 120u);
        assert(!r.session && r.seconds == 120u);
    }

    // 4. set_session() called before 3.5 s stall preserves chosen time on fallback.
    {
        UiClock clk;
        auto r = clk.sample(1000u, 500u);
        assert(!r.session && r.seconds == 500u);
        clk.set_session(2000u, 7200u);
        r = clk.sample(4600u, 500u);
        assert(r.session && r.seconds == 7202u);
    }
}

int main() {
    test_input_helpers();
    test_desktop_navigation();
    test_settings_and_clock();
    test_file_manager_and_viewer();
    test_terminal_and_history();
    test_power_and_standby();
    test_ui_clock();
    return 0;
}
