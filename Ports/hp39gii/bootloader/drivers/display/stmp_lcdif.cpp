/**
 * @file Ports/hp39gii/bootloader/drivers/display/stmp_lcdif.cpp
 * @brief STMP3770 LCDIF display controller driver implementation.
 */

#include "stmp_lcdif.hpp"
#include "stmp_board.hpp"
#include "stmp_clkctrl.hpp"
#include "stmp_power.hpp"

#include "FreeRTOS.h"
#include "task.h"

#include <string.h>

#include "reg_model.hpp"
#include "reg_values.hpp"

#include "debug.h"

#include "hw_irq.h"
#include "interrupt_up.h"

// Screen Size (8 + {127) * 256}
#define DISPLAY_INVERSE (1)

#define SCREEN_START_Y (8u) // 0 - 126
#define SCREEN_END_Y (136u)

#define SCREEN_START_X (0u)
#define SCREEN_END_X (255u / 3u) // 0 - 255

#define SCREEN_WIDTH (256u)
#define SCREEN_HEIGHT (127u)

#define LCDIF_RESET_TIMEOUT_US (10000u)
#define LCDIF_DMA_TIMEOUT_MS   (50u)

typedef struct LCDIF_DMADesc {
    struct LCDIF_DMADesc *pNext;
    union {
        struct {
            union {
                struct {
                    uint8_t DMA_Command : 2;
                    uint8_t DMA_Chain : 1;
                    uint8_t DMA_IRQOnCompletion : 1;
                    uint8_t DMA_NANDLock : 1;
                    uint8_t DMA_NANDWaitForReady : 1;
                    uint8_t DMA_Semaphore : 1;
                    uint8_t DMA_WaitForEndCommand : 1;
                };
                uint8_t Bits;
            };
            uint8_t Reserved : 4;
            uint8_t DMA_PIOWords : 4;
            uint16_t DMA_XferBytes : 16;
        };
        uint32_t DMA_CommandBits;
    };
    uint32_t pDMABuffer;
    reg::hw_lcdif_ctrl_t PioWord;
} LCDIF_DMADesc;

typedef struct LCDIF_Timing_t {
    unsigned char DataSetup_ns;
    unsigned char DataHold_ns;
    unsigned char CmdSetup_ns;
    unsigned char CmdHold_ns;
    uint32_t minOpaTime_us;
    uint32_t minReadBackTime_us;
} LCDIF_Timing_t;

static struct LCDIF_Timing_t defaultTiming = {
    .DataSetup_ns = 50 + 10,
    .DataHold_ns = 0 + 0,
    .CmdSetup_ns = 15 + 10,
    .CmdHold_ns = 15 + 10,
    .minOpaTime_us = 10,
    .minReadBackTime_us = 30
};

static __attribute__((section(".dma_bss"))) LCDIF_DMADesc chains_wr __attribute__((aligned(32)));
static __attribute__((section(".dma_bss"))) LCDIF_DMADesc chains_emitIRQ __attribute__((aligned(32)));

// Double-buffered 288-byte lines (9 x 32-byte cache lines each) for ping-pong DMA streaming.
static __attribute__((section(".dma_bss"))) uint8_t lineBuffers[2][288] __attribute__((aligned(32)));
#define lineBuffer (lineBuffers[0])
static __attribute__((section(".dma_bss"))) uint32_t lcdif_dma_buf[8] __attribute__((aligned(32)));

void Lcdif::interfaceInit() {
    reg::PINCTRL_MUXSEL2::clr(
        reg::PINCTRL_MUXSEL2_::BANK1_PIN07::mask |
        reg::PINCTRL_MUXSEL2_::BANK1_PIN06::mask |
        reg::PINCTRL_MUXSEL2_::BANK1_PIN05::mask |
        reg::PINCTRL_MUXSEL2_::BANK1_PIN04::mask |
        reg::PINCTRL_MUXSEL2_::BANK1_PIN03::mask |
        reg::PINCTRL_MUXSEL2_::BANK1_PIN02::mask |
        reg::PINCTRL_MUXSEL2_::BANK1_PIN01::mask |
        reg::PINCTRL_MUXSEL2_::BANK1_PIN00::mask);
    reg::PINCTRL_MUXSEL2::set(
        reg::PINCTRL_MUXSEL2_::BANK1_PIN07::val(0) |
        reg::PINCTRL_MUXSEL2_::BANK1_PIN06::val(0) |
        reg::PINCTRL_MUXSEL2_::BANK1_PIN05::val(0) |
        reg::PINCTRL_MUXSEL2_::BANK1_PIN04::val(0) |
        reg::PINCTRL_MUXSEL2_::BANK1_PIN03::val(0) |
        reg::PINCTRL_MUXSEL2_::BANK1_PIN02::val(0) |
        reg::PINCTRL_MUXSEL2_::BANK1_PIN01::val(0) |
        reg::PINCTRL_MUXSEL2_::BANK1_PIN00::val(0));

    reg::PINCTRL_MUXSEL3::clr(
        reg::PINCTRL_MUXSEL3_::BANK1_PIN20::mask |
        reg::PINCTRL_MUXSEL3_::BANK1_PIN19::mask |
        reg::PINCTRL_MUXSEL3_::BANK1_PIN18::mask |
        reg::PINCTRL_MUXSEL3_::BANK1_PIN17::mask |
        reg::PINCTRL_MUXSEL3_::BANK1_PIN16::mask);
    reg::PINCTRL_MUXSEL3::set(
        reg::PINCTRL_MUXSEL3_::BANK1_PIN20::val(0) |
        reg::PINCTRL_MUXSEL3_::BANK1_PIN19::val(0) |
        reg::PINCTRL_MUXSEL3_::BANK1_PIN18::val(0) |
        reg::PINCTRL_MUXSEL3_::BANK1_PIN17::val(0) |
        reg::PINCTRL_MUXSEL3_::BANK1_PIN16::val(0));

    LCDIFFreq = 24000000;
    reg::CLKCTRL_PIX::wr(reg::CLKCTRL_PIX::rd() & ~reg::CLKCTRL_PIX_::CLKGATE::mask);
}

