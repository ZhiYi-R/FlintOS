/**
 * @file Ports/hp39gii/bootloader/Src/hid_bridge.hpp
 * @brief TinyUSB HID bridge between host FHID v1 reports and HP 39GII OS / Bootloader.
 */
#pragma once

#include <stdint.h>

// Status bitmask returned by hid_bridge_status() / LL_SWI_HID_STATUS.
inline constexpr uint32_t kHidBridgeTxReady = 1UL << 0;
inline constexpr uint32_t kHidBridgeRxAvail = 1UL << 1;
inline constexpr uint32_t kHidBridgeMounted = 1UL << 2;

void hid_bridge_set_sys_active(bool active);
uint32_t hid_bridge_status();
bool hid_bridge_rx_pop(uint8_t out64[64]);
bool hid_bridge_tx_send(const uint8_t in64[64]);
void hid_bridge_poll_tx();
