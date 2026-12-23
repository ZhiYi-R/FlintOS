/**
 * @file Ports/hp39gii/bootloader/Llapi/llapi.cpp
 * @brief Low-level API SWI handler implementation with SVC in-place fast paths.
 */

#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "reg_model.hpp"

#include "FreeRTOS.h"
#include "queue.h"
#include "semphr.h"
#include "timers.h"

#include "stmp_clkctrl.hpp"
#include "stmp_power.hpp"
#include "stmp_board.hpp"
#include "display_up.hpp"
#include "keyboard_up.h"

#include "llapi.h"
#include "llapi_code.h"
#include "flash_range.h"
#include "debug.h"

#include "FTL_up.hpp"
#include "mmu.h"
#include "vmMgr.h"
extern TaskHandle_t pMainThread;

#include "tusb.h"
#include "hid_bridge.hpp"

#ifndef CONFIG_ENABLE_USB_CHARGING
#define CONFIG_ENABLE_USB_CHARGING 0
#endif

namespace {
constexpr uint32_t kVmContextWords = 17u;
constexpr uint32_t kVmContextDepth = 5u;
constexpr uint32_t kVmSavedContextWords = kVmContextWords * kVmContextDepth;
} // namespace

#ifdef ENABLE_AUIDIOOUT
extern "C" void pcm_buffer_load(void *pcmdat);
#endif

QueueHandle_t LLAPI_Queue = nullptr;
QueueHandle_t LLIRQ_Queue = nullptr;
QueueHandle_t LLAPI_KBDQueue = nullptr;

extern volatile uint32_t g_CDC_TransTo;
extern volatile uint32_t g_latest_key_status;

uint32_t vm_irq_stack_address = 0u, vm_svc_stack_address = 0u;
uint32_t vm_irq_vector_address = 0u, vm_svc_vector_address = 0u;

volatile bool vm_enable_irq = false;
volatile bool vm_in_exception = false;
volatile bool vm_key_input_enable = false;
volatile bool vm_serial_enable = false;
volatile bool g_vm_in_pagefault = false;
volatile bool g_llapi_fin = true;

TimerHandle_t vm_timer = nullptr;
TaskHandle_t vm_sys = nullptr;

volatile uint32_t vm_saved_context[kVmSavedContextWords]; // {SPSR, R0-R14, ret_PC}
volatile uint32_t context_ptr = 0u;

volatile bool isSaved = false;
volatile uint32_t curExp = 0u;

// Caller must hold taskENTER_CRITICAL() and pass a kernel/stack buffer (never direct VM RAM).
static void vm_load_context(const uint32_t *from, bool add_pc_4) {
    if ((vm_sys == nullptr) || (from == nullptr)) {
        return;
    }

    if (!isSaved) {
        if ((from >= const_cast<const uint32_t *>(vm_saved_context)) &&
            (from <= const_cast<const uint32_t *>(&vm_saved_context[kVmSavedContextWords - 1u]))) {
            INFO("Context has been Loaded!\n");
        }
    }
    isSaved = false;

    uint32_t *pRegFrame = reinterpret_cast<uint32_t *>(reinterpret_cast<volatile uint32_t *>(vm_sys)[1]);
    pRegFrame -= kVmContextWords;
    memcpy(pRegFrame, from, kVmContextWords * sizeof(uint32_t));

    // Enforce User mode (0x10) and preserve ONLY N,Z,C,V (bits 31:28) and T (bit 5).
    pRegFrame[0] = (pRegFrame[0] & 0xF0000020u) | 0x10u;
    if (add_pc_4) {
        pRegFrame[16] += 4u;
    }
}

// Caller must hold taskENTER_CRITICAL().
static bool vm_save_context_locked() {
    if (vm_sys == nullptr) {
        return false;
    }

    if ((context_ptr + kVmContextWords) > kVmSavedContextWords) {
        INFO("vm_save_context: saved context stack overflow (%lu)\n",
             static_cast<unsigned long>(context_ptr));
        return false;
    }

    isSaved = true;

    uint32_t *pRegFrame = reinterpret_cast<uint32_t *>(reinterpret_cast<volatile uint32_t *>(vm_sys)[1]);
    pRegFrame -= kVmContextWords;
    memcpy(const_cast<uint32_t *>(&vm_saved_context[context_ptr]), pRegFrame, kVmContextWords * sizeof(uint32_t));
    context_ptr = context_ptr + kVmContextWords;
    return true;
}

void vm_save_context() {
    taskENTER_CRITICAL();
    (void)vm_save_context_locked();
    taskEXIT_CRITICAL();
}

