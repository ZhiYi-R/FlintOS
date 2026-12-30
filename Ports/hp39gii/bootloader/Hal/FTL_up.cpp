/**
 * @file Ports/hp39gii/bootloader/Hal/FTL_up.cpp
 * @brief Flash Translation Layer implementation and Dhara NAND callbacks.
 */

#include "FTL_up.hpp"
#include "debug.h"

#include <stdio.h>
#include <string.h>

//#define PR_FTL_TIMING_STATUS
#ifdef PR_FTL_TIMING_STATUS
#include "reg_model.hpp"
#endif

static int _log2(int x) // log2(x)
{
    int res = 0;
    int r = x;
    while (r > 1) {
        r = r / 2;
        ++res;
    }
    return res;
}

// Dhara NAND page callbacks.
int dhara_nand_is_bad(const struct dhara_nand *n, dhara_block_t b) {
    (void)n;
    uint8_t meta_buf[4];
    int ret = Mtd::readPhyPageMeta((DATA_START_BLOCK + b) * Ftl::st.mtdinfo->PagesPerBlock,
                                   sizeof(meta_buf), meta_buf);
    if (ret < 0) {
        printf("Found BAD Block (ECC/IO err):%lu\n",
               static_cast<unsigned long>(DATA_START_BLOCK + b));
        return 1;
    }

    uint32_t meta_val = 0u;
    memcpy(&meta_val, meta_buf, sizeof(meta_val));
    if (meta_val == DATA_BLOCK) {
        return 0;
    }
    if (meta_buf[0] != 0xFFu) {
        printf("Found BAD Block:%lu\n",
               static_cast<unsigned long>(DATA_START_BLOCK + b));
        return 1;
    }
    return 0;
}

void dhara_nand_mark_bad(const struct dhara_nand *n, dhara_block_t b) {
    (void)n;
    printf("MARK BAD BLOCK:%lu\n", static_cast<unsigned long>(DATA_START_BLOCK + b));
    // Erase then program an all-zero page + BAD_BLOCK spare marker using MTD's
    // worker-owned DMA buffer (no heap allocation, survives OOM).
    (void)Mtd::erasePhyBlock(DATA_START_BLOCK + b);
    (void)Mtd::writeFtlBadMarker((DATA_START_BLOCK + b) * Ftl::st.mtdinfo->PagesPerBlock,
                                 BAD_BLOCK);
}

int dhara_nand_erase(const struct dhara_nand *n, dhara_block_t b,
                     dhara_error_t *err) {
    (void)n;
    int ret = Mtd::erasePhyBlock(DATA_START_BLOCK + b);
    dhara_set_error(err, DHARA_E_NONE);
    if (ret != 0) {
        dhara_set_error(err, DHARA_E_BAD_BLOCK);
        printf("ERASE ERR\n");
        return -1;
    }
    return 0;
}

int dhara_nand_prog(const struct dhara_nand *n, dhara_page_t p,
                    const uint8_t *data,
                    dhara_error_t *err) {
    (void)n;
    uint32_t metadata = DATA_BLOCK;
    int ret = Mtd::writePhyPageWithMeta(
        p + (DATA_START_BLOCK * Ftl::st.mtdinfo->PagesPerBlock),
        sizeof(metadata),
        const_cast<uint8_t *>(data),
        reinterpret_cast<uint8_t *>(&metadata));

    dhara_set_error(err, DHARA_E_NONE);
    if (ret != 0) {
        dhara_set_error(err, DHARA_E_BAD_BLOCK);
        printf("PROG ERR\n");
        return -1;
    }
    return 0;
}

int dhara_nand_is_free(const struct dhara_nand *n, dhara_page_t p) {
    int ret = Mtd::readPhyPage(p + (DATA_START_BLOCK * Ftl::st.mtdinfo->PagesPerBlock),
                               0u, (1u << n->log2_page_size), nullptr);
    return (ret == 1);
}

int dhara_nand_read(const struct dhara_nand *n, dhara_page_t p,
                    size_t offset, size_t length,
                    uint8_t *data,
                    dhara_error_t *err) {
    (void)n;
    uint8_t eccBits = 0u;
    int ret = Mtd::readPhyPageEcc(p + (DATA_START_BLOCK * Ftl::st.mtdinfo->PagesPerBlock),
                                  offset, length, data, &eccBits);

    dhara_set_error(err, DHARA_E_NONE);
    if (ret < 0) {
        dhara_set_error(err, DHARA_E_ECC);
        printf("READ ERR\n");
        return -1;
    }
    if (eccBits > Ftl::st.lastReadMaxEcc) {
        Ftl::st.lastReadMaxEcc = eccBits;
    }
    return 0;
}

