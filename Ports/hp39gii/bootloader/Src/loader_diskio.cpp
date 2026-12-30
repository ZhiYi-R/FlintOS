/**
 * @file Ports/hp39gii/bootloader/Src/loader_diskio.cpp
 * @brief Read-only FatFs disk glue over the bootloader FTL data region.
 */

#include "ff.h"
#include "diskio.h"

#include "FTL_up.hpp"
#include "SystemConfig.h"
#include "flash_range.h"

extern "C" {

DSTATUS disk_initialize(BYTE pdrv) {
    return pdrv == 0U && Ftl::isInited() ? 0U : STA_NOINIT;
}

DSTATUS disk_status(BYTE pdrv) {
    return pdrv == 0U && Ftl::isInited() ? 0U : STA_NOINIT;
}

DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count) {
    if (pdrv != 0U || buff == nullptr || count == 0U || !Ftl::isInited()) return RES_PARERR;
    const uint32_t total = static_cast<uint32_t>(Ftl::getSectorCount());
    if (!flash_data_range_valid(static_cast<uint32_t>(sector), static_cast<uint32_t>(count),
                                FLASH_FTL_DATA_SECTOR, total)) {
        return RES_PARERR;
    }
    return Ftl::readSector(FLASH_FTL_DATA_SECTOR + static_cast<uint32_t>(sector),
                           static_cast<uint32_t>(count), buff) == 0
               ? RES_OK
               : RES_ERROR;
}

DRESULT disk_write(BYTE, const BYTE *, LBA_t, UINT) {
    return RES_WRPRT;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff) {
    if (pdrv != 0U) return RES_PARERR;
    switch (cmd) {
    case CTRL_SYNC:
        return Ftl::sync() == 0 ? RES_OK : RES_ERROR;
    case GET_SECTOR_COUNT: {
        if (buff == nullptr) return RES_PARERR;
        const int total = Ftl::getSectorCount();
        *static_cast<LBA_t *>(buff) = total > FLASH_FTL_DATA_SECTOR
                                          ? static_cast<LBA_t>(total - FLASH_FTL_DATA_SECTOR)
                                          : 0U;
        return RES_OK;
    }
    case GET_SECTOR_SIZE:
        if (buff == nullptr) return RES_PARERR;
        *static_cast<WORD *>(buff) = static_cast<WORD>(Ftl::getSectorSize());
        return RES_OK;
    case GET_BLOCK_SIZE:
        if (buff == nullptr) return RES_PARERR;
        *static_cast<DWORD *>(buff) = 1U;
        return RES_OK;
    default:
        return RES_PARERR;
    }
}

}  // extern "C"