static bool get_saved_context(uint32_t *to_addr) {
    uint32_t tmp[kVmContextWords];

    if (to_addr == nullptr) {
        return false;
    }

    taskENTER_CRITICAL();
    if (context_ptr < kVmContextWords) {
        taskEXIT_CRITICAL();
        INFO("No saved context!\n");
        return false;
    }
    context_ptr = context_ptr - kVmContextWords;
    memcpy(tmp, const_cast<const void *>(static_cast<const volatile void *>(&vm_saved_context[context_ptr])), sizeof(tmp));
    taskEXIT_CRITICAL();

    // Copy to VM memory outside critical section so page faults work safely.
    memcpy(to_addr, tmp, sizeof(tmp));
    return true;
}

void vm_jump_irq() {
    if (vm_sys == nullptr) {
        return;
    }
    if (vm_in_exception && (curExp == EXCEPTION_IRQ)) {
        INFO("Reenter IRQ Exception!\n");
        return;
    }
    curExp = EXCEPTION_IRQ;
    vm_in_exception = true;
    uint32_t *pRegFrame = reinterpret_cast<uint32_t *>(reinterpret_cast<volatile uint32_t *>(vm_sys)[1]);
    pRegFrame -= 16;
    pRegFrame[-1] = 0x10u;
    pRegFrame[15] = vm_irq_vector_address;
    pRegFrame[13] = vm_irq_stack_address;
}

static void vm_jump_svc() {
    if (vm_sys == nullptr) {
        return;
    }
    curExp = EXCEPTION_SWI;
    vm_in_exception = true;
    uint32_t *pRegFrame = reinterpret_cast<uint32_t *>(reinterpret_cast<volatile uint32_t *>(vm_sys)[1]);
    pRegFrame -= 16;
    pRegFrame[-1] = 0x10u;
    pRegFrame[15] = vm_svc_vector_address;
    pRegFrame[13] = vm_svc_stack_address;
}

void vm_set_irq_num(uint32_t IRQNum, uint32_t r1, uint32_t r2, uint32_t r3) {
    if (vm_sys == nullptr) {
        return;
    }
    uint32_t *pRegFrame = reinterpret_cast<uint32_t *>(reinterpret_cast<volatile uint32_t *>(vm_sys)[1]);
    pRegFrame -= 16;
    pRegFrame[0] = IRQNum;
    pRegFrame[1] = r1;
    pRegFrame[2] = r2;
    pRegFrame[3] = r3;
}

void tickTimer(TimerHandle_t xTimer) {
    (void)xTimer;
    LLIRQ_Info_t curIRQ{};
    if (vm_enable_irq && (LLIRQ_Queue != nullptr)) {
        curIRQ.IRQNum = LL_IRQ_TIMER;
        // Non-blocking send: never block inside FreeRTOS Timer Service task.
        (void)xQueueSend(LLIRQ_Queue, &curIRQ, 0);
    }
}

void LLIO_NotifySerialRxAvailable() {
    LLIRQ_Info_t curIRQ{};
    if (vm_serial_enable && vm_enable_irq && (LLIRQ_Queue != nullptr)) {
        curIRQ.IRQNum = LL_IRQ_SERIAL;
        curIRQ.r1 = 1u;
        (void)xQueueSend(LLIRQ_Queue, &curIRQ, 0);
    }
}

void LLIO_NotifySerialTxAvailable() {
    LLIRQ_Info_t curIRQ{};
    if (vm_serial_enable && vm_enable_irq && (LLIRQ_Queue != nullptr)) {
        curIRQ.IRQNum = LL_IRQ_SERIAL;
        curIRQ.r1 = 2u;
        (void)xQueueSend(LLIRQ_Queue, &curIRQ, 0);
    }
}

void LL_CheckIRQAndTrap() {
    LLIRQ_Info_t curIRQ;
    if (!vm_enable_irq || vm_in_exception || (LLIRQ_Queue == nullptr)) {
        return;
    }
    if (xQueueReceive(LLIRQ_Queue, &curIRQ, 0) == pdTRUE) {
        taskENTER_CRITICAL();
        if (!g_vm_in_pagefault && vm_enable_irq && !vm_in_exception && g_llapi_fin) {
            if (vm_save_context_locked()) {
                vm_jump_irq();
                vm_set_irq_num(curIRQ.IRQNum, curIRQ.r1, curIRQ.r2, curIRQ.r3);
            }
        }
        taskEXIT_CRITICAL();
    }
}

