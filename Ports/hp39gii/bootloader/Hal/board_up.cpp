/**
 * @file Ports/hp39gii/bootloader/Hal/board_up.cpp
 * @brief Board initialization (strict power-before-PLL order) and polling wait helpers.
 */

#include <limits.h>
#include <stdint.h>

#include "FreeRTOS.h"
#include "task.h"

#include "stmp_clkctrl.hpp"
#include "stmp_lradc.hpp"
#include "stmp_power.hpp"
#include "stmp_uartdbg.hpp"
#include "interrupt_up.h"

#include "stmp_board.hpp"
#include "stmp_audioout.hpp"
#include "mtd_up.hpp"
#include "display_up.hpp"
#include "keyboard_up.h"
#include "stmp_gpio.hpp"
#include "stmp_rtc.hpp"

#include "debug.h"

namespace {
uint32_t ticks_to_ms_clamped(TickType_t ticks) {
    uint32_t period_ms = static_cast<uint32_t>(portTICK_PERIOD_MS);
    if (period_ms == 0u) {
        period_ms = 1u;
    }
    if (static_cast<uint32_t>(ticks) > (UINT32_MAX / period_ms)) {
        return UINT32_MAX;
    }
    return static_cast<uint32_t>(ticks) * period_ms;
}
} // namespace

bool driverWaitTrueF(bool (*f)(), TickType_t timeout) {
    if (f == nullptr) {
        return true;
    }

    uint32_t start_ms = portBoardGetTime_ms();
    uint32_t timeout_ms = ticks_to_ms_clamped(timeout);

    while (((*f)()) == false) {
        if (timeout != portMAX_DELAY) {
            if (static_cast<uint32_t>(portBoardGetTime_ms() - start_ms) >= timeout_ms) {
                return true;
            }
        }
        portDelayus(1);
    }
    return false;
}

bool driverWaitFalseF(bool (*f)(), TickType_t timeout) {
    if (f == nullptr) {
        return true;
    }

    uint32_t start_ms = portBoardGetTime_ms();
    uint32_t timeout_ms = ticks_to_ms_clamped(timeout);

    while (((*f)()) == true) {
        if (timeout != portMAX_DELAY) {
            if (static_cast<uint32_t>(portBoardGetTime_ms() - start_ms) >= timeout_ms) {
                return true;
            }
        }
        portDelayus(1);
    }
    return false;
}

void boardInit(void) {
    INFO("portBoardInit\n");

    // 1. Initialize ICOLL first so SFTRST does not wipe later IRQ enables.
    IRQInit();

    // 2. Reset and initialize LRADC before power init samples battery voltage.
    Lradc::init();

    // 3. Raise VDDD and configure power rails before enabling PLL / boosting clocks.
    Power::init();

    // 4. Enable PLL and configure CPU/HCLK/USB clocks once power rails are stable.
    Clk::init();

    // 5. Initialize remaining SoC DMA, flash, display, USB PHY, and RTC blocks.
    portBoardInit();

    // 6. Initialize UART and remaining peripheral interfaces.
    Uart::init();
    Mtd::interfaceInit();
    Display::interfaceInit();
    Keyboard::gpioInit();
    Rtc::init();

#ifdef ENABLE_AUIDIOOUT
    AudioOut::init();
#endif
}
