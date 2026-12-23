/**
 * @file Ports/hp39gii/bootloader/drivers/stmp_clkctrl.hpp
 * @brief STMP3770 clock-control driver with 5-floor DVFS/brownout arbitration.
 */
#pragma once

#include <stdint.h>

class Clk {
public:
    static void setCPUDivider(uint32_t div);
    static void setHCLKDivider(uint32_t div);
    static bool setCPUFracDivider(uint32_t div);
    static void getCoreFreqDIV(uint32_t *CPU_DIV, uint32_t *CPU_Frac, uint32_t *HCLK_DIV);

    static void setSlowMinFrac(uint8_t frac);
    static bool isSlowdownEnabled();
    static int getSlowMode();
    static void enterSlow();
    static void exitSlow();
    static void exitSlowFromIsr();
    static void slowEnable(int mode);

    static void setBootFloor(uint32_t min_div);
    static void setPowerFloor(uint32_t min_div);
    static void setShutdownFloor(uint32_t min_div);
    static void setDisplayFloor(uint32_t min_div);
    static void setBrownoutFloorIsr(uint32_t min_div);
    static void brownoutThrottleIsr();
    static void clearBrownoutFloor();
    static uint32_t getEffectiveFloor();

    static void init();

private:
    static uint8_t min_cpu_frac_sd;

    [[gnu::always_inline]] static void PLLEnable(bool enable);
    static void setCPU_HFreqDomain(bool enable);
    [[gnu::always_inline]] static void enableUSBClock(bool enable);
};
