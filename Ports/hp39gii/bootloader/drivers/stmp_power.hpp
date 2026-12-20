/**
 * @file Bootloader/drivers/stmp_power.hpp
 * @brief STMP3770 power, adaptive DVFS, brownout protection, and charger driver.
 */
#pragma once

#include <stdint.h>

enum PowerPerfLevel_t : uint32_t {
    PWR_PERF_LOW = 0,   // Conservative low-battery tier: 1300 mV, 144 MHz max
    PWR_PERF_MID = 1,   // Balanced battery tier:         1375 mV, 288 MHz max
    PWR_PERF_HIGH = 2,  // Full performance tier:         1475 mV, 432 MHz max
};

class Power {
public:
    static void init();
    static void chargeEnable(bool enable);
    static uint32_t getChargeStatus();
    static void powerOff();

    static PowerPerfLevel_t getProfile();
    static uint32_t getVdddTargetMv();
    static void getBrownoutCounts(uint32_t *vddd, uint32_t *vddio,
                                  uint32_t *vdda, uint32_t *batt);
    static void completeBoot();
    static bool service100ms();
    static bool updateForBattery(uint32_t batt_mv);
};
