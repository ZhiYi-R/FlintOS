/**
 * @file Ports/Prime/RevC/drivers/s3c2416_usb.hpp
 * @brief Polling S3C2416 USB 2.0 HS-UDC pure HID driver (64-byte Interrupt IN/OUT).
 */
#pragma once

#include <stdint.h>

#include "protocol/FlintHidProtocol.hpp"

namespace flint::prime_revc::usb {

enum class Mode : uint8_t {
    Stage2Loader = 1,  // VID 0xCAFE / PID 0x4005
    Stage3Os     = 2,  // VID 0xCAFE / PID 0x4004
};

void init(Mode mode = Mode::Stage2Loader);
void shutdown();
bool is_initialized();
void poll_events();

bool is_configured();
bool is_high_speed();

// Non-blocking poll for one 64-byte HID Output report from EP2 OUT.
bool try_read_report(uint8_t out[flint::protocol::kFhidReportSize]);

// Blocking write of one 64-byte HID Input report to EP1 IN.
bool write_report(const uint8_t in[flint::protocol::kFhidReportSize]);

// Wait briefly for the last EP1 IN report to be ACKed by the host.
void flush_tx(uint32_t timeout_ms = 50U);

}  // namespace flint::prime_revc::usb
