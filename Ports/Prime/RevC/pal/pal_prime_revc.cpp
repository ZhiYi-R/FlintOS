/**
 * @file Ports/Prime/RevC/pal/pal_prime_revc.cpp
 * @brief Complete PAL implementation for HP Prime Rev.C (S3C2416, FatFs/NAND + RAMFS fallback, DVFS, PWM).
 */
#include "pal/pal.hpp"
#include "pal/touch.hpp"

#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"

#include "ff.h"
#include "s3c2416_board.hpp"
#include "s3c2416_keypad.hpp"
#include "s3c2416_lcd.hpp"
#include "s3c2416_nand.hpp"
#include "s3c2416_rtc.hpp"
#include "s3c2416_timer.hpp"
#include "s3c2416_touch.hpp"
#include "s3c2416_uart.hpp"

#include <array>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern "C" {
size_t prime_heap_used_bytes(void);
size_t prime_heap_total_bytes(void);

int prime_revc_nand_is_ready(void) {
    return flint::prime_revc::nand::is_ready() ? 1 : 0;
}
uint32_t prime_revc_nand_sector_count(void) {
    return flint::prime_revc::nand::sector_count();
}
int prime_revc_nand_read(uint32_t lba, uint32_t count, uint8_t *dst) {
    return flint::prime_revc::nand::read_sectors(lba, count, dst) ? 1 : 0;
}
int prime_revc_nand_write(uint32_t lba, uint32_t count, const uint8_t *src) {
    return flint::prime_revc::nand::write_sectors(lba, count, src) ? 1 : 0;
}
int prime_revc_nand_sync(void) {
    return flint::prime_revc::nand::sync() ? 1 : 0;
}
uint32_t prime_revc_rtc_fattime(void) {
    return flint::prime_revc::rtc::get_fattime();
}
}  // extern "C"

