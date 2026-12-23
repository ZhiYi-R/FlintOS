/**
 * @file Ports/hp39gii/bootloader/Src/start.cpp
 * @brief Bootloader startup and initialization
 */


#include <stdio.h>

#include "reg_model.hpp"

#include "SystemConfig.h"

#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"
#include "timers.h"

#include "tusb.h"
#include "usbd.h"

#include "FTL_up.hpp"
#include "stmp_clkctrl.hpp"
#include "stmp_board.hpp"
#include "stmp_lradc.hpp"
#include "stmp_power.hpp"
#include "stmp_gpio.hpp"
#include "display_up.hpp"
#include "stmp_lcdif.hpp"
#include "keyboard_up.h"
#include "llapi.h"
#include "llapi_code.h"
#include "hid_bridge.hpp"
#include "mtd_up.hpp"
#include "stmp_rtc.hpp"
#include "vmMgr.h"

#include "debug.h"

#ifndef CONFIG_ENABLE_USB_CHARGING
#define CONFIG_ENABLE_USB_CHARGING 0
#endif

#include "stmp37xxNandConf.h"
#include "stmp_NandControlBlock.h"

#include "reg_model.hpp"

#include "logo.h"
#include "boot/core/boot_manager.h"
#include "boot/services/services.h"

// C entry points referenced by boot_manager.S, FreeRTOS, vectors_asm.S/vectors.cpp, and drivers.
extern "C" {
void _startup();
void vApplicationIdleHook(void);
void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName);
void vApplicationMallocFailedHook(void);
void vApplicationGetTimerTaskMemory(StaticTask_t **ppxTimerTaskTCBBuffer,
                                    StackType_t **ppxTimerTaskStackBuffer,
                                    uint32_t *pulTimerTaskStackSize);
void waitIRQ(int r);
void VM_Unconscious(TaskHandle_t task, const char *res, uint32_t address);
void parseCDCCommand(char *cmd);
void MscNotifyMediaChanged(void);
int capt_ON_Key(int ck, int cp);
}

TaskHandle_t pDispTask = NULL;
TaskHandle_t pStatusPrintTask = NULL;
TaskHandle_t pSysTask = NULL;
TaskHandle_t pLLAPITask = NULL;
TaskHandle_t pKevSvcTask = NULL;
TaskHandle_t pUSBLOGTask = NULL;
TaskHandle_t pLLIRQTask = NULL;
TaskHandle_t pLLIOTask = NULL;
TaskHandle_t pBattmon = NULL;
TaskHandle_t pMainThread = NULL;

extern uint32_t g_mtd_write_cnt;
extern uint32_t g_mtd_read_cnt;
extern uint32_t g_mtd_erase_cnt;
extern uint32_t g_mtd_ecc_cnt;
extern uint32_t g_mtd_ecc_fatal_cnt;

uint32_t CurMount = 0;
uint32_t g_FTL_status = 10;
bool g_sysfault_auto_reboot = true;
uint32_t g_MSC_Configuration = MSC_CONF_OSLOADER_EDB;

enum : UBaseType_t {
    // Guest VM task and periodic background services share priority 2 so
    // time-slicing still runs battery/log updates while FlintOS.sys is active.
    PRIORITY_SYSTEM = 2,
    PRIORITY_BACKGROUND = 2,
    // Virtual IRQ delivery sits between System and LLAPI.
    PRIORITY_LLIRQ = 3,
    // Tasks that may dereference guest VM addresses MUST stay strictly below
    // PRIORITY_VM so Data/Prefetch Aborts immediately preempt into vVMMgrSvc.
    PRIORITY_LLAPI = 4,
    PRIORITY_DISPLAY_RUN = 4,
    // Input/hotkey monitoring stays responsive above LLAPI/System.
    PRIORITY_INPUT = 5,
    // VM page-fault server and USB stack stay above all VM-touching tasks and
    // below the storage drivers they call.
    PRIORITY_VM = 6,
    PRIORITY_USB = 6,
    PRIORITY_FTL = 7,
    PRIORITY_MTD = 8,
    // Boot splash runs on physical RAM only before handing off to FlintOS.sys.
    PRIORITY_DISPLAY_BOOT = configMAX_PRIORITIES - 1
};

extern uint32_t volatile g_latest_key_status;
volatile uint32_t g_vm_status = VM_STATUS_SUSPEND;
bool vm_needto_reset = false;

/// char pcWriteBuffer[4096 + 1024];
uint32_t HCLK_Freq;

extern uint32_t g_page_vram_fault_cnt;
extern uint32_t g_page_vrom_fault_cnt;
extern uint32_t g_page_vrom_soft_fault_cnt;

volatile int32_t g_core_temp = 0;
volatile uint32_t g_batt_volt = 0u;
volatile uint32_t g_core_cur_freq_mhz = 1u;

static void update_cpu_freq() {
    uint32_t cpu_frac = reg::CLKCTRL_FRAC::B().CPUFRAC;
    uint32_t div_cpu = reg::CLKCTRL_CPU::B().DIV_CPU;
    uint32_t hbus_div = reg::CLKCTRL_HBUS::B().DIV;
    if ((cpu_frac >= 18u) && (div_cpu >= 1u) && (hbus_div >= 1u)) {
        uint32_t cpu_mhz = (480u * 18u) / (cpu_frac * div_cpu);
        g_core_cur_freq_mhz = cpu_mhz;
        HCLK_Freq = (cpu_mhz / hbus_div) * 1000000u;
    }
}

// Pure-integer IEEE-754 binary32 encoder for positive ratio num/den (avoids linking soft-float).
static uint32_t u32_ratio_to_f32_bits(uint32_t num, uint32_t den) {
    if ((num == 0u) || (den == 0u)) {
        return 0u;
    }
    uint64_t n = static_cast<uint64_t>(num);
    uint64_t d = static_cast<uint64_t>(den);
    int32_t exp = 127;
    while (n < d) {
        n <<= 1;
        exp--;
    }
    while (n >= (d << 1)) {
        d <<= 1;
        exp++;
    }
    if (exp <= 0) {
        return 0u;
    }
    if (exp >= 255) {
        return 0x7F800000u;
    }
    uint32_t mant = static_cast<uint32_t>(((n << 23) + (d >> 1)) / d);
    if (mant >= (1u << 24)) {
        mant >>= 1;
        exp++;
    }
    return ((static_cast<uint32_t>(exp) & 0xFFu) << 23) | (mant & 0x7FFFFFu);
}

uint32_t mem_cr_bits = 0u;
uint32_t g_mem_comp_rate[16];
uint32_t g_mem_comp_rate_ptr = 0u;