static bool LCDIF_checkSendFinish() {
    return reg::LCDIF_STAT::B().TXFIFO_EMPTY && (reg::LCDIF_CTRL::B().RUN == 0u);
}

static bool LCDIF_checkReceiveFinish() {
    return reg::LCDIF_STAT::B().RXFIFO_EMPTY;
}

static bool LCDIF_checkDMAFin() {
    return (reg::APBH_CHn_SEMA::B(0).PHORE == 0u) &&
           (reg::APBH_CHn_DEBUG2::B(0).AHB_BYTES == 0u) &&
           (reg::APBH_CHn_DEBUG2::B(0).APB_BYTES == 0u);
}

static void LCDIF_EnableDMAChannel(bool enable) {
    if (enable) {
        reg::APBH_CTRL0::clr(reg::APBH_CTRL0_::CLKGATE_CHANNEL::val(0x1));
    } else {
        reg::APBH_CTRL0::set(reg::APBH_CTRL0_::CLKGATE_CHANNEL::val(0x1));
    }
}

static void LCDIF_ResetDMAChannel() {
    reg::APBH_CTRL0::set(reg::APBH_CTRL0_::RESET_CHANNEL::val(0x1));
    uint32_t timeout = LCDIF_RESET_TIMEOUT_US;
    while ((reg::APBH_CTRL0::B().RESET_CHANNEL & 0x1u) && (timeout-- > 0u)) {
        portDelayus(1);
    }
}

inline void Lcdif::SetTiming() {
    reg::LCDIF_TIMING::wr(reg::LCDIF_TIMING::rd() & ~(
        reg::LCDIF_TIMING_::DATA_SETUP::mask |
        reg::LCDIF_TIMING_::DATA_HOLD::mask |
        reg::LCDIF_TIMING_::CMD_SETUP::mask |
        reg::LCDIF_TIMING_::CMD_HOLD::mask));
    reg::LCDIF_TIMING::wr(reg::LCDIF_TIMING::rd() | (
        reg::LCDIF_TIMING_::DATA_SETUP::val(nsToCycles(defaultTiming.DataSetup_ns, 1000000000UL / LCDIFFreq, 1)) |
        reg::LCDIF_TIMING_::DATA_HOLD::val(nsToCycles(defaultTiming.DataHold_ns, 1000000000UL / LCDIFFreq, 1)) |
        reg::LCDIF_TIMING_::CMD_SETUP::val(nsToCycles(defaultTiming.CmdSetup_ns, 1000000000UL / LCDIFFreq, 1)) |
        reg::LCDIF_TIMING_::CMD_HOLD::val(nsToCycles(defaultTiming.CmdHold_ns, 1000000000UL / LCDIFFreq, 1))));
}

inline void Lcdif::DMAChainsInit() {
    memset(&chains_wr, 0, sizeof(chains_wr));
    memset(&chains_emitIRQ, 0, sizeof(chains_emitIRQ));

    chains_wr.pNext = nullptr;
    chains_wr.DMA_Semaphore = 1;
    chains_wr.DMA_Command = reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__DMA_READ);
    chains_wr.DMA_Chain = 0;
    chains_wr.DMA_IRQOnCompletion = 0;
    chains_wr.DMA_NANDLock = 0;
    chains_wr.DMA_NANDWaitForReady = 0;
    chains_wr.DMA_PIOWords = 1;
    chains_wr.pDMABuffer = 0;
    chains_wr.DMA_XferBytes = 0;

    chains_wr.PioWord.B.COUNT = 0;
    chains_wr.PioWord.B.WORD_LENGTH = 1; // 8bit mode
    chains_wr.PioWord.B.DATA_SELECT = 0; // 0:command mode   1:data mode
    chains_wr.PioWord.B.RUN = 1;
    chains_wr.PioWord.B.BYPASS_COUNT = 0;
    chains_wr.PioWord.B.READ_WRITEB = 0; // 0:write mode  1:read mode

    chains_emitIRQ.pNext = nullptr;
    chains_emitIRQ.DMA_Semaphore = 1;
    chains_emitIRQ.DMA_Command = reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__NO_DMA_XFER);
    chains_emitIRQ.DMA_Chain = 0;
    chains_emitIRQ.DMA_IRQOnCompletion = 1;
    chains_emitIRQ.DMA_NANDLock = 0;
    chains_emitIRQ.DMA_NANDWaitForReady = 0;
    chains_emitIRQ.DMA_PIOWords = 0;
    chains_emitIRQ.pDMABuffer = 0;
    chains_emitIRQ.DMA_XferBytes = 0;
}

static void LCDIF_RecoverStall() {
    // Single accounting point for every DMA-timeout/stall recovery so a
    // flushed frame is never declared clean after a recovered hang.
    Lcdif::noteError();
    LCDIF_ResetDMAChannel();
    reg::LCDIF_CTRL::clr(reg::LCDIF_CTRL_::RUN::mask);
    reg::LCDIF_CTRL1::set(reg::LCDIF_CTRL1_::FIFO_CLEAR::mask);
    portDelayus(1);
    reg::LCDIF_CTRL1::clr(reg::LCDIF_CTRL1_::FIFO_CLEAR::mask);
    reg::APBH_CTRL1::clr(reg::APBH_CTRL1_::CH0_AHB_ERROR_IRQ::mask |
                         reg::APBH_CTRL1_::CH0_CMDCMPLT_IRQ::mask);
    reg::LCDIF_CTRL1::clr(reg::LCDIF_CTRL1_::OVERFLOW_IRQ::mask |
                          reg::LCDIF_CTRL1_::UNDERFLOW_IRQ::mask);
}

