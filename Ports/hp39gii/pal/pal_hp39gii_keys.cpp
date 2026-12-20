/**
 * @file Ports/hp39gii/pal/pal_hp39gii_keys.cpp
 * @brief Isolated HP 39GII matrix scan-code <-> logical flint::pal::Key mapper.
 *
 * Kept in its own translation unit so keyboard_gii39.h's hardware KEY_* enum
 * never collides with Core/pal/input.hpp's logical KEY_* constants.
 */
#include <array>
#include <stdint.h>

#include "keyboard_gii39.h"
#include "sys_llapi.h"

namespace {

inline constexpr uint8_t kLogicalCount = 51U;
inline constexpr uint8_t kMaxHwCode = 80U;  // KEY_ON = (10 << 3)
inline constexpr uint8_t kUnmapped = 0xFFU;

/* Indexed by flint::pal::Key (0..50). Must stay aligned with Core/pal/input.hpp. */
inline constexpr std::array<uint8_t, kLogicalCount> kLogicalToHw = {
    KEY_F1, KEY_F2, KEY_F3, KEY_F4, KEY_F5, KEY_F6,
    KEY_UP, KEY_RIGHT, KEY_LEFT, KEY_DOWN,
    KEY_SYMB, KEY_NUM, KEY_HOME, KEY_PLOT, KEY_VIEWS,
    KEY_XTPHIN, KEY_VARS, KEY_APPS, KEY_ABC, KEY_BACKSPACE,
    KEY_SIN, KEY_MATH, KEY_TAN, KEY_LN, KEY_LOG,
    KEY_X2, KEY_COS, KEY_LEFTBRACKET, KEY_RIGHTBRACKET, KEY_DIVISION,
    KEY_COMMA, KEY_XY, KEY_8, KEY_9, KEY_MULTIPLICATION,
    KEY_ALPHA, KEY_7, KEY_5, KEY_6, KEY_SUBTRACTION,
    KEY_SHIFT, KEY_4, KEY_2, KEY_3, KEY_PLUS,
    KEY_0, KEY_1, KEY_DOT, KEY_NEGATIVE, KEY_ENTER,
    KEY_ON,
};

consteval std::array<uint8_t, kMaxHwCode + 1U> build_reverse_table() {
    std::array<uint8_t, kMaxHwCode + 1U> map{};
    map.fill(kUnmapped);
    for (uint8_t logical = 0; logical < kLogicalCount; ++logical) {
        const uint8_t hw = kLogicalToHw[logical];
        if (hw <= kMaxHwCode) {
            map[hw] = logical;
        }
    }
    return map;
}

inline constexpr auto kHwToLogical = build_reverse_table();

consteval bool verify_key_bijection() {
    for (uint8_t logical = 0; logical < kLogicalCount; ++logical) {
        const uint8_t hw = kLogicalToHw[logical];
        if (hw > kMaxHwCode || kHwToLogical[hw] != logical) {
            return false;
        }
    }
    return true;
}

static_assert(verify_key_bijection(),
              "kLogicalToHw must map each logical key to a unique scan code <= kMaxHwCode");

}  // namespace

extern "C" {

bool hp39gii_pal_pop_key(uint8_t *out_logical, bool *out_pressed) {
    for (;;) {
        uint32_t ev = ll_vm_pop_key();
        if (ev == 0xFFFFFFFFU) {
            return false;
        }
        uint32_t hw = ev & 0xFFFFU;
        if (hw <= kMaxHwCode && kHwToLogical[hw] != kUnmapped) {
            *out_logical = kHwToLogical[hw];
            *out_pressed = ((ev >> 16) != 0U);
            return true;
        }
    }
}

bool hp39gii_pal_is_key_down(uint8_t logical) {
    if (logical >= kLogicalCount) {
        return false;
    }
    return ll_vm_is_key_down(kLogicalToHw[logical]) != 0U;
}

void hp39gii_pal_drain_keys(void) {
    while (ll_vm_pop_key() != 0xFFFFFFFFU) {
    }
}

}  // extern "C"
