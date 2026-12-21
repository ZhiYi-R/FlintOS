/**
 * @file Ports/hp39gii/bootloader/Src/hid_bridge.cpp
 * @brief TinyUSB HID report bridge + Bootloader-mode FHID v1 responder for HP 39GII.
 */
#include "hid_bridge.hpp"

#include <string.h>

#include "FreeRTOS.h"
#include "task.h"
#include "tusb.h"

#include "protocol/FlintHidProtocol.hpp"
#include "stmp_board.hpp"
#include "stmp_power.hpp"

extern uint32_t g_core_cur_freq_mhz;

namespace {

using namespace flint::protocol;

constexpr uint32_t kQueueDepth = 4U;

uint8_t s_rx_ring[kQueueDepth][kFhidReportSize]{};
volatile uint32_t s_rx_head = 0U;
volatile uint32_t s_rx_tail = 0U;

uint8_t s_bl_tx_ring[kQueueDepth][kFhidReportSize]{};
volatile uint32_t s_bl_tx_head = 0U;
volatile uint32_t s_bl_tx_tail = 0U;

volatile bool s_sys_active = false;
volatile uint8_t s_deferred_action = 0U;  // 1=reboot, 2=poweroff

bool bl_enqueue_tx(const uint8_t report[kFhidReportSize], void *) {
    const uint32_t next = (s_bl_tx_head + 1U) % kQueueDepth;
    if (next == s_bl_tx_tail) return false;
    memcpy(s_bl_tx_ring[s_bl_tx_head], report, kFhidReportSize);
    s_bl_tx_head = next;
    return true;
}

void bl_pump_tx() {
    if (s_bl_tx_tail == s_bl_tx_head || !tud_hid_ready()) return;
    if (tud_hid_report(0, s_bl_tx_ring[s_bl_tx_tail], kFhidReportSize)) {
        s_bl_tx_tail = (s_bl_tx_tail + 1U) % kQueueDepth;
    }
}

void bl_handle_packet(const FhidPacket &pkt) {
    const uint8_t cmd = pkt.cmd;
    switch (static_cast<FhidCmd>(cmd)) {
    case FhidCmd::Ping: {
        FhidPingResp resp{};
        resp.status = static_cast<uint8_t>(FhidStatus::Ok);
        resp.model_id = static_cast<uint8_t>(FhidModel::Hp39gii);
        resp.stage = static_cast<uint8_t>(FhidStage::Bootloader);
        resp.proto_ver = kFhidProtoVer16;
        resp.caps = kCapInfo | kCapReboot | kCapPowerOff | kCapRebootBootloader |
                    (tud_speed_get() == TUSB_SPEED_HIGH ? kCapUsbHighSpeed : 0U);
        FhidPacket out{};
        init_packet(out, static_cast<uint8_t>(cmd | kFhidRespBit), pkt.seq,
                    kFhidFlagFirst | kFhidFlagLast, &resp, sizeof(resp));
        (void)bl_enqueue_tx(reinterpret_cast<const uint8_t *>(&out), nullptr);
        break;
    }
    case FhidCmd::GetInfo: {
        FhidDeviceInfo info{};
        info.proto_ver = kFhidProtoVer16;
        info.model_id = static_cast<uint8_t>(FhidModel::Hp39gii);
        info.stage = static_cast<uint8_t>(FhidStage::Bootloader);
        info.caps = kCapInfo | kCapReboot | kCapPowerOff | kCapRebootBootloader |
                    (tud_speed_get() == TUSB_SPEED_HIGH ? kCapUsbHighSpeed : 0U);
        info.cpu_hz = g_core_cur_freq_mhz * 1000000UL;
        info.batt_mv = Board::getBatteryVoltage_mv();
        info.uptime_ms = Board::getTime_ms();
        copy_cstr(info.fw_version, sizeof(info.fw_version), "OSLoader");
        copy_cstr(info.platform_name, sizeof(info.platform_name), "HP 39GII");
        (void)send_message_resp(bl_enqueue_tx, nullptr, cmd, FhidStatus::Ok, &info, sizeof(info));
        break;
    }
    case FhidCmd::Reboot:
        (void)send_status_resp(bl_enqueue_tx, nullptr, cmd, pkt.seq, FhidStatus::Ok);
        s_deferred_action = 1U;
        break;
    case FhidCmd::PowerOff:
        (void)send_status_resp(bl_enqueue_tx, nullptr, cmd, pkt.seq, FhidStatus::Ok);
        s_deferred_action = 2U;
        break;
    case FhidCmd::RebootBootloader:
        (void)send_status_resp(bl_enqueue_tx, nullptr, cmd, pkt.seq, FhidStatus::Ok, 1U);
        break;
    default:
        (void)send_status_resp(bl_enqueue_tx, nullptr, cmd, pkt.seq, FhidStatus::Unsupported, cmd);
        break;
    }
    bl_pump_tx();
}

void bl_check_deferred() {
    if (s_deferred_action == 0U || s_bl_tx_tail != s_bl_tx_head) return;
    const uint8_t act = s_deferred_action;
    s_deferred_action = 0U;
    vTaskDelay(pdMS_TO_TICKS(50));
    if (act == 1U) {
        tud_disconnect();
        portBoardReset();
    } else if (act == 2U) {
        Power::powerOff();
    }
}

}  // namespace