static bool LCDIF_WaitIdleFast() {
    uint32_t start = reg::DIGCTL_MICROSECONDS::rd();
    uint32_t polls = 1000000u;
    while (!LCDIF_checkDMAFin() || !LCDIF_checkSendFinish()) {
        if (--polls == 0u ||
            static_cast<uint32_t>(reg::DIGCTL_MICROSECONDS::rd() - start) >= (LCDIF_DMA_TIMEOUT_MS * 1000u)) {
            LCDIF_RecoverStall();
            return false;
        }
    }
    return true;
}

// RAII display-throttle scope for large flush windows: while held, the CPU
// divider floor is raised so panel+DMA activity cannot starve a weak battery.
// notePaced() keeps the floor raised (and restores it on scope exit) when a
// live brownout is seen mid-frame even though the entry check did not fire.
class LcdifDisplayThrottle {
public:
    explicit LcdifDisplayThrottle(uint32_t rows) {
        if (rows >= 16u && Power::needsDisplayThrottle()) {
            Clk::setDisplayFloor(3u);
            raised_ = true;
        }
    }
    ~LcdifDisplayThrottle() {
        if (raised_) {
            Clk::setDisplayFloor(1u);
        }
    }
    LcdifDisplayThrottle(const LcdifDisplayThrottle &) = delete;
    LcdifDisplayThrottle &operator=(const LcdifDisplayThrottle &) = delete;
    void notePaced() { raised_ = true; }
private:
    bool raised_ = false;
};

static void lcdif_bo_pace_if_needed(LcdifDisplayThrottle *throttle) {
    if (Power::hasExternal5V()) {
        return;
    }
    constexpr uint32_t kBoMask = reg::POWER_STS_::VDDD_BO::mask |
                                 reg::POWER_STS_::VDDA_BO::mask |
                                 reg::POWER_STS_::VDDIO_BO::mask |
                                 reg::POWER_STS_::BATT_BO::mask;
    if ((reg::POWER_STS::rd() & kBoMask) == 0u) {
        return;
    }
    Clk::setDisplayFloor(4u);
    throttle->notePaced();
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        vTaskDelay(pdMS_TO_TICKS(1));
    } else {
        portDelayus(200);
    }
}

static void LCDIF_StartDAT_Async(uint8_t *dat, uint32_t len) {
    chains_wr.DMA_Command = reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__DMA_READ);
    chains_wr.PioWord.B.DATA_SELECT = 1; // data mode
    chains_wr.PioWord.B.READ_WRITEB = 0; // write mode
    chains_wr.pDMABuffer = reinterpret_cast<uint32_t>(dat);
    chains_wr.DMA_XferBytes = static_cast<uint16_t>(len);
    chains_wr.PioWord.B.COUNT = static_cast<uint16_t>(len);

    __asm volatile("" ::: "memory");
    reg::APBH_CHn_NXTCMDAR::B(0).CMD_ADDR = reinterpret_cast<uint32_t>(&chains_wr);
    reg::APBH_CHn_SEMA::B(0).INCREMENT_SEMA = 1;
}

static void LCDIF_WriteCMD(uint8_t *dat, uint32_t len) {
    if (dat == nullptr || len == 0u || len > 0xFFFFu) {
        return;
    }

    if (driverWaitTrueF(LCDIF_checkSendFinish, pdMS_TO_TICKS(LCDIF_DMA_TIMEOUT_MS)) ||
        driverWaitTrueF(LCDIF_checkDMAFin, pdMS_TO_TICKS(LCDIF_DMA_TIMEOUT_MS))) {
        LCDIF_RecoverStall();
        return;
    }

    chains_wr.DMA_Command = reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__DMA_READ);
    chains_wr.PioWord.B.DATA_SELECT = 0; // 0:command mode   1:data mode
    chains_wr.PioWord.B.READ_WRITEB = 0; // 0:write mode     1:read mode
    chains_wr.pDMABuffer = reinterpret_cast<uint32_t>(dat);
    chains_wr.DMA_XferBytes = static_cast<uint16_t>(len);
    chains_wr.PioWord.B.COUNT = static_cast<uint16_t>(len);

    __asm volatile("" ::: "memory");
    reg::APBH_CHn_NXTCMDAR::B(0).CMD_ADDR = reinterpret_cast<uint32_t>(&chains_wr);
    reg::APBH_CHn_SEMA::B(0).INCREMENT_SEMA = 1;

    if (driverWaitTrueF(LCDIF_checkDMAFin, pdMS_TO_TICKS(LCDIF_DMA_TIMEOUT_MS)) ||
        driverWaitTrueF(LCDIF_checkSendFinish, pdMS_TO_TICKS(LCDIF_DMA_TIMEOUT_MS))) {
        LCDIF_RecoverStall();
        return;
    }
}

static void LCDIF_WriteDAT(uint8_t *dat, uint32_t len) {
    if (dat == nullptr || len == 0u || len > 0xFFFFu) {
        return;
    }

    if (driverWaitTrueF(LCDIF_checkSendFinish, pdMS_TO_TICKS(LCDIF_DMA_TIMEOUT_MS)) ||
        driverWaitTrueF(LCDIF_checkDMAFin, pdMS_TO_TICKS(LCDIF_DMA_TIMEOUT_MS))) {
        LCDIF_RecoverStall();
        return;
    }

    chains_wr.DMA_Command = reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__DMA_READ);
    chains_wr.PioWord.B.DATA_SELECT = 1; // 0:command mode   1:data mode
    chains_wr.PioWord.B.READ_WRITEB = 0; // 0:write mode     1:read mode
    chains_wr.pDMABuffer = reinterpret_cast<uint32_t>(dat);
    chains_wr.DMA_XferBytes = static_cast<uint16_t>(len);
    chains_wr.PioWord.B.COUNT = static_cast<uint16_t>(len);

    __asm volatile("" ::: "memory");
    reg::APBH_CHn_NXTCMDAR::B(0).CMD_ADDR = reinterpret_cast<uint32_t>(&chains_wr);
    reg::APBH_CHn_SEMA::B(0).INCREMENT_SEMA = 1;

    if (driverWaitTrueF(LCDIF_checkDMAFin, pdMS_TO_TICKS(LCDIF_DMA_TIMEOUT_MS)) ||
        driverWaitTrueF(LCDIF_checkSendFinish, pdMS_TO_TICKS(LCDIF_DMA_TIMEOUT_MS))) {
        LCDIF_RecoverStall();
        return;
    }
}

