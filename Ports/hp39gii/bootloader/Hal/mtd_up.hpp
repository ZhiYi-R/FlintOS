/**
 * @file Ports/hp39gii/bootloader/Hal/mtd_up.hpp
 * @brief MTD NAND service layer over Gpmi.
 */
#pragma once

#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"

#include <stdint.h>
#include <stdbool.h>

typedef struct
{
    uint32_t PageSize_B;
    uint32_t SpareSizePerPage_B;
    uint32_t BlockSize_KB;
    uint32_t PagesPerBlock;
    uint32_t MetaSize_B;
    uint32_t Blocks;
} mtdInfo_t;

typedef enum {
    MTD_PHY_READ,
    MTD_PHY_WRITE,
    MTD_PHY_ERASE,
    MTD_PHY_READ_META,
    MTD_PHY_WRITE_META,
    MTD_PHY_COPY,
    MTD_FTL_RELOCATE,
    MTD_FTL_PROGRAM,
    MTD_FTL_BAD_MARKER
} MTD_OPAS;

typedef struct
{
    MTD_OPAS opa;
    uint32_t page;
    uint32_t copyDstPage;
    uint32_t offset;
    uint8_t *buf;
    uint8_t *metaDat;
    uint32_t len;
    uint8_t *outMaxEcc;
    bool needToMoveData;
    TaskHandle_t task;
} MTD_Operates;

class Mtd {
public:
    static void interfaceInit();
    static void deviceInit();
    static void task();
    static bool isDeviceInited();
    static bool isBusy();
    static mtdInfo_t *getDeviceInfo();
    static uint8_t *getPageBuffer();

    // Completion callback invoked from the GPMI ISRs.
    static bool upOpaFin(uint32_t eccResult);

    static int readPhyPage(uint32_t page, uint32_t offset, uint32_t len, uint8_t *buffer);
    static int readPhyPageEcc(uint32_t page, uint32_t offset, uint32_t len, uint8_t *buffer, uint8_t *outMaxEcc);
    static int writePhyPage(uint32_t page, uint8_t *buffer);
    static int erasePhyBlock(uint32_t block);
    static int writePhyPageWithMeta(uint32_t page, uint32_t meta_len, uint8_t *buffer, uint8_t *meta);
    static int readPhyPageMeta(uint32_t page, uint32_t len, uint8_t *buffer);
    static int copyPhyPage(uint32_t srcPage, uint32_t dstPage);
    static int relocateFtlPage(uint32_t src, uint32_t dst, uint32_t marker);
    static int writeFtlBadMarker(uint32_t page, uint32_t marker);
    static int eraseAllBlock();

private:
    static int submit(MTD_Operates &op);
    static int ftlOperation(MTD_OPAS op, uint32_t src, uint32_t dst, uint32_t marker);
    // Group co-accessed .bss state into one aggregate for base+offset addressing.
    struct State {
        QueueHandle_t opQueue;
        TaskHandle_t  taskHandle;
        mtdInfo_t     info;
        MTD_Operates  curOpa;
        bool          deviceInited;
        volatile bool dmaBusy;
        uint32_t      eccResult;
        volatile bool opaDone;
        uint32_t      retryCnt;
    };
    static inline State st{};

    // GPMI/ECC8 DMA target: 32-byte aligned in non-cacheable .dma_bss.
    static uint8_t pageBuffer[2048];
    static inline uint32_t lastReadPage = 0xFFFFFFFFu;
    static inline uint32_t lastReadEcc = 0u;
};
