/**
 * @file Ports/Prime/RevC/runtime/prime_usb_ctl.cpp
 * @brief Stage-3 FlintOS pure USB HID control task (VID 0xCAFE / PID 0x4004, FHID v1).
 */
#include "prime_usb_ctl.hpp"

#include "FreeRTOS.h"
#include "task.h"

#include "UI_build_stamp.h"
#include "pal/fs.hpp"
#include "pal/os.hpp"
#include "pal/sysinfo.hpp"
#include "protocol/FlintHidOsService.hpp"
#include "s3c2416_board.hpp"
#include "s3c2416_nand.hpp"
#include "s3c2416_regs.hpp"
#include "s3c2416_usb.hpp"

#include <stdint.h>

extern "C" int prime_revc_fat_is_mounted(void);

namespace flint::prime_revc::usb_ctl {

namespace {

using namespace flint::protocol;

constexpr uint32_t kDramBase   = 0x30000000UL;
constexpr uint32_t kDramLimit  = 0x31C00000UL;
constexpr uint32_t kLoaderBase = 0x31C00000UL;

StaticTask_t s_usb_tcb;
StackType_t s_usb_stack[1024];  // 4 KiB for FHID multi-packet framing

bool ops_send_report(const uint8_t report[kFhidReportSize], void *) {
    return usb::write_report(report);
}

bool ops_is_connected(void *) {
    return board::usb_vbus_present() && usb::is_configured();
}

void ops_poll_and_sleep(uint32_t ms, void *) {
    usb::poll_events();
    if (ms > 0U) vTaskDelay(pdMS_TO_TICKS(ms));
}

void ops_fill_info(FhidDeviceInfo &info, void *) {
    uint32_t caps = kCapInfo | kCapRemoteCalc | kCapReboot | kCapPowerOff | kCapRebootBootloader;
    if (usb::is_high_speed()) caps |= kCapUsbHighSpeed;
    if (prime_revc_fat_is_mounted() != 0) caps |= kCapFatMounted;
    if (nand::is_writable()) caps |= kCapNandWritable;

    flint::pal::sysinfo::MemStats ms{};
    flint::pal::sysinfo::get_mem_stats(ms);
    flint::pal::fs::SpaceInfo sp{};
    (void)flint::pal::fs::get_space(sp);

    info.caps = caps;
    info.cpu_hz = board::armclk_hz();
    info.hclk_hz = board::hclk_hz();
    info.pclk_hz = board::pclk_hz();
    info.batt_mv = board::battery_mv();
    info.heap_free_bytes = (ms.heap_total_bytes >= ms.heap_used_bytes)
                               ? (ms.heap_total_bytes - ms.heap_used_bytes)
                               : 0U;
    info.heap_total_bytes = ms.heap_total_bytes;
    info.storage_free_kb = sp.free_kb;
    info.storage_total_kb = sp.total_kb;
    info.nand_virt_bytes = nand::virtual_size_bytes();
    info.uptime_ms = flint::pal::os::ticks_ms();
    info.dram_base = kDramBase;
    info.dram_limit = kDramLimit;
    info.loader_base = kLoaderBase;
    copy_cstr(info.fw_version, sizeof(info.fw_version), BUILD_STAMP);
    copy_cstr(info.platform_name, sizeof(info.platform_name), "HP Prime Rev.C");
}

void ops_reboot(void *) {
    usb::flush_tx(100U);
    usb::shutdown();
    regs::INFORM3 = 0U;
    board::reboot();
}

void ops_reboot_bootloader(void *) {
    usb::flush_tx(100U);
    usb::shutdown();
    regs::INFORM3 = kStayInBlMagic;
    board::reboot();
}

void ops_power_off(void *) {
    usb::flush_tx(100U);
    usb::shutdown();
    board::power_off();
}

void usb_task(void *) {
    const FhidOsPlatformOps ops{
        .ctx = nullptr,
        .model = FhidModel::HpPrimeRevC,
        .send_report = ops_send_report,
        .is_connected = ops_is_connected,
        .poll_and_sleep = ops_poll_and_sleep,
        .fill_info = ops_fill_info,
        .reboot = ops_reboot,
        .reboot_bootloader = ops_reboot_bootloader,
        .power_off = ops_power_off,
        .calc_timeout_ms = nullptr,
    };
    FlintHidOsService service(ops);

    bool prev_vbus = false;
    bool prev_cfg = false;
    uint8_t report[kFhidReportSize]{};

    for (;;) {
        const bool cur_vbus = board::usb_vbus_present();
        if (cur_vbus != prev_vbus) {
            prev_vbus = cur_vbus;
            prev_cfg = false;
            service.reset();
            if (cur_vbus) usb::init(usb::Mode::Stage3Os);
            else          usb::shutdown();
        }

        if (!cur_vbus) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }

        usb::poll_events();
        const bool cfg = usb::is_configured();
        if (cfg != prev_cfg) {
            prev_cfg = cfg;
            if (!cfg) service.reset();
        }

        if (cfg && usb::try_read_report(report)) {
            service.handle_report(report);
        }

        vTaskDelay(1);
    }
}

}  // namespace

void start() {
    xTaskCreateStatic(usb_task, "usb", 1024, nullptr, tskIDLE_PRIORITY + 1,
                      s_usb_stack, &s_usb_tcb);
}

}  // namespace flint::prime_revc::usb_ctl