static void LCDIF_ReadDAT(uint8_t *dat, uint32_t len) {
    if (dat == nullptr || len == 0u || len > 0xFFFFu) {
        return;
    }

    if (driverWaitTrueF(LCDIF_checkReceiveFinish, pdMS_TO_TICKS(LCDIF_DMA_TIMEOUT_MS)) ||
        driverWaitTrueF(LCDIF_checkDMAFin, pdMS_TO_TICKS(LCDIF_DMA_TIMEOUT_MS))) {
        LCDIF_RecoverStall();
        return;
    }

    chains_wr.DMA_Command = reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__DMA_WRITE);
    chains_wr.PioWord.B.DATA_SELECT = 1; // 0:command mode   1:data mode
    chains_wr.PioWord.B.READ_WRITEB = 1; // 0:write mode     1:read mode
    chains_wr.pDMABuffer = reinterpret_cast<uint32_t>(dat);
    chains_wr.DMA_XferBytes = static_cast<uint16_t>(len);
    chains_wr.PioWord.B.COUNT = static_cast<uint16_t>(len);

    __asm volatile("" ::: "memory");
    reg::APBH_CHn_NXTCMDAR::B(0).CMD_ADDR = reinterpret_cast<uint32_t>(&chains_wr);
    reg::APBH_CHn_SEMA::B(0).INCREMENT_SEMA = 1;

    if (driverWaitTrueF(LCDIF_checkReceiveFinish, pdMS_TO_TICKS(LCDIF_DMA_TIMEOUT_MS)) ||
        driverWaitTrueF(LCDIF_checkDMAFin, pdMS_TO_TICKS(LCDIF_DMA_TIMEOUT_MS))) {
        LCDIF_RecoverStall();
        return;
    }
}

static void LCDIF_CMD8(uint8_t x) {
    uint8_t *buf = reinterpret_cast<uint8_t *>(lcdif_dma_buf);
    buf[0] = x;
    LCDIF_WriteCMD(buf, 1);
}

static void LCDIF_DAT8(uint8_t x) {
    uint8_t *buf = reinterpret_cast<uint8_t *>(lcdif_dma_buf);
    buf[0] = x;
    LCDIF_WriteDAT(buf, 1);
}

static void LCDIF_DAT32(uint32_t x) {
    lcdif_dma_buf[0] = x;
    LCDIF_WriteDAT(reinterpret_cast<uint8_t *>(lcdif_dma_buf), 4);
}

#define BigEnd16(x) ((((uint16_t)(x) & 0x00FFu) << 8) | (((uint16_t)(x) & 0xFF00u) >> 8))

extern "C" void portDISP_ISR() {
    if (reg::APBH_CTRL1::B().CH0_AHB_ERROR_IRQ ||
        reg::LCDIF_CTRL1::B().OVERFLOW_IRQ ||
        reg::LCDIF_CTRL1::B().UNDERFLOW_IRQ) {
        Lcdif::errCnt = Lcdif::errCnt + 1u;
    }

    reg::APBH_CTRL1::clr(reg::APBH_CTRL1_::CH0_AHB_ERROR_IRQ::mask |
                         reg::APBH_CTRL1_::CH0_CMDCMPLT_IRQ::mask);
    reg::LCDIF_CTRL1::clr(reg::LCDIF_CTRL1_::OVERFLOW_IRQ::mask |
                          reg::LCDIF_CTRL1_::UNDERFLOW_IRQ::mask);

    Lcdif::opaFinish = true;
}

void Lcdif::clean() {
    uint16_t start_x = SCREEN_START_X;
    uint16_t start_y = 0;
    uint16_t end_x = SCREEN_END_X;
    uint16_t end_y = SCREEN_END_Y;

    LCDIF_CMD8(0x2A);
    LCDIF_DAT32(BigEnd16(start_x) | (BigEnd16(end_x) << 16));
    LCDIF_CMD8(0x2B);
    LCDIF_DAT32(BigEnd16(start_y) | (BigEnd16(end_y) << 16));
    LCDIF_CMD8(0x2C);

    memset(lineBuffer, DISPLAY_INVERSE ? 0xFF : 0x00, 258u);

    uint32_t total = (static_cast<uint32_t>(end_x - start_x + 1u) *
                      static_cast<uint32_t>(end_y - start_y + 1u)) * 3u;
    uint32_t sent = 0;
    while (sent < total) {
        uint32_t chunk = total - sent;
        if (chunk > 258u) {
            chunk = 258u;
        }
        LCDIF_WriteDAT(lineBuffer, chunk);
        sent += chunk;
    }
}

