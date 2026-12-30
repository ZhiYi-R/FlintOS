/**
 * @file Ports/hp39gii/runtime/hp39gii_usb_hid.cpp
 * @brief HP 39GII Stage-3 OS FHID v2 task backed by bootloader TinyUSB HID LLAPI.
 */
#include "hp39gii_usb_hid.hpp"

#include "FreeRTOS.h"
#include "task.h"

#include "UI_build_stamp.h"
#include "pal/fs.hpp"
#include "pal/os.hpp"
#include "pal/sysinfo.hpp"
#include "protocol/FlintHidOsService.hpp"
#include "sys_llapi.h"

namespace flint::hp39gii::usb_hid {

namespace {

using namespace flint::protocol;

constexpr uint32_t kHidMountedBit = 1UL << 2;
constexpr uint32_t kHidTxReadyBit = 1UL << 0;
constexpr uint32_t kHidEpochMask = 0xFFUL << 8;

StaticTask_t s_hid_tcb;
StackType_t s_hid_stack[640];  // 2.5 KiB

bool ops_send_report(const uint8_t report[kFhidReportSize], void *) {
    for (int i = 0; i < 200; ++i) {
        const uint32_t st = ll_hid_status();
        if ((st & kHidMountedBit) == 0U) return false;
        if ((st & kHidTxReadyBit) != 0U && ll_hid_tx(report) != 0U) return true;
        vTaskDelay(1);
    }
    return false;
}

void ops_fill_info(FhidDeviceInfo &info, void *) {
    uint32_t caps = kCapInfo | kCapRemoteCalc | kCapReboot | kCapPowerOff | kCapRebootBootloader;
    if (flint::pal::fs::is_mounted()) caps |= kCapFatMounted | wire::kCapFileRead | wire::kCapFileWrite;

    flint::pal::sysinfo::MemStats ms{};
    flint::pal::sysinfo::get_mem_stats(ms);
    flint::pal::fs::SpaceInfo sp{};
    (void)flint::pal::fs::get_space(sp);

    info.caps = caps;
    info.cpu_hz = ll_get_cur_freq() * 1000000UL;
    info.batt_mv = ll_get_bat_voltage();
    info.heap_free_bytes = (ms.heap_total_bytes >= ms.heap_used_bytes)
                               ? (ms.heap_total_bytes - ms.heap_used_bytes)
                               : 0U;
    info.heap_total_bytes = ms.heap_total_bytes;
    info.storage_free_kb = sp.free_kb;
    info.storage_total_kb = sp.total_kb;
    info.uptime_ms = flint::pal::os::ticks_ms();
    copy_cstr(info.fw_version, sizeof(info.fw_version), BUILD_STAMP);
    copy_cstr(info.platform_name, sizeof(info.platform_name), "HP 39GII");
}

void ops_reboot(void *) {
    vTaskDelay(pdMS_TO_TICKS(50));
    ll_power_reset();
}

void ops_reboot_bootloader(void *) {
    vTaskDelay(pdMS_TO_TICKS(50));
    ll_power_reset_bl();
}

void ops_power_off(void *) {
    vTaskDelay(pdMS_TO_TICKS(50));
    ll_power_off();
}

bool ops_file_write_enabled(void *) {
    return flint::pal::fs::is_mounted();
}

void hid_task(void *) {
    const FhidOsPlatformOps ops{
        .ctx = nullptr,
        .model = FhidModel::Hp39gii,
        .send_report = ops_send_report,
        .fill_info = ops_fill_info,
        .reboot = ops_reboot,
        .reboot_bootloader = ops_reboot_bootloader,
        .power_off = ops_power_off,
        .file_write_enabled = ops_file_write_enabled,
    };
    static FlintHidOsService service(ops);
    uint8_t report[kFhidReportSize]{};
    bool prev_mounted = false;
    uint32_t prev_epoch = 0xFFFFFFFFUL;

    for (;;) {
        const uint32_t st = ll_hid_status();
        const bool mounted = (st & kHidMountedBit) != 0U;
        const uint32_t epoch = st & kHidEpochMask;
        if (epoch != prev_epoch) {
            prev_epoch = epoch;
            service.reset();
        }
        if (mounted != prev_mounted) {
            prev_mounted = mounted;
            if (!mounted) service.reset();
        }
        if (mounted && ll_hid_rx(report) != 0U) {
            service.handle_report(report);
        } else {
            vTaskDelay(pdMS_TO_TICKS(mounted ? 5 : 50));
        }
    }
}

}  // namespace

void start() {
    xTaskCreateStatic(hid_task, "hid", 640, nullptr, tskIDLE_PRIORITY + 1,
                      s_hid_stack, &s_hid_tcb);
}

}  // namespace flint::hp39gii::usb_hid
