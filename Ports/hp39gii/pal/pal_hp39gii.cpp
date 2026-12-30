/**
 * @file Ports/hp39gii/pal/pal_hp39gii.cpp
 * @brief PAL implementation for HP 39GII (STMP3770 / ARM926EJ-S).
 */
#include "pal/pal.hpp"

#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

#include "CrashLog.h"
#include "SysConf.h"
#include "SystemFs.h"
#include "SystemUI.h"
#include "ff.h"
#include "fs_delete.h"
#include "sys_llapi.h"

static_assert(flint::pal::to_index(flint::pal::Key::On) == 50U &&
                  flint::pal::kKeyCount >= 51U,
              "Keep Core/pal/input.hpp aligned with pal_hp39gii_keys.cpp");

extern "C" {
bool hp39gii_pal_pop_key(uint8_t *out_logical, bool *out_pressed);
bool hp39gii_pal_is_key_down(uint8_t logical);
void hp39gii_pal_drain_keys(void);

uint8_t *SystemGetSharedUiBuffer(void);
bool SystemAcquireCasStack(StackType_t **out_stack, uint32_t *out_words, StaticTask_t **out_tcb);
void *SystemTryBorrowCasBuffer(size_t bytes);
void SystemReleaseCasStack(void);
void SystemPrintStats(void);

extern void enableMemSwap(bool enable);
extern bool isSwapHeapActive(void);
extern uint32_t OnChipMemorySize;
extern uint32_t TotalAllocatableSize;
extern bool MemorySwapEnable;
extern size_t getOnChipHeapAllocated(void);
extern size_t getSwapMemHeapAllocated(void);
extern uint32_t getHeapAllocateSize(void);
extern size_t getTotalHeapCapacity(void);
}  // extern "C"