void Lcdif::setIndicate(int indicateBit, int batteryBit) {
    uint32_t sx = 0, ex = 86, sy = 0, ey = 24;
    uint8_t setbit, setBat;

    if (indicateBit == -1) {
        setbit = static_cast<uint8_t>(save_ind_bit);
    } else {
        setbit = static_cast<uint8_t>(indicateBit);
        save_ind_bit = indicateBit;
    }

    if (batteryBit == -1) {
        setBat = static_cast<uint8_t>(save_bat);
    } else {
        save_bat = batteryBit;
        setBat = static_cast<uint8_t>(batteryBit);
    }

    LCDIF_CMD8(0x2A);
    LCDIF_DAT32(BigEnd16(sx) | (BigEnd16(ex) << 16));
    LCDIF_CMD8(0x2B);
    LCDIF_DAT32(BigEnd16(sy) | (BigEnd16(ey) << 16));
    LCDIF_CMD8(0x2C);

    // Build 86-byte pattern once and replicate 3x into 258-byte DMA bursts (8 * 258 = 24 * 86).
    memset(lineBuffer, 0xFF, 86u);
    lineBuffer[84] = 0x00;                                      // Battery Box
    lineBuffer[76] = ((setBat >> 0) & 1u) ? 0x00 : 0xFF;        // Battery 1st
    lineBuffer[77] = ((setBat >> 1) & 1u) ? 0x00 : 0xFF;        // Battery 2nd
    lineBuffer[75] = ((setBat >> 2) & 1u) ? 0x00 : 0xFF;        // Battery 3rd
    lineBuffer[78] = ((setBat >> 3) & 1u) ? 0x00 : 0xFF;        // Battery 4th
    lineBuffer[10] = ((setbit >> 2) & 1u) ? 0x00 : 0xFF;        // A..Z
    lineBuffer[28] = ((setbit >> 5) & 1u) ? 0x00 : 0xFF;        // TX
    lineBuffer[37] = ((setbit >> 0) & 1u) ? 0x00 : 0xFF;        // Left
    lineBuffer[44] = ((setbit >> 3) & 1u) ? 0x00 : 0xFF;        // a..z
    lineBuffer[50] = ((setbit >> 6) & 1u) ? 0x00 : 0xFF;        // RX
    lineBuffer[64] = ((setbit >> 1) & 1u) ? 0x00 : 0xFF;        // Right
    lineBuffer[82] = ((setbit >> 4) & 1u) ? 0x00 : 0xFF;        // Busy
    memcpy(&lineBuffer[86], lineBuffer, 86u);
    memcpy(&lineBuffer[172], lineBuffer, 86u);

    for (uint32_t i = 0u; i < 8u; i++) {
        LCDIF_WriteDAT(lineBuffer, 258u);
    }
}

void Lcdif::readBackVRAM(uint32_t x_start, uint32_t y_start, uint32_t x_end, uint32_t y_end, uint8_t *buf) {
    if (buf == nullptr ||
        x_start > x_end || x_end >= SCREEN_WIDTH ||
        y_start > y_end || y_end >= SCREEN_HEIGHT) {
        return;
    }

    uint32_t xstart = x_start;
    uint32_t xend = x_end;
    uint32_t ystart = y_start + SCREEN_START_Y;
    uint32_t yend = y_end + SCREEN_START_Y;
    uint32_t width = xend - xstart + 1u;
    uint32_t read_len = ((xend / 3u) - (xstart / 3u) + 1u) * 3u;
    if (read_len > (sizeof(lineBuffer) - 1u)) {
        return;
    }

    uint32_t p = 0;
    for (uint32_t line_i = ystart; line_i <= yend; line_i++) {
        LCDIF_CMD8(0x2A);
        LCDIF_DAT32(BigEnd16(xstart / 3u) | (BigEnd16(xend / 3u) << 16));
        LCDIF_CMD8(0x2B);
        LCDIF_DAT32(BigEnd16(line_i) | (BigEnd16(line_i) << 16));
        LCDIF_CMD8(0x2E);
        LCDIF_ReadDAT(lineBuffer, read_len);

        memcpy(&buf[p], &lineBuffer[xstart % 3u], width);
        p += width;
    }
}

void Lcdif::flushAreaBuf(uint32_t x_start, uint32_t y_start, uint32_t x_end, uint32_t y_end, uint8_t *buf) {
    if (buf == nullptr ||
        x_start > x_end || x_end >= SCREEN_WIDTH ||
        y_start > y_end || y_end >= SCREEN_HEIGHT) {
        return;
    }

    uint32_t xstart = x_start;
    uint32_t xend = x_end;
    uint32_t ystart = y_start + SCREEN_START_Y;
    uint32_t yend = y_end + SCREEN_START_Y;
    uint32_t x_off = xstart % 3u;
    uint32_t width = xend - xstart + 1u;
    uint32_t tx_len = x_off + width;
    if (tx_len > (sizeof(lineBuffer) - 1u)) {
        return;
    }

    LCDIF_CMD8(0x2A);
    LCDIF_DAT32(BigEnd16(xstart / 3u) | (BigEnd16(xend / 3u) << 16));

    LcdifDisplayThrottle display_throttle(yend - ystart + 1u);
    uint32_t p = 0;
    lineBuffer[sizeof(lineBuffer) - 1u] = 0x5Au;
    for (uint32_t line_i = ystart; line_i <= yend; line_i++) {
        LCDIF_CMD8(0x2B);
        LCDIF_DAT32(BigEnd16(line_i) | (BigEnd16(line_i) << 16));

        if (x_off != 0u) {
            LCDIF_CMD8(0x2E);
            LCDIF_ReadDAT(lineBuffer, 3);
        }
        memcpy(&lineBuffer[x_off], &buf[p], width);
        p += width;

        lcdif_bo_pace_if_needed(&display_throttle);
        LCDIF_CMD8(0x2C);
        LCDIF_WriteDAT(lineBuffer, tx_len);
    }
    if (lineBuffer[sizeof(lineBuffer) - 1u] != 0x5Au) {
        noteError();
        INFO("LineBuffer Error.\n");
    }
}

