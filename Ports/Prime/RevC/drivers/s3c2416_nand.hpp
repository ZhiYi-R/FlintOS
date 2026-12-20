/**
 * @file Ports/Prime/RevC/drivers/s3c2416_nand.hpp
 * @brief S3C2416 NFCON 256 MiB NAND driver with 4-bit HW ECC, BFX map, and write-back cache.
 */
#pragma once

#include <stdint.h>

namespace flint::prime_revc::nand {

inline constexpr uint32_t kSectorSize    = 512U;
inline constexpr uint32_t kPageSize      = 2048U;
inline constexpr uint32_t kBlockSize     = 131072U;
inline constexpr uint32_t kFatVirtualBase = 0x00502000UL;  // stock Prime FAT volume offset

bool init();
bool is_ready();
uint32_t virtual_size_bytes();
uint32_t sector_count();
bool read_virtual(uint32_t vaddr, uint32_t len, uint8_t *dst);
bool read_sectors(uint32_t lba, uint32_t count, uint8_t *dst);
bool write_sectors(uint32_t lba, uint32_t count, const uint8_t *src);
bool sync();

}  // namespace flint::prime_revc::nand