void LLIRQ_task(void *pvParameters) {
    (void)pvParameters;
    LLIRQ_Info_t curIRQ;

    for (;;) {
        if (LLIRQ_Queue == nullptr) {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }

        while (xQueueReceive(LLIRQ_Queue, &curIRQ, portMAX_DELAY) == pdTRUE) {
            for (;;) {
                taskENTER_CRITICAL();
                if (!g_vm_in_pagefault && vm_enable_irq && !vm_in_exception && g_llapi_fin) {
                    if (vm_save_context_locked()) {
                        vm_jump_irq();
                        vm_set_irq_num(curIRQ.IRQNum, curIRQ.r1, curIRQ.r2, curIRQ.r3);
                    }
                    taskEXIT_CRITICAL();
                    break;
                }
                taskEXIT_CRITICAL();
                vTaskDelay(1);
            }
        }
    }
}

bool LLIRQ_enable(bool enable) {
    taskENTER_CRITICAL();
    bool ret = vm_enable_irq;
    vm_enable_irq = enable;
    taskEXIT_CRITICAL();
    return ret;
}

void LLIRQ_ClearIRQs() {
    if (LLIRQ_Queue != nullptr) {
        xQueueReset(LLIRQ_Queue);
    }
}

void LLAPI_ClearAPIs() {
    if (LLAPI_Queue != nullptr) {
        xQueueReset(LLAPI_Queue);
    }
}

void LLAPI_init(TaskHandle_t upSys) {
    vm_sys = upSys;
    LLAPI_Queue = xQueueCreate(8, sizeof(LLAPI_CallInfo_t));
    LLIRQ_Queue = xQueueCreate(8, sizeof(LLIRQ_Info_t));
    vm_timer = xTimerCreate("Tick Timer", pdMS_TO_TICKS(10), pdTRUE, nullptr, tickTimer);
    if ((LLAPI_Queue == nullptr) || (LLIRQ_Queue == nullptr) || (vm_timer == nullptr)) {
        INFO("LLAPI_init: failed to allocate queue/timer\n");
    }
}

static uint32_t data_page_buffer[2048u / sizeof(uint32_t)];

