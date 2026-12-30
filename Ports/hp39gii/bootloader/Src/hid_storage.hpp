#pragma once

#include <stdint.h>

#include "protocol/FlintHidService.hpp"

uint32_t hid_storage_caps();
void hid_storage_reset();
bool hid_storage_disk_info(uint8_t body[13]);

flint::protocol::wire::Status hid_storage_open(const flint::protocol::wire::OpenRequest &req,
                                               uint32_t &actual_size);
flint::protocol::wire::Status hid_storage_read(uint32_t offset, uint8_t *out,
                                               uint16_t count, uint32_t &flags);
flint::protocol::wire::Status hid_storage_write(uint32_t offset, const uint8_t *data,
                                                uint16_t count);
flint::protocol::wire::Status hid_storage_close(flint::protocol::wire::Close action);
void hid_storage_boot();
