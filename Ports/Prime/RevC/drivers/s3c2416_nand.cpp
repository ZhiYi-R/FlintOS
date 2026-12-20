/**
 * @file Ports/Prime/RevC/drivers/s3c2416_nand.cpp
 * @brief S3C2416 NAND controller driver with BFX translation and BXCBOOT0 write-safety guards.
 */
#include "s3c2416_nand.hpp"
#include "s3c2416_board.hpp"
#include "s3c2416_regs.hpp"

#include <stddef.h>
#include <string.h>

extern "C" {
uint32_t g_prime_boot_nfconf = 0xFFFFFFFFUL;
uint32_t g_prime_boot_nfcont = 0xFFFFFFFFUL;
}

namespace flint::prime_revc::nand {

namespace {

constexpr uint32_t kNandSize      = 0x10000000UL;  // 256 MiB
constexpr uint32_t kNumBlocks     = kNandSize / kBlockSize;  // 2048
constexpr uint32_t kPagesPerBlock = kBlockSize / kPageSize;  // 64
constexpr uint32_t kPacketSize    = 512U;
constexpr uint32_t kPacketsPerPage = kPageSize / kPacketSize;  // 4
constexpr uint32_t kMinBootLockSectors   = 0x80UL;  // 256 KiB (first 2 blocks)
constexpr uint32_t kMaxBootUnlockSectors = 0x00FFFFE0UL;  // Max 24-bit NFEBLK (low 5 bits zero)
constexpr uint32_t kMinWritableVBlock    = kFatVirtualBase / kBlockSize; // 40 (0x00500000)
constexpr uint32_t kReservedTailBlocks   = 1U;  // Preserve factory "BESTA TAD BLOCK" at last virtual block

constexpr uint32_t kNfConfMsgLen512 = 0x02000000UL;
constexpr uint32_t kNfConfEccMask   = 0x01800000UL;
constexpr uint32_t kNfConfEcc4Bit   = 0x01000000UL;

constexpr uint32_t kNfContCe0        = 0x00000002UL;
constexpr uint32_t kNfContInitSecc   = 0x00000010UL;
constexpr uint32_t kNfContInitMecc   = 0x00000020UL;
constexpr uint32_t kNfContMainEccLck = 0x00000080UL;
constexpr uint32_t kNfContSoftLock   = 0x00010000UL;
constexpr uint32_t kNfContLockTight  = 0x00020000UL;
constexpr uint32_t kNfContEccDirEnc  = 0x00040000UL;

constexpr uint32_t kNfStatRnbTrans   = 0x00000010UL;
constexpr uint32_t kNfStatIllegal    = 0x00000020UL;
constexpr uint32_t kNfStatEccDecDone = 0x00000040UL;
constexpr uint32_t kNfStatEccEncDone = 0x00000080UL;
constexpr uint32_t kNfEccErr0Ready   = 0x40000000UL;

constexpr uint8_t kCmdRead1   = 0x00U;
constexpr uint8_t kCmdRead2   = 0x30U;
constexpr uint8_t kCmdRndOut1 = 0x05U;
constexpr uint8_t kCmdRndOut2 = 0xE0U;
constexpr uint8_t kCmdProg1   = 0x80U;
constexpr uint8_t kCmdProg2   = 0x10U;
constexpr uint8_t kCmdStatus  = 0x70U;
constexpr uint8_t kCmdErase1  = 0x60U;
constexpr uint8_t kCmdErase2  = 0xD0U;
constexpr uint8_t kCmdReset   = 0xFFU;

constexpr uint32_t kBfxMagic = 0x00584642UL;  // "BFX\0"
constexpr uint32_t kBfxAddr  = 0x00002000UL;

struct __attribute__((packed)) SparePacket {
    uint8_t bad;
    uint8_t other;
    uint8_t unused[6];
    uint32_t parity_low;
    uint32_t parity_high;
};

struct __attribute__((packed)) SparePage {
    SparePacket packets[kPacketsPerPage];
};

struct __attribute__((packed)) BfxHeader {
    uint32_t reserved0;
    uint32_t reserved1;
    uint32_t magic;
    uint16_t size;
    uint16_t num_blocks;
    uint16_t num_bytes;
    uint16_t block_size;
    uint16_t num_blocks2;
    uint16_t good_block_count;
    uint8_t pad[488];
    uint16_t locked_blocks[2816];
};

static bool s_ready = false;
static uint32_t s_good_blocks = 0U;
static uint16_t s_v2p[kNumBlocks]{};
static bool s_locked[kNumBlocks]{};

// Single 128 KiB write-back block cache (in DDR .bss).
static uint8_t s_cache_buf[kBlockSize];
static bool s_cache_valid = false;
static bool s_cache_dirty = false;
static uint32_t s_cache_vblock = 0U;
static uint8_t s_last_nand_status = 0U;
static uint32_t s_active_lock_mode = 1U;

inline void cs_enable() noexcept { regs::NFCONT &= ~kNfContCe0; }
inline void cs_disable() noexcept { regs::NFCONT |= kNfContCe0; }
inline void clear_rnb() noexcept { regs::NFSTAT |= kNfStatRnbTrans; }
inline void clear_dec_done() noexcept { regs::NFSTAT |= kNfStatEccDecDone; }

void fill_diag(NandDiag &out, uint32_t step) noexcept {
    out.step = step;
    out.lock_mode = s_active_lock_mode;
    out.nfstat = regs::NFSTAT;
    out.nfsblk = regs::NFSBLK;
    out.nfeblk = regs::NFEBLK;
    out.nfcont = regs::NFCONT;
    out.gpldat = regs::GPLDAT;
    out.nand_status = s_last_nand_status;
    out.ecc_err0 = regs::NFECCERR0;
    out.nfconf = regs::NFCONF;
    out.boot_nfcont = g_prime_boot_nfcont;
    out.boot_nfconf = g_prime_boot_nfconf;
}

bool wait_ready() noexcept {
    uint32_t guard = 2000000U;
    while ((regs::NFSTAT & kNfStatRnbTrans) == 0U && --guard > 0U) {}
    return guard > 0U;
}

void send_row(uint32_t row) noexcept {
    regs::NFADDR = row & 0xFFU;
    regs::NFADDR = (row >> 8) & 0xFFU;
    regs::NFADDR = (row >> 16) & 0xFFU;
}

void send_col_row(uint32_t row, uint32_t col) noexcept {
    regs::NFADDR = col & 0xFFU;
    regs::NFADDR = (col >> 8) & 0xFFU;
    send_row(row);
}

void rnd_out(uint32_t col) noexcept {
    regs::NFCMMD = kCmdRndOut1;
    regs::NFADDR = col & 0xFFU;
    regs::NFADDR = (col >> 8) & 0xFFU;
    regs::NFCMMD = kCmdRndOut2;
}

void config_ecc4() noexcept {
    regs::NFCONF &= ~kNfConfMsgLen512;
    regs::NFCONF = (regs::NFCONF & ~kNfConfEccMask) | kNfConfEcc4Bit;
    regs::NFCONT |= (kNfContInitSecc | kNfContInitMecc);
}

bool wait_ecc_dec() noexcept {
    uint32_t g = 200000U;
    while ((regs::NFSTAT & kNfStatEccDecDone) == 0U && --g > 0U) {}
    clear_dec_done();
    g = 200000U;
    while ((regs::NFECCERR0 & kNfEccErr0Ready) == 0U && --g > 0U) {}
    return g > 0U;
}

bool ecc4_correct(uint8_t *pkt) noexcept {
    uint32_t errs = (regs::NFECCERR0 >> 26) & 0x07U;
    if (errs == 0U) return true;
    if (errs > 4U) return false;
    for (uint32_t i = 0; i < errs; ++i) {
        const uint16_t loc = regs::NFECCERR0_16[i];
        const uint8_t pat = regs::NFMLCBITPT_8[i];
        if (loc < kPacketSize) pkt[loc] ^= pat;
    }
    return true;
}

#ifndef FLINT_PRIME_NAND_RO
bool wait_ecc_enc() noexcept {
    uint32_t g = 200000U;
    while ((regs::NFSTAT & kNfStatEccEncDone) == 0U && --g > 0U) {}
    regs::NFSTAT = kNfStatEccEncDone;
    return g > 0U;
}

bool check_write_status() noexcept {
    if ((regs::NFSTAT & kNfStatIllegal) != 0U) return false;
    regs::NFCMMD = kCmdStatus;
    board::delay_us(2);
    for (uint32_t i = 0; i < 4096U; ++i) {
        const uint8_t st = regs::NFDATA8;
        s_last_nand_status = st;
        if ((st & 0x40U) == 0U) continue;      // busy
        if ((st & 0x80U) == 0U) return false;  // write protected
        return (st & 0x01U) == 0U;             // pass/fail
    }
    return false;
}
#endif

void enforce_boot_lock() noexcept {
    regs::NFCONT &= ~kNfContSoftLock;
    regs::NFSBLK = kMinBootLockSectors;
    regs::NFEBLK = kMaxBootUnlockSectors;
    regs::NFCONT |= kNfContSoftLock;
}

#ifndef FLINT_PRIME_NAND_RO
bool phys_block_writable(uint32_t pblock) noexcept {
    if (pblock < 2U || pblock >= kNumBlocks) return false;
    if (s_locked[pblock]) return false;
    return true;
}
#endif

bool read_page_raw(uint32_t phys_addr, uint8_t *dst) noexcept {
    cs_enable();
    regs::NFCMMD = kCmdRead1;
    send_col_row(phys_addr >> 11, 0U);
    clear_rnb();
    regs::NFCMMD = kCmdRead2;
    const bool ready = wait_ready();
    bool ok = ready;

    regs::NFCONT &= ~kNfContEccDirEnc;
    for (uint32_t p = 0; p < kPacketsPerPage; ++p) {
        config_ecc4();
        regs::NFCONT &= ~kNfContMainEccLck;
        uint8_t *pkt = dst + p * kPacketSize;
        for (uint32_t i = 0; i < kPacketSize; ++i) {
            pkt[i] = regs::NFDATA8;
        }
        rnd_out(kPageSize + offsetof(SparePage, packets[0]) + p * sizeof(SparePacket) +
                offsetof(SparePacket, parity_low));
        for (uint32_t i = 0; i < 7U; ++i) {
            const uint8_t discard = regs::NFDATA8;
            (void)discard;
        }
        if (!wait_ecc_dec() || !ecc4_correct(pkt)) ok = false;
        if (p + 1U < kPacketsPerPage) rnd_out((p + 1U) * kPacketSize);
    }
    cs_disable();
    return ok;
}

#ifndef FLINT_PRIME_NAND_RO
bool erase_phys_block(uint32_t pblock) noexcept {
    if (!phys_block_writable(pblock)) return false;
    enforce_boot_lock();

    const uint32_t page_row = (pblock * kBlockSize) >> 11;
    cs_enable();
    regs::NFSTAT = kNfStatIllegal | kNfStatRnbTrans;
    regs::NFCMMD = kCmdErase1;
    send_row(page_row);
    clear_rnb();
    regs::NFCMMD = kCmdErase2;
    const bool ok = wait_ready() && check_write_status();
    cs_disable();
    return ok;
}

bool write_page_raw(uint32_t pblock, uint32_t page_in_block, const uint8_t *src) noexcept {
    if (!phys_block_writable(pblock) || page_in_block >= kPagesPerBlock) return false;
    enforce_boot_lock();

    SparePage spare;
    memset(&spare, 0xFF, sizeof(spare));
    const uint32_t phys_addr = pblock * kBlockSize + page_in_block * kPageSize;

    cs_enable();
    regs::NFSTAT = kNfStatIllegal | kNfStatRnbTrans | kNfStatEccEncDone;
    regs::NFCMMD = kCmdProg1;
    send_col_row(phys_addr >> 11, 0U);
    regs::NFCONT |= kNfContEccDirEnc;
    for (uint32_t p = 0; p < kPacketsPerPage; ++p) {
        regs::NFSTAT = kNfStatEccEncDone;
        config_ecc4();
        regs::NFCONT &= ~kNfContMainEccLck;
        const uint8_t *pkt = src + p * kPacketSize;
        for (uint32_t i = 0; i < kPacketSize; ++i) {
            regs::NFDATA8 = pkt[i];
        }
        regs::NFCONT |= kNfContMainEccLck;
        if (!wait_ecc_enc()) {
            s_last_nand_status = 0xEEU;
            cs_disable();
            return false;
        }
        spare.packets[p].bad = 0xFFU;
        spare.packets[p].other = 0xFEU;
        spare.packets[p].parity_low = regs::NFMECC0;
        spare.packets[p].parity_high = 0xFF000000UL | (regs::NFMECC1 & 0x00FFFFFFUL);
    }
    const auto *sp = reinterpret_cast<const uint8_t *>(&spare);
    for (size_t i = 0; i < sizeof(SparePage); ++i) regs::NFDATA8 = sp[i];
    regs::NFSTAT = kNfStatIllegal | kNfStatRnbTrans;
    regs::NFCMMD = kCmdProg2;
    const bool ok = wait_ready() && check_write_status();
    cs_disable();
    return ok;
}
#endif

bool reset_chip() noexcept {
    cs_enable();
    clear_rnb();
    regs::NFCMMD = kCmdReset;
    const bool ok = wait_ready();
    cs_disable();
    return ok;
}

bool load_bfx() noexcept {
    static BfxHeader bfx;
    const uint32_t pages = sizeof(BfxHeader) / kPageSize;
    auto *raw = reinterpret_cast<uint8_t *>(&bfx);
    for (uint32_t i = 0; i < pages; ++i) {
        if (!read_page_raw(kBfxAddr + i * kPageSize, raw + i * kPageSize)) {
            return false;
        }
    }
    if (bfx.magic != kBfxMagic) return false;

    memset(s_locked, 0, sizeof(s_locked));
    s_locked[0] = true;
    s_locked[1] = true;
    uint32_t l = 0U, n = 0U;
    for (uint32_t blk = 0U; blk < kNumBlocks; ++blk) {
        if (l < 2816U && bfx.locked_blocks[l] == blk) {
            s_locked[blk] = true;
            ++l;
        } else {
            s_v2p[n++] = static_cast<uint16_t>(blk);
        }
    }
    s_good_blocks = n;
    return n > kMinWritableVBlock + kReservedTailBlocks + 1U;
}

bool flush_cache() noexcept {
    if (!s_cache_valid || !s_cache_dirty) return true;
#ifdef FLINT_PRIME_NAND_RO
    return false;
#else
    // Hard safety guard: never write below virtual block 40 or into reserved tail blocks.
    const uint32_t max_writable_vblock =
        (s_good_blocks > kReservedTailBlocks) ? (s_good_blocks - kReservedTailBlocks) : 0U;
    if (s_cache_vblock < kMinWritableVBlock || s_cache_vblock >= max_writable_vblock) return false;
    const uint32_t pblock = s_v2p[s_cache_vblock];
    if (!phys_block_writable(pblock)) return false;
    if (!erase_phys_block(pblock)) return false;
    for (uint32_t p = 0; p < kPagesPerBlock; ++p) {
        if (!write_page_raw(pblock, p, s_cache_buf + p * kPageSize)) return false;
    }
    s_cache_dirty = false;
    return true;
#endif
}

bool load_cache(uint32_t vblock) noexcept {
    if (s_cache_valid && s_cache_vblock == vblock) return true;
    if (!flush_cache()) return false;
    if (vblock >= s_good_blocks) return false;
    const uint32_t pblock = s_v2p[vblock];
    for (uint32_t p = 0; p < kPagesPerBlock; ++p) {
        if (!read_page_raw(pblock * kBlockSize + p * kPageSize, s_cache_buf + p * kPageSize)) {
            s_cache_valid = false;
            return false;
        }
    }
    s_cache_vblock = vblock;
    s_cache_valid = true;
    s_cache_dirty = false;
    return true;
}

}  // namespace

bool init() {
    s_ready = false;
    s_cache_valid = false;
    s_cache_dirty = false;

    regs::NFCONF = (regs::NFCONF & 0x0000000FUL) | 0x01007770UL;
    regs::NFCONT = (regs::NFCONT & (kNfContLockTight | kNfContSoftLock)) | 0x000000F7UL;
    enforce_boot_lock();

    // GPM1 = FRnB, GPL13 = NAND nWP (active high = writable beyond NFSBLK).
    regs::GPMCON = (regs::GPMCON & ~0x0CUL) | 0x08UL;
    regs::GPLCON = (regs::GPLCON & ~0x0C000000UL) | 0x04000000UL;
    regs::GPLUDP &= ~0x0C000000UL;
#ifdef FLINT_PRIME_NAND_RO
    regs::GPLDAT &= ~(1UL << 13);  // Keep hardware nWP asserted LOW (read-only)
#else
    regs::GPLDAT |= (1UL << 13);
#endif
    regs::NFSTAT = 0xF0UL;

    if (!reset_chip() || !load_bfx()) {
        return false;
    }
    s_ready = true;
    return true;
}

bool is_ready() { return s_ready; }

bool is_writable() {
#ifdef FLINT_PRIME_NAND_RO
    return false;
#else
    return s_ready;
#endif
}

uint32_t virtual_size_bytes() {
    if (!s_ready) return 0U;
    return s_good_blocks * kBlockSize;
}

uint32_t sector_count() {
    if (!s_ready) return 0U;
    const uint32_t usable_blocks =
        (s_good_blocks > kReservedTailBlocks) ? (s_good_blocks - kReservedTailBlocks) : 0U;
    const uint32_t total_virtual_bytes = usable_blocks * kBlockSize;
    if (total_virtual_bytes <= kFatVirtualBase) return 0U;
    return (total_virtual_bytes - kFatVirtualBase) / kSectorSize;
}

bool read_virtual(uint32_t vaddr, uint32_t len, uint8_t *dst) {
    if (!s_ready || !dst || len == 0U) return false;
    const uint32_t total = virtual_size_bytes();
    if (vaddr >= total || len > total - vaddr) return false;

    uint32_t rem = len;
    while (rem > 0U) {
        const uint32_t vblock = vaddr / kBlockSize;
        const uint32_t off = vaddr % kBlockSize;
        if (!load_cache(vblock)) return false;
        uint32_t n = kBlockSize - off;
        if (n > rem) n = rem;
        memcpy(dst, s_cache_buf + off, n);
        dst += n;
        vaddr += n;
        rem -= n;
    }
    return true;
}

bool read_sectors(uint32_t lba, uint32_t count, uint8_t *dst) {
    if (!s_ready || !dst || count == 0U) return false;
    const uint32_t max_lba = sector_count();
    if (lba >= max_lba || count > max_lba - lba) return false;

    uint32_t vaddr = kFatVirtualBase + lba * kSectorSize;
    uint32_t rem = count * kSectorSize;
    while (rem > 0U) {
        const uint32_t vblock = vaddr / kBlockSize;
        const uint32_t off = vaddr % kBlockSize;
        if (!load_cache(vblock)) return false;
        uint32_t n = kBlockSize - off;
        if (n > rem) n = rem;
        memcpy(dst, s_cache_buf + off, n);
        dst += n;
        vaddr += n;
        rem -= n;
    }
    return true;
}

bool write_sectors(uint32_t lba, uint32_t count, const uint8_t *src) {
#ifdef FLINT_PRIME_NAND_RO
    (void)lba;
    (void)count;
    (void)src;
    return false;
#else
    if (!s_ready || !src || count == 0U) return false;
    const uint32_t max_lba = sector_count();
    if (lba >= max_lba || count > max_lba - lba) return false;

    uint32_t vaddr = kFatVirtualBase + lba * kSectorSize;
    if (vaddr < kFatVirtualBase) return false;
    uint32_t rem = count * kSectorSize;
    while (rem > 0U) {
        const uint32_t vblock = vaddr / kBlockSize;
        const uint32_t off = vaddr % kBlockSize;
        if (!load_cache(vblock)) return false;
        uint32_t n = kBlockSize - off;
        if (n > rem) n = rem;
        memcpy(s_cache_buf + off, src, n);
        s_cache_dirty = true;
        src += n;
        vaddr += n;
        rem -= n;
    }
    return true;
#endif
}

bool sync() {
    if (!s_ready) return true;
    return flush_cache();
}

bool invalidate_cache() {
    if (!flush_cache()) return false;
    s_cache_valid = false;
    return true;
}

bool self_test_tail_block(NandDiag &out) {
    fill_diag(out, 0U);
#ifdef FLINT_PRIME_NAND_RO
    fill_diag(out, 0xFFU);
    return false;
#else
    if (!s_ready || s_good_blocks <= kMinWritableVBlock + 2U) {
        fill_diag(out, 0xFEU);
        return false;
    }
    if (!invalidate_cache()) {
        fill_diag(out, 0xFDU);
        return false;
    }

    static uint8_t wr_page[kPageSize];
    static uint8_t rd_page[kPageSize];
    const uint32_t vblock = s_good_blocks - kReservedTailBlocks - 1U;
    const uint32_t pblock = s_v2p[vblock];
    if (vblock < kMinWritableVBlock || pblock < 40U || pblock >= kNumBlocks) {
        fill_diag(out, 0xFCU);
        return false;
    }

    if (!erase_phys_block(pblock)) {
        fill_diag(out, 1U);
        return false;
    }

    for (uint32_t page = 0U; page < kPagesPerBlock; ++page) {
        for (uint32_t i = 0U; i < kPageSize; ++i) {
            wr_page[i] = static_cast<uint8_t>((page * 37U + i * 13U + 0x5AU) ^ (i >> 8));
        }
        if (!write_page_raw(pblock, page, wr_page)) {
            fill_diag(out, 2U | (page << 8));
            return false;
        }
    }

    for (uint32_t page = 0U; page < kPagesPerBlock; ++page) {
        for (uint32_t i = 0U; i < kPageSize; ++i) {
            wr_page[i] = static_cast<uint8_t>((page * 37U + i * 13U + 0x5AU) ^ (i >> 8));
        }
        if (!read_page_raw(pblock * kBlockSize + page * kPageSize, rd_page)) {
            fill_diag(out, 3U | (page << 8));
            return false;
        }
        if (memcmp(wr_page, rd_page, kPageSize) != 0) {
            fill_diag(out, 4U | (page << 8));
            return false;
        }
    }

    if (!erase_phys_block(pblock)) {
        fill_diag(out, 5U);
        return false;
    }

    fill_diag(out, 0U);
    return true;
#endif
}

}  // namespace flint::prime_revc::nand
