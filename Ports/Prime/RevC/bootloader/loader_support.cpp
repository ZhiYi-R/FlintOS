/**
 * @file Ports/Prime/RevC/bootloader/loader_support.cpp
 * @brief Polling timer init, read-only FatFs diskio bridge, and minimal C/newlib stubs.
 */
#include <errno.h>
#include <stddef.h>
#include <stdint.h>

#include "ff.h"
#include "diskio.h"
#include "s3c2416_board.hpp"
#include "s3c2416_nand.hpp"
#include "s3c2416_regs.hpp"
#include "s3c2416_timer.hpp"

namespace flint::prime_revc::timer {

void init() {
    // Polling-only prescaler/mux setup for exact 100 kHz Timer 1 PWM backlight.
    regs::TCON &= ~0x0070001FUL;
    regs::TCFG0 = (regs::TCFG0 & ~0xFFFFUL) | 249UL | (249UL << 8);
    regs::TCFG1 = (regs::TCFG1 & ~0x000F00FFUL) | 0x00000000UL;
}

void start_rtos_tick(uint32_t, void (*)()) {}

void recompute_clock() {
    regs::TCFG0 = (regs::TCFG0 & ~0xFFFFUL) | 249UL | (249UL << 8);
    regs::TCFG1 = (regs::TCFG1 & ~0x000F00FFUL) | 0x00000000UL;
}

uint32_t ticks_ms() { return 0U; }
uint64_t ticks_us() { return 0ULL; }

}  // namespace flint::prime_revc::timer

extern "C" {

DSTATUS disk_status(BYTE pdrv) {
    (void)pdrv;
    return flint::prime_revc::nand::is_ready() ? 0 : STA_NOINIT;
}

DSTATUS disk_initialize(BYTE pdrv) {
    (void)pdrv;
    return flint::prime_revc::nand::is_ready() ? 0 : STA_NOINIT;
}

DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count) {
    (void)pdrv;
    if (!buff || count == 0U) return RES_PARERR;
    return flint::prime_revc::nand::read_sectors(
               static_cast<uint32_t>(sector),
               static_cast<uint32_t>(count),
               buff)
               ? RES_OK
               : RES_ERROR;
}

DRESULT disk_write(BYTE pdrv, const BYTE *buff, LBA_t sector, UINT count) {
    (void)pdrv;
#ifdef FLINT_PRIME_NAND_RO
    (void)buff;
    (void)sector;
    (void)count;
    return RES_WRPRT;
#else
    if (!buff || count == 0U) return RES_PARERR;
    return flint::prime_revc::nand::write_sectors(
               static_cast<uint32_t>(sector),
               static_cast<uint32_t>(count),
               buff)
               ? RES_OK
               : RES_ERROR;
#endif
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff) {
    (void)pdrv;
    switch (cmd) {
    case CTRL_SYNC:
        return flint::prime_revc::nand::sync() ? RES_OK : RES_ERROR;
    case GET_BLOCK_SIZE:
        if (!buff) return RES_PARERR;
        *static_cast<DWORD *>(buff) = 256U;
        return RES_OK;
    case GET_SECTOR_COUNT:
        if (!buff) return RES_PARERR;
        *static_cast<LBA_t *>(buff) = static_cast<LBA_t>(flint::prime_revc::nand::sector_count());
        return RES_OK;
    case GET_SECTOR_SIZE:
        if (!buff) return RES_PARERR;
        *static_cast<WORD *>(buff) = 512U;
        return RES_OK;
    default:
        return RES_PARERR;
    }
}

void *_sbrk(ptrdiff_t) {
    errno = ENOMEM;
    return reinterpret_cast<void *>(-1);
}

void _exit(int) {
    flint::prime_revc::board::reboot();
}

int _kill(int, int) {
    errno = EINVAL;
    return -1;
}

int _getpid(void) { return 1; }

void __cxa_pure_virtual(void) {
    for (;;) {}
}

int __aeabi_atexit(void *, void (*)(void *), void *) { return 0; }

void _init(void) {}

void *__dso_handle = nullptr;

}  // extern "C"