int dhara_nand_copy(const struct dhara_nand *n,
                    dhara_page_t src, dhara_page_t dst,
                    dhara_error_t *err) {
    (void)n;
    const uint32_t base = DATA_START_BLOCK * Ftl::st.mtdinfo->PagesPerBlock;
    const int ret = Mtd::relocateFtlPage(base + src, base + dst, DATA_BLOCK);
    dhara_set_error(err, ret == 0 ? DHARA_E_NONE
                                  : (ret == -2 ? DHARA_E_BAD_BLOCK : DHARA_E_ECC));
    return (ret == 0) ? 0 : -1;
}

//===================================================================================

// static EventGroupHandle_t FTLLockEventGroup;

// static int32_t FTLStatusBuf[32];
// static int32_t pFTLStatus = 0;

// static int32_t FTLLockBit = 0;

bool Ftl::isInited() {
    return st.inited;
}

void Ftl::clearAllSector() {
    if (!isInited()) {
        return;
    }

    FTL_Operates operation{};
    operation.opa = FTL_CLEAR;
    operation.task = xTaskGetCurrentTaskHandle();
    xTaskNotifyStateClear(NULL);
    xQueueSend(st.opQueue, &operation, portMAX_DELAY);
    uint32_t result = 0;
    xTaskNotifyWait(0, 0xFFFFFFFF, &result, portMAX_DELAY);
}

int Ftl::mapInit() {
    dhara_error_t err;
    int ret = 0;
    dhara_map_init(&st.ftlMap, &st.nandDevice, PageBuffer, GC_RATIO);
    err = (dhara_error_t)0;
    ret = dhara_map_resume(&st.ftlMap, &err);
    INFO("Resume FTL: %d\n", ret);

    st.maxFtlPages = dhara_map_capacity(&st.ftlMap);
    INFO("FTL capacity %u/%u (%u K/ %u K)\n", dhara_map_size(&st.ftlMap), st.maxFtlPages, dhara_map_size(&st.ftlMap) * st.mtdinfo->PageSize_B / 1024, dhara_map_capacity(&st.ftlMap) * st.mtdinfo->PageSize_B / 1024);

    return ret;
}

int Ftl::init() {
    int ret = 0;

    st.opQueue = xQueueCreate(32, sizeof(FTL_Operates));
    if (st.opQueue == nullptr) {
        return -1;
    }
    // FTLLockEventGroup = xEventGroupCreate();

    while (!Mtd::isDeviceInited()) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    st.mtdinfo = Mtd::getDeviceInfo();

    st.nandDevice.num_blocks = st.mtdinfo->Blocks - DATA_START_BLOCK;
    st.nandDevice.log2_page_size = _log2(st.mtdinfo->PageSize_B);
    st.nandDevice.log2_ppb = _log2(st.mtdinfo->PagesPerBlock);

    INFO("FTL num_blocks:%d\n", st.nandDevice.num_blocks);
    INFO("FTL log2_page_size:%d\n", st.nandDevice.log2_page_size);
    INFO("FTL log2_ppb:%d\n", st.nandDevice.log2_ppb);

    ret = mapInit();

    // err = 0;
    // ret = dhara_map_sync(&FTLmap, &err);
    // INFO("Sync FTL: %d,%s\n",ret,dhara_strerror(err));

    /*
        FTLLockBit = 0;
        for(int i=0; i<(sizeof(FTLStatusBuf) / sizeof(int32_t)); i++){
            FTLStatusBuf[i] = -5;
        }
        pFTLStatus = 0;
    */

    // A freshly erased NAND has no journal to resume yet, but map_init still
    // leaves a valid map that Dhara can populate on the first write.
    st.inited = true;

    return ret;
}