void __attribute__((target("thumb"))) printTaskList() {
    update_cpu_freq();

    printf("Free PhyMem:   %u Bytes\n", static_cast<unsigned int>(xPortGetFreeHeapSize()));

    printf("=================OS Loader Info==================\r\n");
    printf("VRAM PageFault:   %lu \n", static_cast<unsigned long>(g_page_vram_fault_cnt));
    printf("VROM PageFault:   %lu \n", static_cast<unsigned long>(g_page_vrom_fault_cnt));
    printf("VROM SoftFault:   %lu \n", static_cast<unsigned long>(g_page_vrom_soft_fault_cnt));
    printf("HCLK Freq:%lu MHz\n", static_cast<unsigned long>(HCLK_Freq / 1000000u));
    printf("CPU Freq:%lu MHz\n", static_cast<unsigned long>(g_core_cur_freq_mhz));
    printf("Flash IO_Writes:%lu\n", static_cast<unsigned long>(g_mtd_write_cnt));
    printf("Flash IO_Reads:%lu\n", static_cast<unsigned long>(g_mtd_read_cnt));
    printf("Flash IO_Erases:%lu\n", static_cast<unsigned long>(g_mtd_erase_cnt));
    printf("Flash ECC Count:%lu\n", static_cast<unsigned long>(g_mtd_ecc_cnt));
    printf("Flash ECC FATAL:%lu\n", static_cast<unsigned long>(g_mtd_ecc_fatal_cnt));
    uint32_t bo_d = 0u, bo_io = 0u, bo_a = 0u, bo_b = 0u;
    Power::getBrownoutCounts(&bo_d, &bo_io, &bo_a, &bo_b);
    printf("PWR Prof:%u VDDD:%lu mV Floor:%lu BO(D/I/A/B):%lu/%lu/%lu/%lu\n",
           static_cast<unsigned int>(Power::getProfile()),
           static_cast<unsigned long>(Power::getVdddTargetMv()),
           static_cast<unsigned long>(Clk::getEffectiveFloor()),
           static_cast<unsigned long>(bo_d), static_cast<unsigned long>(bo_io),
           static_cast<unsigned long>(bo_a), static_cast<unsigned long>(bo_b));
    printf("Batt Charge:%u\n", static_cast<unsigned int>(reg::POWER_STS::B().CHRGSTS));
    printf("PWD_BATTCHRG:%u\n", static_cast<unsigned int>(reg::POWER_CHARGE::B().PWD_BATTCHRG));
    printf("RTC:%lu\n", static_cast<unsigned long>(rtc_get_seconds()));

    uint32_t sum = 0u;
    for (int i = 0; i < 16; i++) {
        sum += g_mem_comp_rate[i];
    }
    mem_cr_bits = u32_ratio_to_f32_bits(sum, 1600u);

    uint32_t cr_pct = sum / 16u;
    printf("Memory Compression Rate:%lu.%02lu\n",
           static_cast<unsigned long>(cr_pct / 100u),
           static_cast<unsigned long>(cr_pct % 100u));
    printf("=============================================\r\n\n");
}

static void getKey(uint32_t *key, uint32_t *press) {
    {
        *key = g_latest_key_status & 0xFFFF;
        *press = g_latest_key_status >> 16;
    }
}

static uint32_t waitAnyKey() {
    uint32_t key = 0;
    uint32_t lkey = 0;

    key = g_latest_key_status & 0xFFFF;
    lkey = key;
    do {
        vTaskDelay(pdMS_TO_TICKS(30));
        key = g_latest_key_status & 0xFFFF;
    } while (key == lkey);
    return key;
}

extern bool g_vm_inited;
uint32_t *bootAddr;
uint32_t *atagsAddr;
bool isInterrupted = false;
void __attribute__((target("arm"))) System(void *par) {
    bootAddr = (uint32_t *)VM_ROM_BASE;

    // vTaskDelay(pdMS_TO_TICKS(5000));
    INFO("Booting...\n");
    // Display::clean();

    // Display::fillBox(32, 32, 224, 64, 128);
    Display::flushArea(FLINTOS_LOGO_X0, FLINTOS_LOGO_Y0, FLINTOS_LOGO_X1, FLINTOS_LOGO_Y1, const_cast<uint8_t *>(logo), false);
    // Display::putStr(64, 42, "System Booting...", 255, 128, 16);

    for (int i = 90; i <= 120; ++i)
        Display::fillBox(i - 2, 84, i, 92, 72);

    // Display::putStr(64, 16 * 2, "System Booting...", 255, 32, 16);
    // Display::putStr(64, 16 * 3, "Waiting for Flash GC...", 255, 32, 16);

    vTaskDelay(pdMS_TO_TICKS(100));
    uint32_t k;
    uint32_t kp;
    getKey(&k, &kp);
    if ((k == KEY_F2) && kp) {
        Clk::slowEnable(false);
        Power::setMode(0);
        tud_disconnect();

        Display::fillBox(FLINTOS_LOGO_X0, FLINTOS_LOGO_Y0, FLINTOS_LOGO_X1, FLINTOS_LOGO_Y1, 255);
        Display::fillBox(32, 32, 224, 64, 128);
        Display::putStr(80, 42, "USB MSC Mode", 255, 128, 16);
        Display::putStr(42, 8, "Press [Views] to exit", 128, 255, 16);

        vTaskDelay(pdMS_TO_TICKS(1000));
        g_MSC_Configuration = MSC_CONF_SYS_DATA;
        MscNotifyMediaChanged();
        vTaskDelay(pdMS_TO_TICKS(20));
        tud_connect();

        while (1) {
            vTaskDelay(pdMS_TO_TICKS(200));
            getKey(&k, &kp);
            if ((k == KEY_VIEWS) && kp) {
                Ftl::sync();

                tud_disconnect();

                Display::fillBox(42, 8, 210, 24, 255);
                Display::fillBox(32, 24, 224, 64, 255);
                Display::flushArea(FLINTOS_LOGO_X0, FLINTOS_LOGO_Y0, FLINTOS_LOGO_X1, FLINTOS_LOGO_Y1, const_cast<uint8_t *>(logo), false);
                // Display::putStr(64, 42, "System Booting...", 255, 128, 16);

                vTaskDelay(pdMS_TO_TICKS(1000));
                g_MSC_Configuration = MSC_CONF_OSLOADER_EDB;
                MscNotifyMediaChanged();
                vTaskDelay(pdMS_TO_TICKS(20));
                tud_connect();
                break;
            }
        }
    }

    for (int i = 120; i <= 150; ++i)
        Display::fillBox(i - 2, 84, i, 92, 72);

    const bool stay_in_bl = (reg::RTC_PERSISTENT3::rd() == 0x464C424Cu);
    if (stay_in_bl) {
        reg::RTC_PERSISTENT3::wr(0u);
    }

    if (((*bootAddr != 0xEF5AE0EF) || (*(bootAddr + 1) != 0xFECDAFDE)) ||
        (isInterrupted = (stay_in_bl || Keyboard::isKeyDown(KEY_F3)))) {
        hid_bridge_set_sys_active(false);
        Clk::slowEnable(false);
        Power::setMode(0);
        // Display::clean();
        // Display::putStr(0, 16 * 0, "========[Exist OS Loader]======", 0, 255, 16);
        // Display::putStr(0, 16 * 1, "Could not find the System!", 0, 255, 16);

        Display::fillBox(FLINTOS_LOGO_X0, FLINTOS_LOGO_Y0, FLINTOS_LOGO_X1, FLINTOS_LOGO_Y1, 255);
        Display::fillBox(32, 32, 224, 64, 128);
        Display::fillBox(48, 80, 208, 96, 255);
        Display::putStr(54, 42, (char *)((int)isInterrupted ? " Boot  Interrupted  " : "No System Installed "), 255, 128, 16);

        // Display::fillBox(0, 0, 255, 126, 255);

        // Display::fillBox(103, 16, 153, 66, 32);

        // Display::fillBox(128, 16, 153, 41, 128);

        for (int i = 16; i >= 0; --i) {
            Display::fillBox(115, 76, 141, 128, 255);
            Display::fillBox(123, 112 + i, 132, 128 + i, 128);
            Display::fillBox(120, 76 + i, 136, 80 + i, 192);
            Display::fillBox(115, 80 + i, 141, 112 + i, 0);
            vTaskDelay(pdMS_TO_TICKS(4 * (16 - i)));
        }

        g_vm_status = VM_STATUS_SUSPEND;
        vTaskSuspend(NULL);
    }

    for (int i = 150; i <= 180; ++i)
        Display::fillBox(i - 2, 84, i, 92, 72);

    Clk::setCPUDivider(CPU_DIVIDE_NORMAL);
    bootAddr += 4;
    atagsAddr = (uint32_t *)(VM_ROM_BASE + (4234 - 1984) * 2048);
    // 1984 is the System page in options of Updater
    //atagsAddr = (uint32_t *)(VM_ROM_BASE + 3000 * 2048);

    g_vm_status = VM_STATUS_RUNNING;

    for (int i = 180; i <= 202; ++i)
        Display::fillBox(i - 2, 84, i, 92, 72);

    vTaskPrioritySet(pDispTask, PRIORITY_DISPLAY_RUN);

    __asm volatile("mrs r1,cpsr_all");
    __asm volatile("bic r1,r1,#0x1f");
    __asm volatile("orr r1,r1,#0x10");
    __asm volatile("msr cpsr_all,r1");

    __asm volatile("mov r13,#0x02000000");
    __asm volatile("add r13,#0x00040000"); // VM_RAM_BASE + 256KB - 4
    __asm volatile("sub r13,#0x00000040"); // VM_RAM_BASE + 256KB - 0x40

    __asm volatile("mov r0,#0");

    __asm volatile("mov r1,#0x02300000"); // machine type id
    __asm volatile("add r1,#0x00023000");

    __asm volatile("ldr r2,=atagsAddr"); // atags/dtb pointer
    __asm volatile("ldr r2,[r2]");

    __asm volatile("ldr r4,=bootAddr");
    __asm volatile("ldr r4,[r4]");
    __asm volatile("mov pc,r4");

    while (1)
        ;
}