void Lcdif::fillArea(uint32_t x_start, uint32_t y_start, uint32_t x_end, uint32_t y_end, uint8_t color) {
    if (x_start > x_end || x_end >= SCREEN_WIDTH ||
        y_start > y_end || y_end >= SCREEN_HEIGHT) {
        return;
    }

    uint32_t ystart = y_start + SCREEN_START_Y;
    uint32_t yend = y_end + SCREEN_START_Y;
    uint32_t x_off = x_start % 3u;
    uint32_t width = x_end - x_start + 1u;
    uint32_t tx_len = x_off + width;
    if (tx_len > (sizeof(lineBuffer) - 1u)) {
        return;
    }

    LCDIF_CMD8(0x2A);
    LCDIF_DAT32(BigEnd16(x_start / 3u) | (BigEnd16(x_end / 3u) << 16));

    LcdifDisplayThrottle display_throttle(yend - ystart + 1u);
    memset(&lineBuffer[x_off], color, width);
    for (uint32_t line_i = ystart; line_i <= yend; line_i++) {
        LCDIF_CMD8(0x2B);
        LCDIF_DAT32(BigEnd16(line_i) | (BigEnd16(line_i) << 16));

        if (x_off != 0u) {
            LCDIF_CMD8(0x2E);
            LCDIF_ReadDAT(lineBuffer, 3);
            memset(&lineBuffer[x_off], color, width);
        }

        lcdif_bo_pace_if_needed(&display_throttle);
        LCDIF_CMD8(0x2C);
        LCDIF_WriteDAT(lineBuffer, tx_len);
    }
}

static const uint8_t kNibTo8[16] = {
    0x00u, 0x11u, 0x22u, 0x33u, 0x44u, 0x55u, 0x66u, 0x77u,
    0x88u, 0x99u, 0xAAu, 0xBBu, 0xCCu, 0xDDu, 0xEEu, 0xFFu
};

static const uint16_t kByteTo2Pix[256] = {
    0x0000u, 0x1100u, 0x2200u, 0x3300u, 0x4400u, 0x5500u, 0x6600u, 0x7700u,
    0x8800u, 0x9900u, 0xAA00u, 0xBB00u, 0xCC00u, 0xDD00u, 0xEE00u, 0xFF00u,
    0x0011u, 0x1111u, 0x2211u, 0x3311u, 0x4411u, 0x5511u, 0x6611u, 0x7711u,
    0x8811u, 0x9911u, 0xAA11u, 0xBB11u, 0xCC11u, 0xDD11u, 0xEE11u, 0xFF11u,
    0x0022u, 0x1122u, 0x2222u, 0x3322u, 0x4422u, 0x5522u, 0x6622u, 0x7722u,
    0x8822u, 0x9922u, 0xAA22u, 0xBB22u, 0xCC22u, 0xDD22u, 0xEE22u, 0xFF22u,
    0x0033u, 0x1133u, 0x2233u, 0x3333u, 0x4433u, 0x5533u, 0x6633u, 0x7733u,
    0x8833u, 0x9933u, 0xAA33u, 0xBB33u, 0xCC33u, 0xDD33u, 0xEE33u, 0xFF33u,
    0x0044u, 0x1144u, 0x2244u, 0x3344u, 0x4444u, 0x5544u, 0x6644u, 0x7744u,
    0x8844u, 0x9944u, 0xAA44u, 0xBB44u, 0xCC44u, 0xDD44u, 0xEE44u, 0xFF44u,
    0x0055u, 0x1155u, 0x2255u, 0x3355u, 0x4455u, 0x5555u, 0x6655u, 0x7755u,
    0x8855u, 0x9955u, 0xAA55u, 0xBB55u, 0xCC55u, 0xDD55u, 0xEE55u, 0xFF55u,
    0x0066u, 0x1166u, 0x2266u, 0x3366u, 0x4466u, 0x5566u, 0x6666u, 0x7766u,
    0x8866u, 0x9966u, 0xAA66u, 0xBB66u, 0xCC66u, 0xDD66u, 0xEE66u, 0xFF66u,
    0x0077u, 0x1177u, 0x2277u, 0x3377u, 0x4477u, 0x5577u, 0x6677u, 0x7777u,
    0x8877u, 0x9977u, 0xAA77u, 0xBB77u, 0xCC77u, 0xDD77u, 0xEE77u, 0xFF77u,
    0x0088u, 0x1188u, 0x2288u, 0x3388u, 0x4488u, 0x5588u, 0x6688u, 0x7788u,
    0x8888u, 0x9988u, 0xAA88u, 0xBB88u, 0xCC88u, 0xDD88u, 0xEE88u, 0xFF88u,
    0x0099u, 0x1199u, 0x2299u, 0x3399u, 0x4499u, 0x5599u, 0x6699u, 0x7799u,
    0x8899u, 0x9999u, 0xAA99u, 0xBB99u, 0xCC99u, 0xDD99u, 0xEE99u, 0xFF99u,
    0x00AAu, 0x11AAu, 0x22AAu, 0x33AAu, 0x44AAu, 0x55AAu, 0x66AAu, 0x77AAu,
    0x88AAu, 0x99AAu, 0xAAAAu, 0xBBAAu, 0xCCAAu, 0xDDAAu, 0xEEAAu, 0xFFAAu,
    0x00BBu, 0x11BBu, 0x22BBu, 0x33BBu, 0x44BBu, 0x55BBu, 0x66BBu, 0x77BBu,
    0x88BBu, 0x99BBu, 0xAABBu, 0xBBBBu, 0xCCBBu, 0xDDBBu, 0xEEBBu, 0xFFBBu,
    0x00CCu, 0x11CCu, 0x22CCu, 0x33CCu, 0x44CCu, 0x55CCu, 0x66CCu, 0x77CCu,
    0x88CCu, 0x99CCu, 0xAACCu, 0xBBCCu, 0xCCCCu, 0xDDCCu, 0xEECCu, 0xFFCCu,
    0x00DDu, 0x11DDu, 0x22DDu, 0x33DDu, 0x44DDu, 0x55DDu, 0x66DDu, 0x77DDu,
    0x88DDu, 0x99DDu, 0xAADDu, 0xBBDDu, 0xCCDDu, 0xDDDDu, 0xEEDDu, 0xFFDDu,
    0x00EEu, 0x11EEu, 0x22EEu, 0x33EEu, 0x44EEu, 0x55EEu, 0x66EEu, 0x77EEu,
    0x88EEu, 0x99EEu, 0xAAEEu, 0xBBEEu, 0xCCEEu, 0xDDEEu, 0xEEEEu, 0xFFEEu,
    0x00FFu, 0x11FFu, 0x22FFu, 0x33FFu, 0x44FFu, 0x55FFu, 0x66FFu, 0x77FFu,
    0x88FFu, 0x99FFu, 0xAAFFu, 0xBBFFu, 0xCCFFu, 0xDDFFu, 0xEEFFu, 0xFFFFu,
};

