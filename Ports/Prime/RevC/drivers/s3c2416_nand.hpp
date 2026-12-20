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

struct NandDiag {
    uint32_t step;
    uint32_t lock_mode;
    uint32_t nfstat;
    uint32_t nfsblk;
    uint32_t nfeblk;
    uint32_t nfcont;
    uint32_t gpldat;
    uint32_t nand_status;
    uint32_t ecc_err0;
    uint32_t nfconf;
    uint32_t boot_nfcont;
    uint32_t boot_nfconf;
};
static_assert(sizeof(NandDiag) == 48U, "NandDiag must be 48 bytes");

bool init();
bool is_ready();
bool is_writable();
uint32_t virtual_size_bytes();
uint32_t sector_count();
bool read_virtual(uint32_t vaddr, uint32_t len, uint8_t *dst);
bool read_sectors(uint32_t lba, uint32_t count, uint8_t *dst);
bool write_sectors(uint32_t lba, uint32_t count, const uint8_t *src);
bool sync();
bool invalidate_cache();
bool self_test_tail_block(NandDiag &out);

}  // namespace flint::prime_revc::nand
