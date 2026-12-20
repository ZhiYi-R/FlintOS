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
inline constexpr size_t kCalcHelpPages = 2;
inline constexpr size_t kCalcHelpRows = 6;

struct UiKeyLabels {
    const char *home = "HOME";
    const char *apps = "APPS";
    const char *views = "VIEWS";
    const char *symb = "SYMB";
    const char *plot = "PLOT";
    const char *num = "NUM";
    const char *vars = "VARS";
    const char *math = "MATH";
    const char *on = "ON";
    const char *shift = "SH";
    const char *enter = "ENTER";
    const char *reboot_hint = "Reboot";
    const char *ee_combo = "SH+F5";
    const char *matrix_combo = "SH+4";
    const char *list_combo = "SH+7";
    const char *modes_combo = "SH+HOME";
    const char *chars_combo = "SH+VARS";
    const char *cas_combo = "SH+MATH";
    const char *copy_combo = "SH+(";
    const char *paste_combo = "SH+)";
    const char *exp_combo = "SH+LN";
    const char *pi_key = "a b/c";
};

struct Keymap {
    std::array<char, kKeyCount> alpha_lower{};
    std::array<TermKeyEntry, kKeyCount> term{};
    std::array<CalcAction, kKeyCount> calc_normal{};
    std::array<CalcAction, kKeyCount> calc_shift{};
    std::array<ShortcutHintRow, kMaxShortcutHints> shortcut_hints{};
    uint8_t shortcut_hint_count = 0;
    UiKeyLabels labels{};
    std::array<std::array<const char *, kCalcHelpRows>, kCalcHelpPages> calc_help_en{};
    std::array<std::array<const char *, kCalcHelpRows>, kCalcHelpPages> calc_help_zh{};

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

    constexpr void set_calc_help(size_t page, size_t row, const char *en, const char *zh) noexcept {
        if (page < kCalcHelpPages && row < kCalcHelpRows) {
            calc_help_en[page][row] = en;
            calc_help_zh[page][row] = zh;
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

constexpr void set_hp39_default_labels(Keymap &km) noexcept {
    km.labels = UiKeyLabels{};
    km.set_calc_help(0, 0, "SYMB: f1..f4  PLOT: Graph  NUM: Table",
                           "SYMB:函数  PLOT:绘图  NUM:数表");
    km.set_calc_help(0, 1, "SH+PLOT: Window   SH+NUM: Table Setup",
                           "SH+PLOT:窗口   SH+NUM:数表设置");
    km.set_calc_help(0, 2, "SH+4: M1-M9     SH+7: L1-L9",
                           "SH+4:矩阵 M1-9  SH+7:列表 L1-9");
    km.set_calc_help(0, 3, "SH+Vars: Chars    SH+Math: CAS Tmpl",
                           "SH+VARS:符号盘  SH+MATH:CAS模板");
    km.set_calc_help(0, 4, "SH+(:Copy  SH+):Paste  SH+F5:EE Menu",
                           "SH+(:复制 SH+):粘贴 SH+F5:EE公式");
    km.set_calc_help(0, 5, "HOME: Menu   VIEWS: View   APPS: Calc",
                           "HOME:主页 VIEWS:视图 APPS:计算");
    km.set_calc_help(1, 0, "Plot: UP/DN switch curve/branch",
                           "绘图: 上下键切换曲线或分支");
    km.set_calc_help(1, 1, "Plot: 1..4 jump Trace to f1..f4",
                           "绘图: 按 1..4 跳转追踪 f1..f4");
    km.set_calc_help(1, 2, "Plot: MATH=Analysis  SH+F6:Bode/RL/Nyq",
                           "绘图: MATH 分析  SH+F6 频域图");
    km.set_calc_help(1, 3, "SH+1: :=   SH+(-): abs()  SH++: sum()",
                           "SH+1::=  SH+(-):abs  SH++:sum");
    km.set_calc_help(1, 4, "SH+a b/c: *pi/180   SH+,: Free RAM",
                           "SH+a b/c:转弧度  SH+,:剩余内存");
    km.set_calc_help(1, 5, "SH+ALPHA: a-z/A-Z   ON: Cancel/Clear",
                           "SH+ALPHA:小写锁  ON:取消/清空");
}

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

consteval const UiKeyLabels &labels() noexcept {
    return kKeymap.labels;
}

consteval const char *reboot_hint() noexcept {
    return kKeymap.labels.reboot_hint;
}

constexpr const std::array<const char *, kCalcHelpRows> &calc_help(int page, bool zh) noexcept {
    const size_t p = (page & 1) ? 1U : 0U;
    return zh ? kKeymap.calc_help_zh[p] : kKeymap.calc_help_en[p];
}

}  // namespace flint::pal::keymap
