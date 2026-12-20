/**
 * @file Ports/hp39gii/bootloader/drivers/stmp_gpmi.hpp
 * @brief STMP3770 GPMI NAND flash controller driver.
 */
#pragma once

#include <stdint.h>
#include <stdbool.h>

#include "mtd_up.hpp"

typedef struct GPMI_DMA_Desc
{
    // DMA related fields
    uint32_t dma_nxtcmdar;
    uint32_t dma_cmd;
    uint32_t dma_bar;
    // GPMI related fields
    uint32_t gpmi_ctrl0;    // PIO 0
    uint32_t gpmi_compare;  // PIO 1
    uint32_t gpmi_eccctrl;  // PIO 2
    uint32_t gpmi_ecccount; // PIO 3
    uint32_t gpmi_data_ptr; // PIO 4
    uint32_t gpmi_aux_ptr;  // PIO 5
} GPMI_DMA_Desc;

typedef struct GPMI_Timing_t {
    uint32_t tPROG_us;
    uint32_t tBERS_us;
    uint32_t tREAD_us;
    unsigned char DataSetup_ns;
    unsigned char DataHold_ns;
    unsigned char AddressSetup_ns;
    uint8_t SampleDelay_half_cyc;
} GPMI_Timing_t;

typedef enum {
    GPMI_OPA_NONE,
    GPMI_OPA_WRITE,
    GPMI_OPA_READ,
    GPMI_OPA_ERASE,
    GPMI_OPA_COPY
} GPMI_Operation;

// Interrupt callbacks dispatched from interrupt_up.cpp.
extern "C" {
void portMTD_ISR();
bool portMTD_DMA_ISR();
bool portMTD_ECC_ISR();
}

class Gpmi {
public:
    static void interfaceInit();
    static void deviceInit(mtdInfo_t *mtdinfo);
    static void readPage(uint32_t page, uint8_t *buf);
    static void writePage(uint32_t page, uint8_t *buf);
    static void writePageMeta(uint32_t page, uint8_t *buf, uint8_t *metaBuf);
    static uint8_t *getMetaData();
    static void eraseBlock(uint32_t block);
    static void copyPage(uint32_t src, uint32_t dst);
    static void waitDmaIdle(bool isRead);
    static void reset();
    static void dumpRegs();

private:
    static inline GPMI_Timing_t defaultTiming =
    {
        .tPROG_us = 15,
        .tBERS_us = 2000,
        .tREAD_us = 7,
        .DataSetup_ns = 6 + 2,
        .DataHold_ns = 5 + 2,
        .AddressSetup_ns = 6 + 2,
        .SampleDelay_half_cyc = 6u,
    };

    static inline uint64_t GPMIFreq = 0;
    static inline uint64_t DeviceTimeOutCycles = 0;

    static volatile GPMI_DMA_Desc chains_cmd[4];
    static volatile GPMI_DMA_Desc chains_read[8 + 1];
    static volatile GPMI_DMA_Desc chains_write[10 + 1];
    static volatile GPMI_DMA_Desc chains_erase[8 + 1];

    static uint32_t FlashSendCommandBuffer[8];
    static uint32_t FlashSendParaBuffer[4];
    static uint32_t FlashRecCommandBuffer[4];

    static uint32_t GPMI_AuxiliaryBuffer[128 / 4];

    // Group co-accessed .bss state into one aggregate for base+offset addressing.
    struct SharedState {
        volatile bool           ECC_FIN;
        volatile bool           read_ecc_done;
        volatile bool           read_dma_done;
        volatile bool           copy_read_done;
        volatile bool           copy_read_err;
        volatile GPMI_Operation GPMI_curOpa;
        volatile uint32_t       GPMI_CopyState;
        volatile uint32_t       ECCResult;
        volatile uint32_t       read_ecc_res;
        volatile uint32_t       CopyECCResult;
        volatile uint32_t       timeout_irq_cnt;
        volatile uint32_t       dev_irq_cnt;
        volatile uint32_t       dma_err_cnt;
        uint8_t                 row_bytes;
        uint32_t                pages_per_block;
        uint32_t                LastProgTime;
        uint32_t                LastEraseTime;
        uint32_t                LastReadTime;
        uint32_t                LastOpa;
#ifdef PR_NAND_WR_TIMING_STATUS
        uint32_t                pgwdt;
        uint32_t                pgrdt;
#endif
    };
    static inline SharedState st{};

    static void GPMI_EnableDMAChannel(bool enable);
    static void GPMI_ResetDMAChannel();
    static bool GPMI_WaitDMAPhore(uint32_t timeout_us);
    static bool GPMI_WaitDMADebugIdle(uint32_t timeout_us);
    static void GPMI_SetAccessTiming(GPMI_Timing_t timing);
    static void GPMI_ClockConfigure();
    static void GPMI_UpdateAddressCycles(uint8_t rowBytes);
    static void GPMI_DMAChainsInit();
    static void GPMIConfigure();
    static void waitLastOpa();
    static void GPMI_sendCommand(uint32_t *cmd, uint32_t *para, uint16_t paraLen, uint32_t *buf, uint32_t RBlen, bool block);
    static void GPMI_ReadPage(uint32_t ColumnAddress, uint32_t RowAddress, uint32_t *data, uint32_t *auxData, bool block);
    static void GPMI_EraseBlock(uint32_t blockAddress, bool block);
    static void GPMI_WritePage(uint32_t ColumnAddress, uint32_t RowAddress, uint32_t *data, uint32_t *auxData, bool block);
    static void GPMI_CopyPage(uint32_t srcPage, uint32_t dstPage);
    static void NAND_Reset();
    static void GPMI_GetNANDInfo(mtdInfo_t *mtdinfo);

    friend void ::portMTD_ISR();
    friend bool ::portMTD_DMA_ISR();
    friend bool ::portMTD_ECC_ISR();
};
