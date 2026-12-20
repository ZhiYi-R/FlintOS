/**
 * @file Core/pal/touch.hpp
 * @brief Optional capacitive/resistive touch input abstraction.
 */
#pragma once

#include <stdint.h>

namespace flint::pal {

enum class TouchKind : uint8_t {
    Down = 0,
    Move = 1,
    Up   = 2,
};

struct TouchEvent {
    TouchKind kind;
    int16_t x;
    int16_t y;
    uint8_t id;
};

namespace touch {

bool pop_event(TouchEvent &out);
void drain();

}  // namespace touch

}  // namespace flint::pal
