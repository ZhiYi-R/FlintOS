/**
 * @file Ports/hp39gii/bootloader/Src/hid_bridge.hpp
 * @brief TinyUSB HID report transport shared by the loader worker and guest OS.
 */
#pragma once

#include <stdint.h>

// Status bitmask returned by hid_bridge_status() / LL_SWI_HID_STATUS.
inline constexpr uint32_t kHidBridgeTxReady = 1UL << 0;
inline constexpr uint32_t kHidBridgeRxAvail = 1UL << 1;
inline constexpr uint32_t kHidBridgeMounted = 1UL << 2;
inline constexpr uint32_t kHidBridgeEpochShift = 8U;
inline constexpr uint32_t kHidBridgeEpochMask = 0xFFUL << kHidBridgeEpochShift;

void hid_bridge_start();
void hid_bridge_set_sys_active(bool active);
void hid_bridge_enter_maintenance();
bool hid_bridge_maintenance();
bool hid_bridge_sys_active();
uint32_t hid_bridge_status();
bool hid_bridge_rx_pop(uint8_t out64[64]);
bool hid_bridge_tx_send(const uint8_t in64[64]);
bool hid_bridge_take_reset_event();
void hid_bridge_note_vbus(bool present);