void __attribute__((target("arm"), optimize("O2")))
Lcdif::flushAreaBuf4bpp(uint32_t x_start, uint32_t y_start, uint32_t x_end, uint32_t y_end, const uint8_t *fb4bpp) {
    if (fb4bpp == nullptr ||
        x_start > x_end || x_end >= SCREEN_WIDTH ||
        y_start > y_end || y_end >= SCREEN_HEIGHT) {
        return;
    }

    // ST7586S addresses 3 pixels per column and auto-wraps across rows inside a single
    // 0x2A/0x2B/0x2C window. Aligning to full 3-pixel column groups from the complete 4bpp
    // framebuffer eliminates all 0x2E readbacks and replaces per-row 0x2B/0x2C overhead
    // with ping-pong async APBH DMA streaming.
    uint32_t col_start = x_start / 3u;
    uint32_t col_end = x_end / 3u;
    uint32_t ax0 = col_start * 3u;
    uint32_t row_bytes = (col_end - col_start + 1u) * 3u;
    uint32_t ystart = y_start + SCREEN_START_Y;
    uint32_t yend = y_end + SCREEN_START_Y;
    if (row_bytes > (sizeof(lineBuffers[0]) - 1u)) {
        return;
    }

    uint32_t x_limit = ax0 + row_bytes;
    uint32_t pad_bytes = 0u;
    if (x_limit > SCREEN_WIDTH) {
        pad_bytes = x_limit - SCREEN_WIDTH;
        x_limit = SCREEN_WIDTH;
    }

    LCDIF_CMD8(0x2A);
    LCDIF_DAT32(BigEnd16(col_start) | (BigEnd16(col_end) << 16));
    LCDIF_CMD8(0x2B);
    LCDIF_DAT32(BigEnd16(ystart) | (BigEnd16(yend) << 16));
    LCDIF_CMD8(0x2C);

    LcdifDisplayThrottle display_throttle(yend - ystart + 1u);
    uint32_t cur = 0u;
    bool dma_inflight = false;
    lineBuffers[0][sizeof(lineBuffers[0]) - 1u] = 0x5Au;
    lineBuffers[1][sizeof(lineBuffers[1]) - 1u] = 0x5Au;

    for (uint32_t row = y_start; row <= y_end; row++) {
        const uint8_t *src_row = fb4bpp + (row * 128u);
        uint8_t *dst = lineBuffers[cur];
        uint32_t x = ax0;

        if ((x < x_limit) && ((x & 1u) != 0u)) {
            *dst++ = kNibTo8[src_row[x >> 1] & 0x0Fu];
            x++;
        }
        if ((reinterpret_cast<uintptr_t>(dst) & 3u) == 0u) {
            uint32_t *dst32 = reinterpret_cast<uint32_t *>(dst);
            const uint8_t *src = &src_row[x >> 1];
            while ((x + 3u) < x_limit) {
                uint32_t p01 = kByteTo2Pix[src[0]];
                uint32_t p23 = kByteTo2Pix[src[1]];
                *dst32++ = p01 | (p23 << 16);
                src += 2;
                x += 4u;
            }
            dst = reinterpret_cast<uint8_t *>(dst32);
            while ((x + 1u) < x_limit) {
                uint16_t pair = kByteTo2Pix[*src++];
                dst[0] = static_cast<uint8_t>(pair);
                dst[1] = static_cast<uint8_t>(pair >> 8);
                dst += 2;
                x += 2u;
            }
        } else {
            const uint8_t *src = &src_row[x >> 1];
            while ((x + 1u) < x_limit) {
                uint16_t pair = kByteTo2Pix[*src++];
                dst[0] = static_cast<uint8_t>(pair);
                dst[1] = static_cast<uint8_t>(pair >> 8);
                dst += 2;
                x += 2u;
            }
        }
        if (x < x_limit) {
            *dst++ = kNibTo8[src_row[x >> 1] >> 4];
        }
        for (uint32_t p = 0u; p < pad_bytes; p++) {
            *dst++ = 0xFFu;
        }

        if (dma_inflight) {
            if (!LCDIF_WaitIdleFast()) {
                // RecoverStall already counted the stall; just drop the frame.
                dma_inflight = false;
                break;
            }
        }
        lcdif_bo_pace_if_needed(&display_throttle);
        LCDIF_StartDAT_Async(lineBuffers[cur], row_bytes);
        dma_inflight = true;
        cur ^= 1u;
    }

    if (dma_inflight) {
        (void)LCDIF_WaitIdleFast();
    }

    if (lineBuffers[0][sizeof(lineBuffers[0]) - 1u] != 0x5Au ||
        lineBuffers[1][sizeof(lineBuffers[1]) - 1u] != 0x5Au) {
        noteError();
        INFO("LineBuffer Error.\n");
    }
}

void Lcdif::setContrast(uint8_t contrast) {
    LCDIF_CMD8(0x25);
    LCDIF_DAT8(contrast & 0x7Fu);
}

