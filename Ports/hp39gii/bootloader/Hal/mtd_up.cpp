/**
 * @file Ports/hp39gii/bootloader/Hal/mtd_up.cpp
 * @brief MTD NAND service layer implementation.
 */

#include "SystemConfig.h"
#include "FreeRTOS.h"

#include <stdio.h>
#include <string.h>

#include "stmp_clkctrl.hpp"

#include "mtd_up.hpp"
#include "stmp_gpmi.hpp"
#include "dhara/nand.h"
#include "debug.h"

uint32_t g_mtd_write_cnt = 0;
uint32_t g_mtd_read_cnt = 0;
uint32_t g_mtd_erase_cnt = 0;
uint32_t g_mtd_ecc_cnt = 0;
uint32_t g_mtd_ecc_fatal_cnt = 0;

DMA_BSS_ATTR alignas(32) uint8_t Mtd::pageBuffer[2048];

extern char __dma_start[];
extern char __dma_end[];

static inline bool is_dma_coherent_buf(const void *buf, uint32_t len)
{
    if (buf == nullptr) {
        return true;
    }
    const uintptr_t addr = reinterpret_cast<uintptr_t>(buf);
    const uintptr_t start = reinterpret_cast<uintptr_t>(__dma_start);
    const uintptr_t end = reinterpret_cast<uintptr_t>(__dma_end);
    return (addr >= start) && (len <= (end - start)) && (addr <= (end - len));
}

void Mtd::interfaceInit()
{
    Gpmi::interfaceInit();
}

bool Mtd::isDeviceInited()
{
    return st.deviceInited;
}

bool Mtd::isBusy()
{
    return st.dmaBusy;
}

mtdInfo_t *Mtd::getDeviceInfo()
{
    return &st.info;
}

uint8_t *Mtd::getPageBuffer()
{
    return pageBuffer;
}

static bool uncorrectable_ecc(uint32_t res)
{
    return (((res) & 0xFu) == 0xEu) ||
           (((res >> 8) & 0xFu) == 0xEu) ||
           (((res >> 16) & 0xFu) == 0xEu) ||
           (((res >> 24) & 0xFu) == 0xEu);
}

static uint8_t max_ecc_bits(uint32_t res)
{
    uint8_t max_bits = 0u;
    for (uint32_t i = 0u; i < 4u; ++i) {
        uint8_t v = static_cast<uint8_t>((res >> (i * 8u)) & 0xFFu);
        if (v != 0xEu && v != 0xFu && v > max_bits) {
            max_bits = v;
        }
    }
    return max_bits;
}

bool Mtd::upOpaFin(uint32_t eccResult)
{
    BaseType_t higherPriorityTaskWoken = pdFALSE;
    st.eccResult = eccResult;
    st.opaDone = true;
    if (st.taskHandle != NULL) {
        vTaskNotifyGiveFromISR(st.taskHandle, &higherPriorityTaskWoken);
    }
    return higherPriorityTaskWoken != pdFALSE;
}

