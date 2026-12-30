/**
 * @file Core/ui/KeyText.hpp
 * @brief Shared keypad-to-expression text helper for FormState-driven apps.
 */
#pragma once

#include "input/InputHelpers.hpp"
#include "pal/input.hpp"
#include "pal/keymap.hpp"

namespace flint::ui {

// Translates a physical PAL key + sticky modifier into an insertable math/identifier
// string for FormState text fields. Returns nullptr if the key is a navigation/action key.
inline const char *key_to_form_text(flint::pal::Key key,
                                    const flint::input::StickyModifier &mod,
                                    char (&scratch)[4],
                                    bool *consumed_shift = nullptr) noexcept {
    if (consumed_shift) *consumed_shift = false;
    using K = flint::pal::Key;
    const bool sh = mod.has_shift();

    if (mod.has_alpha() && !sh) {
        const char ch = flint::pal::keymap::alpha_char(key, mod.alpha() == flint::input::AlphaMode::Upper);
        if (ch != '\0') {
            scratch[0] = ch;
            scratch[1] = '\0';
            return scratch;
        }
    }

    switch (key) {
    case K::Num0: return sh ? "0" : "0";
    case K::Num1: return "1";
    case K::Num2: return "2";
    case K::Num3: return "3";
    case K::Num4: return "4";
    case K::Num5: return "5";
    case K::Num6: return "6";
    case K::Num7: return "7";
    case K::Num8: return "8";
    case K::Num9: return "9";
    case K::Dot:
        if (sh) { if (consumed_shift) *consumed_shift = true; return ","; }
        return ".";
    case K::Comma:
        return ",";
    case K::Plus:
        return "+";
    case K::Subtraction:
        return "-";
    case K::Negative:
        return "-";
    case K::Multiplication:
        if (sh) { if (consumed_shift) *consumed_shift = true; return "<"; }
        return "*";
    case K::Division:
        if (sh) { if (consumed_shift) *consumed_shift = true; return "e"; }
        return "/";
    case K::LeftBracket:
        return "(";
    case K::RightBracket:
        return ")";
    case K::Xy:
        return "^";
    case K::X2:
        return "^2";
    case K::XtPhiN:
        if (sh) { if (consumed_shift) *consumed_shift = true; return "j"; }
        return "s";
    case K::Abc:
        if (sh) { if (consumed_shift) *consumed_shift = true; return "pi"; }
        return "/";
    case K::Eex:
        return "e";
    case K::Space:
        return " ";
    case K::Sin:
        return sh ? "asin(" : "sin(";
    case K::Cos:
        return sh ? "acos(" : "cos(";
    case K::Tan:
        return sh ? "atan(" : "tan(";
    case K::Ln:
        return sh ? "exp(" : "ln(";
    case K::Log:
        return sh ? "10^(" : "log10(";
    default:
        break;
    }

    // Fallback to platform term_text for hardware-specific symbol keys (e.g. Prime keyboard).
    const auto sh_state = sh ? flint::pal::display::ShiftState::Primary
                             : flint::pal::display::ShiftState::None;
    const auto al_state = (mod.alpha() == flint::input::AlphaMode::Upper)
                              ? flint::pal::display::AlphaState::Upper
                          : (mod.alpha() == flint::input::AlphaMode::Lower)
                              ? flint::pal::display::AlphaState::Lower
                              : flint::pal::display::AlphaState::None;
    bool csh = false;
    const char *txt = flint::pal::keymap::term_text(key, sh_state, al_state, &csh);
    if (txt && txt[0] != '\0' && txt[0] >= 0x20 && txt[0] <= 0x7E) {
        if (consumed_shift && csh) *consumed_shift = true;
        return txt;
    }
    return nullptr;
}

inline int key_to_digit(flint::pal::Key key) noexcept {
    using K = flint::pal::Key;
    switch (key) {
    case K::Num0: return 0;
    case K::Num1: return 1;
    case K::Num2: return 2;
    case K::Num3: return 3;
    case K::Num4: return 4;
    case K::Num5: return 5;
    case K::Num6: return 6;
    case K::Num7: return 7;
    case K::Num8: return 8;
    case K::Num9: return 9;
    default:      return -1;
    }
}

}  // namespace flint::ui