namespace flint::pal {

namespace display {

constexpr uint32_t encode_hp39gii_indicators(IndicatorState state) noexcept {
    uint32_t mask = 0U;
    if (state.shift == ShiftState::Primary) mask |= INDICATE_LEFT;
    else if (state.shift == ShiftState::Secondary) mask |= INDICATE_RIGHT;

    if (state.alpha == AlphaState::Upper) mask |= INDICATE_A__Z;
    else if (state.alpha == AlphaState::Lower) mask |= INDICATE_a__z;

    if (state.busy) mask |= INDICATE_BUSY;
    if (state.tx) mask |= INDICATE_TX;
    if (state.rx) mask |= INDICATE_RX;
    return mask;
}

static_assert(encode_hp39gii_indicators({}) == 0U);
static_assert(encode_hp39gii_indicators({.shift = ShiftState::Primary, .alpha = AlphaState::Upper, .busy = true}) ==
              (INDICATE_LEFT | INDICATE_A__Z | INDICATE_BUSY));
static_assert(encode_hp39gii_indicators({.shift = ShiftState::Secondary, .alpha = AlphaState::Lower, .tx = true, .rx = true}) ==
              (INDICATE_RIGHT | INDICATE_a__z | INDICATE_TX | INDICATE_RX));

uint8_t *framebuffer() {
    return SystemGetSharedUiBuffer();
}

void flush_rect(const uint8_t *fb,
                uint32_t x0, uint32_t y0,
                uint32_t x1, uint32_t y1) {
    ll_disp_put_area_4bpp(fb, x0, y0, x1, y1);
}

void set_contrast(uint32_t contrast) {
    ll_disp_set_contrast(contrast);
}

void set_grayscale(bool) {}

void set_indicators(IndicatorState state) {
    ll_disp_set_indicator(static_cast<int>(encode_hp39gii_indicators(state)), -1);
}

}  // namespace display

namespace input {

bool pop_event(KeyEvent &out) {
    uint8_t logical = 0xFFU;
    bool pressed = false;
    if (!hp39gii_pal_pop_key(&logical, &pressed)) {
        return false;
    }
    out.key = static_cast<Key>(logical);
    out.pressed = pressed;
    return true;
}

bool is_key_down(Key key) {
    return hp39gii_pal_is_key_down(static_cast<uint8_t>(key));
}

void drain() {
    hp39gii_pal_drain_keys();
}

}  // namespace input

namespace os {

static std::array<StaticSemaphore_t, kMaxSemSlots> s_sem_bufs;
static TaskHandle_t s_cas_task = nullptr;

uint32_t ticks_ms() {
    return ll_get_time_ms();
}

void sleep_ms(uint32_t ms) {
    if (ms == 0U) {
        return;
    }
    TickType_t ticks = pdMS_TO_TICKS(ms);
    if (ticks == 0U) {
        ticks = 1U;
    }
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
    if (!is_valid_slot(slot)) {
        sem.handle = nullptr;
        return false;
    }
    sem.handle = reinterpret_cast<void *>(xSemaphoreCreateBinaryStatic(&s_sem_bufs[static_cast<size_t>(slot)]));
    return sem.handle != nullptr;
}

void sem_destroy(BinarySem &sem) {
    sem.handle = nullptr;
}

void sem_give(BinarySem &sem) {
    if (sem.handle != nullptr) {
        (void)xSemaphoreGive(reinterpret_cast<SemaphoreHandle_t>(sem.handle));
    }
}

bool sem_take(BinarySem &sem) {
    if (sem.handle == nullptr) {
        return false;
    }
    return xSemaphoreTake(reinterpret_cast<SemaphoreHandle_t>(sem.handle), portMAX_DELAY) == pdTRUE;
}

bool start_cas_worker(void (*entry)(void *), void *arg) {
    if (s_cas_task != nullptr) {
        return false;
    }
    StackType_t *stack = nullptr;
    uint32_t words = 0U;
    StaticTask_t *tcb = nullptr;
    if (!SystemAcquireCasStack(&stack, &words, &tcb)) {
        return false;
    }
    TaskHandle_t h = xTaskCreateStatic(entry, "CalcEval", words, arg,
                                       configMAX_PRIORITIES - 3, stack, tcb);
    if (h == nullptr) {
        SystemReleaseCasStack();
        return false;
    }
    s_cas_task = h;
    return true;
}

void join_cas_worker() {
    if (s_cas_task != nullptr) {
        vTaskDelete(s_cas_task);
        s_cas_task = nullptr;
    }
    SystemReleaseCasStack();
}

void cas_worker_finish() {
    for (;;) {
        vTaskSuspend(nullptr);
    }
}

void *try_borrow_cas_scratch(size_t bytes) {
    return SystemTryBorrowCasBuffer(bytes);
}

void release_cas_scratch() {
    SystemReleaseCasStack();
}

uint32_t task_count() {
    return static_cast<uint32_t>(uxTaskGetNumberOfTasks());
}

void print_task_stats() {
    SystemPrintStats();
}

void check_ui_suspend_point() {
    SystemUICheckSuspendPoint();
}

}  // namespace os

namespace fs {

inline constexpr size_t kFilePoolSize = 4;
static std::array<FIL, kFilePoolSize> s_fil_pool;
static std::array<bool, kFilePoolSize> s_fil_used{};

struct DirPair {
    DIR dir;
    FILINFO fno;
};

constexpr Status map_fresult(FRESULT r) noexcept {
    switch (r) {
    case FR_OK:            return Status::Ok;
    case FR_NO_FILE:
    case FR_NO_PATH:       return Status::NoFile;
    case FR_NO_FILESYSTEM: return Status::NoFilesystem;
    case FR_DENIED:
    case FR_WRITE_PROTECTED: return Status::Denied;
    case FR_INVALID_NAME:
    case FR_INVALID_OBJECT:
    case FR_INVALID_PARAMETER: return Status::Invalid;
    default:               return Status::IoError;
    }
}

static FIL *alloc_fil() {
    os::CriticalGuard guard;
    for (size_t i = 0; i < kFilePoolSize; ++i) {
        if (!s_fil_used[i]) {
            s_fil_used[i] = true;
            memset(&s_fil_pool[i], 0, sizeof(FIL));
            return &s_fil_pool[i];
        }
    }
    return nullptr;
}

static void free_fil(FIL *fp) {
    if (fp == nullptr) {
        return;
    }
    os::CriticalGuard guard;
    for (size_t i = 0; i < kFilePoolSize; ++i) {
        if (&s_fil_pool[i] == fp) {
            s_fil_used[i] = false;
            return;
        }
    }
}

bool is_mounted() {
    return SystemFSIsMounted();
}

Status mount() {
    if (SystemFSIsMounted()) {
        return Status::Ok;
    }
    FATFS *fs_obj = static_cast<FATFS *>(GetFsObj());
    if (fs_obj == nullptr) {
        return Status::IoError;
    }
    FRESULT r = f_mount(fs_obj, FS_FLASH_PATH, 1);
    if (r == FR_OK) {
        SystemFSSetMounted(true);
        crash_log_init();
    }
    return map_fresult(r);
}

Status format() {
    FATFS *fs_obj = static_cast<FATFS *>(GetFsObj());
    if (fs_obj == nullptr) {
        return Status::IoError;
    }
    BYTE *work = static_cast<BYTE *>(pvPortMalloc(FF_MAX_SS));
    if (work == nullptr) {
        return Status::IoError;
    }
    FRESULT r = f_mkfs(FS_FLASH_PATH, 0, work, FF_MAX_SS);
    vPortFree(work);
    if (r == FR_OK) {
        r = f_mount(fs_obj, FS_FLASH_PATH, 1);
    }
    if (r == FR_OK) {
        SystemFSSetMounted(true);
        crash_log_init();
    }
    return map_fresult(r);
}

Status sync_storage() {
    return (ll_flash_sync() == 0) ? Status::Ok : Status::IoError;
}

Status open(File &f, const char *path, OpenMode mode) {
    f.handle = nullptr;
    if (path == nullptr) {
        return Status::Invalid;
    }
    FIL *fp = alloc_fil();
    if (fp == nullptr) {
        return Status::IoError;
    }
    BYTE flags = (mode == OpenMode::WriteCreate) ? (FA_CREATE_ALWAYS | FA_WRITE) : FA_READ;
    FRESULT r = f_open(fp, path, flags);
    if (r != FR_OK) {
        free_fil(fp);
        return map_fresult(r);
    }
    f.handle = fp;
    return Status::Ok;
}

Status read(File &f, void *buf, uint32_t len, uint32_t *out_read) {
    if (out_read != nullptr) *out_read = 0U;
    if (f.handle == nullptr) {
        return Status::Invalid;
    }
    UINT br = 0U;
    FRESULT r = f_read(static_cast<FIL *>(f.handle), buf, static_cast<UINT>(len), &br);
    if (out_read != nullptr) *out_read = static_cast<uint32_t>(br);
    return map_fresult(r);
}

Status write(File &f, const void *buf, uint32_t len, uint32_t *out_written) {
    if (out_written != nullptr) *out_written = 0U;
    if (f.handle == nullptr) {
        return Status::Invalid;
    }
    UINT bw = 0U;
    FRESULT r = f_write(static_cast<FIL *>(f.handle), buf, static_cast<UINT>(len), &bw);
    if (out_written != nullptr) *out_written = static_cast<uint32_t>(bw);
    return map_fresult(r);
}

Status seek(File &f, uint32_t offset) {
    if (f.handle == nullptr) {
        return Status::Invalid;
    }
    return map_fresult(f_lseek(static_cast<FIL *>(f.handle), static_cast<FSIZE_t>(offset)));
}

uint32_t size(const File &f) {
    if (f.handle == nullptr) {
        return 0U;
    }
    return static_cast<uint32_t>(f_size(static_cast<FIL *>(f.handle)));
}

Status sync(File &f) {
    if (f.handle == nullptr) {
        return Status::Invalid;
    }
    return map_fresult(f_sync(static_cast<FIL *>(f.handle)));
}

Status close(File &f) {
    if (f.handle == nullptr) {
        return Status::Ok;
    }
    FIL *fp = static_cast<FIL *>(f.handle);
    f.handle = nullptr;
    FRESULT r = f_close(fp);
    free_fil(fp);
    return map_fresult(r);
}

bool exists(const char *path) {
    if (path == nullptr || path[0] == '\0') {
        return false;
    }
    FILINFO fno;
    return f_stat(path, &fno) == FR_OK;
}

Status remove(const char *path) {
    if (path == nullptr) {
        return Status::Invalid;
    }
    return map_fresult(f_unlink(path));
}

Status remove_recursive(const char *path) {
    if (path == nullptr) {
        return Status::Invalid;
    }
    return map_fresult(FS_DeleteFolderOrFile(const_cast<TCHAR *>(path)));
}

Status mkdir(const char *path) {
    if (path == nullptr) {
        return Status::Invalid;
    }
    return map_fresult(f_mkdir(path));
}

Status rename(const char *from, const char *to) {
    if (from == nullptr || to == nullptr) {
        return Status::Invalid;
    }
    return map_fresult(f_rename(from, to));
}

Status opendir(Dir &d, const char *path) {
    d.handle = nullptr;
    if (path == nullptr) {
        return Status::Invalid;
    }
    DirPair *dp = static_cast<DirPair *>(pvPortMalloc(sizeof(DirPair)));
    if (dp == nullptr) {
        return Status::IoError;
    }
    memset(dp, 0, sizeof(DirPair));
    FRESULT r = f_opendir(&dp->dir, path);
    if (r != FR_OK) {
        vPortFree(dp);
        return map_fresult(r);
    }
    d.handle = dp;
    return Status::Ok;
}

Status readdir(Dir &d, Entry &out, bool *has_entry) {
    if (has_entry != nullptr) *has_entry = false;
    if (d.handle == nullptr) {
        return Status::Invalid;
    }
    DirPair *dp = static_cast<DirPair *>(d.handle);
    FRESULT r = f_readdir(&dp->dir, &dp->fno);
    if (r != FR_OK) {
        return map_fresult(r);
    }
    if (dp->fno.fname[0] == '\0') {
        return Status::Ok;
    }
    strncpy(out.name, dp->fno.fname, sizeof(out.name) - 1U);
    out.name[sizeof(out.name) - 1U] = '\0';
    out.size = static_cast<uint32_t>(dp->fno.fsize);
    out.is_dir = (dp->fno.fattrib & AM_DIR) != 0U;
    if (has_entry != nullptr) *has_entry = true;
    return Status::Ok;
}

Status closedir(Dir &d) {
    if (d.handle == nullptr) {
        return Status::Ok;
    }
    DirPair *dp = static_cast<DirPair *>(d.handle);
    d.handle = nullptr;
    FRESULT r = f_closedir(&dp->dir);
    vPortFree(dp);
    return map_fresult(r);
}

Status get_space(SpaceInfo &out) {
    out = {0U, 0U};
    if (!SystemFSIsMounted()) {
        return Status::NoFilesystem;
    }
    DWORD fre_clust = 0;
    FATFS *fs1 = nullptr;
    FRESULT res = f_getfree("0:", &fre_clust, &fs1);
    if (res != FR_OK || fs1 == nullptr) {
        return map_fresult(res);
    }
    uint64_t tot_sect = static_cast<uint64_t>(fs1->n_fatent - 2U) * fs1->csize;
    uint64_t fre_sect = static_cast<uint64_t>(fre_clust) * fs1->csize;
#if FF_MAX_SS != FF_MIN_SS
    tot_sect *= (fs1->ssize / 512U);
    fre_sect *= (fs1->ssize / 512U);
#elif FF_MAX_SS != 512
    tot_sect *= (FF_MAX_SS / 512U);
    fre_sect *= (FF_MAX_SS / 512U);
#endif
    out.total_kb = static_cast<uint32_t>(tot_sect >> 1);
    out.free_kb = static_cast<uint32_t>(fre_sect >> 1);
    return Status::Ok;
}

}  // namespace fs

namespace power {

BatteryStatus battery_status() {
    const uint32_t mv = ll_get_bat_voltage();
    const uint32_t ext_raw = ll_get_ext_power();
    // ext_raw == 1U on new Bootloader when VDD5V_GT_VDDIO && !VDD5V_FAULT;
    // old Bootloaders return 0xFFFFFFFFU and safely fall back to mv < 400U.
    const bool ext = (ext_raw == 1U) || (mv < 400U);
    return { mv, ext, !ext && (mv <= 950U) };
}

uint32_t cpu_freq_mhz() {
    return ll_get_cur_freq();
}

int32_t core_temp_c() {
    return static_cast<int32_t>(ll_get_core_temp());
}

uint32_t rtc_get_sec() {
    return ll_rtc_get_sec();
}

void rtc_set_sec(uint32_t sec) {
    ll_rtc_set_sec(sec);
}

void set_power_policy(PowerPolicy policy) {
    ll_cpu_slowdown_enable(static_cast<int>(policy));
}

void set_usb_charge(bool enable) {
    if constexpr (caps().has_usb_charge) {
        (void)ll_charge_enable(enable);
    } else {
        (void)ll_charge_enable(false);
    }
}

void perf_hint_acquire(PerfHint hint) {
    if (hint == PerfHint::Compute) {
        (void)ll_perf_hint(1u);
    } else if (hint == PerfHint::Interactive) {
        (void)ll_perf_hint(2u);
    }
}

void perf_hint_release(PerfHint hint) {
    if (hint == PerfHint::Compute) {
        (void)ll_perf_hint(0u);
    }
}

void perf_pulse_interactive() {
    (void)ll_perf_hint(2u);
}

PerfStatus perf_status() {
    uint32_t raw = ll_perf_status();
    PerfStatus st{};
    st.level = static_cast<uint8_t>(raw & 0xFu);
    st.max_level = static_cast<uint8_t>((raw >> 4) & 0xFu);
    st.busy_pct = static_cast<uint8_t>((raw >> 8) & 0xFFu);
    return st;
}

size_t format_perf_detail(char *buf, size_t buf_size) {
    if (buf == nullptr || buf_size == 0U) {
        return 0U;
    }
    uint32_t raw = ll_perf_status();
    uint32_t vddd_mv = (raw >> 16) & 0xFFFu;
    uint32_t bo_count = (raw >> 28) & 0xFu;
    int n = snprintf(buf, buf_size, "%lumV BO:%lu",
                     static_cast<unsigned long>(vddd_mv),
                     static_cast<unsigned long>(bo_count));
    return (n > 0) ? static_cast<size_t>(n) : 0U;
}

void reboot() {
    ll_power_reset();
}

bool power_off() {
    // LLAPI POWEROFF returns 0 on success (incl. standby wake); UINT32_MAX when
    // the battery cut was vetoed or every PWD attempt failed.
    return ll_power_off() == 0u;
}

bool standby() {
    if (ll_get_ext_power() == 0xFFFFFFFFU) {
        return false;  // Old Bootloader without standby SWI support
    }
    (void)ll_power_standby();
    return true;
}

bool should_quit() {
    return false;
}

}  // namespace power

namespace sysinfo {

void get_mem_stats(MemStats &out) {
    uint32_t zfree_b = 0U, ztot_b = 0U;
    (void)ll_mem_phy_info(&zfree_b, &ztot_b);
    out.heap_used_bytes = getHeapAllocateSize();
    out.heap_total_bytes = static_cast<uint32_t>(getTotalHeapCapacity());
    out.zram_total_bytes = ztot_b;
    out.zram_used_bytes = (ztot_b >= zfree_b) ? (ztot_b - zfree_b) : 0U;
    out.zram_comp_rate = ll_mem_comprate();
    out.swap_enabled = MemorySwapEnable;
    out.swap_active = isSwapHeapActive();
}

void set_swap_enabled(bool enable) {
    enableMemSwap(enable);
}

size_t format_heap_detail(char *buf, size_t buf_size) {
    if (buf == nullptr || buf_size == 0U) {
        return 0U;
    }
    const unsigned long onchip_k = static_cast<unsigned long>(getOnChipHeapAllocated() / 1024U);
    const unsigned long swap_k = static_cast<unsigned long>(getSwapMemHeapAllocated() / 1024U);
    const int n = snprintf(buf, buf_size, "%luK+%luK", onchip_k, swap_k);
    return (n > 0) ? static_cast<size_t>(n) : 0U;
}

struct CasSlabLayout {
    uintptr_t tab16 = 0x02000000U;
    uintptr_t tab24 = 0x02001000U;
    uintptr_t tab32 = 0x02004000U;
    uintptr_t end   = 0x02007000U;

    consteval bool valid() const noexcept {
        return tab16 < tab24 && tab24 < tab32 && tab32 < end &&
               (end - tab16) == 28U * 1024U;
    }
};

inline constexpr CasSlabLayout kCasSlabLayout{};
static_assert(kCasSlabLayout.valid(),
              "HP 39GII Giac slab layout must stay contiguous within 28 KB");

CasSlabRegion get_cas_slab() {
    return {
        reinterpret_cast<void *>(kCasSlabLayout.tab16),
        reinterpret_cast<void *>(kCasSlabLayout.tab24),
        reinterpret_cast<void *>(kCasSlabLayout.tab32),
        nullptr,
    };
}

void poll_events() {
    // Hardware interrupts/DMA drive events asynchronously on HP 39GII.
}

}  // namespace sysinfo

}  // namespace flint::pal