void Mtd::task()
{
    st.taskHandle = xTaskGetCurrentTaskHandle();

    while(1){

        if(xQueueReceive(st.opQueue, &st.curOpa, portMAX_DELAY) == pdTRUE)
        {
            // Fast path: partial/unaligned read hitting the page already in pageBuffer.
            if ((st.curOpa.opa == MTD_PHY_READ) &&
                st.curOpa.needToMoveData &&
                (st.curOpa.page == lastReadPage))
            {
                st.eccResult = lastReadEcc;
                if(st.curOpa.len > st.info.PageSize_B - st.curOpa.offset){
                    st.curOpa.len = st.info.PageSize_B - st.curOpa.offset;
                }
                memcpy(st.curOpa.buf, pageBuffer + st.curOpa.offset, st.curOpa.len);
                if (st.curOpa.outMaxEcc != nullptr) {
                    *st.curOpa.outMaxEcc = (st.eccResult == 0x0F0F0F0Fu) ? 0u : max_ecc_bits(st.eccResult);
                }
                if(st.eccResult == 0x0F0F0F0F){
                    xTaskNotify(st.curOpa.task, 1, eSetValueWithOverwrite);
                }else{
                    xTaskNotify(st.curOpa.task, 0, eSetValueWithOverwrite);
                }
                continue;
            }

            st.retryCnt = 5;
            retry:

            MTD_INFO("MTD REC OPA\n");
            st.opaDone = false;
            st.dmaBusy = true;
            xTaskNotifyStateClear(NULL);

            switch (st.curOpa.opa)
            {

            case MTD_PHY_READ:

                MTD_INFO_READ("QUEUE READ, page:%d, buf:%p, len: %d, needMove:%d\n",st.curOpa.page, st.curOpa.buf, st.curOpa.len, st.curOpa.needToMoveData);

                g_mtd_read_cnt++;
                if(st.curOpa.needToMoveData)
                {
                    lastReadPage = 0xFFFFFFFFu;
                    MTD_INFO_READ("Move Dat Read,page:%d,%p\n",st.curOpa.page,pageBuffer);
                    Gpmi::readPage(st.curOpa.page, pageBuffer);
                }else{
                    if (st.curOpa.buf == NULL) {
                        lastReadPage = 0xFFFFFFFFu;
                    }
                    Gpmi::readPage(st.curOpa.page, st.curOpa.buf);
                }

                break;
            case MTD_PHY_READ_META:
                lastReadPage = 0xFFFFFFFFu;
                MTD_INFO_READ("MTD READ META:page:%d\n", st.curOpa.page);
                g_mtd_read_cnt++;
                Gpmi::readPage(st.curOpa.page, NULL);
                break;


            case MTD_PHY_ERASE:
                MTD_INFO_ERASE("MTD ERASE:b %d\n", st.curOpa.page);
                if ((lastReadPage != 0xFFFFFFFFu) &&
                    (st.info.PagesPerBlock != 0u) &&
                    ((lastReadPage / st.info.PagesPerBlock) == st.curOpa.page)) {
                    lastReadPage = 0xFFFFFFFFu;
                }
                Gpmi::eraseBlock(st.curOpa.page);
                break;
            case MTD_PHY_WRITE:
                MTD_INFO_WRITE("MTD WRITE, page:%d,data:%08x, move:%d\n", st.curOpa.page, st.curOpa.buf, st.curOpa.needToMoveData);
                if (st.curOpa.page == lastReadPage) {
                    lastReadPage = 0xFFFFFFFFu;
                }
                if(st.curOpa.needToMoveData)
                {
                    memcpy(pageBuffer, st.curOpa.buf, st.info.PageSize_B);
                    lastReadPage = 0xFFFFFFFFu;
                    Gpmi::writePage(st.curOpa.page, pageBuffer);

                }else{
                    Gpmi::writePage(st.curOpa.page, st.curOpa.buf);
                }

                break;
            case MTD_PHY_WRITE_META:
                MTD_INFO_WRITE("MTD WRITE META, page:%d,data:%08x, len:%d\n", st.curOpa.page, st.curOpa.metaDat, st.curOpa.len);
                if (st.curOpa.page == lastReadPage) {
                    lastReadPage = 0xFFFFFFFFu;
                }
                memset(Gpmi::getMetaData(), 0xFF, st.info.MetaSize_B);
                memcpy(Gpmi::getMetaData(), st.curOpa.metaDat, st.curOpa.len);

                if(st.curOpa.needToMoveData)
                {
                    memcpy(pageBuffer, st.curOpa.buf, st.info.PageSize_B);
                    lastReadPage = 0xFFFFFFFFu;
                    Gpmi::writePageMeta(st.curOpa.page, pageBuffer, Gpmi::getMetaData());

                }else{
                    Gpmi::writePageMeta(st.curOpa.page, st.curOpa.buf, Gpmi::getMetaData());
                }


                break;

            case MTD_PHY_COPY:
                lastReadPage = 0xFFFFFFFFu;
                Gpmi::copyPage(st.curOpa.page, st.curOpa.copyDstPage);
                break;

            default:
                MTD_WARN("UNEXPECTED MTD REC OPA!\n");
                st.opaDone = true;
                break;
            }

            uint32_t start_tick = xTaskGetTickCount();
            while(!st.opaDone)
            {
                uint32_t elapsed = xTaskGetTickCount() - start_tick;
                if(elapsed > pdMS_TO_TICKS(2000)){
                    INFO("MTD Waiting Timeout! %u\n", st.retryCnt);
                    INFO("Cur opa:%d\n", st.curOpa.opa);
                    INFO("Cur opa.page:%u\n", st.curOpa.page);
                    INFO("Cur opa.offset:%u\n", st.curOpa.offset);
                    INFO("Cur opa.needToMoveData:%d\n", st.curOpa.needToMoveData);
                    INFO("Cur opa.buf:%p\n", st.curOpa.buf);
                    Gpmi::dumpRegs();
                    lastReadPage = 0xFFFFFFFFu;
                    Gpmi::reset();
                    if(st.retryCnt)
                    {
                        st.retryCnt--;
                        goto retry;
                    }else{
                        st.opaDone = true;
                        st.eccResult = 0x0E0E0E0E;
                    }
                } else {
                    TickType_t wait_ticks = pdMS_TO_TICKS(2000) - elapsed;
                    if (wait_ticks == 0) {
                        wait_ticks = 1;
                    }
                    ulTaskNotifyTake(pdTRUE, wait_ticks);
                }
            }

            if (st.eccResult != 0x0E0E0E0Eu) {
                Gpmi::waitDmaIdle((st.curOpa.opa == MTD_PHY_READ) || (st.curOpa.opa == MTD_PHY_READ_META));
            }
            st.dmaBusy = false;

            switch (st.curOpa.opa)
            {
            case MTD_PHY_READ_META:
                memcpy(st.curOpa.buf, Gpmi::getMetaData(), st.curOpa.len);
            case MTD_PHY_READ:
                if(st.curOpa.needToMoveData)
                {
                    if(st.curOpa.len > st.info.PageSize_B - st.curOpa.offset){
                        MTD_WARN("MTD READ DATA Corrupted.page:%u len:%u offset:%u\n",st.curOpa.page, st.curOpa.len, st.curOpa.offset);
                        st.curOpa.len = st.info.PageSize_B - st.curOpa.offset;
                    }
                    MTD_INFO("Read Move Data,dst:%p,src:%p,len:%d\n",st.curOpa.buf, pageBuffer + st.curOpa.offset, st.curOpa.len);
                    memcpy(st.curOpa.buf, pageBuffer + st.curOpa.offset, st.curOpa.len);
                }

                if(uncorrectable_ecc(st.eccResult)){
                    g_mtd_ecc_fatal_cnt++;
                    MTD_WARN("BAD BLOCK:%u\n", st.curOpa.page);
                    lastReadPage = 0xFFFFFFFFu;
                    if (st.curOpa.outMaxEcc != nullptr) {
                        *st.curOpa.outMaxEcc = 0u;
                    }
                    xTaskNotify(st.curOpa.task, -1, eSetValueWithOverwrite);
                }else if(st.eccResult == 0x0F0F0F0F){
                    lastReadPage = 0xFFFFFFFFu;
                    if (st.curOpa.outMaxEcc != nullptr) {
                        *st.curOpa.outMaxEcc = 0u;
                    }
                    xTaskNotify(st.curOpa.task, 1, eSetValueWithOverwrite);
                    MTD_INFO_READ("EMPTY PAGE\n");
                }else {
                    if (st.eccResult != 0u) {
                        g_mtd_ecc_cnt++;
                    }
                    if (st.curOpa.outMaxEcc != nullptr) {
                        *st.curOpa.outMaxEcc = max_ecc_bits(st.eccResult);
                    }
                    if ((st.curOpa.opa == MTD_PHY_READ) && st.curOpa.needToMoveData) {
                        lastReadPage = st.curOpa.page;
                        lastReadEcc = st.eccResult;
                    }
                    xTaskNotify(st.curOpa.task, 0, eSetValueWithOverwrite);
                }

                break;



                case MTD_PHY_ERASE:
                    //*st.curOpa.StatusBuf = st.eccResult;
                    xTaskNotify(st.curOpa.task, st.eccResult, eSetValueWithOverwrite);
                    break;

                case MTD_PHY_WRITE_META:
                case MTD_PHY_WRITE:
                    xTaskNotify(st.curOpa.task, st.eccResult, eSetValueWithOverwrite);
                    //*st.curOpa.StatusBuf = st.eccResult;
                    break;

                case MTD_PHY_COPY:
                    if(
                        (((st.eccResult ) & 0xF)      == 0xE) ||
                        (((st.eccResult >> 8) & 0xF)  == 0xE) ||
                        (((st.eccResult >> 16) & 0xF) == 0xE) ||
                        (((st.eccResult >> 24) & 0xF) == 0xE)
                    ){
                        g_mtd_ecc_fatal_cnt++;
                        MTD_WARN("BAD BLOCK:%u\n", st.curOpa.page);
                        //*st.curOpa.StatusBuf =  -1;
                        xTaskNotify(st.curOpa.task, -1, eSetValueWithOverwrite);
                    }else if(st.eccResult == 0x0F0F0F0F){
                        xTaskNotify(st.curOpa.task, 0, eSetValueWithOverwrite);
                        //*st.curOpa.StatusBuf = 0;      //EMPTY
                    }else {
                        xTaskNotify(st.curOpa.task, 0, eSetValueWithOverwrite);
                        //*st.curOpa.StatusBuf = 0;
                    }

                    break;

            default:
                break;
            }
        }

    }
}
/**
static EventBits_t MTD_getLock()
{
    uint32_t bit;
    EventBits_t GroupBits;
    EventBits_t curBits;

    taskENTER_CRITICAL();

    GroupBits = xEventGroupGetBits(MTDLockEventGroup);

    curBits = (GroupBits >> MTDLockBit) & 1;
    while(curBits == 1)
    {
        GroupBits = xEventGroupGetBits(MTDLockEventGroup);
        MTDLockBit++;
        if(MTDLockBit > 23)
        {
            MTDLockBit = 0;
        }
        curBits = (GroupBits >> MTDLockBit) & 1;
    }

    bit = MTDLockBit;
    xEventGroupClearBits(MTDLockEventGroup, 1 << bit);

    MTDLockBit++;
    if(MTDLockBit > 23)
    {
        MTDLockBit = 0;
    }

    taskEXIT_CRITICAL();
    return bit;

}

static uint32_t *MTD_GetStatusBuf()
{
    int32_t *StatusBuf;
    taskENTER_CRITICAL();

    StatusBuf = &MTDStatusBuf[pMTDStatus];
    while(*StatusBuf != -5){
        pMTDStatus++;
        if(pMTDStatus >= (sizeof(MTDStatusBuf)/sizeof(int32_t))){
            pMTDStatus = 0;
        }
        StatusBuf = &MTDStatusBuf[pMTDStatus];
    }

    *StatusBuf = 0;

    pMTDStatus++;
    if(pMTDStatus >= (sizeof(MTDStatusBuf)/sizeof(int32_t))){
        pMTDStatus = 0;
    }
    //MTD_INFO("pMTDStatus:%d\n",pMTDStatus);
    taskEXIT_CRITICAL();
    return StatusBuf;
}

*/

