/**
 * @file Ports/hp39gii/bootloader/Src/hid_bridge.cpp
 * @brief 64-byte TinyUSB HID report queue.
 */

#include "hid_bridge.hpp"

#include <string.h>

#include "FreeRTOS.h"
#include "task.h"
#include "tusb.h"
#include "device/dcd.h"

void hid_loader_start();

namespace {

constexpr uint8_t kQueueSlots = 4U;
constexpr uint8_t kQueueUsable = 3U;

uint8_t s_rx_queue[kQueueSlots][64];
volatile uint8_t s_rx_head = 0U;
volatile uint8_t s_rx_tail = 0U;
volatile uint8_t s_rx_count = 0U;
volatile bool s_sys_active = false;
volatile bool s_maintenance = false;
volatile bool s_reset_pending = false;
volatile bool s_vbus_present = false;
volatile bool s_vbus_seen = false;
uint8_t s_vbus_absent_streak = 0U;
volatile uint8_t s_epoch = 0U;

void clear_queue_locked() {
    s_rx_head = 0U;
    s_rx_tail = 0U;
    s_rx_count = 0U;
}

void note_reset_locked() {
    clear_queue_locked();
    s_epoch = static_cast<uint8_t>(s_epoch + 1U);
    s_reset_pending = true;
}

}  // namespace

void hid_bridge_start() {
    hid_loader_start();
}

void hid_bridge_set_sys_active(bool active) {
    taskENTER_CRITICAL();
    if (s_sys_active != active) {
        s_sys_active = active;
        note_reset_locked();
    }
    taskEXIT_CRITICAL();
}

void hid_bridge_enter_maintenance() {
    taskENTER_CRITICAL();
    s_maintenance = true;
    taskEXIT_CRITICAL();
}

bool hid_bridge_maintenance() {
    return s_maintenance;
}

bool hid_bridge_sys_active() {
    return s_sys_active;
}

uint32_t hid_bridge_status() {
    uint32_t st = 0U;
    taskENTER_CRITICAL();
    const bool physically_present = !s_vbus_seen || s_vbus_present;
    if (physically_present && tud_hid_ready()) st |= kHidBridgeTxReady;
    if (s_rx_count != 0U) st |= kHidBridgeRxAvail;
    if (physically_present && tud_mounted()) st |= kHidBridgeMounted;
    st |= static_cast<uint32_t>(s_epoch) << kHidBridgeEpochShift;
    taskEXIT_CRITICAL();
    return st;
}

bool hid_bridge_rx_pop(uint8_t out64[64]) {
    if (out64 == nullptr) return false;
    bool ok = false;
    taskENTER_CRITICAL();
    if (s_rx_count != 0U) {
        memcpy(out64, s_rx_queue[s_rx_tail], 64U);
        s_rx_tail = static_cast<uint8_t>((s_rx_tail + 1U) % kQueueSlots);
        s_rx_count = static_cast<uint8_t>(s_rx_count - 1U);
        ok = true;
    }
    taskEXIT_CRITICAL();
    return ok;
}

bool hid_bridge_tx_send(const uint8_t in64[64]) {
    if (in64 == nullptr) return false;
    bool physically_present = true;
    taskENTER_CRITICAL();
    physically_present = !s_vbus_seen || s_vbus_present;
    taskEXIT_CRITICAL();
    if (!physically_present || !tud_mounted() || !tud_hid_ready()) return false;
    return tud_hid_report(0U, in64, 64U);
}

bool hid_bridge_take_reset_event() {
    bool pending = false;
    taskENTER_CRITICAL();
    pending = s_reset_pending;
    s_reset_pending = false;
    taskEXIT_CRITICAL();
    return pending;
}

void hid_bridge_note_vbus(bool present) {
    bool notify_unplug = false;
    taskENTER_CRITICAL();
    if (present) {
        s_vbus_seen = true;
        s_vbus_present = true;
        s_vbus_absent_streak = 0U;
    } else if (s_vbus_seen && s_vbus_present) {
        s_vbus_absent_streak = static_cast<uint8_t>(s_vbus_absent_streak + 1U);
        if (s_vbus_absent_streak >= 25U) {
            s_vbus_absent_streak = 0U;
            s_vbus_present = false;
            note_reset_locked();
            notify_unplug = true;
        }
    }
    taskEXIT_CRITICAL();
    if (notify_unplug && tusb_inited()) {
        dcd_event_bus_signal(0U, DCD_EVENT_UNPLUGGED, false);
    }
}

uint16_t tud_hid_get_report_cb(uint8_t report_id,
                               hid_report_type_t report_type,
                               uint8_t *buffer,
                               uint16_t reqlen) {
    (void)report_id;
    (void)report_type;
    (void)buffer;
    (void)reqlen;
    return 0U;
}

void tud_hid_set_report_cb(uint8_t report_id,
                           hid_report_type_t report_type,
                           uint8_t const *buffer,
                           uint16_t bufsize) {
    if (report_type != HID_REPORT_TYPE_OUTPUT && report_type != HID_REPORT_TYPE_INVALID) {
        return;
    }
    if (buffer == nullptr || bufsize != 64U || report_id != 0U) {
        taskENTER_CRITICAL();
        note_reset_locked();
        taskEXIT_CRITICAL();
        return;
    }

    taskENTER_CRITICAL();
    if (s_rx_count >= kQueueUsable) {
        note_reset_locked();
    } else {
        memcpy(s_rx_queue[s_rx_head], buffer, 64U);
        s_rx_head = static_cast<uint8_t>((s_rx_head + 1U) % kQueueSlots);
        s_rx_count = static_cast<uint8_t>(s_rx_count + 1U);
    }
    taskEXIT_CRITICAL();
}

void tud_mount_cb() {
    taskENTER_CRITICAL();
    s_vbus_seen = true;
    s_vbus_present = true;
    s_vbus_absent_streak = 0U;
    note_reset_locked();
    taskEXIT_CRITICAL();
}

void tud_umount_cb() {
    taskENTER_CRITICAL();
    note_reset_locked();
    taskEXIT_CRITICAL();
}