void __attribute__((target("thumb"))) LLAPI_Task_thumb_entry() {
    LLAPI_CallInfo_t currentCall;

    for (;;) {
        if (LLAPI_Queue == nullptr) {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }

        while (xQueueReceive(LLAPI_Queue, &currentCall, portMAX_DELAY) == pdTRUE) {
            taskENTER_CRITICAL();
            g_llapi_fin = false;
            taskEXIT_CRITICAL();

            if (currentCall.task != nullptr) {
                vTaskSuspend(currentCall.task);
            }

            switch (currentCall.SWINum) {
            case LL_SWI_SET_IRQ_STACK:
                vm_irq_stack_address = currentCall.para0;
                LLAPI_INFO("SET vm_irq_stack_address:%08lx\n", static_cast<unsigned long>(vm_irq_stack_address));
                break;

            case LL_SWI_SET_IRQ_VECTOR:
                vm_irq_vector_address = currentCall.para0;
                LLAPI_INFO("SET vm_irq_vector_address:%08lx\n", static_cast<unsigned long>(vm_irq_vector_address));
                break;

            case LL_SWI_SET_SVC_STACK:
                vm_svc_stack_address = currentCall.para0;
                LLAPI_INFO("SET vm_svc_stack_address:%08lx\n", static_cast<unsigned long>(vm_svc_stack_address));
                break;

            case LL_SWI_SET_SVC_VECTOR:
                vm_svc_vector_address = currentCall.para0 + 4u;
                LLAPI_INFO("SET vm_svc_vector_address:%08lx\n", static_cast<unsigned long>(vm_svc_vector_address));
                break;

            case LL_SWI_ENABLE_TIMER: {
                uint32_t enable = currentCall.para0;
                uint32_t period_ms = currentCall.para1;
                if (vm_timer == nullptr) {
                    *currentCall.pRet = static_cast<uint32_t>(-1);
                    break;
                }
                if (enable != 0u) {
                    TickType_t ticks = pdMS_TO_TICKS(period_ms);
                    if ((period_ms == 0u) || (ticks == 0u)) {
                        *currentCall.pRet = static_cast<uint32_t>(-1);
                        break;
                    }
                    (void)xTimerChangePeriod(vm_timer, ticks, pdMS_TO_TICKS(10));
                    (void)xTimerStart(vm_timer, pdMS_TO_TICKS(10));
                } else {
                    (void)xTimerStop(vm_timer, pdMS_TO_TICKS(10));
                }
                *currentCall.pRet = 0u;
                LLAPI_INFO("Set Timer:%lu,%lu ms\n", static_cast<unsigned long>(enable), static_cast<unsigned long>(period_ms));
                break;
            }

            case LL_SWI_ENABLE_IRQ:
                taskENTER_CRITICAL();
                vm_enable_irq = (currentCall.para0 != 0u);
                taskEXIT_CRITICAL();
                LLAPI_INFO("enable IRQ:%d\n", vm_enable_irq);
                break;

            case LL_SWI_GET_CONTEXT: {
                if (!vmMgr_checkUserRangeValid(currentCall.para0, kVmContextWords * sizeof(uint32_t), PERM_W)) {
                    *currentCall.pRet = static_cast<uint32_t>(-1);
                    break;
                }
                if (!get_saved_context(reinterpret_cast<uint32_t *>(currentCall.para0))) {
                    *currentCall.pRet = static_cast<uint32_t>(-1);
                    break;
                }
                *currentCall.pRet = 0u;
                LLAPI_INFO("GET_CONTEXT:%08lx\n", static_cast<unsigned long>(currentCall.para0));
                break;
            }

            case LL_SWI_RESTORE_CONTEXT: {
                if (!vmMgr_checkUserRangeValid(currentCall.para0, kVmContextWords * sizeof(uint32_t), PERM_R)) {
                    INFO("FAIL TO RESTORE CONTEXT: MEM CAN NOT READ!\n");
                    *currentCall.pRet = static_cast<uint32_t>(-1);
                    break;
                }
                uint32_t ctx_buf[kVmContextWords];
                memcpy(ctx_buf, reinterpret_cast<const void *>(currentCall.para0), sizeof(ctx_buf));

                taskENTER_CRITICAL();
                vm_load_context(ctx_buf, false);
                vm_enable_irq = (currentCall.para1 != 0u);
                vm_in_exception = false;
                curExp = 0u;
                taskEXIT_CRITICAL();
                LLAPI_INFO("RESTORE_CONTEXT:%08lx\n", static_cast<unsigned long>(currentCall.para0));
                break;
            }

            case LL_SWI_SET_CONTEXT: {
                if (!vmMgr_checkUserRangeValid(currentCall.para0, kVmContextWords * sizeof(uint32_t), PERM_R)) {
                    INFO("FAIL TO SET CONTEXT: MEM CAN NOT READ!\n");
                    *currentCall.pRet = static_cast<uint32_t>(-1);
                    break;
                }
                uint32_t ctx_buf[kVmContextWords];
                memcpy(ctx_buf, reinterpret_cast<const void *>(currentCall.para0), sizeof(ctx_buf));

                taskENTER_CRITICAL();
                vm_load_context(ctx_buf, false);
                vm_enable_irq = (currentCall.para1 != 0u);
                taskEXIT_CRITICAL();
                LLAPI_INFO("SET_CONTEXT:%08lx\n", static_cast<unsigned long>(currentCall.para0));
                break;
            }

            case LL_SWI_WRITE_STRING1: {
                uint32_t addr = currentCall.para0;
                if (!vmMgr_checkUserRangeValid(addr, 1u, PERM_R)) {
                    *currentCall.pRet = static_cast<uint32_t>(-1);
                    break;
                }
                uint32_t written = 0u;
                for (uint32_t i = 0u; i < 400u; i++) {
                    uint32_t cur = addr + i;
                    if ((cur < addr) || !vmMgr_checkUserRangeValid(cur, 1u, PERM_R)) {
                        break;
                    }
                    char ch = *reinterpret_cast<const char *>(cur);
                    if (ch == '\0') {
                        break;
                    }
                    if (g_CDC_TransTo == CDC_PATH_SYS) {
                        tud_cdc_write_char(ch);
                    }
                    putchar(static_cast<unsigned char>(ch));
                    written++;
                }
                if (g_CDC_TransTo == CDC_PATH_SYS) {
                    tud_cdc_write_flush();
                }
                *currentCall.pRet = written;
                break;
            }

            case LL_SWI_WRITE_STRING2: {
                uint32_t len = currentCall.para1;
                if (len == 0u) {
                    *currentCall.pRet = 0u;
                    break;
                }
                if (!vmMgr_checkUserRangeValid(currentCall.para0, len, PERM_R)) {
                    *currentCall.pRet = static_cast<uint32_t>(-1);
                    break;
                }
                const char *s = reinterpret_cast<const char *>(currentCall.para0);
                for (uint32_t i = 0u; i < len; i++) {
                    if (g_CDC_TransTo == CDC_PATH_SYS) {
                        tud_cdc_write_char(s[i]);
                    }
                    putchar(static_cast<unsigned char>(s[i]));
                }
                if (g_CDC_TransTo == CDC_PATH_SYS) {
                    tud_cdc_write_flush();
                }
                *currentCall.pRet = len;
                break;
            }

            case LL_SWI_PUT_CH: {
                putchar(static_cast<int>(currentCall.para0 & 0xFFu));
                if (g_CDC_TransTo == CDC_PATH_SYS) {
                    tud_cdc_write_char(static_cast<char>(currentCall.para0 & 0xFFu));
                    tud_cdc_write_flush();
                }
                *currentCall.pRet = 0u;
                break;
            }

            case LL_SWI_SERIAL_RX_COUNT:
                *currentCall.pRet = tud_cdc_available();
                INFO("get cnt:%lu\n", static_cast<unsigned long>(*currentCall.pRet));
                break;

            case LL_SWI_SERIAL_GETCH:
                *currentCall.pRet = static_cast<uint32_t>(tud_cdc_read_char());
                break;

            case LL_SWI_SET_KEY_REPORT:
                vm_key_input_enable = (currentCall.para0 != 0u);
                break;

            case LL_SWI_SET_SERIALPORT:
                vm_serial_enable = (currentCall.para0 != 0u);
                break;

            case LL_SWI_DISPLAY_SET_INDICATION:
                Display::setIndicate(static_cast<int>(currentCall.para0), static_cast<int>(currentCall.para1));
                break;

            case LL_SWI_DISPLAY_FLUSH: {
                if (!vmMgr_checkUserRangeValid(currentCall.sp, sizeof(uint32_t), PERM_R)) {
                    *currentCall.pRet = static_cast<uint32_t>(-1);
                    break;
                }
                uint32_t y1_val = 0u;
                memcpy(&y1_val, reinterpret_cast<const void *>(currentCall.sp), sizeof(y1_val));

                uint32_t x0 = currentCall.para1;
                uint32_t y0 = currentCall.para2;
                uint32_t x1 = currentCall.para3;
                uint32_t y1 = y1_val;

                if ((x0 > x1) || (y0 > y1) || (x1 >= 256u) || (y1 >= 127u)) {
                    *currentCall.pRet = static_cast<uint32_t>(-1);
                    break;
                }

                uint32_t bufSize = (x1 - x0 + 1u) * (y1 - y0 + 1u);
                if (!vmMgr_checkUserRangeValid(currentCall.para0, bufSize, PERM_R)) {
                    *currentCall.pRet = static_cast<uint32_t>(-1);
                    break;
                }

                Display::flushArea(x0, y0, x1, y1, reinterpret_cast<uint8_t *>(currentCall.para0), true);
                *currentCall.pRet = 0u;
                break;
            }

            case LL_SWI_DISPLAY_FLUSH_4BPP: {
                if (!vmMgr_checkUserRangeValid(currentCall.sp, sizeof(uint32_t), PERM_R)) {
                    *currentCall.pRet = static_cast<uint32_t>(-1);
                    break;
                }
                uint32_t y1_val = 0u;
                memcpy(&y1_val, reinterpret_cast<const void *>(currentCall.sp), sizeof(y1_val));

                uint32_t x0 = currentCall.para1;
                uint32_t y0 = currentCall.para2;
                uint32_t x1 = currentCall.para3;
                uint32_t y1 = y1_val;

                if ((x0 > x1) || (y0 > y1) || (x1 >= 256u) || (y1 >= 127u)) {
                    *currentCall.pRet = static_cast<uint32_t>(-1);
                    break;
                }

                uint32_t row_off = y0 * 128u;
                uint32_t row_bytes = (y1 - y0 + 1u) * 128u;
                if ((currentCall.para0 > UINT32_MAX - row_off) ||
                    !vmMgr_checkUserRangeValid(currentCall.para0 + row_off, row_bytes, PERM_R)) {
                    *currentCall.pRet = static_cast<uint32_t>(-1);
                    break;
                }

                Display::flushArea4bpp(x0, y0, x1, y1, reinterpret_cast<const uint8_t *>(currentCall.para0), true);
                *currentCall.pRet = 0u;
                break;
            }

            case LL_SWI_DISPLAY_SET_CONTRAST: {
                extern uint32_t g_lcd_contrast;
                g_lcd_contrast = currentCall.para0 & 0x7Fu;
                Display::setContrast(static_cast<uint8_t>(g_lcd_contrast));
                *currentCall.pRet = 0u;
                break;
            }

            case LL_SWI_CLKCTL_GET_DIV: {
                if (!vmMgr_checkUserRangeValid(currentCall.para0, 3u * sizeof(uint32_t), PERM_W)) {
                    *currentCall.pRet = static_cast<uint32_t>(-1);
                    break;
                }
                uint32_t divs[3] = {0u, 0u, 0u};
                Clk::getCoreFreqDIV(&divs[0], &divs[1], &divs[2]);
                memcpy(reinterpret_cast<void *>(currentCall.para0), divs, sizeof(divs));
                *currentCall.pRet = 0u;
                break;
            }

            case LL_SWI_CLKCTL_SET_DIV: {
                uint32_t CPU_DIV = currentCall.para0;
                uint32_t CPU_FRAC = currentCall.para1;
                uint32_t HCLK_DIV = currentCall.para2;
                if ((CPU_DIV < 1u) || (CPU_DIV > 1023u) ||
                    (CPU_FRAC < 18u) || (CPU_FRAC > 35u) ||
                    (HCLK_DIV < 1u) || (HCLK_DIV > 31u)) {
                    *currentCall.pRet = static_cast<uint32_t>(-1);
                    break;
                }
                Clk::setHCLKDivider(HCLK_DIV);
                Clk::setCPUDivider(CPU_DIV);
                Clk::setCPUFracDivider(CPU_FRAC);
                *currentCall.pRet = 0u;
                break;
            }

            case LL_SWI_FLASH_PAGE_READ: { // start page, pages, buf
                int ret = 0;
                uint32_t spage = currentCall.para0;
                uint32_t pages = currentCall.para1;
                uint8_t *buffer = reinterpret_cast<uint8_t *>(currentCall.para2);
                if (pages == 0u) {
                    *currentCall.pRet = 0u;
                    break;
                }

                const uint32_t total_pages = static_cast<uint32_t>(Ftl::getSectorCount());
                if ((pages > UINT32_MAX / 2048u) ||
                    !flash_data_range_valid(spage, pages, FLASH_FTL_DATA_SECTOR, total_pages) ||
                    !vmMgr_checkUserRangeValid(currentCall.para2, pages * 2048u, PERM_W)) {
                    *currentCall.pRet = static_cast<uint32_t>(-1);
                    break;
                }

                LLAPI_INFO("VM Read:%lu, pages:%lu, buf:%08lx\n",
                           static_cast<unsigned long>(currentCall.para0),
                           static_cast<unsigned long>(currentCall.para1),
                           static_cast<unsigned long>(currentCall.para2));
                while (pages > 0u) {
                    ret = Ftl::readSector(FLASH_FTL_DATA_SECTOR + spage, 1u, reinterpret_cast<uint8_t *>(data_page_buffer));
                    if (ret != 0) {
                        INFO("LL_SWI_FLASH_PAGE_READ FAIL:%d\n", ret);
                        break;
                    }
                    memcpy(buffer, data_page_buffer, 2048u);
                    buffer += 2048u;
                    spage++;
                    pages--;
                }
                *currentCall.pRet = static_cast<uint32_t>(ret);
                break;
            }

            case LL_SWI_FLASH_PAGE_WRITE: { // start page, pages, buf
                int ret = 0;
                uint32_t spage = currentCall.para0;
                uint32_t pages = currentCall.para1;
                const uint8_t *buffer = reinterpret_cast<const uint8_t *>(currentCall.para2);
                if (pages == 0u) {
                    *currentCall.pRet = 0u;
                    break;
                }

                const uint32_t total_pages = static_cast<uint32_t>(Ftl::getSectorCount());
                if ((pages > UINT32_MAX / 2048u) ||
                    !flash_data_range_valid(spage, pages, FLASH_FTL_DATA_SECTOR, total_pages) ||
                    !vmMgr_checkUserRangeValid(currentCall.para2, pages * 2048u, PERM_R)) {
                    *currentCall.pRet = static_cast<uint32_t>(-1);
                    break;
                }

                LLAPI_INFO("VM Write:%lu, pages:%lu, buf:%08lx\n",
                           static_cast<unsigned long>(currentCall.para0),
                           static_cast<unsigned long>(currentCall.para1),
                           static_cast<unsigned long>(currentCall.para2));
                while (pages > 0u) {
                    memcpy(data_page_buffer, buffer, 2048u);
                    ret = Ftl::writeSector(FLASH_FTL_DATA_SECTOR + spage, 1u, reinterpret_cast<uint8_t *>(data_page_buffer));
                    if (ret != 0) {
                        INFO("LL_SWI_FLASH_PAGE_WRITE FAIL:%d\n", ret);
                        break;
                    }
                    buffer += 2048u;
                    spage++;
                    pages--;
                }
                *currentCall.pRet = static_cast<uint32_t>(ret);
                break;
            }

            case LL_SWI_FLASH_PAGE_TRIM: {
                const uint32_t total_pages = static_cast<uint32_t>(Ftl::getSectorCount());
                int ret = -1;
                if (flash_data_range_valid(currentCall.para0, 1u,
                                           FLASH_FTL_DATA_SECTOR, total_pages)) {
                    ret = Ftl::trimSector(FLASH_FTL_DATA_SECTOR + currentCall.para0);
                }
                *currentCall.pRet = static_cast<uint32_t>(ret);
                break;
            }

            case LL_SWI_FLASH_PAGE_NUM: {
                const int total_pages = Ftl::getSectorCount();
                *currentCall.pRet = total_pages > FLASH_FTL_DATA_SECTOR
                                        ? static_cast<uint32_t>(total_pages - FLASH_FTL_DATA_SECTOR)
                                        : 0u;
                break;
            }

            case LL_SWI_FLASH_PAGE_SIZE_B:
                *currentCall.pRet = static_cast<uint32_t>(Ftl::getSectorSize());
                break;

            case LL_SWI_FLASH_SYNC:
                *currentCall.pRet = static_cast<uint32_t>(Ftl::sync());
                break;

            case LL_SWI_CHARGE_ENABLE: {
#if CONFIG_ENABLE_USB_CHARGING
                Power::chargeEnable(currentCall.para0 != 0u);
                *currentCall.pRet = 0u;
#else
                Power::chargeEnable(false);
                *currentCall.pRet = (currentCall.para0 != 0u) ? static_cast<uint32_t>(-1) : 0u;
#endif
                break;
            }

            case LL_SWI_SLOW_DOWN_ENABLE: {
                int mode = static_cast<int>(currentCall.para0);
                Clk::slowEnable(mode);
                Power::setMode(mode);
                if (pMainThread != nullptr) {
                    xTaskNotifyGive(pMainThread);
                }
                *currentCall.pRet = 0u;
                break;
            }

            case LL_SWI_PWR_SPEED:
                *currentCall.pRet = Board::getPWRSpeed();
                break;

            case LL_SWI_SLOW_DOWN_MINFRAC:
                Clk::setSlowMinFrac(static_cast<uint8_t>(currentCall.para0));
                *currentCall.pRet = 0u;
                break;

            case LL_SWI_PWR_POWEROFF:
                *currentCall.pRet = Power::powerOff() ? 0u : UINT32_MAX;
                break;

            case LL_SWI_PWR_HIBERNATE:
                Power::enterStandby();
                *currentCall.pRet = 0u;
                break;

            case LL_SWI_PWR_RESET:
                // Guest-initiated reboot: FTL sync, RTC wake-policy cleanup,
                // then IRQs masked for the reset (fault/early resets keep the
                // default user=false path via portBoardReset).
                Board::reset(true);
                break;

            case LL_SWI_PWR_RESET_BL:
                reg::RTC_PERSISTENT3::wr(0x464C424Cu);
                portBoardReset();
                break;

            case LL_SWI_HID_STATUS:
                hid_bridge_set_sys_active(true);
                *currentCall.pRet = hid_bridge_status();
                break;

            case LL_SWI_HID_RX: {
                if (!vmMgr_checkUserRangeValid(currentCall.para0, 64u, PERM_W)) {
                    *currentCall.pRet = 0u;
                    break;
                }
                hid_bridge_set_sys_active(true);
                uint8_t tmp[64];
                if (hid_bridge_rx_pop(tmp)) {
                    memcpy(reinterpret_cast<void *>(currentCall.para0), tmp, 64u);
                    *currentCall.pRet = 1u;
                } else {
                    *currentCall.pRet = 0u;
                }
                break;
            }

            case LL_SWI_HID_TX: {
                if (!vmMgr_checkUserRangeValid(currentCall.para0, 64u, PERM_R)) {
                    *currentCall.pRet = 0u;
                    break;
                }
                uint8_t tmp[64];
                memcpy(tmp, reinterpret_cast<const void *>(currentCall.para0), 64u);
                *currentCall.pRet = hid_bridge_tx_send(tmp) ? 1u : 0u;
                break;
            }

            case LL_SWI_MEM_PHY_INFO: {
                if (!vmMgr_checkUserRangeValid(currentCall.para0, sizeof(uint32_t), PERM_W) ||
                    !vmMgr_checkUserRangeValid(currentCall.para1, sizeof(uint32_t), PERM_W)) {
                    *currentCall.pRet = static_cast<uint32_t>(-1);
                    break;
                }
                uint32_t free_bytes = 0u;
                uint32_t total_bytes = 0u;
                zram_info(&free_bytes, &total_bytes);
                memcpy(reinterpret_cast<void *>(currentCall.para0), &free_bytes, sizeof(free_bytes));
                memcpy(reinterpret_cast<void *>(currentCall.para1), &total_bytes, sizeof(total_bytes));
#if VMRAM_USE_FTL
                *currentCall.pRet = static_cast<uint32_t>(ZRAM_COMPRESSED_SIZE);
#else
                *currentCall.pRet = static_cast<uint32_t>(VM_RAM_SIZE_NONE_FTL);
#endif
                break;
            }

            case LL_FAST_SWI_PCM_BUFFER_PLAY: {
                if (!vmMgr_checkUserRangeValid(currentCall.para0, 16384u, PERM_R)) {
                    *currentCall.pRet = static_cast<uint32_t>(-1);
                    break;
                }
#ifdef ENABLE_AUIDIOOUT
                pcm_buffer_load(reinterpret_cast<void *>(currentCall.para0));
#endif
                *currentCall.pRet = 0u;
                break;
            }

            default: {
                taskENTER_CRITICAL();
                if (vm_save_context_locked()) {
                    vm_jump_svc();
                }
                taskEXIT_CRITICAL();
                break;
            }
            }

            if (currentCall.task != nullptr) {
                vTaskResume(currentCall.task);
            }
            taskENTER_CRITICAL();
            g_llapi_fin = true;
            taskEXIT_CRITICAL();
        }
    }
}