int Mtd::readPhyPage(uint32_t page, uint32_t offset, uint32_t len, uint8_t *buffer)
{
    return readPhyPageEcc(page, offset, len, buffer, nullptr);
}

int Mtd::readPhyPageEcc(uint32_t page, uint32_t offset, uint32_t len, uint8_t *buffer, uint8_t *outMaxEcc)
{
    MTD_Operates newOpa{};
    int retVal = 0;

    newOpa.opa = MTD_PHY_READ;
    newOpa.page = page;
    newOpa.offset = offset;
    newOpa.buf = buffer;
    newOpa.len = len;
    newOpa.outMaxEcc = outMaxEcc;
    newOpa.needToMoveData = false;
    newOpa.task = xTaskGetCurrentTaskHandle();


    if((offset != 0) || (len != st.info.PageSize_B) || (((uint32_t)buffer & 3) != 0) ||
       !is_dma_coherent_buf(buffer, st.info.PageSize_B)){
        newOpa.needToMoveData = true;
    }
    if(buffer == NULL){
        newOpa.needToMoveData = false;
    }
    while (!st.deviceInited)
    {
        vTaskDelay(2);
    }
    MTD_INFO("POST READ CMD, queue num:%lx\n",uxQueueGetQueueNumber(st.opQueue));

    xTaskNotifyStateClear(NULL);

    xQueueSend(st.opQueue, &newOpa, portMAX_DELAY);

    MTD_INFO("POST READ CMD END:%lx\n", uxQueueGetQueueNumber(st.opQueue));

    xTaskNotifyWait(0, 0xFFFFFFFF, (uint32_t *)&retVal, portMAX_DELAY);

    MTD_INFO("POST READ RET:%d\n", retVal);
    return retVal;
}

