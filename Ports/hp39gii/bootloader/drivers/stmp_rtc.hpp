/**
 * @file Ports/hp39gii/bootloader/drivers/stmp_rtc.hpp
 * @brief STMP3770 RTC driver.
 */
#pragma once

#include <stdint.h>

#ifdef __cplusplus

class Rtc {
public:
    static void init();
    static void syncBeforePowerOff();

    static uint32_t getSeconds();
    static void     setSeconds(uint32_t s);
};

extern "C" {
#endif

uint32_t rtc_get_seconds(void);
void     rtc_set_seconds(uint32_t s);
void     rtc_sync_before_poweroff(void);

#ifdef __cplusplus
}
#endif
