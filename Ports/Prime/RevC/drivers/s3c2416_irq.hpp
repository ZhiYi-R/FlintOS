/**
 * @file Ports/Prime/RevC/drivers/s3c2416_irq.hpp
 * @brief S3C2416 dual-bank interrupt controller (INTC) interface.
 */
#pragma once

#include <stdint.h>

namespace flint::prime_revc::irq {

using Handler = void (*)();

inline constexpr int kMaxIrqs = 40;
inline constexpr int kIrqEint2  = 2;   // Touch panel INT
inline constexpr int kIrqEint47 = 4;
inline constexpr int kIrqEint8  = 5;   // Keypad / ON key
inline constexpr int kIrqTimer0 = 10;
inline constexpr int kIrqTimer4 = 14;  // FreeRTOS tick

void init();
void register_handler(int num, Handler fn);
void enable(int num);
void disable(int num);
void clear_pending(int num);

}  // namespace flint::prime_revc::irq

extern "C" void s3c2416_dispatch_irq(void);
