/**
 * @file Ports/Prime/RevC/drivers/s3c2416_timer.hpp
 * @brief S3C2416 PWM timer driver (TIMER0 monotonic clock + TIMER4 100 Hz FreeRTOS tick).
 */
#pragma once

#include <stdint.h>

namespace flint::prime_revc::timer {

void init();
void start_rtos_tick(uint32_t tick_hz, void (*tick_fn)());
void recompute_clock();
uint32_t ticks_ms();
uint64_t ticks_us();

}  // namespace flint::prime_revc::timer
