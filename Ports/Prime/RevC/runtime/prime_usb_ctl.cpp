/**
 * @file Ports/Prime/RevC/runtime/prime_usb_ctl.cpp
 * @brief Stage-3 FlintOS USB control task (VID 0xCAFE / PID 0x4003, interface 0xFF/0xF1/0x02).
 */
#include "prime_usb_ctl.hpp"

#include "FreeRTOS.h"
#include "task.h"

#include "s3c2416_board.hpp"
#include "s3c2416_nand.hpp"
#include "s3c2416_regs.hpp"
#include "s3c2416_usb.hpp"

#include <stdint.h>
#include <string.h>

extern "C" int prime_revc_fat_is_mounted(void);

namespace flint::prime_revc::usb_ctl {

namespace {

constexpr uint32_t kDramBase   = 0x30000000UL;
constexpr uint32_t kDramLimit  = 0x31C00000UL;
constexpr uint32_t kLoaderBase = 0x31C00000UL;

constexpr uint32_t kFls2Magic     = 0x32534C46UL;  // "FLS2"
constexpr uint32_t kFls2Version   = 0x00010002UL;
constexpr uint32_t kStayInBlMagic = 0x464C424CUL;  // "FLBL"

constexpr uint32_t kCmdPing             = 0x01U;
constexpr uint32_t kCmdInfo             = 0x02U;
constexpr uint32_t kCmdReboot           = 0x30U;
constexpr uint32_t kCmdPowerOff         = 0x31U;
constexpr uint32_t kCmdRebootBootloader = 0x32U;

constexpr uint32_t kStatusOk     = 0U;
constexpr uint32_t kStatusBadCmd = 1U;

constexpr uint32_t kFlagNandOk = 1UL << 0;
constexpr uint32_t kFlagUsbHs  = 1UL << 1;
constexpr uint32_t kFlagFatOk  = 1UL << 2;
constexpr uint32_t kFlagNandRw = 1UL << 5;
constexpr uint32_t kFlagOsMode = 1UL << 8;

struct Fls2Req {
    uint32_t magic;
    uint32_t cmd;
    uint32_t arg0;
    uint32_t arg1;
};

struct Fls2Resp {
    uint32_t magic;
    uint32_t status;
    uint32_t value0;
    uint32_t value1;
};

struct LoaderInfo {
    uint32_t version;
    uint32_t dram_base;
    uint32_t dram_limit;
    uint32_t loader_base;
    uint32_t armclk_hz;
    uint32_t hclk_hz;
    uint32_t pclk_hz;
    uint32_t nand_virt_bytes;
    uint32_t fat_sectors;
    uint32_t batt_mv;
    uint32_t flags;
    uint32_t flintos_size;
    uint32_t stock_size;
    uint32_t last_load_addr;
    uint32_t last_load_size;
    uint32_t last_load_crc32;
};

static_assert(sizeof(Fls2Req) == 16U, "Fls2Req must be 16 bytes");
static_assert(sizeof(Fls2Resp) == 16U, "Fls2Resp must be 16 bytes");
static_assert(sizeof(LoaderInfo) == 64U, "LoaderInfo must be 64 bytes");

StaticTask_t s_usb_tcb;
StackType_t s_usb_stack[512];  // 2 KiB

uint32_t collect_flags() {
    uint32_t flags = kFlagOsMode;
    if (nand::virtual_size_bytes() > 0U) flags |= kFlagNandOk;
    if (usb::is_high_speed()) flags |= kFlagUsbHs;
    if (prime_revc_fat_is_mounted() != 0) flags |= kFlagFatOk;
    if (nand::is_writable()) flags |= kFlagNandRw;
    return flags;
}

void send_resp(uint32_t status, uint32_t value0 = 0U, uint32_t value1 = 0U) {
    const Fls2Resp resp{kFls2Magic, status, value0, value1};
    (void)usb::write_bulk_exact(reinterpret_cast<const uint8_t *>(&resp), sizeof(resp));
}

void handle_command(const Fls2Req &req) {
    if (req.magic != kFls2Magic) {
        send_resp(kStatusBadCmd, 0U, 0U);
        return;
    }

    switch (req.cmd) {
    case kCmdPing:
        send_resp(kStatusOk, kFls2Version, collect_flags());
        return;

    case kCmdInfo: {
        LoaderInfo info{};
        info.version = kFls2Version;
        info.dram_base = kDramBase;
        info.dram_limit = kDramLimit;
        info.loader_base = kLoaderBase;
        info.armclk_hz = board::armclk_hz();
        info.hclk_hz = board::hclk_hz();
        info.pclk_hz = board::pclk_hz();
        info.nand_virt_bytes = nand::virtual_size_bytes();
        info.fat_sectors = nand::sector_count();
        info.batt_mv = board::battery_mv();
        info.flags = collect_flags();
        send_resp(kStatusOk, sizeof(info), 0U);
        (void)usb::write_bulk_exact(reinterpret_cast<const uint8_t *>(&info), sizeof(info));
        return;
    }

    case kCmdReboot:
        send_resp(kStatusOk, 0U, 0U);
        usb::flush_tx(100U);
        usb::shutdown();
        regs::INFORM3 = 0U;
        board::reboot();

    case kCmdRebootBootloader:
        send_resp(kStatusOk, 0U, 0U);
        usb::flush_tx(100U);
        usb::shutdown();
        regs::INFORM3 = kStayInBlMagic;
        board::reboot();

    case kCmdPowerOff:
        send_resp(kStatusOk, 0U, 0U);
        usb::flush_tx(100U);
        usb::shutdown();
        board::power_off();

    default:
        send_resp(kStatusBadCmd, req.cmd, 0U);
        return;
    }
}

void usb_task(void *) {
    bool prev_vbus = false;
    bool prev_cfg = false;
    uint8_t req_buf[sizeof(Fls2Req)]{};
    uint32_t req_off = 0U;

    for (;;) {
        const bool cur_vbus = board::usb_vbus_present();
        if (cur_vbus != prev_vbus) {
            prev_vbus = cur_vbus;
            req_off = 0U;
            prev_cfg = false;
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
            if (!cfg) req_off = 0U;
        }

        if (cfg) {
            const uint32_t n = usb::try_read_bulk(req_buf + req_off, sizeof(req_buf) - req_off);
            if (n > 0U) {
                req_off += n;
                if (req_off == sizeof(req_buf)) {
                    req_off = 0U;
                    Fls2Req req{};
                    memcpy(&req, req_buf, sizeof(req));
                    handle_command(req);
                }
            }
        }

        vTaskDelay(1);
    }
}

}  // namespace

void start() {
    xTaskCreateStatic(usb_task, "usb", 512, nullptr, tskIDLE_PRIORITY + 1,
                      s_usb_stack, &s_usb_tcb);
}

}  // namespace flint::prime_revc::usb_ctl
