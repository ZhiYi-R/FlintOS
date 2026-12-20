/**
 * @file Ports/Prime/RevC/drivers/s3c2416_usb.hpp
 * @brief Polling S3C2416 USB 2.0 HS-UDC driver shared by Stage-2 Loader and Stage-3 FlintOS.
 */
#pragma once

#include <stdint.h>

namespace flint::prime_revc::usb {

enum class Mode : uint8_t {
    Stage2Loader = 1,
    Stage3Os     = 2,
};

using ProgressCb = void (*)(uint32_t done, uint32_t total, void *ctx);

void init(Mode mode = Mode::Stage2Loader);
void shutdown();
bool is_initialized();
void poll_events();

bool is_configured();
bool is_high_speed();
uint16_t max_packet_size();

// Non-blocking poll for up to max_len bytes from Bulk OUT EP2. Returns 0 if no packet ready.
uint32_t try_read_bulk(uint8_t *dst, uint32_t max_len);

// Blocking exact-length Bulk OUT read (EP2). Returns false on disconnect/reset.
bool read_bulk_exact(uint8_t *dst, uint32_t total_len, ProgressCb cb = nullptr, void *ctx = nullptr);

// Blocking exact-length Bulk IN write (EP1). Returns false on disconnect/reset.
bool write_bulk_exact(const uint8_t *src, uint32_t total_len);

// Wait briefly for the last EP1 IN packet to be ACKed by the host.
void flush_tx(uint32_t timeout_ms = 50U);

}  // namespace flint::prime_revc::usb
