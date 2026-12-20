/**
 * @file Ports/hp39gii/bootloader/Hal/FTL_up.hpp
 * @brief Flash Translation Layer over Dhara and Mtd.
 */
#pragma once

#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"
#include "semphr.h"
#include "event_groups.h"

#include "SystemConfig.h"

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#include "mtd_up.hpp"

// Dhara headers have no extern "C" guards; wrap so calls and callbacks use C linkage.
#ifdef __cplusplus
extern "C" {
#endif
#include "dhara/map.h"
#ifdef __cplusplus
}
#endif

#define BAD_BLOCK           (0)
#define DATA_BLOCK          (0xDADADADA)
#define GOOD_BLOCK          (0xFFFFFFFF)

#define DATA_START_BLOCK    FLASH_DATA_BLOCK
#define GC_RATIO        6

typedef enum {
    FTL_SECTOR_READ,
    FTL_SECTOR_WRITE,
    FTL_SECTOR_TRIM,
    FTL_SYNC,
    FTL_CLEAR

}FTL_OPAS;

typedef struct
{
    FTL_OPAS opa;
    uint32_t sector;
    uint32_t num;
    uint8_t *buf;
    //EventBits_t BLock;
    //int32_t *StatusBuf;
    TaskHandle_t task;
}FTL_Operates;

typedef struct PartitionInfo_t
{
  uint32_t Partitions;
  uint32_t SectorStart[4];
  uint32_t Sectors[4];
}PartitionInfo_t;

class Ftl {
public:
    static int  init();
    static int  mapInit();
    static bool isInited();
    static void task();

    static int  getSectorCount();
    static int  getSectorSize();

    static int  readSector(uint32_t sector, uint32_t num, uint8_t *buf);
    static int  writeSector(uint32_t sector, uint32_t num, uint8_t *buf);
    static int  trimSector(uint32_t sector);
    static int  sync();
    static void clearAllSector();

    static bool scanPartition();
    static PartitionInfo_t *getPartitionInfo();

private:
    // Group co-accessed .bss state into one aggregate for base+offset addressing.
    struct State {
        QueueHandle_t      opQueue;
        mtdInfo_t         *mtdinfo;
        struct dhara_nand  nandDevice;
        struct dhara_map   ftlMap;
        PartitionInfo_t   *partitionInfo;
        FTL_Operates       curOpa;
        uint32_t           maxFtlPages;
        uint32_t           meta;
        uint8_t            lastReadMaxEcc;
        bool               inited;
#ifdef PR_FTL_TIMING_STATUS
        uint32_t           rdt;
        uint32_t           wrt;
#endif
    };
    static inline State st{};

    static inline uint8_t PageBuffer[2048] __attribute__((aligned(4)));

    // Dhara NAND callbacks (declared in map.h).
    friend int  ::dhara_nand_is_bad(const struct dhara_nand *n, dhara_block_t b);
    friend void ::dhara_nand_mark_bad(const struct dhara_nand *n, dhara_block_t b);
    friend int  ::dhara_nand_erase(const struct dhara_nand *n, dhara_block_t b, dhara_error_t *err);
    friend int  ::dhara_nand_prog(const struct dhara_nand *n, dhara_page_t p, const uint8_t *data, dhara_error_t *err);
    friend int  ::dhara_nand_is_free(const struct dhara_nand *n, dhara_page_t p);
    friend int  ::dhara_nand_read(const struct dhara_nand *n, dhara_page_t p, size_t offset, size_t length, uint8_t *data, dhara_error_t *err);
    friend int  ::dhara_nand_copy(const struct dhara_nand *n, dhara_page_t src, dhara_page_t dst, dhara_error_t *err);
};