bool VMsavedIrq;
void VMSuspend() {
    if (g_vm_status == VM_STATUS_SUSPEND) {
        return;
    }
    if (pSysTask && pLLAPITask && pLLIRQTask) {

        vTaskSuspend(pLLIRQTask);
        vTaskSuspend(pLLAPITask);
        vTaskSuspend(pSysTask);
        VMsavedIrq = LLIRQ_enable(false);
        LLIRQ_ClearIRQs();

        g_vm_status = VM_STATUS_SUSPEND;
        // vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

void VMResume() {
    if (g_vm_status == VM_STATUS_RUNNING) {
        return;
    }
    if (pSysTask && pLLAPITask && pLLIRQTask) {
        LLIRQ_ClearIRQs();
        LLIRQ_enable(VMsavedIrq);
        vTaskResume(pLLIRQTask);
        vTaskResume(pLLAPITask);
        vTaskResume(pSysTask);

        g_vm_status = VM_STATUS_RUNNING;
    }
}

void VM_Unconscious(TaskHandle_t task, const char *res, uint32_t address) {
    char buf[32];

    // if ((task == pSysTask) && g_sysfault_auto_reboot)
    {

        vTaskSuspend(pLLIRQTask);
        vTaskSuspend(pLLAPITask);
        LLIRQ_enable(false);

        uint32_t *pRegFrame = NULL;
        if (task != NULL) {
            pRegFrame = (uint32_t *)(((uint32_t *)task)[1]);
            pRegFrame -= 16;
        }

        Power::requestWakeFromStandby();
        if (Display::isSleeping()) {
            Display::setSleep(false, true);
        }

        Display::clean();
        Display::fillBox(4, 4, 252, 20, 0);
        Display::putStr(16, 5, "System Panic! ", 255, 0, 16);
        Display::fillBox(8, 24, 248, 120, 208);

        if (res != NULL && res[0]) {
            snprintf(buf, sizeof(buf), "%s ", res);
            Display::putStr(240 - 8 * strlen(buf), 5, buf, 208, 0, 16);
        }

        Display::putStr(24, 16 * 2 - 8, "[ON+F5] > Maintenance Menu", 96, 208, 16);
        /*
                for(i = 0; i < 4; i++){
                    memset(buf, 0, sizeof(buf));
                    sprintf(buf, "%08lx %08lx ", pRegFrame[12 + i], pRegFrame[i]);
                    Display::putStr(56, 16 * (i + 2), buf, 0, 208, 16);
                }
                memset(buf, 0, sizeof(buf));
                sprintf(buf, "%08lx %08lx ", pRegFrame[-1], address);
                Display::putStr(56, 96, buf, 0, 208, 16);
        */

        if (pRegFrame != NULL) {
            memset(buf, 0, sizeof(buf));
            sprintf(buf, "R12:%08lx  R0:%08lx ", pRegFrame[12], pRegFrame[0]);
            Display::putStr(24, 16 * 3 - 8, buf, 0, 208, 16);

            memset(buf, 0, sizeof(buf));
            sprintf(buf, "R13:%08lx  R1:%08lx ", pRegFrame[13], pRegFrame[1]);
            Display::putStr(24, 16 * 4 - 8, buf, 0, 208, 16);

            memset(buf, 0, sizeof(buf));
            sprintf(buf, "R14:%08lx  R2:%08lx ", pRegFrame[14], pRegFrame[2]);
            Display::putStr(24, 16 * 5 - 8, buf, 0, 208, 16);

            memset(buf, 0, sizeof(buf));
            sprintf(buf, "R15:%08lx  R3:%08lx ", pRegFrame[15], pRegFrame[3]);
            Display::putStr(24, 16 * 6 - 8, buf, 0, 208, 16);

            memset(buf, 0, sizeof(buf));
            sprintf(buf, "CPSR:%08lx FAR:%08lx ", pRegFrame[-1], address);
            Display::putStr(24, 16 * 7 - 8, buf, 0, 208, 16);
        } else {
            memset(buf, 0, sizeof(buf));
            sprintf(buf, "FAR:%08lx ", address);
            Display::putStr(24, 16 * 3 - 8, buf, 0, 208, 16);
        }

        g_vm_status = VM_STATUS_UNCONSCIOUS;

        // portBoardReset();
    }
}

unsigned char blockChksum(char *block, unsigned int blockSize) {
    unsigned char sum = 0x5A;
    for (unsigned int i = 0; i < blockSize; i++) {
        sum += block[i];
    }
    return sum;
}

#define CDC_BINMODE_BUFSIZE 32768
bool transBinMode = false;
char *binBuf = NULL;
uint32_t cdcBlockCnt;
// Defined extern "C" in msc_disk.cpp / stmp37xxNandConf.cpp; declare them with C
// linkage here so this C++ caller resolves the unmangled symbols.
extern "C" void MscSetCmd(const char *cmd);
extern "C" void mkSTMPNandStructure(uint32_t OLStartBlock, uint32_t OLPages);

static StaticTimer_t s_edb_reboot_timer_buf;
static TimerHandle_t s_edb_reboot_timer = nullptr;
static StaticTimer_t s_edb_mscdata_timer_buf;
static TimerHandle_t s_edb_mscdata_timer = nullptr;

static void edb_reboot_timer_cb(TimerHandle_t) {
    tud_disconnect();
    vTaskDelay(pdMS_TO_TICKS(50));
    portBoardReset();
}

static void edb_mscdata_timer_cb(TimerHandle_t) {
    tud_disconnect();
    vTaskDelay(pdMS_TO_TICKS(1000));
    g_MSC_Configuration = MSC_CONF_SYS_DATA;
    MscNotifyMediaChanged();
    vTaskDelay(pdMS_TO_TICKS(20));
    tud_connect();
}

void parseCDCCommand(char *cmd) {
    if (strcmp(cmd, "PING") == 0) {
        Power::requestWakeFromStandby();
        Clk::slowEnable(false);
        Power::setMode(0);

        if (pMainThread) vTaskSuspend(pMainThread);
        if (pUSBLOGTask) vTaskSuspend(pUSBLOGTask);
        if (pDispTask) vTaskSuspend(pDispTask);
        if (pStatusPrintTask) vTaskSuspend(pStatusPrintTask);
        if (pKevSvcTask) vTaskSuspend(pKevSvcTask);
        if (pBattmon) vTaskSuspend(pBattmon);

        printf("CDC PING\n");
        MscSetCmd("PONG\n");

        VMSuspend();
        return;
    }

    if (strcmp(cmd, "RESETDBUF") == 0) {

        if (binBuf == NULL) {
            binBuf = (char *)VMMGR_GetCacheAddress();
        }
        printf("REC DATA BUF.\n");
        memset(binBuf, 0xFF, CDC_BINMODE_BUFSIZE);
        MscSetCmd("READY\n");

        return;
    }

    if (strcmp(cmd, "BUFCHK") == 0) {
        uint8_t chk = 0;
        if (binBuf == NULL) {
            binBuf = (char *)VMMGR_GetCacheAddress();
        }
        char res[16];

        chk = blockChksum(binBuf, CDC_BINMODE_BUFSIZE);
        // printf("CHKSUM:%02x\n", chk);
        sprintf(res, "CHKSUM:%02x\n", chk);
        MscSetCmd(res);

        return;
    }

    if (memcmp(cmd, "ERASEB", 6) == 0) {
        uint32_t erase_blk = 30;
        if (cmd[6] == ':') {
            const char *p = cmd + 7;
            uint32_t parsed = 0u;
            while (*p == ' ' || *p == '\t') {
                ++p;
            }
            if (*p >= '0' && *p <= '9') {
                while (*p >= '0' && *p <= '9') {
                    parsed = parsed * 10u + static_cast<uint32_t>(*p - '0');
                    ++p;
                }
                erase_blk = parsed;
            }
        }
        printf("ERASEB:%lu\n", erase_blk);

        Mtd::erasePhyBlock(erase_blk);

        MscSetCmd("EROK\n");

        return;
    }

    if (memcmp(cmd, "PROGP", 5) == 0) {
        uint32_t prog_page = 1111;
        uint32_t wrMeta = 0;
        uint8_t mtbuff[32];
        if (cmd[5] == ':') {
            const char *p = cmd + 6;
            uint32_t v0 = 0u;
            while (*p == ' ' || *p == '\t') {
                ++p;
            }
            if (*p >= '0' && *p <= '9') {
                while (*p >= '0' && *p <= '9') {
                    v0 = v0 * 10u + static_cast<uint32_t>(*p - '0');
                    ++p;
                }
                prog_page = v0;
                if (*p == ',') {
                    ++p;
                    while (*p == ' ' || *p == '\t') {
                        ++p;
                    }
                    if (*p >= '0' && *p <= '9') {
                        uint32_t v1 = 0u;
                        while (*p >= '0' && *p <= '9') {
                            v1 = v1 * 10u + static_cast<uint32_t>(*p - '0');
                            ++p;
                        }
                        wrMeta = v1;
                    }
                }
            }
        }
        printf("PROGP:%lu,%lu\n", prog_page, wrMeta);

        if (wrMeta) {
            // mtbuff = pvPortMalloc(19);
            memset(mtbuff, 0xFF, sizeof(mtbuff));
            mtbuff[1] = 0x00;
            mtbuff[2] = 0x53; // S
            mtbuff[3] = 0x54; // T
            mtbuff[4] = 0x4D; // M
            mtbuff[5] = 0x50; // P
        }

        for (int i = 0; i < CDC_BINMODE_BUFSIZE / 2048; i++) {
            if (wrMeta) {
                Mtd::writePhyPageWithMeta(prog_page + i, 6, (uint8_t *)&binBuf[i * 2048], mtbuff);
            } else {
                Mtd::writePhyPage(prog_page + i, (uint8_t *)&binBuf[i * 2048]);
            }
        }

        if (wrMeta) {
            // vPortFree(mtbuff);
        }

        MscSetCmd("PGOK\n");
        return;
    }

    if (memcmp(cmd, "MKNCB", 5) == 0) {
        uint32_t stblock = 0;
        uint32_t pages = 0;
        bool ok = false;
        if (cmd[5] == ':') {
            const char *p = cmd + 6;
            while (*p == ' ' || *p == '\t') {
                ++p;
            }
            if (*p >= '0' && *p <= '9') {
                uint32_t v0 = 0u;
                while (*p >= '0' && *p <= '9') {
                    v0 = v0 * 10u + static_cast<uint32_t>(*p - '0');
                    ++p;
                }
                if (*p == ',') {
                    ++p;
                    while (*p == ' ' || *p == '\t') {
                        ++p;
                    }
                    if (*p >= '0' && *p <= '9') {
                        uint32_t v1 = 0u;
                        while (*p >= '0' && *p <= '9') {
                            v1 = v1 * 10u + static_cast<uint32_t>(*p - '0');
                            ++p;
                        }
                        stblock = v0;
                        pages = v1;
                        ok = true;
                    }
                }
            }
        }
        if (!ok) {
            MscSetCmd("MKERR\n");
            return;
        }
        printf("MKNCB:%lu,%lu\n", stblock, pages);
        mkSTMPNandStructure(stblock, pages);
        MscSetCmd("MKOK\n");

        return;
    }

    if (strcmp(cmd, "FLASHINFO") == 0) {
        const mtdInfo_t *info = Mtd::getDeviceInfo();
        if (info == nullptr || info->PageSize_B == 0u || info->Blocks == 0u || info->PagesPerBlock == 0u ||
            info->Blocks > 0xFFFFFu || info->PagesPerBlock > 0xFFFFu || info->PageSize_B > 0xFFFFu) {
            MscSetCmd("FIERR\n");
            return;
        }
        char res[32];
        snprintf(res, sizeof(res), "FI:%lu,%lu,%lu\n",
                 static_cast<unsigned long>(info->Blocks & 0xFFFFFu),
                 static_cast<unsigned long>(info->PagesPerBlock & 0xFFFFu),
                 static_cast<unsigned long>(info->PageSize_B & 0xFFFFu));
        MscSetCmd(res);
        return;
    }

    if (memcmp(cmd, "READP", 5) == 0) {
        uint32_t start_page = 0u;
        bool ok = false;
        if (cmd[5] == ':') {
            const char *p = cmd + 6;
            while (*p == ' ' || *p == '\t') {
                ++p;
            }
            if (*p >= '0' && *p <= '9') {
                uint32_t v0 = 0u;
                while (*p >= '0' && *p <= '9') {
                    v0 = v0 * 10u + static_cast<uint32_t>(*p - '0');
                    ++p;
                }
                start_page = v0;
                ok = true;
            }
        }
        if (binBuf == NULL) {
            binBuf = (char *)VMMGR_GetCacheAddress();
        }
        const mtdInfo_t *info = Mtd::getDeviceInfo();
        if (!ok || binBuf == NULL || info == nullptr || info->PageSize_B != 2048u ||
            info->Blocks == 0u || info->PagesPerBlock == 0u) {
            MscSetCmd("RDERR\n");
            return;
        }
        const uint32_t total_pages = info->Blocks * info->PagesPerBlock;
        if (start_page >= total_pages) {
            MscSetCmd("RDERR\n");
            return;
        }
        const uint32_t chunk_pages = CDC_BINMODE_BUFSIZE / 2048u;
        memset(binBuf, 0xFF, CDC_BINMODE_BUFSIZE);
        uint16_t ecc_err_mask = 0u;
        for (uint32_t i = 0u; i < chunk_pages; ++i) {
            if (start_page + i >= total_pages) {
                break;
            }
            const int rc = Mtd::readPhyPage(
                start_page + i, 0u, 2048u,
                reinterpret_cast<uint8_t *>(&binBuf[i * 2048u]));
            if (rc < 0) {
                ecc_err_mask |= static_cast<uint16_t>(1u << i);
            }
        }
        const uint8_t chk = blockChksum(binBuf, CDC_BINMODE_BUFSIZE);
        char res[32];
        snprintf(res, sizeof(res), "RDOK:%02x,%04x\n", chk, static_cast<unsigned>(ecc_err_mask));
        MscSetCmd(res);
        return;
    }

    if (strcmp(cmd, "REBOOT") == 0) {
        MscSetCmd("OK\n");
        if (s_edb_reboot_timer == nullptr) {
            s_edb_reboot_timer = xTimerCreateStatic(
                "EdbRbt", pdMS_TO_TICKS(250), pdFALSE, nullptr,
                edb_reboot_timer_cb, &s_edb_reboot_timer_buf);
        }
        if (s_edb_reboot_timer != nullptr) {
            xTimerStart(s_edb_reboot_timer, 0);
        } else {
            tud_disconnect();
            portBoardReset();
        }
        return;
    }

    if (strcmp(cmd, "ERASEALL") == 0) {
        Mtd::eraseAllBlock();
        return;
    }

    if (strcmp(cmd, "MSCDATA") == 0) {
        if (Display::isSleeping()) {
            Display::setSleep(false, true);
        }
        Display::clean();
        Display::putStr(0, 0, "USB MSC Mode.", 0, 255, 16);
        MscSetCmd("OK\n");
        if (s_edb_mscdata_timer == nullptr) {
            s_edb_mscdata_timer = xTimerCreateStatic(
                "EdbMsc", pdMS_TO_TICKS(250), pdFALSE, nullptr,
                edb_mscdata_timer_cb, &s_edb_mscdata_timer_buf);
        }
        if (s_edb_mscdata_timer != nullptr) {
            xTimerStart(s_edb_mscdata_timer, 0);
        } else {
            tud_disconnect();
            vTaskDelay(pdMS_TO_TICKS(1000));
            g_MSC_Configuration = MSC_CONF_SYS_DATA;
            MscNotifyMediaChanged();
            vTaskDelay(pdMS_TO_TICKS(20));
            tud_connect();
        }
        return;
    }
}

volatile uint32_t g_CDC_TransTo = 100;
// Invoked when cdc when line state changed e.g connected/disconnected
void tud_cdc_line_state_cb(uint8_t itf, bool dtr, bool rts) {
    (void)itf;
    (void)rts;
    cdc_line_coding_t c;

    // connected
    if (dtr) {
        // print initial message when connected
        // tud_cdc_write_str("\r\nTinyUSB CDC MSC device example\r\n");
        printf("CDC RESET\n");
        // tud_cdc_write_flush();
    }
    tud_cdc_get_line_coding(&c);

    switch (c.bit_rate) {
    case 14400:

        printf("CDC LOADER PATH\n");
        g_CDC_TransTo = CDC_PATH_LOADER;
        // if(tud_cdc_write_available())
        {
            tud_cdc_write_str("USB CDC-ACM OPEN.\n");
            // tud_cdc_write_flush();
        }
        break;
    case 9600:
        printf("CDC SYS PATH\n");
        g_CDC_TransTo = CDC_PATH_SYS;
        break;
    case 38400:
        printf("CDC SCRCAP PATH\n");
        g_CDC_TransTo = CDC_PATH_SCRCAP;
        break;
    default:
        break;
    }

    tud_cdc_read_flush();
    transBinMode = rts;
    if (transBinMode) {
        cdcBlockCnt = 0;
        printf("CDC BIN MODE\n");
    } else {
        printf("CDC TEXT MODE\n");
    }
}

extern volatile bool g_vm_in_pagefault;
extern volatile bool g_llapi_fin;

static volatile bool requestPowerOff = false;

char cdc_path_loader_buffer[64];
// Invoked when CDC interface received data from host
void tud_cdc_rx_cb(uint8_t itf) {
    (void)itf;
    int32_t nRead = 0;

    if (g_CDC_TransTo == CDC_PATH_SYS) {
        nRead = tud_cdc_available();
        if (nRead) {
            LLIO_NotifySerialRxAvailable();
        }
    }

    if (g_CDC_TransTo == CDC_PATH_LOADER) {
        nRead = tud_cdc_available();
        if (nRead < (int32_t)sizeof(cdc_path_loader_buffer)) {
            tud_cdc_read(cdc_path_loader_buffer, sizeof(cdc_path_loader_buffer));
            cdc_path_loader_buffer[nRead] = 0;
            printf("cmd:%s\n", cdc_path_loader_buffer);

            if (strcmp(cdc_path_loader_buffer, "getstatus") == 0) {
                printTaskList();
                goto fin;
            }

            if (strcmp(cdc_path_loader_buffer, "poweroff") == 0) {
                requestPowerOff = true;
                if (pMainThread != nullptr) {
                    xTaskNotifyGive(pMainThread);
                }
                goto fin;
            }

            if (strcmp(cdc_path_loader_buffer, "clearall") == 0) {
                Ftl::clearAllSector();
                printf("clear all sector.\n");
                goto fin;
            }
        }

    fin:
        tud_cdc_read_flush();
    }
}

static volatile bool eraseDataMenu = false;
static volatile bool transScr = false;
static volatile int contrast_adj = 0;

extern uint32_t log_i;
extern uint32_t log_j;
extern char log_buf[SYS_LOG_BUFSIZE];

static void __attribute__((target("thumb"))) flush_usb_log_once() {
    if (g_CDC_TransTo != CDC_PATH_LOADER) {
        return;
    }
    for (int pass = 0; pass < 2; pass++) {
        uint32_t ava = tud_cdc_write_available();
        uint32_t cur_i = *reinterpret_cast<volatile uint32_t *>(&log_i);
        uint32_t cur_j = *reinterpret_cast<volatile uint32_t *>(&log_j);

        if (cur_i >= SYS_LOG_BUFSIZE) cur_i = 0u;
        if (cur_j >= SYS_LOG_BUFSIZE) {
            cur_j = 0u;
            *reinterpret_cast<volatile uint32_t *>(&log_j) = 0u;
        }
        if ((ava == 0u) || (cur_j == cur_i)) {
            break;
        }

        uint32_t chunk = (cur_j < cur_i) ? (cur_i - cur_j) : (SYS_LOG_BUFSIZE - cur_j);
        if (chunk > ava) chunk = ava;
        uint32_t written = tud_cdc_write(&log_buf[cur_j], chunk);
        if (written == 0u) {
            break;
        }
        tud_cdc_write_flush();
        cur_j += written;
        if (cur_j >= SYS_LOG_BUFSIZE) cur_j = 0u;
        *reinterpret_cast<volatile uint32_t *>(&log_j) = cur_j;
    }
}

static void __attribute__((target("thumb"))) battery_mon_step(bool verbose_log) {
    static int last_bat_ind = -1;
    static uint8_t low_batt_shutdown_streak = 0u;

    (void)Lradc::convCh(7, 2);
    uint32_t batt_voltage = Board::getBatteryVoltage_mv();
    int32_t ch4 = static_cast<int32_t>(Lradc::convCh(4, 5));
    int32_t ch3 = static_cast<int32_t>(Lradc::convCh(3, 5));
    int32_t coreTemp = ((ch4 - ch3) * 253 - 273150) / 1000;

    if (Power::updateForBattery(batt_voltage)) {
        update_cpu_freq();
    }

    bool has_5v = (reg::POWER_STS::B().VDD5V_GT_VDDIO != 0u) &&
                  (reg::POWER_STS::B().VDD5V_FAULT == 0u);
    if (!Power::isShuttingDown() && !has_5v && (batt_voltage >= 400u) && (batt_voltage < 880u)) {
        low_batt_shutdown_streak++;
        if (low_batt_shutdown_streak >= 3u) {
            // Reset at threshold so a vetoed emergency cut does not retry on
            // every subsequent single sample.
            low_batt_shutdown_streak = 0u;
            (void)Power::emergencyPowerOff();
        }
    } else {
        low_batt_shutdown_streak = 0u;
    }

    extern bool g_chargeEnable;
#if CONFIG_ENABLE_USB_CHARGING
    if (g_chargeEnable) {
        if (batt_voltage >= 1420u) {
            reg::POWER_5VCTRL::clr(reg::POWER_5VCTRL_::ENABLE_DCDC::mask);
            if (batt_voltage >= 1500u) {
                Power::chargeEnable(false);
            }
        }
    }
#else
    if (g_chargeEnable || (reg::POWER_CHARGE::B().PWD_BATTCHRG == 0u)) {
        Power::chargeEnable(false);
    }
#endif

    g_core_temp = coreTemp;
    g_batt_volt = batt_voltage;

    if (verbose_log) {
        uint32_t vatt_adc = Lradc::convCh(7, 5);
        uint32_t vdd5v_voltage = (Lradc::convCh(5, 5) * 9u) / 5u;
        uint32_t vddio_mv = (Lradc::convCh(6, 5) * 9u) / 10u;
        printf("Batt. voltage:%lu mv, adc:%lu\n",
               static_cast<unsigned long>(batt_voltage),
               static_cast<unsigned long>(vatt_adc));
        printf("VDDIO: %lu mV\n", static_cast<unsigned long>(vddio_mv));
        printf("VDD5V: %lu mV\n", static_cast<unsigned long>(vdd5v_voltage));
        printf("Core Temp: %ld C\n", static_cast<long>(coreTemp));
        printf("Power Speed:%lu\n", static_cast<unsigned long>(Board::getPWRSpeed()));
    }

    uint32_t show_bat_val = batt_voltage;
    if (show_bat_val > 1500u) show_bat_val = 1500u;
    if (show_bat_val < 800u) show_bat_val = 800u;

    int n = 0;
    uint32_t pct = ((show_bat_val - 800u) * 100u) / (1500u - 800u);
    if (pct >= 25u) n |= (1 << 0);
    if (pct >= 50u) n |= (1 << 1);
    if (pct >= 75u) n |= (1 << 2);
    if (pct >= 100u) n |= (1 << 3);
    if (n != last_bat_ind) {
        last_bat_ind = n;
        Display::setIndicate(-1, n);
    }
}

void __attribute__((target("thumb"))) vMainThread_thumb_entry(void *pvParameters) {
    (void)pvParameters;

    // Hold boot clock floor (DIV_CPU >= 2) while FTL finishes NAND resume.
    for (uint32_t wait_ms = 0u; !Ftl::isInited() && (wait_ms < 5000u); wait_ms += 20u) {
        Rtc::service();
        vTaskDelay(pdMS_TO_TICKS(20));
    }

    Clk::setHCLKDivider(2);
    update_cpu_freq();

    printf("FTL Code:%lu\n", g_FTL_status);

    (void)Lradc::convCh(7, 2);

    // Sample the loaded rail, then wait (bounded ~1 s) for the guest's first
    // real frame plus a healthy rail before completeBoot() may unlock Turbo.
    Power::noteBootLoad();
    for (uint32_t wait = 0u; wait < 1000u && !Power::canUnlockBoot(); wait += 20u) {
        Rtc::service();
        vTaskDelay(pdMS_TO_TICKS(20));
    }

    // Keep charger disabled via safe HAL helper without disturbing battery-only DC-DC power rails.
    // Release boot clock floor only after LCD charge pump + FTL + System init have settled.
    Power::chargeEnable(false);
    Power::completeBoot();
    battery_mon_step(false);
    update_cpu_freq();

    uint32_t tick100 = 0u;
    uint32_t next_tick100_ms = (xTaskGetTickCount() * portTICK_PERIOD_MS) + 100u;
    extern volatile uint32_t g_idle_accum_us;
    uint32_t last_window_us = reg::DIGCTL_MICROSECONDS::rd();
    uint32_t last_idle_us = g_idle_accum_us;

    for (;;) {
        uint32_t now_ms = xTaskGetTickCount() * portTICK_PERIOD_MS;
        int32_t rem_ms = static_cast<int32_t>(next_tick100_ms - now_ms);
        if (rem_ms > 0) {
            uint32_t notified = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(static_cast<uint32_t>(rem_ms)));
            if (notified != 0u) {
                if (Power::serviceBoostNow()) {
                    update_cpu_freq();
                }
                if (!requestPowerOff && !eraseDataMenu) {
                    continue;
                }
            }
        }

        now_ms = xTaskGetTickCount() * portTICK_PERIOD_MS;
        if (static_cast<int32_t>(now_ms - next_tick100_ms) < 0) {
            continue;
        }
        if (static_cast<int32_t>(now_ms - next_tick100_ms) > 500) {
            next_tick100_ms = now_ms + 100u;
        } else {
            next_tick100_ms += 100u;
        }

        uint32_t now_us = reg::DIGCTL_MICROSECONDS::rd();
        uint32_t cur_idle_us = g_idle_accum_us;
        uint32_t dt_us = static_cast<uint32_t>(now_us - last_window_us);
        uint32_t di_us = static_cast<uint32_t>(cur_idle_us - last_idle_us);
        last_window_us = now_us;
        last_idle_us = cur_idle_us;

        uint32_t busy_pct = 0u;
        if (dt_us > 0u && di_us < dt_us) {
            uint32_t idle_pct = (dt_us > 40000000u)
                                    ? (((di_us / 1000u) * 100u) / (dt_us / 1000u))
                                    : ((di_us * 100u) / dt_us);
            busy_pct = (idle_pct >= 100u) ? 0u : (100u - idle_pct);
        }

        tick100++;

        Rtc::service();
        if (Power::service100ms(busy_pct, g_core_temp)) {
            update_cpu_freq();
        }

        if ((tick100 % 2u) == 0u) {
            flush_usb_log_once();
        }
        if ((tick100 % 10u) == 0u) {
            update_cpu_freq();
#if CONFIG_ENABLE_USB_CHARGING
            battery_mon_step(false);
#endif
        }
        if ((tick100 % 30u) == 0u) {
            battery_mon_step(tud_cdc_connected());
        }
        if ((tick100 % 300u) == 0u) {
            printTaskList();
        }

        int adj = contrast_adj;
        if (adj != 0) {
            extern uint32_t g_lcd_contrast;
            int32_t next_contrast = static_cast<int32_t>(g_lcd_contrast) + adj;
            if (next_contrast < 0) next_contrast = 0;
            else if (next_contrast > 127) next_contrast = 127;
            g_lcd_contrast = static_cast<uint32_t>(next_contrast);
            Display::setContrast(static_cast<uint8_t>(g_lcd_contrast));
        }

        if (requestPowerOff) {
            requestPowerOff = false;
            if (Power::hasExternal5V()) {
                for (uint32_t w = 0u; (w < 500u) && (g_vm_in_pagefault || !g_llapi_fin); w += 10u) {
                    vTaskDelay(pdMS_TO_TICKS(10));
                }
                VMSuspend();
                Power::enterStandby();
                update_cpu_freq();
                VMResume();
            } else {
                Power::powerOff();
            }
        }

        if (eraseDataMenu) {
            Power::requestWakeFromStandby();
            if (Display::isSleeping()) {
                Display::setSleep(false, true);
            }

            VMSuspend();
            Display::clean();

            uint8_t key;
            uint8_t op;
            op = 0;
            Display::fillBox(4, 4, 252, 20, 0);
            Display::putStr(36, 5, "Device Maintenance Menu ", 255, 0, 16);

            do {
                Display::fillBox(8, 24, 248, 120, 208);
                Display::putStr(36, 44, "[F1]  Clear System Data ", 32, 208, 16);
                Display::putStr(36, 60, "[F2]  Erase All Flash ", 32, 208, 16);
                Display::putStr(36, 76, "[F3]  Exit & Reboot ", 32, 208, 16);
                // Display::flushArea(20, 100, 39, 109, &logo, true);
                //  DisplayCircle(128, 64, 48, 129, true);

                vTaskDelay(pdMS_TO_TICKS(200));
                key = waitAnyKey();

                Display::fillBox(8, 24, 248, 120, 208);
                vTaskDelay(pdMS_TO_TICKS(200));
                if (key == KEY_F1) {
                    Display::putStr(16, 32, "Clear System Data?", 32, 208, 16);
                    // Display::putStr(16, 48, "User data will be erased! ", 128, 208, 16);
                    Display::putStr(16, 104, "[Enter]: YES    [Else]: NO ", 32, 208, 16);

                    // vTaskDelay(pdMS_TO_TICKS(200));
                    key = waitAnyKey();

                    Display::fillBox(8, 24, 248, 120, 208);
                    if (key == KEY_ENTER) {
                        Display::fillBox(32, 32, 224, 64, 128);
                        Display::putStr(48, 42, "Clearing System Data", 255, 128, 16);
                        Display::fillBox(48, 80, 208, 96, 200);
                        Display::fillBox(50, 82, 206, 94, 255);

                        // vTaskDelay(pdMS_TO_TICKS(500));
                        for (int i = FLASH_DATA_BLOCK; i < 1024; i++) {
                            Mtd::erasePhyBlock(i);
                            Display::fillBox(52, 84, 52 + (i * 15) / 100, 92, 16);
                        }
                        op = 1;
                    }

                } else if (key == KEY_F2) {
                    Display::putStr(16, 32, "Erase ALL Flash? ", 32, 208, 16);
                    // Display::putStr(16, 48, "You need to ", 128, 208, 16);
                    // Display::putStr(16, 64, "reinstall firmware! ", 128, 208, 16);
                    Display::putStr(16, 104, "[Enter]: YES    [Else]: NO ", 32, 208, 16);

                    // vTaskDelay(pdMS_TO_TICKS(200));
                    key = waitAnyKey();

                    Display::fillBox(8, 24, 248, 120, 208);
                    if (key == KEY_ENTER) {
                        Display::fillBox(32, 32, 224, 64, 128);
                        Display::putStr(60, 42, "Erasing All Flash", 255, 128, 16);
                        Display::fillBox(48, 80, 208, 96, 200);
                        Display::fillBox(50, 82, 206, 94, 255);

                        // vTaskDelay(pdMS_TO_TICKS(500));
                        for (int i = 0; i < 1024; i++) {
                            Mtd::erasePhyBlock(i);
                            Display::fillBox(52, 84, 52 + (i * 15) / 100, 92, 16);
                        }

                        // Display::fillBox(8, 24, 248, 120, 208);
                        // Display::putStr(30, 48, "ALL FLASH HAS BEEN ERASED ", 32, 208, 16);
                        // vTaskDelay(pdMS_TO_TICKS(1000));
                        op = 2;
                    }

                } else if (key == KEY_F3) {
                    op = 1;
                }
            } while (op == 0);

            Display::fillBox(8, 24, 248, 120, 208);
            if (op == 1) {
                Display::putStr(48, 52, "Device is Rebooting", 32, 208, 16);
                vTaskDelay(pdMS_TO_TICKS(500));
                portBoardReset();
            } else if (op == 2) {
                Display::clean();
                Display::putStr(76, 52, "Flash Cleared ", 0, 255, 16);
                vTaskDelay(pdMS_TO_TICKS(500));
                portBoardReset();
            }
        }

        uint8_t *vramBuf = NULL;
        if (transScr) {
            vTaskDelay(pdMS_TO_TICKS(1000));

            vramBuf = (uint8_t *)pvPortMalloc(256 * 3);
            if (!vramBuf) {
                goto fin;
            }

            for (uint32_t y = 0u; y < 127u; y += 3u) {
                uint32_t y_end = y + 2u;
                if (y_end > 126u) y_end = 126u;
                uint32_t rows = y_end - y + 1u;
                volatile bool fin = false;
                Display::readArea(0u, y, 255u, y_end, vramBuf, const_cast<bool *>(&fin));
                while (!fin) {
                    vTaskDelay(pdMS_TO_TICKS(30));
                }

                tud_cdc_write(vramBuf, 256u * rows);
                tud_cdc_write_flush();
                vTaskDelay(pdMS_TO_TICKS(15));
            }

            vPortFree(vramBuf);

        fin:
            vTaskDelay(pdMS_TO_TICKS(100));
            transScr = false;
        }
    }
}

void __attribute__((target("arm"))) vMainThread(void *pvParameters) {
    vMainThread_thumb_entry(pvParameters);
}

int __attribute__((target("thumb"))) capt_ON_Key(int ck, int cp) {

    if (ck == KEY_F3 && cp) {
        requestPowerOff = true;
        if (pMainThread != nullptr) {
            xTaskNotifyGive(pMainThread);
        }
        return 1;
    }

    if ((ck == KEY_PLUS)) {
        if (cp) {
            contrast_adj = 1;
        } else {
            contrast_adj = 0;
        }

        return 1;
    }
    if ((ck == KEY_SUBTRACTION)) {
        if (cp) {
            contrast_adj = -1;
        } else {
            contrast_adj = 0;
        }
        return 1;
    }

    if ((ck == KEY_F6) && cp) { // [ON] + [F6]
        // Display::clean();

        // Ftl::sync();
        portBoardReset();
        return 1;
    }

    if ((ck == KEY_F5) && cp) { // [ON] + [F5]
        eraseDataMenu = true;
        Power::requestWakeFromStandby();
        if (pMainThread != nullptr) {
            xTaskNotifyGive(pMainThread);
        }
        return 1;
    }

    if ((ck == KEY_F2) && cp) {
        if (g_CDC_TransTo == CDC_PATH_SCRCAP) {
            // tud_cdc_write_clear();
            // tud_cdc_write_flush();
            if (!transScr) {
                transScr = true;
            }
        }

        return 1;
    }

    return 0;
}
/**
void get_cpu_info() {
    register uint32_t val;
    __asm volatile("mrc p15,0,%0,c0,c0,0"
                   : "=r"(val));
    printf("CPU ID:%08lx\n", val);

    __asm volatile("mrc p15,0,%0,c0,c0,1"
                   : "=r"(val));

    printf("ICache Size[%08lx]:%d KB\n", val, 1 << ((((val >> 0) >> 6) & 0xF) - 1));
    printf("DCache Size[%08lx]:%d KB\n", val, 1 << ((((val >> 12) >> 6) & 0xF) - 1));

    __asm volatile("mrc p15,0,%0,c0,c0,2"
                   : "=r"(val));
    printf("DTCM:%ld, ITCM:%ld\n", (val >> 16) & 1, val & 1);

    __asm volatile("mrc p15,0,%0,c9,c0,1"
                   : "=r"(val));
    printf("Cache LOCK:%08lx\n", val);
}
*/

extern int g_slowdown_enable;
volatile uint32_t g_idle_accum_us = 0u;
static volatile uint32_t g_idle_wfi_start_us = 0u;
static volatile uint8_t g_idle_wfi_active = 0u;

extern "C" void __attribute__((target("arm"), noinline)) idle_wfi_on_irq_entry(void) {
    uint32_t cpsr;
    uint32_t tmp;
    __asm volatile(
        "mrs %0, cpsr\n\t"
        "orr %1, %0, #0x80\n\t"
        "msr cpsr_c, %1\n\t"
        : "=&r"(cpsr), "=&r"(tmp)
        :
        : "memory"
    );

    if (g_idle_wfi_active != 0u) {
        g_idle_wfi_active = 0u;
        uint32_t now_us = reg::DIGCTL_MICROSECONDS::rd();
        g_idle_accum_us = g_idle_accum_us + static_cast<uint32_t>(now_us - g_idle_wfi_start_us);
    }
    Clk::exitSlowFromIsr();

    uint32_t cur;
    __asm volatile(
        "mrs %0, cpsr\n\t"
        "bic %0, %0, #0x80\n\t"
        "and %1, %1, #0x80\n\t"
        "orr %0, %0, %1\n\t"
        "msr cpsr_c, %0\n\t"
        : "=&r"(cur), "+r"(cpsr)
        :
        : "memory"
    );
}

void __attribute__((target("arm"), noinline)) waitIRQ(int r) {
    (void)r;

    const bool can_slow = (!Mtd::isBusy()) && (g_slowdown_enable != 0);
    if (can_slow) {
        Clk::enterSlow();
    }

    // Keep CPSR.I=0 across WFI so both STMP3770 silicon and EmuGII wake cleanly;
    // INTERRUPT_WAIT stays set from Clk::init(). Mask IRQ briefly while recording
    // idle entry state so up_isr() never sees a torn timestamp/active pair.
    uint32_t cpsr;
    uint32_t tmp;
    __asm volatile(
        "mrs %0, cpsr\n\t"
        "orr %1, %0, #0x80\n\t"
        "msr cpsr_c, %1\n\t"
        : "=&r"(cpsr), "=&r"(tmp)
        :
        : "memory"
    );
    g_idle_wfi_start_us = reg::DIGCTL_MICROSECONDS::rd();
    g_idle_wfi_active = 1u;
    uint32_t cur;
    __asm volatile(
        "mrs %0, cpsr\n\t"
        "bic %0, %0, #0x80\n\t"
        "and %1, %1, #0x80\n\t"
        "orr %0, %0, %1\n\t"
        "msr cpsr_c, %0\n\t"
        : "=&r"(cur), "+r"(cpsr)
        :
        : "memory"
    );
    asm volatile("mov r0, #0\n\t"
                 "mcr p15, 0, r0, c7, c0, 4\n\t"
                 "nop"
                 ::: "r0", "memory");
    idle_wfi_on_irq_entry();
}

void vApplicationIdleHook(void) {
    waitIRQ(0);
}

extern int bootTimes;
void __attribute__((target("arm"))) _startup() {
    // Avoid allocating a 1 KB newlib stdout buffer on the first printf().
    setvbuf(stdout, NULL, _IONBF, 0);

    printf("OSLoader starting...\nreboot count: %d\n", bootTimes);

    boardInit();
    printf("booting .....\n");

    xTaskCreate(vMTDSvc, "MTD Svc", configMINIMAL_STACK_SIZE, NULL, PRIORITY_MTD, NULL);
    xTaskCreate(vFTLSvc, "FTL Svc", configMINIMAL_STACK_SIZE, NULL, PRIORITY_FTL, NULL);
    xTaskCreate(vDispSvc, "Display Svc", configMINIMAL_STACK_SIZE, NULL, PRIORITY_DISPLAY_BOOT, &pDispTask);

    xTaskCreate(vTaskTinyUSB, "TinyUSB", configMINIMAL_STACK_SIZE, NULL, PRIORITY_USB, NULL);

    xTaskCreate(vVMMgrSvc, "VM Svc", configMINIMAL_STACK_SIZE, NULL, PRIORITY_VM, NULL);

    xTaskCreate(vKeysSvc, "Keys Svc", configMINIMAL_STACK_SIZE, NULL, PRIORITY_INPUT, &pKevSvcTask);

    xTaskCreate(vLLAPISvc, "LLAPI Svc", configMINIMAL_STACK_SIZE, NULL, PRIORITY_LLAPI, &pLLAPITask);
    xTaskCreate(LLIRQ_task, "LLIRQ Svc", configMINIMAL_STACK_SIZE, NULL, PRIORITY_LLIRQ, &pLLIRQTask);

    xTaskCreate(System, "System", configMINIMAL_STACK_SIZE, NULL, PRIORITY_SYSTEM, &pSysTask);

    // Main Thread absorbs periodic Status Print, USB Log, and Battery Mon.
    xTaskCreate((TaskFunction_t)vMainThread, "Main Thread", configMINIMAL_STACK_SIZE, NULL, PRIORITY_INPUT, &pMainThread);

    vTaskStartScheduler();
    printf("booting fail.\n");

    while (1)
        ;
}

void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName) {
    PANIC("StackOverflowHook:%s\n", pcTaskName);
}

void vApplicationGetTimerTaskMemory(StaticTask_t **ppxTimerTaskTCBBuffer,
                                    StackType_t **ppxTimerTaskStackBuffer,
                                    uint32_t *pulTimerTaskStackSize) {
    static StaticTask_t xTimerTaskTCB;
    static StackType_t uxTimerTaskStack[configTIMER_TASK_STACK_DEPTH] __attribute__((aligned(8)));
    *ppxTimerTaskTCBBuffer = &xTimerTaskTCB;
    *ppxTimerTaskStackBuffer = uxTimerTaskStack;
    *pulTimerTaskStackSize = configTIMER_TASK_STACK_DEPTH;
}

void vApplicationMallocFailedHook() {
    PANIC("ASSERT: Out of Memory.\n");
}
