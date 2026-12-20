/**
 * @file Core/pal/power.hpp
 * @brief Platform power, clocks, RTC, thermal, and lifecycle abstraction
 */
#pragma once

#include <stdint.h>

namespace flint {
namespace pal {
namespace power {

uint32_t battery_mv();
uint32_t cpu_freq_mhz();
int32_t core_temp_c();

uint32_t rtc_get_sec();
void rtc_set_sec(uint32_t sec);

void set_power_save(char mode);
void set_usb_charge(bool enable);

void reboot();
void power_off();
bool should_quit();

}  // namespace power
}  // namespace pal
}  // namespace flint