bool Lcdif::isSleeping() {
    return sleeping;
}

void Lcdif::setSleep(bool sleep) {
    if (sleep == sleeping) {
        return;
    }
    if (sleep) {
        LCDIF_CMD8(0x28); // Display OFF
        LCDIF_CMD8(0x10); // Sleep IN (booster off, DDRAM/contrast retained)
        sleeping = true;
    } else {
        LCDIF_CMD8(0x11); // Sleep OUT
        if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
            vTaskDelay(pdMS_TO_TICKS(120));
        } else {
            portDelayms(120);
        }
        LCDIF_CMD8(0x29); // Display ON
        sleeping = false;
    }
}

void Lcdif::deviceInit() {
    DMAChainsInit();
    LCDIF_EnableDMAChannel(true);
    LCDIF_ResetDMAChannel();
    SetTiming();

    portEnableIRQ(HW_IRQ_LCDIF_DMA, true);
    portEnableIRQ(HW_IRQ_LCDIF_ERROR, true);
    reg::APBH_CTRL1::clr(reg::APBH_CTRL1_::CH0_CMDCMPLT_IRQ_EN::mask);
    reg::APBH_CTRL1::set(reg::APBH_CTRL1_::CH0_CMDCMPLT_IRQ_EN::val(1));

    reg::LCDIF_CTRL1::clr(reg::LCDIF_CTRL1_::MODE86::mask |
                          reg::LCDIF_CTRL1_::LCD_CS_CTRL::mask);
    reg::LCDIF_CTRL1::set(reg::LCDIF_CTRL1_::OVERFLOW_IRQ_EN::mask |
                          reg::LCDIF_CTRL1_::UNDERFLOW_IRQ_EN::mask |
                          reg::LCDIF_CTRL1_::BUSY_ENABLE::mask);

    reg::LCDIF_CTRL1::clr(reg::LCDIF_CTRL1_::BYTE_PACKING_FORMAT::mask);
    reg::LCDIF_CTRL1::set(reg::LCDIF_CTRL1_::BYTE_PACKING_FORMAT::val(0xF));
    reg::LCDIF_CTRL1::clr(reg::LCDIF_CTRL1_::READ_MODE_NUM_PACKED_SUBWORDS::mask);
    reg::LCDIF_CTRL1::set(reg::LCDIF_CTRL1_::READ_MODE_NUM_PACKED_SUBWORDS::val(4));
    reg::LCDIF_CTRL1::clr(reg::LCDIF_CTRL1_::FIRST_READ_DUMMY::mask);
    reg::LCDIF_CTRL1::set(reg::LCDIF_CTRL1_::FIRST_READ_DUMMY::val(1));

    reg::LCDIF_CTRL1::clr(reg::LCDIF_CTRL1_::RESET::mask);
    vTaskDelay(pdMS_TO_TICKS(120));
    reg::LCDIF_CTRL1::set(reg::LCDIF_CTRL1_::RESET::mask);

    opaFinish = true;

    LCDIF_CMD8(0xD7); // Auto Load Set
    LCDIF_DAT8(0x9F);
    LCDIF_CMD8(0xE0); // EE Read/write mode
    LCDIF_DAT8(0x00); // Set read mode

    vTaskDelay(pdMS_TO_TICKS(100));

    LCDIF_CMD8(0xE3); // Read active

    vTaskDelay(pdMS_TO_TICKS(100));

    LCDIF_CMD8(0xE1); // Cancel control

    LCDIF_CMD8(0x11); // sleep out

    vTaskDelay(pdMS_TO_TICKS(500));

    LCDIF_CMD8(0x28); // Display off

    LCDIF_CMD8(0xC0); // Set Vop by initial Module
    LCDIF_DAT8(0x01);
    LCDIF_DAT8(0x01);

    LCDIF_CMD8(0xC3); // Bias select
    LCDIF_DAT8(0x02);

    LCDIF_CMD8(0xC4); // Setting Booster times
    LCDIF_DAT8(0x07);

    LCDIF_CMD8(0xC5); // Booster Efficiency selection
    LCDIF_DAT8(0x02);

    LCDIF_CMD8(0xD0); // Analog circuit setting
    LCDIF_DAT8(0x1D);

    LCDIF_CMD8(0xB5); // N-Line
    LCDIF_DAT8(0x8C);
    LCDIF_DAT8(0x00);

    LCDIF_CMD8(0x38); // Idle mode off

    LCDIF_CMD8(0x3A); // pix format
    LCDIF_DAT8(7);

    LCDIF_CMD8(0x36); // Memory Access Control
    LCDIF_DAT8(0x48);

    LCDIF_CMD8(0xB0); // Set Duty
    LCDIF_DAT8(0x87);

    LCDIF_CMD8(0xB4); // Partial Saving Power Mode Selection
    LCDIF_DAT8(0xA0);

    LCDIF_CMD8(0x29); // Display on
    sleeping = false;

    if (DISPLAY_INVERSE) {
        LCDIF_CMD8(0x21); // Display inversion on
    }

    uint8_t ID[3];
    uint8_t *rx_buf = reinterpret_cast<uint8_t *>(lcdif_dma_buf);

    LCDIF_CMD8(0xDA);
    LCDIF_ReadDAT(rx_buf, 1);
    ID[0] = rx_buf[0];

    LCDIF_CMD8(0xDB);
    LCDIF_ReadDAT(rx_buf, 1);
    ID[1] = rx_buf[0];

    LCDIF_CMD8(0xDC);
    LCDIF_ReadDAT(rx_buf, 1);
    ID[2] = rx_buf[0];

    for (int i = 0; i < 3; i++) {
        printf("LCD ID[%d]:%02x\n", i, ID[i]);
    }

    extern uint32_t g_lcd_contrast;
    setContrast(static_cast<uint8_t>(g_lcd_contrast));

    clean();
}