void Ftl::task() {
    dhara_error_t err;
    int ret = 0;
    while (1) {
        if (xQueueReceive(st.opQueue, &st.curOpa, portMAX_DELAY) == pdTRUE) {
            ret = 0;
            switch (st.curOpa.opa) {
            case FTL_SECTOR_READ:
                for (int i = 0; i < st.curOpa.num; i++) {
                    const uint32_t sec = st.curOpa.sector++;
                    uint8_t *const secBuf = st.curOpa.buf;
                    st.lastReadMaxEcc = 0u;
                    #ifdef PR_FTL_TIMING_STATUS
                    st.rdt = reg::DIGCTL_MICROSECONDS::rd();
                    #endif
                    ret = dhara_map_read(&st.ftlMap, sec, secBuf, &err);
                    #ifdef PR_FTL_TIMING_STATUS
                    INFO("frd=%ld\n",reg::DIGCTL_MICROSECONDS::rd() - st.rdt);
                    #endif
                    st.curOpa.buf += st.mtdinfo->PageSize_B;
                    if (ret) {
                        FTL_WARN("FTL READ FAIL:%d,%s\n", ret, dhara_strerror(err));
                        break;
                    }
                    // Out-of-band refresh when GPMI 4-bit ECC corrected >= 3 bits.
                    if (st.lastReadMaxEcc >= 3u) {
                        dhara_error_t scrub_err = DHARA_E_NONE;
                        if (dhara_map_write(&st.ftlMap, sec, secBuf, &scrub_err) != 0) {
                            FTL_WARN("ECC scrub failed sec=%lu err=%s\n",
                                     static_cast<unsigned long>(sec), dhara_strerror(scrub_err));
                        }
                    }
                }
                //*st.curOpa.StatusBuf = ret;
                xTaskNotify(st.curOpa.task, ret, eSetValueWithOverwrite);
                break;

            case FTL_SECTOR_WRITE:
                for (int i = 0; i < st.curOpa.num; i++) {
                    #ifdef PR_FTL_TIMING_STATUS
                    st.wrt = reg::DIGCTL_MICROSECONDS::rd();
                    #endif
                    ret = dhara_map_write(&st.ftlMap, st.curOpa.sector++, st.curOpa.buf, &err);
                    #ifdef PR_FTL_TIMING_STATUS
                    INFO("fwr=%ld\n",reg::DIGCTL_MICROSECONDS::rd() - st.wrt);
                    #endif
                    st.curOpa.buf += st.mtdinfo->PageSize_B;
                    if (ret) {
                        FTL_WARN("FTL WRITE FAIL:%d,%s\n", ret, dhara_strerror(err));
                        break;
                    }
                }

                //*st.curOpa.StatusBuf = ret;
                xTaskNotify(st.curOpa.task, ret, eSetValueWithOverwrite);
                break;

            case FTL_SECTOR_TRIM:
                ret = dhara_map_trim(&st.ftlMap, st.curOpa.sector, &err);
                //*st.curOpa.StatusBuf = ret;
                xTaskNotify(st.curOpa.task, ret, eSetValueWithOverwrite);
                break;

            case FTL_SYNC:
                ret = dhara_map_sync(&st.ftlMap, &err);
                if (ret) {
                    FTL_WARN("FTL SYNC FAIL:%d,%s\n", ret, dhara_strerror(err));
                }
                //*st.curOpa.StatusBuf = ret;
                xTaskNotify(st.curOpa.task, ret, eSetValueWithOverwrite);
                break;

            case FTL_CLEAR:
                dhara_map_clear(&st.ftlMap);
                xTaskNotify(st.curOpa.task, 0, eSetValueWithOverwrite);
                break;

            default:
                break;
            }

            // xEventGroupSetBits(FTLLockEventGroup , (1 << st.curOpa.BLock));
        }
    }
}

int Ftl::getSectorCount() {
    return isInited() ? static_cast<int>(dhara_map_capacity(&st.ftlMap)) : 0;
}

int Ftl::getSectorSize() {
    return st.mtdinfo != nullptr ? static_cast<int>(st.mtdinfo->PageSize_B) : 0;
}

int Ftl::readSector(uint32_t sector, uint32_t num, uint8_t *buf) {

    FTL_Operates newOpa;
    int retVal = 0;
    if (!isInited()) {
        INFO("FTL Not Inited.\n");
        return -1;
    }

    if (num == 0) {
        return 0;
    }
    if ((buf == nullptr) || (sector > st.maxFtlPages) || (num > st.maxFtlPages - sector)) {
        INFO("sector + num > max_ftl_pages, %u, %u, %u\n", sector, num, st.maxFtlPages);
        return -1;
    }

    newOpa.opa = FTL_SECTOR_READ;
    newOpa.sector = sector;
    newOpa.num = num;
    newOpa.buf = buf;
    newOpa.task = xTaskGetCurrentTaskHandle();
    xTaskNotifyStateClear(NULL);
    xQueueSend(st.opQueue, &newOpa, portMAX_DELAY);

    xTaskNotifyWait(0, 0xFFFFFFFF, (uint32_t *)&retVal, portMAX_DELAY);

    return retVal;
}

