/**
 * @file Ports/Prime/RevC/drivers/s3c2416_rtc.hpp
 * @brief S3C2416 BCD RTC interface.
 */
#pragma once

#include <stdint.h>

namespace flint::prime_revc::rtc {

void init();
uint32_t get_sec();
void set_sec(uint32_t sec);
uint32_t get_fattime();

}  // namespace flint::prime_revc::rtc
