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
uint32_t ticks_to_us_clamped(TickType_t ticks) {
    uint32_t period_ms = static_cast<uint32_t>(portTICK_PERIOD_MS);
    if (period_ms == 0u) {
        period_ms = 1u;
    }
    uint64_t us = static_cast<uint64_t>(static_cast<uint32_t>(ticks)) * period_ms * 1000u;
    return (us > UINT32_MAX) ? UINT32_MAX : static_cast<uint32_t>(us);
}
} // namespace

// DIGCTL-elapsed waits with an independent poll escape: RTC_MILLISECONDS can
// stall with a dead 32 kHz crystal, and a wedged LCD must never hang boot.
bool driverWaitTrueF(bool (*f)(), TickType_t timeout) {
    if (f == nullptr) {
        return true;
    }

    const uint32_t start_us = portBoardGetTime_us();
    const uint32_t timeout_us = ticks_to_us_clamped(timeout);
    const bool bounded = (timeout != portMAX_DELAY);
    uint32_t polls = 4000000u;

    while (((*f)()) == false) {
        if (bounded &&
            (static_cast<uint32_t>(portBoardGetTime_us() - start_us) >= timeout_us ||
             --polls == 0u)) {
            return true;
        }
    }
    return false;
}

bool driverWaitFalseF(bool (*f)(), TickType_t timeout) {
    if (f == nullptr) {
        return true;
    }

    const uint32_t start_us = portBoardGetTime_us();
    const uint32_t timeout_us = ticks_to_us_clamped(timeout);
    const bool bounded = (timeout != portMAX_DELAY);
    uint32_t polls = 4000000u;

    while (((*f)()) == true) {
        if (bounded &&
            (static_cast<uint32_t>(portBoardGetTime_us() - start_us) >= timeout_us ||
             --polls == 0u)) {
            return true;
        }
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