namespace flint::pal {

namespace display {

uint8_t *framebuffer() {
    return reinterpret_cast<uint8_t *>(prime_revc::lcd::framebuffer());
}

void flush_rect(const uint8_t *, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1) {
    prime_revc::lcd::flush_rect(x0, y0, x1, y1);
}

void set_contrast(uint32_t contrast) {
    if (contrast > 100U) contrast = 100U;
    prime_revc::lcd::set_brightness(static_cast<uint8_t>(contrast));
}

void set_grayscale(bool enabled) {
    prime_revc::lcd::set_grayscale(enabled);
}

void set_indicators(IndicatorState) {}

}  // namespace display

namespace input {

bool pop_event(KeyEvent &out) {
    return prime_revc::keypad::pop_event(out);
}

bool is_key_down(Key key) {
    return prime_revc::keypad::is_key_down(key);
}

void drain() {
    prime_revc::keypad::drain();
}

}  // namespace input

namespace touch {

bool pop_event(TouchEvent &out) {
    return prime_revc::touch::pop_event(out);
}

void drain() {
    prime_revc::touch::drain();
}

}  // namespace touch

namespace os {

static std::array<StaticSemaphore_t, kMaxSemSlots> s_sem_bufs;
static StaticTask_t s_cas_tcb;
static StackType_t s_cas_stack[12288];  // 48 KiB dedicated DDR stack
static uint8_t s_cas_scratch[65536];    // 64 KiB scratch buffer
static TaskHandle_t s_cas_task = nullptr;
static bool s_cas_scratch_busy = false;
static volatile bool s_ui_suspended = false;

uint32_t ticks_ms() {
    return prime_revc::timer::ticks_ms();
}

void sleep_ms(uint32_t ms) {
    if (ms == 0U) return;
    TickType_t ticks = pdMS_TO_TICKS(ms);
    if (ticks == 0U) ticks = 1U;
    vTaskDelay(ticks);
}

void yield_tick() {
    vTaskDelay(1);
}

void enter_critical() {
    taskENTER_CRITICAL();
}

void exit_critical() {
    taskEXIT_CRITICAL();
}

bool sem_init(BinarySem &sem, SemSlot slot) {
    if (!is_valid_slot(slot)) return false;
    sem.handle = xSemaphoreCreateBinaryStatic(&s_sem_bufs[static_cast<int>(slot)]);
    return sem.handle != nullptr;
}

void sem_destroy(BinarySem &sem) {
    sem.handle = nullptr;
}

void sem_give(BinarySem &sem) {
    if (sem.handle) xSemaphoreGive(static_cast<SemaphoreHandle_t>(sem.handle));
}

bool sem_take(BinarySem &sem) {
    if (!sem.handle) return false;
    return xSemaphoreTake(static_cast<SemaphoreHandle_t>(sem.handle), portMAX_DELAY) == pdTRUE;
}

bool start_cas_worker(void (*entry)(void *), void *arg) {
    if (!entry || s_cas_task != nullptr) return false;
    s_cas_task = xTaskCreateStatic(entry, "cas", 12288, arg,
                                   tskIDLE_PRIORITY + 1, s_cas_stack, &s_cas_tcb);
    return s_cas_task != nullptr;
}

void join_cas_worker() {
    while (s_cas_task != nullptr) {
        vTaskDelay(1);
    }
}

void cas_worker_finish() {
    s_cas_task = nullptr;
    vTaskDelete(nullptr);
}

void *try_borrow_cas_scratch(size_t bytes) {
    if (s_cas_scratch_busy || bytes > sizeof(s_cas_scratch)) return nullptr;
    s_cas_scratch_busy = true;
    return s_cas_scratch;
}

void release_cas_scratch() {
    s_cas_scratch_busy = false;
}

uint32_t task_count() {
    return static_cast<uint32_t>(uxTaskGetNumberOfTasks());
}

void print_task_stats() {
    char buf[512];
    buf[0] = '\0';
    vTaskList(buf);
    prime_revc::uart::puts("\nName          State Prio Stack Num\n");
    prime_revc::uart::puts(buf);
}

void check_ui_suspend_point() {
    while (s_ui_suspended) {
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

}  // namespace os

namespace fs {

namespace {

static FATFS s_fatfs;
static bool s_fat_mounted = false;

Status map_fresult(FRESULT r) noexcept {
    switch (r) {
    case FR_OK:          return Status::Ok;
    case FR_NO_FILE:
    case FR_NO_PATH:     return Status::NoFile;
    case FR_NO_FILESYSTEM: return Status::NoFilesystem;
    case FR_DENIED:
    case FR_WRITE_PROTECTED: return Status::Denied;
    case FR_INVALID_NAME:
    case FR_INVALID_PARAMETER: return Status::Invalid;
    default:             return Status::IoError;
    }
}

struct FatDirPair {
    DIR dir;
    FILINFO fno;
};

Status remove_tree_fat(const char *path) {
    FILINFO fno;
    FRESULT r = f_stat(path, &fno);
    if (r != FR_OK) return map_fresult(r);
    if ((fno.fattrib & AM_DIR) == 0U) {
        return map_fresult(f_unlink(path));
    }
    DIR d;
    r = f_opendir(&d, path);
    if (r != FR_OK) return map_fresult(r);
    for (;;) {
        r = f_readdir(&d, &fno);
        if (r != FR_OK || fno.fname[0] == '\0') break;
        if (strcmp(fno.fname, ".") == 0 || strcmp(fno.fname, "..") == 0) continue;
        char child[320];
        const size_t plen = strlen(path);
        const bool slash = (plen > 0U && path[plen - 1U] == '/');
        snprintf(child, sizeof(child), "%s%s%s", path, slash ? "" : "/", fno.fname);
        const Status st = remove_tree_fat(child);
        if (!ok(st)) {
            f_closedir(&d);
            return st;
        }
    }
    f_closedir(&d);
    return map_fresult(f_unlink(path));
}

// Safe volatile RAMFS fallback when NAND BFX is unavailable.
constexpr size_t kMaxRamFiles = 16U;
constexpr size_t kMaxRamFileBytes = 8192U;

struct RamFile {
    bool used = false;
    char path[64]{};
    uint32_t len = 0U;
    uint8_t data[kMaxRamFileBytes]{};
};

struct RamHandle {
    size_t idx = 0U;
    uint32_t pos = 0U;
    bool writable = false;
};

struct RamDir {
    size_t cursor = 0U;
};

RamFile s_files[kMaxRamFiles]{};

int ram_find(const char *path) {
    if (!path) return -1;
    for (size_t i = 0; i < kMaxRamFiles; ++i) {
        if (s_files[i].used && strcmp(s_files[i].path, path) == 0) return static_cast<int>(i);
    }
    return -1;
}

int ram_alloc(const char *path) {
    const int ex = ram_find(path);
    if (ex >= 0) return ex;
    for (size_t i = 0; i < kMaxRamFiles; ++i) {
        if (!s_files[i].used) {
            s_files[i].used = true;
            strncpy(s_files[i].path, path, sizeof(s_files[i].path) - 1U);
            s_files[i].path[sizeof(s_files[i].path) - 1U] = '\0';
            s_files[i].len = 0U;
            return static_cast<int>(i);
        }
    }
    return -1;
}

}  // namespace

bool is_mounted() { return true; }

Status mount() {
    if (s_fat_mounted) return Status::Ok;
    if (prime_revc::nand::is_ready()) {
        const FRESULT r = f_mount(&s_fatfs, "", 1);
        if (r == FR_OK) {
            s_fat_mounted = true;
            prime_revc::uart::puts("[FS] FatFs mounted on NAND\n");
            return Status::Ok;
        }
        prime_revc::uart::puts("[FS] FatFs mount failed, using RAMFS\n");
    }
    return Status::Ok;
}

Status format() { return Status::Denied; }

Status sync_storage() {
    if (s_fat_mounted) {
        return prime_revc::nand::sync() ? Status::Ok : Status::IoError;
    }
    return Status::Ok;
}

Status open(File &f, const char *path, OpenMode mode) {
    f.handle = nullptr;
    if (!path) return Status::Invalid;
    if (s_fat_mounted) {
        auto *fp = static_cast<FIL *>(malloc(sizeof(FIL)));
        if (!fp) return Status::IoError;
        const BYTE flags = (mode == OpenMode::WriteCreate) ? (FA_CREATE_ALWAYS | FA_WRITE) : FA_READ;
        const FRESULT r = f_open(fp, path, flags);
        if (r != FR_OK) {
            free(fp);
            return map_fresult(r);
        }
        f.handle = fp;
        return Status::Ok;
    }
    const int idx = (mode == OpenMode::Read) ? ram_find(path) : ram_alloc(path);
    if (idx < 0) return (mode == OpenMode::Read) ? Status::NoFile : Status::IoError;
    if (mode == OpenMode::WriteCreate) s_files[idx].len = 0U;
    auto *h = static_cast<RamHandle *>(malloc(sizeof(RamHandle)));
    if (!h) return Status::IoError;
    h->idx = static_cast<size_t>(idx);
    h->pos = 0U;
    h->writable = (mode != OpenMode::Read);
    f.handle = h;
    return Status::Ok;
}

Status read(File &f, void *buf, uint32_t len, uint32_t *out_read) {
    if (out_read) *out_read = 0U;
    if (!f.handle || !buf) return Status::Invalid;
    if (s_fat_mounted) {
        UINT br = 0U;
        const FRESULT r = f_read(static_cast<FIL *>(f.handle), buf, len, &br);
        if (out_read) *out_read = static_cast<uint32_t>(br);
        return map_fresult(r);
    }
    auto *h = static_cast<RamHandle *>(f.handle);
    const RamFile &rf = s_files[h->idx];
    if (h->pos >= rf.len) return Status::Ok;
    uint32_t n = rf.len - h->pos;
    if (n > len) n = len;
    memcpy(buf, rf.data + h->pos, n);
    h->pos += n;
    if (out_read) *out_read = n;
    return Status::Ok;
}

Status write(File &f, const void *buf, uint32_t len, uint32_t *out_written) {
    if (out_written) *out_written = 0U;
    if (!f.handle || !buf) return Status::Invalid;
    if (s_fat_mounted) {
        UINT bw = 0U;
        const FRESULT r = f_write(static_cast<FIL *>(f.handle), buf, len, &bw);
        if (out_written) *out_written = static_cast<uint32_t>(bw);
        return map_fresult(r);
    }
    auto *h = static_cast<RamHandle *>(f.handle);
    if (!h->writable) return Status::Denied;
    RamFile &rf = s_files[h->idx];
    if (h->pos >= kMaxRamFileBytes) return Status::IoError;
    uint32_t n = len;
    if (h->pos + n > kMaxRamFileBytes) n = static_cast<uint32_t>(kMaxRamFileBytes - h->pos);
    memcpy(rf.data + h->pos, buf, n);
    h->pos += n;
    if (h->pos > rf.len) rf.len = h->pos;
    if (out_written) *out_written = n;
    return Status::Ok;
}

Status seek(File &f, uint32_t offset) {
    if (!f.handle) return Status::Invalid;
    if (s_fat_mounted) {
        return map_fresult(f_lseek(static_cast<FIL *>(f.handle), offset));
    }
    static_cast<RamHandle *>(f.handle)->pos = offset;
    return Status::Ok;
}

uint32_t size(const File &f) {
    if (!f.handle) return 0U;
    if (s_fat_mounted) return static_cast<uint32_t>(f_size(static_cast<FIL *>(f.handle)));
    return s_files[static_cast<RamHandle *>(f.handle)->idx].len;
}

Status sync(File &f) {
    if (!f.handle) return Status::Invalid;
    if (s_fat_mounted) return map_fresult(f_sync(static_cast<FIL *>(f.handle)));
    return Status::Ok;
}

Status close(File &f) {
    if (!f.handle) return Status::Ok;
    if (s_fat_mounted) {
        auto *fp = static_cast<FIL *>(f.handle);
        f.handle = nullptr;
        const FRESULT r = f_close(fp);
        free(fp);
        return map_fresult(r);
    }
    free(f.handle);
    f.handle = nullptr;
    return Status::Ok;
}

bool exists(const char *path) {
    if (!path || path[0] == '\0') return false;
    if (strcmp(path, "/") == 0) return true;
    if (s_fat_mounted) {
        FILINFO fno;
        return f_stat(path, &fno) == FR_OK;
    }
    return ram_find(path) >= 0;
}

Status remove(const char *path) {
    if (!path) return Status::Invalid;
    if (s_fat_mounted) return map_fresult(f_unlink(path));
    const int idx = ram_find(path);
    if (idx < 0) return Status::NoFile;
    s_files[idx].used = false;
    s_files[idx].len = 0U;
    return Status::Ok;
}

Status remove_recursive(const char *path) {
    if (!path) return Status::Invalid;
    if (s_fat_mounted) return remove_tree_fat(path);
    return remove(path);
}

Status mkdir(const char *path) {
    if (!path) return Status::Invalid;
    if (s_fat_mounted) return map_fresult(f_mkdir(path));
    return Status::Ok;
}

Status rename(const char *from, const char *to) {
    if (!from || !to) return Status::Invalid;
    if (s_fat_mounted) return map_fresult(f_rename(from, to));
    const int src = ram_find(from);
    if (src < 0 || ram_find(to) >= 0) return src < 0 ? Status::NoFile : Status::Denied;
    strncpy(s_files[src].path, to, sizeof(s_files[src].path) - 1U);
    s_files[src].path[sizeof(s_files[src].path) - 1U] = '\0';
    return Status::Ok;
}

Status opendir(Dir &d, const char *path) {
    d.handle = nullptr;
    if (!path) return Status::Invalid;
    if (s_fat_mounted) {
        auto *dp = static_cast<FatDirPair *>(malloc(sizeof(FatDirPair)));
        if (!dp) return Status::IoError;
        memset(dp, 0, sizeof(*dp));
        const FRESULT r = f_opendir(&dp->dir, path);
        if (r != FR_OK) {
            free(dp);
            return map_fresult(r);
        }
        d.handle = dp;
        return Status::Ok;
    }
    auto *rd = static_cast<RamDir *>(malloc(sizeof(RamDir)));
    if (!rd) return Status::IoError;
    rd->cursor = 0U;
    d.handle = rd;
    return Status::Ok;
}

Status readdir(Dir &d, Entry &out, bool *has_entry) {
    if (has_entry) *has_entry = false;
    if (!d.handle) return Status::Invalid;
    if (s_fat_mounted) {
        auto *dp = static_cast<FatDirPair *>(d.handle);
        const FRESULT r = f_readdir(&dp->dir, &dp->fno);
        if (r != FR_OK) return map_fresult(r);
        if (dp->fno.fname[0] == '\0') return Status::Ok;
        strncpy(out.name, dp->fno.fname, sizeof(out.name) - 1U);
        out.name[sizeof(out.name) - 1U] = '\0';
        out.size = static_cast<uint32_t>(dp->fno.fsize);
        out.is_dir = (dp->fno.fattrib & AM_DIR) != 0U;
        if (has_entry) *has_entry = true;
        return Status::Ok;
    }
    auto *rd = static_cast<RamDir *>(d.handle);
    while (rd->cursor < kMaxRamFiles) {
        const RamFile &rf = s_files[rd->cursor++];
        if (!rf.used) continue;
        const char *name = (rf.path[0] == '/') ? (rf.path + 1) : rf.path;
        strncpy(out.name, name, sizeof(out.name) - 1U);
        out.name[sizeof(out.name) - 1U] = '\0';
        out.is_dir = false;
        out.size = rf.len;
        if (has_entry) *has_entry = true;
        return Status::Ok;
    }
    return Status::Ok;
}

Status closedir(Dir &d) {
    if (!d.handle) return Status::Ok;
    if (s_fat_mounted) {
        auto *dp = static_cast<FatDirPair *>(d.handle);
        d.handle = nullptr;
        const FRESULT r = f_closedir(&dp->dir);
        free(dp);
        return map_fresult(r);
    }
    free(d.handle);
    d.handle = nullptr;
    return Status::Ok;
}

Status get_space(SpaceInfo &out) {
    out = {0U, 0U};
    if (s_fat_mounted) {
        DWORD free_clust = 0U;
        FATFS *fs_ptr = nullptr;
        const FRESULT r = f_getfree("", &free_clust, &fs_ptr);
        if (r != FR_OK || !fs_ptr) return map_fresult(r);
        const uint64_t total_sec = static_cast<uint64_t>(fs_ptr->n_fatent - 2U) * fs_ptr->csize;
        const uint64_t free_sec = static_cast<uint64_t>(free_clust) * fs_ptr->csize;
        out.total_kb = static_cast<uint32_t>(total_sec / 2ULL);
        out.free_kb = static_cast<uint32_t>(free_sec / 2ULL);
        return Status::Ok;
    }
    out.total_kb = static_cast<uint32_t>((kMaxRamFiles * kMaxRamFileBytes) / 1024U);
    uint32_t used = 0U;
    for (const auto &rf : s_files) {
        if (rf.used) used += rf.len;
    }
    out.free_kb = (used / 1024U < out.total_kb) ? (out.total_kb - used / 1024U) : 0U;
    return Status::Ok;
}

bool fat_is_mounted() { return s_fat_mounted; }

}  // namespace fs

namespace power {

namespace {
PowerPolicy s_policy = PowerPolicy::Max;
uint8_t s_perf_level = 2U;
uint32_t s_hint_mask = 0U;
uint32_t s_boost_until_ms = 0U;

void recompute_perf() {
    uint8_t target = 1U;
    if (s_policy == PowerPolicy::Max) target = 2U;
    else if (s_policy == PowerPolicy::Eco) target = 0U;
    else {
        const bool boost_active =
            (s_hint_mask != 0U) ||
            (s_boost_until_ms != 0U &&
             static_cast<int32_t>(prime_revc::timer::ticks_ms() - s_boost_until_ms) < 0);
        target = boost_active ? 2U : 1U;
    }
    if (target != s_perf_level) {
        s_perf_level = target;
        prime_revc::board::set_cpu_level(target);
    }
}
}  // namespace

BatteryStatus battery_status() {
    const bool ext = prime_revc::board::usb_vbus_present();
    const uint32_t mv = prime_revc::board::battery_mv();
    return {mv, ext, (!ext && mv < 3300U)};
}

uint32_t cpu_freq_mhz() {
    return prime_revc::board::armclk_hz() / 1000000U;
}

int32_t core_temp_c() { return 0; }

uint32_t rtc_get_sec() {
    return prime_revc::rtc::get_sec();
}

void rtc_set_sec(uint32_t sec) {
    prime_revc::rtc::set_sec(sec);
}

void set_power_policy(PowerPolicy policy) {
    s_policy = policy;
    recompute_perf();
}

void set_usb_charge(bool) {}

void perf_hint_acquire(PerfHint hint) {
    s_hint_mask |= (1UL << static_cast<uint32_t>(hint));
    recompute_perf();
}

void perf_hint_release(PerfHint hint) {
    s_hint_mask &= ~(1UL << static_cast<uint32_t>(hint));
    recompute_perf();
}

void perf_pulse_interactive() {
    s_boost_until_ms = prime_revc::timer::ticks_ms() + 1500U;
    recompute_perf();
}

PerfStatus perf_status() {
    recompute_perf();
    return {static_cast<uint8_t>(s_perf_level + 1U), 3U, static_cast<uint8_t>(s_hint_mask ? 100U : 0U)};
}

size_t format_perf_detail(char *buf, size_t buf_size) {
    if (!buf || buf_size == 0U) return 0U;
    const int n = snprintf(buf, buf_size, "%luMHz P%u",
                           static_cast<unsigned long>(cpu_freq_mhz()),
                           static_cast<unsigned>(s_perf_level + 1U));
    return (n > 0) ? static_cast<size_t>(n) : 0U;
}

void reboot() {
    (void)prime_revc::nand::sync();
    prime_revc::board::reboot();
}
bool power_off() {
    (void)prime_revc::nand::sync();
    prime_revc::board::power_off();
    return true;  // unreachable: board::power_off() is [[noreturn]]
}

bool standby() {
    prime_revc::lcd::set_backlight(false);
    prime_revc::board::wait_for_interrupt();
    prime_revc::lcd::set_backlight(true);
    return true;
}

bool should_quit() { return false; }

}  // namespace power

namespace sysinfo {

// Static Giac slab pools in 32 MiB DDR.
alignas(8) static uint8_t s_slab16[16384];
alignas(8) static uint8_t s_slab24[24576];
alignas(8) static uint8_t s_slab32[32768];
alignas(8) static uint8_t s_slab48[24576];

void get_mem_stats(MemStats &out) {
    out = {};
    out.heap_used_bytes = static_cast<uint32_t>(prime_heap_used_bytes());
    out.heap_total_bytes = static_cast<uint32_t>(prime_heap_total_bytes());
}

void set_swap_enabled(bool) {}

size_t format_heap_detail(char *buf, size_t buf_size) {
    if (!buf || buf_size == 0U) return 0U;
    const unsigned used_k = static_cast<unsigned>(prime_heap_used_bytes() / 1024U);
    const unsigned tot_k = static_cast<unsigned>(prime_heap_total_bytes() / 1024U);
    const int n = snprintf(buf, buf_size, "%u/%uK", used_k, tot_k);
    return (n > 0) ? static_cast<size_t>(n) : 0U;
}

CasSlabRegion get_cas_slab() {
    return {s_slab16, s_slab24, s_slab32, s_slab48};
}

void poll_events() {}

}  // namespace sysinfo

}  // namespace flint::pal

extern "C" int prime_revc_fat_is_mounted(void) {
    return flint::pal::fs::fat_is_mounted() ? 1 : 0;
}
