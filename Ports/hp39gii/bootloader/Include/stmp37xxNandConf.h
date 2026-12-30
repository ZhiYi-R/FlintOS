/**
 * @file Ports/hp39gii/bootloader/Include/stmp37xxNandConf.h
 * @brief STMP37xx NAND boot-block builder declarations.
 */

#ifndef __STMP37XX_NAND_CONF__
#define __STMP37XX_NAND_CONF__


#include <stdbool.h>
#include <stdint.h>

#include "stmp_NandControlBlock.h"

bool RestoreLDLB2(void);
bool mkNCB(uint32_t inBlock);
bool mkDBBT(uint32_t inBlock);
bool mkLDLB(uint32_t inBlock, uint32_t fwPageOffset, uint32_t fwPageTotal, uint32_t DBBT1_page, uint32_t DBBT2_page);

#ifdef __cplusplus
extern "C"
#endif
bool mkSTMPNandStructure(uint32_t OLStartBlock, uint32_t OLPages);




#endif