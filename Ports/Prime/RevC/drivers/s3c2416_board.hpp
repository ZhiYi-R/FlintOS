/**
 * @file Ports/Prime/RevC/drivers/s3c2416_board.hpp
 * @brief S3C2416 board clocks, cache, LEDs, battery ADC, and power control.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace flint::prime_revc::board {

void init();
void set_led_rgb(bool blue, bool green, bool red);
void set_cpu_level(uint8_t level);  // 0=100 MHz, 1=200 MHz, 2=400 MHz

uint32_t fclk_hz();
uint32_t armclk_hz();
uint32_t hclk_hz();
uint32_t pclk_hz();

void delay_us(uint32_t us);
void dcache_clean_range(const void *addr, size_t len);
void dcache_clean_invalidate_all();
void icache_invalidate_all();
void wait_for_interrupt();

bool usb_vbus_present();
uint32_t battery_mv();

[[noreturn]] void reboot();
[[noreturn]] void power_off();

}  // namespace flint::prime_revc::board