void hid_bridge_set_sys_active(bool active) {
    taskENTER_CRITICAL();
    s_sys_active = active;
    if (!active) {
        s_rx_head = 0U;
        s_rx_tail = 0U;
    }
    taskEXIT_CRITICAL();
}

uint32_t hid_bridge_status() {
    uint32_t st = 0U;
    if (tud_mounted()) st |= kHidBridgeMounted;
    if (tud_hid_ready()) st |= kHidBridgeTxReady;
    if (s_rx_tail != s_rx_head) st |= kHidBridgeRxAvail;
    return st;
}

bool hid_bridge_rx_pop(uint8_t out64[64]) {
    if (!out64) return false;
    taskENTER_CRITICAL();
    if (s_rx_tail == s_rx_head) {
        taskEXIT_CRITICAL();
        return false;
    }
    memcpy(out64, s_rx_ring[s_rx_tail], kFhidReportSize);
    s_rx_tail = (s_rx_tail + 1U) % kQueueDepth;
    taskEXIT_CRITICAL();
    return true;
}

bool hid_bridge_tx_send(const uint8_t in64[64]) {
    if (!in64 || !tud_mounted() || !tud_hid_ready()) return false;
    return tud_hid_report(0, in64, kFhidReportSize);
}

void hid_bridge_poll_tx() {
    if (!s_sys_active) {
        bl_pump_tx();
        bl_check_deferred();
    }
}

extern "C" {

uint16_t tud_hid_get_report_cb(uint8_t report_id,
                               hid_report_type_t report_type,
                               uint8_t *buffer, uint16_t reqlen) {
    (void)report_id;
    (void)report_type;
    const uint16_t n = (reqlen < kFhidReportSize) ? reqlen : static_cast<uint16_t>(kFhidReportSize);
    if (buffer && n > 0U) memset(buffer, 0, n);
    return n;
}

void tud_hid_set_report_cb(uint8_t report_id,
                           hid_report_type_t report_type,
                           uint8_t const *buffer, uint16_t bufsize) {
    (void)report_id;
    (void)report_type;
    if (!buffer || bufsize == 0U) return;

    uint8_t frame[kFhidReportSize]{};
    const uint16_t copy_n = (bufsize < kFhidReportSize) ? bufsize : static_cast<uint16_t>(kFhidReportSize);
    memcpy(frame, buffer, copy_n);

    if (s_sys_active) {
        const uint32_t next = (s_rx_head + 1U) % kQueueDepth;
        if (next != s_rx_tail) {
            memcpy(s_rx_ring[s_rx_head], frame, kFhidReportSize);
            s_rx_head = next;
        }
        return;
    }

    flint::protocol::FhidPacket pkt{};
    if (flint::protocol::parse_packet(frame, pkt)) {
        bl_handle_packet(pkt);
    }
}

}  // extern "C"