int Mtd::writePhyPage(uint32_t page,uint8_t *buffer)
{
    MTD_Operates newOpa{};
    int retVal = 0;

    newOpa.opa = MTD_PHY_WRITE;
    newOpa.page = page;
    newOpa.buf = buffer;
    //newOpa.BLock = MTD_getLock();
    //newOpa.StatusBuf = MTD_GetStatusBuf();
    newOpa.needToMoveData = false;
    newOpa.task = xTaskGetCurrentTaskHandle();
/*
    if(((uint32_t)buffer) >= MEMORY_SIZE ){
        newOpa.needToMoveData = true;
        INFO("Data is not loaded in RAM.\n");
    }
    */
    if((((uint32_t)buffer) & 0x3) || !is_dma_coherent_buf(buffer, st.info.PageSize_B))
    {
        newOpa.needToMoveData = true;
    }

    if(buffer == NULL){
        newOpa.needToMoveData = false;
    }

    while (!st.deviceInited)
    {
        vTaskDelay(2);
    }

    g_mtd_write_cnt++;
    xTaskNotifyStateClear(NULL);
    xQueueSend(st.opQueue, &newOpa, portMAX_DELAY);
    /*
    xEventGroupWaitBits(MTDLockEventGroup, (1 << newOpa.BLock), pdTRUE, pdFALSE, portMAX_DELAY);
    if(*newOpa.StatusBuf){
        retVal = -1;
    }
    *newOpa.StatusBuf = -5;*/

    xTaskNotifyWait(0, 0xFFFFFFFF, (uint32_t *)&retVal, portMAX_DELAY);

    //MTD_WARN("BAD BLOCK 2:%d\n", retVal);

    return retVal;
}




