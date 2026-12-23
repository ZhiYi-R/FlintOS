/**
 * @file Ports/hp39gii/bootloader/drivers/stmp_board.hpp
 * @brief STMP3770 board initialization, timing, and power/reset helpers.
 */
#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "FreeRTOS.h"   // TickType_t for driverWait*

#ifdef __cplusplus

class Board {
public:
    static void init();

    // Non-inline so function-local `static last_val` keeps internal linkage.
    static uint32_t getPWRSpeed();

    static uint32_t getTime_us();
    static uint32_t getTime_ms();
    static uint32_t getTime_s();
    static uint32_t getTick();
    static void     resetTick();
    static void     reset(bool user = false);
    static uint32_t getBatteryVoltage_mv();
    static uint32_t getBatteryMode();

private:
    static inline uint32_t boardTick = 0;

    [[gnu::always_inline]] static void AHBH_DMAInit();
    [[gnu::always_inline]] static void AHBX_DMAInit();
    [[gnu::always_inline]] static void GPMI_Init();
    [[gnu::always_inline]] static void HardECC8_Init();
    [[gnu::always_inline]] static void USBPHYInit();
    [[gnu::always_inline]] static void LCDIF_Init();
    [[gnu::always_inline]] static void RTC_Init();
};

extern "C" {
#endif

uint64_t nsToCycles(uint64_t nstime, uint64_t period, uint64_t min);

bool driverWaitTrueF(bool (*f)(), TickType_t timeout);
bool driverWaitFalseF(bool (*f)(), TickType_t timeout);

void portBoardInit(void);
void portDelayus(uint32_t us);
void portDelayms(uint32_t ms);
void boardInit(void);

uint32_t portBoardGetTime_us(void);
uint32_t portBoardGetTime_ms(void);

void portBoardReset(void);

#ifdef __cplusplus
}
#endif
