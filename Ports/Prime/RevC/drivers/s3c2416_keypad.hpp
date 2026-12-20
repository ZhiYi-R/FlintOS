/**
 * @file Ports/Prime/RevC/drivers/s3c2416_keypad.hpp
 * @brief HP Prime Rev.C 8x8 matrix keypad driver (GPD0..7 / GPG0..7).
 */
#pragma once

#include "pal/input.hpp"

namespace flint::prime_revc::keypad {

void init();
void scan();
bool pop_event(flint::pal::KeyEvent &out);
bool is_key_down(flint::pal::Key key);
void drain();

}  // namespace flint::prime_revc::keypad
