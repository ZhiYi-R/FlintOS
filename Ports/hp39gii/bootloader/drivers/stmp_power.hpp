/**
 * @file Ports/hp39gii/bootloader/drivers/stmp_power.hpp
 * @brief STMP3770 power, Turbo DVFS governor, brownout protection, and charger driver.
 */
#pragma once

#include <stdint.h>

#include "turbo_governor.hpp"

enum PowerPerfLevel_t : uint32_t {
    PWR_PERF_LOW = 0,   // P1 Cruise:      131 MHz, 1200 mV batt / 1300 mV USB
    PWR_PERF_MID = 1,   // P2 Interactive: 262 MHz, 1300 mV
    PWR_PERF_HIGH = 2,  // P3 Turbo:       320 MHz, 1450 mV
};

class Power {
public:
    static void init();
    static void chargeEnable(bool enable);
    static uint32_t getChargeStatus();
    static bool hasExternal5V();
    static bool hasUsbVbus();
    static int getMode();
    static void enterStandby();
    static void requestWakeFromStandby();
    static bool isInStandby();
    static bool powerOff();
    static bool forcePowerOff();
    static bool emergencyPowerOff();
    static bool isShuttingDown();
    static void noteFirstSystemFrame();
    static void noteBootLoad();
    static bool isFastBootOk();
    static bool canUnlockBoot();
    static bool needsDisplayThrottle();

    static PowerPerfLevel_t getProfile();
    static uint32_t getVdddTargetMv();
    static void getBrownoutCounts(uint32_t *vddd, uint32_t *vddio,
                                  uint32_t *vdda, uint32_t *batt);
    static void completeBoot();

    static void setMode(int mode);
    static bool onPerfHintIsr(uint32_t op);
    static bool serviceBoostNow();
    static bool service100ms(uint32_t busy_pct, int32_t core_temp_c);
    static bool updateForBattery(uint32_t batt_mv);
    static uint32_t getPackedPerfStatus();
};
