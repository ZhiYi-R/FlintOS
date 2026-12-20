/**
 * @file Ports/hp39gii/bootloader/drivers/timer/stmp_timer.hpp
 * @brief STMP3770 TIMROT timer driver.
 */
#pragma once

#include <stdint.h>

class Timer {
public:
    static void init();
    static bool enableIRQ(int timer, bool enable);
    static bool enable(int timer, bool enable);
    static bool setPeriod(int timer, unsigned int us);
    static int  getTimer();

private:
    static inline uint32_t timer0ReloadVal = 0;
    static inline uint32_t timer1ReloadVal = 0;
};
