/**
 * @file Ports/hp39gii/bootloader/Src/stmp37xxNandConf.cpp
 * @brief STMP37xx NAND timing and chip geometry configuration tables.
 */


#include "stmp37xxNandConf.h"

#include <string.h>

#include "mtd_up.hpp"
#include "vmMgr.h"

namespace {
// mkSTMPNandStructure only runs in bootloader maintenance mode while the guest
// VM is stopped; reuse idle VM cache SRAM past 32 KiB so NAND header writes
// never trigger _sbrk OOM.
uint8_t *nandConfPageBuf() { return VMMGR_GetCacheAddress() + 32768; }

__attribute__((noinline)) uint8_t *initBcbBuf(uint8_t fill, bool bcbTag)
{
    mtdInfo_t *info = Mtd::getDeviceInfo();
    uint8_t *pageBuff = nandConfPageBuf();
    uint8_t *metaBuff = pageBuff + info->PageSize_B;
    memset(pageBuff, fill, info->PageSize_B);
    memset(metaBuff, 0xff, info->MetaSize_B);
    if (bcbTag) {
        metaBuff[2] = 'B';
        metaBuff[3] = 'C';
        metaBuff[4] = 'B';
        metaBuff[5] = ' ';
    } else {
        memset(&metaBuff[2], 0, 6);
    }
    return pageBuff;
}

__attribute__((noinline)) bool commitBcbPage(uint32_t inBlock, uint32_t pageInBlock, bool eraseBlock)
{
    mtdInfo_t *info = Mtd::getDeviceInfo();
    uint8_t *pageBuff = nandConfPageBuf();
    if (eraseBlock && Mtd::erasePhyBlock(inBlock) != 0) return false;
    return Mtd::writePhyPageWithMeta(inBlock * info->PagesPerBlock + pageInBlock,
                                     info->MetaSize_B, pageBuff, pageBuff + info->PageSize_B) == 0;
}

__attribute__((noinline)) bool writeLDLB2(uint32_t inBlock);
} // namespace

uint8_t LDLB2[144] = {
	0x03, 0x02, 0x01, 0x00, 0x0B, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0x06, 0x00, 0x00, 0x00, 
	0x2A, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x50, 0x00, 0x00, 0x00, 0x31, 0x00, 0x00, 0x00, 
	0x00, 0x00, 0x00, 0x00, 0x16, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x60, 0x00, 0x00, 0x00, 
	0x31, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x47, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 
	0x70, 0x00, 0x00, 0x00, 0x31, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x78, 0x00, 0x00, 0x00, 
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x47, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
	0xA9, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 
	0x00, 0x00, 0x00, 0x00, 0xF0, 0x03, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 
	0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xF8, 0x03, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF
};

namespace {
__attribute__((noinline)) bool writeLDLB2(uint32_t inBlock)
{
    uint8_t *pageBuff = initBcbBuf(0xff, true);
    memcpy(pageBuff, LDLB2, sizeof(LDLB2));
    return commitBcbPage(inBlock, 1u, false);
}

__attribute__((noinline)) int32_t writeDbbtRange(uint32_t firstBlock, uint32_t lastBlock)
{
    for (uint32_t blk = firstBlock; blk <= lastBlock; ++blk) {
        if (mkDBBT(blk)) return static_cast<int32_t>(blk);
    }
    return -1;
}
} // namespace

bool mkNCB(uint32_t inBlock)
{
    NAND_Control_Block *NCB = (NAND_Control_Block *)initBcbBuf(0xff, true);
    NCB->m_u32Fingerprint1 = 0x504D5453;
    NCB->NAND_Timing.m_u8DataSetup = 0x10;
    NCB->NAND_Timing.m_u8DataHold = 0x0C;
    NCB->NAND_Timing.m_u8AddressSetup = 0x14;
    NCB->NAND_Timing.m_u8DSAMPLE_TIME = 0x06;
    NCB->m_u32DataPageSize = 0x800;
    NCB->m_u32TotalPageSize = 0x840;
    NCB->m_u32SectorsPerBlock = 0x40;
    NCB->m_u32SectorInPageMask = 0;
    NCB->m_u32SectorToPageShift = 0;
    NCB->m_u32NumberOfNANDs = 1;
    NCB->m_u32Fingerprint2 = 0x2042434E;
    NCB->m_u32NumRowBytes = 2;
    NCB->m_u32NumColumnBytes = 2;
    NCB->m_u32TotalInternalDie = 1;
    NCB->m_u32InternalPlanesPerDie = 1;
    NCB->m_u32CellType = 2;
    NCB->m_u32ECCType = 0;
    NCB->m_u32Read1stCode = 0x00;
    NCB->m_u32Read2ndCode = 0x30;
    NCB->m_u32Fingerprint3 = 0x4E494252;

    return commitBcbPage(inBlock, 0u, true);
}