int Ftl::writeSector(uint32_t sector, uint32_t num, uint8_t *buf) {
    FTL_Operates newOpa;
    int retVal = 0;
    if (!isInited()) {
        return -1;
    }

    if (num == 0) {
        return 0;
    }
    if ((buf == nullptr) || (sector > st.maxFtlPages) || (num > st.maxFtlPages - sector)) {
        return -1;
    }

    newOpa.opa = FTL_SECTOR_WRITE;
    newOpa.sector = sector;
    newOpa.num = num;
    newOpa.buf = buf;
    // newOpa.BLock = FTL_getLock();
    // newOpa.StatusBuf = FTL_GetStatusBuf();
    newOpa.task = xTaskGetCurrentTaskHandle();
    xTaskNotifyStateClear(NULL);
    xQueueSend(st.opQueue, &newOpa, portMAX_DELAY);
    /*
        xEventGroupWaitBits(FTLLockEventGroup, (1 << newOpa.BLock), pdTRUE, pdFALSE, portMAX_DELAY);
        retVal = *newOpa.StatusBuf;
        *newOpa.StatusBuf = -5;
        */
    xTaskNotifyWait(0, 0xFFFFFFFF, (uint32_t *)&retVal, portMAX_DELAY);

    return retVal;
}

int Ftl::trimSector(uint32_t sector) {
    FTL_Operates newOpa;
    int retVal = 0;
    if (!isInited()) {
        INFO("FTL Not Inited.\n");
        return -1;
    }
    if (sector >= st.maxFtlPages) {
        return -1;
    }

    newOpa.opa = FTL_SECTOR_TRIM;
    newOpa.sector = sector;

    // newOpa.BLock = FTL_getLock();
    // newOpa.StatusBuf = FTL_GetStatusBuf();
    newOpa.task = xTaskGetCurrentTaskHandle();

    xTaskNotifyStateClear(NULL);
    xQueueSend(st.opQueue, &newOpa, portMAX_DELAY);

    /*
        xEventGroupWaitBits(FTLLockEventGroup, (1 << newOpa.BLock), pdTRUE, pdFALSE, portMAX_DELAY);
        retVal = *newOpa.StatusBuf;
        *newOpa.StatusBuf = -5;
        */
    xTaskNotifyWait(0, 0xFFFFFFFF, (uint32_t *)&retVal, portMAX_DELAY);
    return retVal;
}

int Ftl::sync() {
    if (!isInited()) {
        return -1;
    }

    FTL_Operates operation{};
    operation.opa = FTL_SYNC;
    operation.task = xTaskGetCurrentTaskHandle();
    xTaskNotifyStateClear(NULL);
    xQueueSend(st.opQueue, &operation, portMAX_DELAY);

    int result = 0;
    xTaskNotifyWait(0, 0xFFFFFFFF, (uint32_t *)&result, portMAX_DELAY);
    return result;
}

PartitionInfo_t *Ftl::getPartitionInfo() {
    return st.partitionInfo;
}

/*
bool Ftl::scanPartition()
{
  uint8_t *buf;
  uint32_t SectorStart[4];
  uint32_t Sectors[4];

    if(st.partitionInfo == NULL){
        st.partitionInfo = pvPortMalloc(sizeof(PartitionInfo_t));
      }
    memset(st.partitionInfo, 0, sizeof(PartitionInfo_t));
  buf = pvPortMalloc(getSectorSize());
  readSector(0, 1, buf);

  if((buf[0x1FE] != 0x55) || (buf[0x1FF] != 0xAA)){
    return false;
  }

  for(int i = 0; i < 4 ; i++){
    memcpy(&SectorStart[i],(void *) (((uint32_t)&buf[0x1c6]) + 0x10 * i)  , 4);
    memcpy(&Sectors[i],(void *) (((uint32_t)&buf[0x1ca]) + 0x10 * i)  , 4);
  }
  for(int i = 0; i < 4 ; i++){
    if((SectorStart[i] < getSectorCount()) && (Sectors[i] > 0)){
      INFO("DISK PART[%d], Start Sector:%u, Size:%ld\n",i,SectorStart[i], Sectors[i] * getSectorSize());
      st.partitionInfo->Partitions++;
      st.partitionInfo->Sectors[i] = Sectors[i];
      st.partitionInfo->SectorStart[i] = SectorStart[i];
    }
  }

  if(st.partitionInfo->Partitions > 1){
    return true;
  }
  return false;
}
*/
