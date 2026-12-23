/**
 * @file Ports/hp39gii/bootloader/Src/vectors.cpp
 * @brief Exception vector C++ dispatchers (invoked from vectors_asm.S)
 */

#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"
#include "timers.h"

#include "SystemConfig.h"
#include <stdio.h>

#include "debug.h"
#include "interrupt_up.h"
#include "portmacro.h"

#include "mmu.h"
#include "vmMgr.h"

#include "stmp_board.hpp"
#include "stmp_power.hpp"
#include "keyboard_up.h"
#include "llapi.h"
#include "llapi_code.h"

#include "stmp_rtc.hpp"
#ifdef ENABLE_AUIDIOOUT
#include "stmp_audioout.hpp"
#endif

extern "C" {
extern volatile bool g_vm_in_pagefault;
extern volatile uint32_t g_latest_key_status;
extern volatile int32_t g_core_temp;
extern volatile uint32_t g_batt_volt, g_core_cur_freq_mhz;
extern bool g_chargeEnable;
extern uint32_t mem_cr_bits;
extern TaskHandle_t pMainThread;
#if SEPARATE_VMM_CACHE
extern bool mem_swap_enable;
#endif

void VM_Unconscious(TaskHandle_t task, const char *res, uint32_t address);

unsigned int faultAddress = 0;
unsigned int FSR = 0;
volatile uint32_t swapping = 0;
}

static uint32_t vm_temp_storage[16];

static void enqueue_llapi_from_swi(uint32_t SWINum, uint32_t *pRegFrame) {
    LLAPI_CallInfo_t currentCall;
    BaseType_t SwitchContext = pdFALSE;

    if (LLAPI_Queue == NULL) {
        pRegFrame[2] = static_cast<uint32_t>(-1);
        vTaskSwitchContext();
        return;
    }

    currentCall.task = xTaskGetCurrentTaskHandle();
    currentCall.SWINum = SWINum;
    currentCall.para0 = pRegFrame[0 + 2];
    currentCall.para1 = pRegFrame[1 + 2];
    currentCall.para2 = pRegFrame[2 + 2];
    currentCall.para3 = pRegFrame[3 + 2];
    currentCall.sp = pRegFrame[13 + 2];
    currentCall.pRet = &pRegFrame[0 + 2];

    if (xQueueSendFromISR(LLAPI_Queue, &currentCall, &SwitchContext) != pdTRUE) {
        pRegFrame[2] = static_cast<uint32_t>(-1);
    }

    vTaskSwitchContext();
}