int Mtd::erasePhyBlock(uint32_t block)
{
    MTD_Operates newOpa{};
    int retVal = 0;

    newOpa.opa = MTD_PHY_ERASE;
    newOpa.page = block;
    //newOpa.BLock = MTD_getLock();
    //newOpa.StatusBuf = MTD_GetStatusBuf();
    newOpa.task = xTaskGetCurrentTaskHandle();
    while (!st.deviceInited)
    {
        vTaskDelay(2);
    }

    g_mtd_erase_cnt++;
    xTaskNotifyStateClear(NULL);
    xQueueSend(st.opQueue, &newOpa, portMAX_DELAY);

    xTaskNotifyWait(0, 0xFFFFFFFF, (uint32_t *)&retVal, portMAX_DELAY);
/*
    xEventGroupWaitBits(MTDLockEventGroup, (1 << newOpa.BLock), pdTRUE, pdFALSE, portMAX_DELAY);
    if(*newOpa.StatusBuf){
        retVal = -1;
    }
    *newOpa.StatusBuf = -5;
*/

    return retVal;
}

int Mtd::eraseAllBlock(void)
{
    int ret = 0;
    for(int i=0; i<st.info.Blocks; i++){
        ret = erasePhyBlock(i);
        MTD_WARN("Erase Block:%d ret:%d\n",i , ret);
        if(ret)
        {
            return ret;
        }
    }
    return ret;
}

int Mtd::readPhyPageMeta(uint32_t page, uint32_t len, uint8_t *buffer)
{
    MTD_Operates newOpa{};
    int retVal = 0;

    newOpa.opa = MTD_PHY_READ_META;
    newOpa.page = page;
    newOpa.offset = 0;
    newOpa.buf = buffer;
    newOpa.len = len > st.info.MetaSize_B ? st.info.MetaSize_B : len;
    //newOpa.BLock = MTD_getLock();
    //newOpa.StatusBuf = MTD_GetStatusBuf();
    newOpa.needToMoveData = false;
    newOpa.task = xTaskGetCurrentTaskHandle();

    while (!st.deviceInited)
    {
        vTaskDelay(2);
    }
    xTaskNotifyStateClear(NULL);
    xQueueSend(st.opQueue, &newOpa, portMAX_DELAY);
    /*
    xEventGroupWaitBits(MTDLockEventGroup, (1 << newOpa.BLock), pdTRUE, pdFALSE, portMAX_DELAY);

    retVal = *newOpa.StatusBuf;
    *newOpa.StatusBuf = -5;*/

    xTaskNotifyWait(0, 0xFFFFFFFF, (uint32_t *)&retVal, portMAX_DELAY);

    return retVal;
}

