/**
 * @file Ports/Prime/RevC/drivers/s3c2416_lcd.hpp
 * @brief S3C2416 FIMD + ILI9322 320x240 RGB565 display driver.
 */
#pragma once

#include <stdint.h>

namespace flint::prime_revc::lcd {

inline constexpr uint32_t kWidth  = 320U;
inline constexpr uint32_t kHeight = 240U;
inline constexpr uint32_t kStride = kWidth * 2U;

void init();
void set_backlight(bool on);
void set_brightness(uint8_t pct);  // 0..100 via Timer 1 PWM on GPB1/TOUT1
void set_grayscale(bool enabled);
void recompute_clock();
uint16_t *framebuffer();
void flush_rect(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1);

}  // namespace flint::prime_revc::lcd