extern "C" {

// Invoked by FreeRTOS configASSERT.
void vAssertCalled(char *file, int line) {
    PANIC("ASSERT %s:%d\n", file, line);
}

void arm_do_swi(uint32_t *pRegFrame) {
    uint32_t spsr = pRegFrame[1];
    uint32_t ret_pc = pRegFrame[17];
    uint32_t SWINum;

    // Decode SWI comment for both ARM (32-bit SWI) and Thumb (16-bit SWI) callers.
    if ((spsr & 0x20U) != 0U) {
        SWINum = static_cast<uint32_t>(*reinterpret_cast<const uint16_t *>(ret_pc - 6U) & 0x00FFU);
    } else {
        SWINum = (*reinterpret_cast<const uint32_t *>(ret_pc - 8U)) & 0x00FFFFFFU;
    }

    switch (SWINum >> 8) {
    case 0xEFU:
        switch (SWINum) {
        case LL_FAST_SWI_GET_STVAL: {
            uint32_t idx = pRegFrame[0 + 2];
            pRegFrame[0 + 2] = (idx < 16U) ? vm_temp_storage[idx] : 0U;
            break;
        }
        case LL_FAST_SWI_SET_STVAL: {
            uint32_t idx = pRegFrame[0 + 2];
            if (idx < 16U) {
                vm_temp_storage[idx] = pRegFrame[1 + 2];
            }
            pRegFrame[0 + 2] = 0U;
            break;
        }

        case LL_FAST_SWI_GET_TIME_US:
            pRegFrame[0 + 2] = portBoardGetTime_us();
            break;
        case LL_FAST_SWI_GET_TIME_MS:
            // RTOS tick (TIMROT 1 kHz), not RTC_MILLISECONDS: guest timing must
            // not depend on the RTC crystal state being repaired.
            pRegFrame[0 + 2] = xTaskGetTickCountFromISR() * portTICK_PERIOD_MS;
            break;
        case LL_FAST_SWI_VM_SLEEP_MS:
            vTaskDelayInSWI(pdMS_TO_TICKS(pRegFrame[0 + 2]));
            pRegFrame[0 + 2] = 0U;
            vTaskSwitchContext();
            break;
        case LL_FAST_SWI_CHECK_KEY:
            pRegFrame[0 + 2] = g_latest_key_status;
            break;
        case LL_FAST_SWI_POP_KEY:
            pRegFrame[0 + 2] = key_vm_fifo_pop();
            break;
        case LL_FAST_SWI_IS_KEY_DOWN:
            pRegFrame[0 + 2] = key_vm_is_down(pRegFrame[0 + 2]) ? 1U : 0U;
            break;

        case LL_FAST_SWI_PWR_VOLTAGE:
            pRegFrame[0 + 2] = g_batt_volt;
            break;
        case LL_FAST_SWI_CORE_TEMP:
            pRegFrame[0 + 2] = static_cast<uint32_t>(g_core_temp);
            break;

        case LL_FAST_SWI_SYSTEM_IDLE:
            vTaskDelayInSWI(1);
            pRegFrame[0 + 2] = 0U;
            vTaskSwitchContext();
            break;

        case LL_FAST_SWI_CORE_CUR_FREQ:
            pRegFrame[0 + 2] = g_core_cur_freq_mhz;
            break;

        case LL_FAST_SWI_PERF_HINT: {
            bool wake = Power::onPerfHintIsr(pRegFrame[0 + 2]);
            pRegFrame[0 + 2] = 0U;
            if (wake && (pMainThread != nullptr)) {
                BaseType_t woken = pdFALSE;
                vTaskNotifyGiveFromISR(pMainThread, &woken);
                if (woken != pdFALSE) {
                    vTaskSwitchContext();
                }
            }
            break;
        }
        case LL_FAST_SWI_PERF_STATUS:
            pRegFrame[0 + 2] = Power::getPackedPerfStatus();
            break;

        case LL_FAST_SWI_GET_CHARGE_STATUS:
            pRegFrame[0 + 2] = g_chargeEnable ? 1U : 0U;
            break;

        case LL_FAST_SWI_RTC_GET_SEC:
            pRegFrame[0 + 2] = rtc_get_seconds();
            break;
        case LL_FAST_SWI_RTC_SET_SEC:
            rtc_set_seconds(pRegFrame[0 + 2]);
            pRegFrame[0 + 2] = 0U;
            break;

        case LL_FAST_SWI_PWR_EXT_PRESENT:
            pRegFrame[0 + 2] = Power::hasExternal5V() ? 1U : 0U;
            break;

        case LL_FAST_SWI_MEM_COMPRATE:
            pRegFrame[0 + 2] = mem_cr_bits;
            break;

        case LL_FAST_SWI_MEM_SWAP_SIZE: {
#if SEPARATE_VMM_CACHE
            if (mem_swap_enable) {
                const uint32_t compressed_capacity = static_cast<uint32_t>(ZRAM_COMPRESSED_SIZE);
                pRegFrame[0 + 2] = (VM_RAM_SIZE > compressed_capacity) ? (VM_RAM_SIZE - compressed_capacity) : 0U;
            } else {
                pRegFrame[0 + 2] = 0U;
            }
#else
            pRegFrame[0 + 2] = VM_RAM_SIZE;
#endif
            break;
        }

        case LL_FAST_SWI_MEM_ENABLE_SWAP: {
#if SEPARATE_VMM_CACHE
            /* Swap backing pages and heap allocations remain live until reboot. */
            if (pRegFrame[0 + 2] != 0u) {
                mem_swap_enable = true;
            }
#endif
            pRegFrame[0 + 2] = 0U;
            break;
        }

        case LL_FAST_SWI_PCM_BUFFER_IS_IDLE:
            pRegFrame[0 + 2] = 1U;
#ifdef ENABLE_AUIDIOOUT
            pRegFrame[0 + 2] = is_pcm_buffer_idle() ? 1U : 0U;
#endif
            break;

        case LL_FAST_SWI_PCM_BUFFER_PLAY:
            enqueue_llapi_from_swi(SWINum, pRegFrame);
            break;

        default:
            pRegFrame[0 + 2] = static_cast<uint32_t>(-1);
            break;
        }
        break;

    case 0xACU:
    case 0x00U:
    case 0xEEU:
        if (!llapi_try_fast_swi_in_svc(SWINum, pRegFrame)) {
            enqueue_llapi_from_swi(SWINum, pRegFrame);
        }
        break;

    default:
        vTaskSwitchContext();
        break;
    }
}

void arm_do_und(uint32_t *pRegFrame) {
    printf("ERROR: [%s] Undefined Instruction AT:%08lx\n",
           pcTaskGetName(xTaskGetCurrentTaskHandle()),
           static_cast<unsigned long>(pRegFrame[2 + 15]));
    printf("NESTING:%ld\nSPSR:%08lx\n",
           static_cast<long>(pRegFrame[0]),
           static_cast<unsigned long>(pRegFrame[1]));
    for (int i = 2; i < 18; i++) {
        printf("R%d: %08lx\n", i - 2, static_cast<unsigned long>(pRegFrame[i]));
    }

    VM_Unconscious(NULL, "[UND]", pRegFrame[2 + 15]);
    vTaskSuspend(NULL);
}

void arm_do_dab(uint32_t *context) {
    uint32_t dfar = 0;
    uint32_t dfsr = 0;
    __asm volatile("mrc p15, 0, %0, c6, c0, 0" : "=r"(dfar));
    __asm volatile("mrc p15, 0, %0, c5, c0, 0" : "=r"(dfsr));
    faultAddress = dfar;
    FSR = dfsr;

    pageFaultInfo_t FaultInfo;
    FaultInfo.FaultTask = xTaskGetCurrentTaskHandle();
    FaultInfo.FaultMemAddr = faultAddress;

    switch (FSR & 0xF) {
    case 0x1:
    case 0x3:
        FaultInfo.FSR = FSR_DATA_UNALIGN;
        break;
    case 0x5:
    case 0x7:
        FaultInfo.FSR = FSR_DATA_ACCESS_UNMAP_DAB;
        break;
    case 0xD:
    case 0xF:
        FaultInfo.FSR = FSR_DATA_WR_RDONLY;
        break;
    default:
        FaultInfo.FSR = FSR_UNKNOWN;
        printf("TASK [%s] UNKNOWN DAB. AT:%08lx access %08x, FSR:%08x\n",
               pcTaskGetName(NULL),
               static_cast<unsigned long>(context[15 + 2]),
               faultAddress,
               FSR);
        break;
    }

    FAULT_INFO("TASK [%s] DAB. AT:%08x access %08x, FSR:%08x\n",
               pcTaskGetName(NULL),
               context[15 + 2],
               faultAddress,
               FSR);

    BaseType_t SwitchContext = pdFALSE;
    g_vm_in_pagefault = true;
    xQueueSendFromISR(PageFaultQueue, &FaultInfo, &SwitchContext);

    if (SwitchContext) {
        vTaskSwitchContext();
    }
}

void arm_do_pab(uint32_t *context) {
    pageFaultInfo_t FaultInfo;
    FaultInfo.FaultTask = xTaskGetCurrentTaskHandle();
    FaultInfo.FaultMemAddr = context[15 + 2] - 4;
    FaultInfo.FSR = FSR_DATA_ACCESS_UNMAP_PAB;

    BaseType_t SwitchContext = pdFALSE;
    g_vm_in_pagefault = true;
    xQueueSendFromISR(PageFaultQueue, &FaultInfo, &SwitchContext);
    if (SwitchContext) {
        vTaskSwitchContext();
    }
}

void arm_do_fiq(void) {
    printf("ERROR: FIQ Mode Unsupported.\n");
    for (;;) {
    }
}

}  // extern "C"
