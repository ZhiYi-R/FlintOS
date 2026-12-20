/**
 * @file Core/pal/keymap.hpp
 * @brief Compile-time keypad legend, terminal character, Calc action, and Info shortcut mapping
 */
#pragma once

#include <array>
#include <stddef.h>
#include <stdint.h>

#include "display.hpp"
#include "input.hpp"

namespace flint::pal::keymap {

struct TermKeyEntry {
    const char *normal = nullptr;
    const char *shifted = nullptr;
    const char *alpha_upper = nullptr;
    const char *alpha_lower = nullptr;
};

enum class CalcAction : uint8_t {
    None = 0,
    Digit0, Digit1, Digit2, Digit3, Digit4,
    Digit5, Digit6, Digit7, Digit8, Digit9,
    Dot, Comma,
    LParen, RParen,
    LBracket, RBracket,
    LBrace, RBrace,
    Add, Sub, Mul, Div, Negate,
    Fraction, Square, Power, Sqrt, NthRoot,
    Reciprocal, Factorial,
    Equal, Assign, Angle,
    Sin, Cos, Tan, Asin, Acos, Atan,
    Ln, Exp, Log10, Pow10,
    VarX, ConstE, ConstPi, ConstImagI,
    Abs, Sum, DegToRad, Ans,
    OpenChars, OpenCas, OpenMatrixGrid, OpenListGrid, OpenHelp,
    Copy, Paste, ShowMem,
};

struct ShortcutHintRow {
    const char *k1 = "";
    const char *d1_en = "";
    const char *d1_zh = "";
    const char *k2 = "";
    const char *d2_en = "";
    const char *d2_zh = "";
};

inline constexpr size_t kMaxShortcutHints = 5;

struct Keymap {
    std::array<char, kKeyCount> alpha_lower{};
    std::array<TermKeyEntry, kKeyCount> term{};
    std::array<CalcAction, kKeyCount> calc_normal{};
    std::array<CalcAction, kKeyCount> calc_shift{};
    std::array<ShortcutHintRow, kMaxShortcutHints> shortcut_hints{};
    uint8_t shortcut_hint_count = 0;

    constexpr void set_alpha(Key key, char lower_ch) noexcept {
        if (is_valid_key(key)) {
            alpha_lower[to_index(key)] = lower_ch;
        }
    }

    constexpr void set_term(Key key,
                            const char *normal,
                            const char *shifted,
                            const char *alpha_upper,
                            const char *alpha_lower_str) noexcept {
        if (is_valid_key(key)) {
            term[to_index(key)] = TermKeyEntry{
                .normal = normal,
                .shifted = shifted,
                .alpha_upper = alpha_upper,
                .alpha_lower = alpha_lower_str,
            };
        }
    }

    constexpr void set_calc(Key key, CalcAction normal, CalcAction shifted = CalcAction::None) noexcept {
        if (is_valid_key(key)) {
            const size_t idx = to_index(key);
            calc_normal[idx] = normal;
            calc_shift[idx] = shifted;
        }
    }

    constexpr void set_hint(size_t row, ShortcutHintRow hint) noexcept {
        if (row < kMaxShortcutHints) {
            shortcut_hints[row] = hint;
            if (row + 1U > shortcut_hint_count) {
                shortcut_hint_count = static_cast<uint8_t>(row + 1U);
            }
        }
    }

    constexpr char alpha_char(Key key, bool upper) const noexcept {
        if (!is_valid_key(key)) return 0;
        char ch = alpha_lower[to_index(key)];
        if (upper && ch >= 'a' && ch <= 'z') {
            ch = static_cast<char>(ch - 'a' + 'A');
        }
        return ch;
    }

    constexpr const char *term_text(Key key,
                                    display::ShiftState shift,
                                    display::AlphaState alpha,
                                    bool *consume_shift = nullptr) const noexcept {
        if (consume_shift != nullptr) *consume_shift = false;
        if (!is_valid_key(key)) return nullptr;
        const TermKeyEntry &e = term[to_index(key)];
        if (shift != display::ShiftState::None) {
            if (e.shifted != nullptr && consume_shift != nullptr) {
                *consume_shift = true;
            }
            return e.shifted;
        }
        if (alpha == display::AlphaState::Upper) return e.alpha_upper;
        if (alpha == display::AlphaState::Lower) return e.alpha_lower;
        return e.normal;
    }

    constexpr CalcAction calc_action(Key key, bool shifted) const noexcept {
        if (!is_valid_key(key)) return CalcAction::None;
        const size_t idx = to_index(key);
        return shifted ? calc_shift[idx] : calc_normal[idx];
    }

    constexpr bool valid() const noexcept {
        return shortcut_hint_count <= kMaxShortcutHints;
    }
};

}  // namespace flint::pal::keymap

#include "pal_keymap.hpp"

namespace flint::pal::keymap {

inline constexpr Keymap kKeymap = detail::kPlatformKeymap;

static_assert(kKeymap.valid(), "Platform Keymap must be valid");

consteval const Keymap &keymap() noexcept {
    return kKeymap;
}

constexpr char alpha_char(Key key, bool upper) noexcept {
    return kKeymap.alpha_char(key, upper);
}

constexpr char alpha_char(uint32_t key_id, bool upper) noexcept {
    return kKeymap.alpha_char(to_key(key_id), upper);
}

constexpr const char *term_text(Key key,
                                display::ShiftState shift,
                                display::AlphaState alpha,
                                bool *consume_shift = nullptr) noexcept {
    return kKeymap.term_text(key, shift, alpha, consume_shift);
}

constexpr const char *term_text(uint32_t key_id,
                                display::ShiftState shift,
                                display::AlphaState alpha,
                                bool *consume_shift = nullptr) noexcept {
    return kKeymap.term_text(to_key(key_id), shift, alpha, consume_shift);
}

constexpr CalcAction calc_action(Key key, bool shifted) noexcept {
    return kKeymap.calc_action(key, shifted);
}

constexpr CalcAction calc_action(uint32_t key_id, bool shifted) noexcept {
    return kKeymap.calc_action(to_key(key_id), shifted);
}

consteval const std::array<ShortcutHintRow, kMaxShortcutHints> &shortcut_hints() noexcept {
    return kKeymap.shortcut_hints;
}

consteval size_t shortcut_hint_count() noexcept {
    return static_cast<size_t>(kKeymap.shortcut_hint_count);
}

}  // namespace flint::pal::keymap