void LLAPI_Task() {
    LLAPI_Task_thumb_entry();
}

// Fast in-place SVC handler for hot VM scheduling/IRQ primitives.
// Runs in SVC mode with hardware IRQs masked, so any user VM memory access
// is strictly guarded by mmu_is_user_range_mapped(); non-resident or RO pages
// return false and fall back cleanly to LLAPI_Task (SYS mode, page-fault safe).
extern "C" bool __attribute__((target("arm"))) llapi_try_fast_swi_in_svc(uint32_t SWINum, uint32_t *pRegFrame) {
    if (SWINum == LL_SWI_ENABLE_IRQ) {
        vm_enable_irq = (pRegFrame[2] != 0u);
        return true;
    }

    if ((vm_sys == nullptr) || (xTaskGetCurrentTaskHandle() != vm_sys)) {
        return false;
    }

    if (SWINum == LL_SWI_GET_CONTEXT) {
        uint32_t addr = pRegFrame[2];
        if (((addr & 3u) != 0u) ||
            !vmMgr_checkUserRangeValid(addr, kVmContextWords * sizeof(uint32_t), PERM_W) ||
            !mmu_is_user_range_mapped(addr, kVmContextWords * sizeof(uint32_t), true)) {
            return false;
        }
        if (context_ptr < kVmContextWords) {
            pRegFrame[2] = static_cast<uint32_t>(-1);
            return true;
        }
        context_ptr = context_ptr - kVmContextWords;
        memcpy(reinterpret_cast<void *>(addr),
               const_cast<const void *>(static_cast<const volatile void *>(&vm_saved_context[context_ptr])),
               kVmContextWords * sizeof(uint32_t));
        pRegFrame[2] = 0u;
        return true;
    }

    if ((SWINum == LL_SWI_RESTORE_CONTEXT) || (SWINum == LL_SWI_SET_CONTEXT)) {
        uint32_t addr = pRegFrame[2];
        uint32_t en_irq = pRegFrame[3];
        if (((addr & 3u) != 0u) ||
            !vmMgr_checkUserRangeValid(addr, kVmContextWords * sizeof(uint32_t), PERM_R) ||
            !mmu_is_user_range_mapped(addr, kVmContextWords * sizeof(uint32_t), false)) {
            return false;
        }
        memcpy(&pRegFrame[1], reinterpret_cast<const void *>(addr), kVmContextWords * sizeof(uint32_t));
        // Enforce User mode (0x10) and preserve only N,Z,C,V and T bits.
        pRegFrame[1] = (pRegFrame[1] & 0xF0000020u) | 0x10u;
        isSaved = false;
        vm_enable_irq = (en_irq != 0u);
        if (SWINum == LL_SWI_RESTORE_CONTEXT) {
            vm_in_exception = false;
            curExp = 0u;
        }
        return true;
    }

    if ((SWINum == 0u) || ((SWINum >> 8) == 0xACu)) {
        if ((vm_svc_vector_address == 0u) ||
            ((context_ptr + kVmContextWords) > kVmSavedContextWords)) {
            return false;
        }
        memcpy(const_cast<uint32_t *>(&vm_saved_context[context_ptr]),
               &pRegFrame[1], kVmContextWords * sizeof(uint32_t));
        context_ptr = context_ptr + kVmContextWords;
        isSaved = true;
        curExp = EXCEPTION_SWI;
        vm_in_exception = true;
        pRegFrame[1] = 0x10u;
        pRegFrame[15] = vm_svc_stack_address;
        pRegFrame[17] = vm_svc_vector_address;
        return true;
    }

    return false;
}
