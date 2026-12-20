/**
 * @file Ports/Prime/RevC/runtime/diskio.c
 * @brief FatFs disk I/O bridge to S3C2416 NAND driver (via C bridge in pal_prime_revc.cpp).
 */
#include "ff.h"
#include "diskio.h"

#include <stdint.h>

extern int prime_revc_nand_is_ready(void);
extern uint32_t prime_revc_nand_sector_count(void);
extern int prime_revc_nand_read(uint32_t lba, uint32_t count, uint8_t *dst);
extern int prime_revc_nand_write(uint32_t lba, uint32_t count, const uint8_t *src);
extern int prime_revc_nand_sync(void);
extern uint32_t prime_revc_rtc_fattime(void);

DSTATUS disk_status(BYTE pdrv) {
    (void)pdrv;
    return prime_revc_nand_is_ready() ? 0 : STA_NOINIT;
}

DSTATUS disk_initialize(BYTE pdrv) {
    (void)pdrv;
    return prime_revc_nand_is_ready() ? 0 : STA_NOINIT;
}

DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count) {
    (void)pdrv;
    if (!buff || count == 0U) return RES_PARERR;
    return prime_revc_nand_read((uint32_t)sector, (uint32_t)count, buff) ? RES_OK : RES_ERROR;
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
    return prime_revc_nand_write((uint32_t)sector, (uint32_t)count, buff) ? RES_OK : RES_ERROR;
#endif
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff) {
    (void)pdrv;
    switch (cmd) {
    case CTRL_SYNC:
        return prime_revc_nand_sync() ? RES_OK : RES_ERROR;
    case GET_BLOCK_SIZE:
        if (!buff) return RES_PARERR;
        *(DWORD *)buff = 256U;  /* 128 KiB erase block / 512 B sector */
        return RES_OK;
    case GET_SECTOR_COUNT:
        if (!buff) return RES_PARERR;
        *(LBA_t *)buff = (LBA_t)prime_revc_nand_sector_count();
        return RES_OK;
    case GET_SECTOR_SIZE:
        if (!buff) return RES_PARERR;
        *(WORD *)buff = 512U;
        return RES_OK;
    default:
        return RES_PARERR;
    }
}

DWORD get_fattime(void) {
    return (DWORD)prime_revc_rtc_fattime();
}