bool mkDBBT(uint32_t inBlock)
{
    DiscoveredBadBlockTable_t *DBBT = (DiscoveredBadBlockTable_t *)initBcbBuf(0x00, false);
    DBBT->m_u32Fingerprint1 = 0x504D5453;
    DBBT->m_u32Number2KPagesBB_NAND0 = 1;
    DBBT->m_u32Number2KPagesBB_NAND1 = 1;
    DBBT->m_u32Number2KPagesBB_NAND2 = 1;
    DBBT->m_u32Number2KPagesBB_NAND3 = 1;
    DBBT->m_u32Fingerprint2 = 0x54424244;
    DBBT->m_u32Fingerprint3 = 0x44494252;

    return commitBcbPage(inBlock, 0u, true);
}

bool mkLDLB(uint32_t inBlock, uint32_t fwPageOffset, uint32_t fwPageTotal, uint32_t DBBT1_page, uint32_t DBBT2_page)
{
    LogicalDriveLayoutBlock_t *LDLB = (LogicalDriveLayoutBlock_t *)initBcbBuf(0xff, true);
    LDLB->m_u32Fingerprint1 = 0x504D5453;
    LDLB->LDLB_Version.m_u16Major = 1;
    LDLB->LDLB_Version.m_u16Minor = 0;
    LDLB->LDLB_Version.m_u16Sub = 0;
    LDLB->m_u32Fingerprint2 = 0x424C444C;
    LDLB->m_u32Firmware_startingNAND = 0;
    LDLB->m_u32Firmware_startingSector = fwPageOffset;
    LDLB->m_u32Firmware_sectorStride = 0;
    LDLB->m_u32SectorsInFirmware = fwPageTotal;
    LDLB->m_u32Firmware_StartingNAND2 = 0;
    LDLB->m_u32Firmware_StartingSector2 = fwPageOffset;
    LDLB->m_u32Firmware_SectorStride2 = 0;
    LDLB->m_u32SectorsInFirmware2 = fwPageTotal;
    LDLB->FirmwareVersion.m_u16Major = 1;
    LDLB->FirmwareVersion.m_u16Minor = 0;
    LDLB->FirmwareVersion.m_u16Sub = 0;
    LDLB->m_u32DiscoveredBBTableSector = DBBT1_page;
    LDLB->m_u32DiscoveredBBTableSector2 = DBBT2_page;
    LDLB->m_u32Fingerprint3 = 0x4C494252;

    return commitBcbPage(inBlock, 0u, true);
}

bool RestoreLDLB2()
{
    const bool ok8 = writeLDLB2(8);
    const bool ok12 = writeLDLB2(12);
    return ok8 || ok12;
}

extern "C" bool mkSTMPNandStructure(uint32_t OLStartBlock, uint32_t OLPages)
{
    // Each STMP BCB pair has a redundant backup block; allow individual
    // factory-bad blocks (such as block 19) as long as at least one valid copy
    // of NCB, DBBT, and LDLB+LDLB2 is committed.
    const bool ncb0 = mkNCB(0);
    const bool ncb4 = mkNCB(4);
    if (!ncb0 && !ncb4) return false;

    const int32_t dbbt1 = writeDbbtRange(16, 18);
    const int32_t dbbt2 = writeDbbtRange(19, 21);
    if (dbbt1 < 0 && dbbt2 < 0) return false;
    const uint32_t dbbt1Page = static_cast<uint32_t>(dbbt1 >= 0 ? dbbt1 : dbbt2) * 64u;
    const uint32_t dbbt2Page = static_cast<uint32_t>(dbbt2 >= 0 ? dbbt2 : dbbt1) * 64u;

    const uint32_t fwPage = OLStartBlock * 64u;
    const bool ldlb8 = mkLDLB(8, fwPage, OLPages, dbbt1Page, dbbt2Page) && writeLDLB2(8);
    const bool ldlb12 = mkLDLB(12, fwPage, OLPages, dbbt1Page, dbbt2Page) && writeLDLB2(12);
    return ldlb8 || ldlb12;
}