/**
int MTD_WritePhyPageMeta(uint32_t page, uint32_t len, uint8_t *buffer)
{
    MTD_Operates newOpa;
    int retVal = 0;

    newOpa.opa = MTD_PHY_WRITE_META;
    newOpa.page = page;
    newOpa.len = len > mtdinfo.MetaSize_B ? mtdinfo.MetaSize_B : len;
    newOpa.buf = buffer;
    newOpa.BLock = MTD_getLock();
    newOpa.StatusBuf = MTD_GetStatusBuf();

    while (!deviceInited)
    {
        vTaskDelay(2);
    }
    xQueueSend(MTD_Operates_Queue, &newOpa, portMAX_DELAY);

    xEventGroupWaitBits(MTDLockEventGroup, (1 << newOpa.BLock), pdTRUE, pdFALSE, portMAX_DELAY);
    if(*newOpa.StatusBuf){
        retVal = -1;
    }
    *newOpa.StatusBuf = -5;
    return retVal;
}
*/

int Mtd::writePhyPageWithMeta(uint32_t page, uint32_t meta_len, uint8_t *buffer, uint8_t *meta)
{
    MTD_Operates newOpa{};
    int retVal = 0;

    newOpa.opa = MTD_PHY_WRITE_META;
    newOpa.page = page;
    newOpa.len = meta_len > st.info.MetaSize_B ? st.info.MetaSize_B : meta_len  ;
    newOpa.buf = buffer;
    newOpa.metaDat = meta;
    //newOpa.BLock = MTD_getLock();
    //newOpa.StatusBuf = MTD_GetStatusBuf();
    newOpa.task = xTaskGetCurrentTaskHandle();

    if((((uint32_t)buffer) & 3) || !is_dma_coherent_buf(buffer, st.info.PageSize_B))
    {
        newOpa.needToMoveData = true;
    }
    if(buffer == NULL){
        newOpa.needToMoveData = false;
    }

    g_mtd_write_cnt++;

    while (!st.deviceInited)
    {
        vTaskDelay(2);
    }
    xTaskNotifyStateClear(NULL);
    xQueueSend(st.opQueue, &newOpa, portMAX_DELAY);
/*
    xEventGroupWaitBits(MTDLockEventGroup, (1 << newOpa.BLock), pdTRUE, pdFALSE, portMAX_DELAY);
    if(*newOpa.StatusBuf){
        retVal = -1;
    }
    *newOpa.StatusBuf = -5;*/

    xTaskNotifyWait(0, 0xFFFFFFFF, (uint32_t *)&retVal, portMAX_DELAY);

    return retVal;
}


int Mtd::copyPhyPage(uint32_t srcPage, uint32_t dstPage)
{


    MTD_Operates newOpa{};
    int retVal = 0;

    newOpa.opa = MTD_PHY_COPY;
    newOpa.page = srcPage;
    newOpa.copyDstPage = dstPage;
    //newOpa.BLock = MTD_getLock();
    //newOpa.StatusBuf = MTD_GetStatusBuf();
    newOpa.task = xTaskGetCurrentTaskHandle();

    while (!st.deviceInited)
    {
        vTaskDelay(2);
    }

    xTaskNotifyStateClear(NULL);
    xQueueSend(st.opQueue, &newOpa, portMAX_DELAY);

    g_mtd_read_cnt++;
    g_mtd_write_cnt++;
/*
    xEventGroupWaitBits(MTDLockEventGroup, (1 << newOpa.BLock), pdTRUE, pdFALSE, portMAX_DELAY);
    retVal = *newOpa.StatusBuf;
    *newOpa.StatusBuf = -5;*/

    xTaskNotifyWait(0, 0xFFFFFFFF, (uint32_t *)&retVal, portMAX_DELAY);

    return retVal;
}


void Mtd::deviceInit()
{
    st.taskHandle = xTaskGetCurrentTaskHandle();
    st.opQueue = xQueueCreate(4, sizeof(MTD_Operates));
    printf("MTD_Operates_Queue:%p\n", st.opQueue);
    Gpmi::deviceInit(&st.info);
    st.deviceInited = true;
}
