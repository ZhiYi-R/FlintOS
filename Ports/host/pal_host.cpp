/**
 * @file Ports/host/pal_host.cpp
 * @brief Minimal PAL implementation for native host unit tests
 */
#include "pal/pal.hpp"

#include <array>

namespace flint::pal {

static std::array<uint8_t, display::kFramebufferBytes> s_host_fb{};

namespace display {
uint8_t *framebuffer() { return s_host_fb.data(); }
void flush_rect(const uint8_t *, uint32_t, uint32_t, uint32_t, uint32_t) {}
void set_contrast(uint32_t) {}
void set_grayscale(bool) {}
void set_indicators(IndicatorState) {}
}  // namespace display

namespace input {
bool pop_event(KeyEvent &) { return false; }
bool is_key_down(Key) { return false; }
void drain() {}
}  // namespace input

namespace os {
uint32_t ticks_ms() { return 0U; }
void sleep_ms(uint32_t) {}
void yield_tick() {}
void enter_critical() {}
void exit_critical() {}
bool sem_init(BinarySem &sem, SemSlot) { sem.handle = nullptr; return true; }
void sem_destroy(BinarySem &sem) { sem.handle = nullptr; }
void sem_give(BinarySem &) {}
bool sem_take(BinarySem &) { return false; }
bool start_cas_worker(void (*)(void *), void *) { return false; }
void join_cas_worker() {}
void cas_worker_finish() {}
void *try_borrow_cas_scratch(size_t) { return nullptr; }
void release_cas_scratch() {}
uint32_t task_count() { return 1U; }
void print_task_stats() {}
void check_ui_suspend_point() {}
}  // namespace os

namespace fs {
bool is_mounted() { return false; }
Status mount() { return Status::NoFilesystem; }
Status format() { return Status::Denied; }
Status sync_storage() { return Status::Ok; }
Status open(File &, const char *, OpenMode) { return Status::NoFilesystem; }
Status read(File &, void *, uint32_t, uint32_t *out_read) { if (out_read) *out_read = 0U; return Status::NoFilesystem; }
Status write(File &, const void *, uint32_t, uint32_t *out_written) { if (out_written) *out_written = 0U; return Status::NoFilesystem; }
Status seek(File &, uint32_t) { return Status::NoFilesystem; }
uint32_t size(const File &) { return 0U; }
Status sync(File &) { return Status::NoFilesystem; }
Status close(File &f) { f.handle = nullptr; return Status::Ok; }
bool exists(const char *) { return false; }
Status remove(const char *) { return Status::NoFilesystem; }
Status remove_recursive(const char *) { return Status::NoFilesystem; }
Status mkdir(const char *) { return Status::NoFilesystem; }
Status rename(const char *, const char *) { return Status::NoFilesystem; }
Status opendir(Dir &, const char *) { return Status::NoFilesystem; }
Status readdir(Dir &, Entry &, bool *has_entry) { if (has_entry) *has_entry = false; return Status::NoFilesystem; }
Status closedir(Dir &d) { d.handle = nullptr; return Status::Ok; }
Status get_space(SpaceInfo &out) { out = {0U, 0U}; return Status::NoFilesystem; }
}  // namespace fs

namespace power {
BatteryStatus battery_status() { return {0U, true, false}; }
uint32_t cpu_freq_mhz() { return 0U; }
int32_t core_temp_c() { return 0; }
uint32_t rtc_get_sec() { return 0U; }
void rtc_set_sec(uint32_t) {}
void set_power_policy(PowerPolicy) {}
void set_usb_charge(bool) {}
void perf_hint_acquire(PerfHint) {}
void perf_hint_release(PerfHint) {}
void perf_pulse_interactive() {}
PerfStatus perf_status() { return {}; }
size_t format_perf_detail(char *buf, size_t buf_size) {
    if (buf != nullptr && buf_size > 0U) buf[0] = '\0';
    return 0U;
}
void reboot() {}
bool power_off() { return true; }
bool standby() { return false; }
bool should_quit() { return true; }
}  // namespace power

namespace sysinfo {
void get_mem_stats(MemStats &out) { out = {}; }
void set_swap_enabled(bool) {}
size_t format_heap_detail(char *buf, size_t buf_size) {
    if (buf != nullptr && buf_size > 0U) buf[0] = '\0';
    return 0U;
}
CasSlabRegion get_cas_slab() { return {nullptr, nullptr, nullptr, nullptr}; }
void poll_events() {}
}  // namespace sysinfo

}  // namespace flint::pal
