/**
 * @file Ports/Prime/RevC/drivers/s3c2416_touch.hpp
 * @brief HP Prime Rev.C I2C0 capacitive touch driver (NT11002 / GT9137 auto-probe).
 */
#pragma once

#include "pal/touch.hpp"

namespace flint::prime_revc::touch {

bool init();
void poll();
bool pop_event(flint::pal::TouchEvent &out);
void drain();

}  // namespace flint::prime_revc::touch
