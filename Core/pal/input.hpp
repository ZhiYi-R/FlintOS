/**
 * @file Core/pal/input.hpp
 * @brief Logical key codes and input polling interface.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace flint {
namespace pal {

enum class Key : uint8_t {
    F1 = 0,
    F2,
    F3,
    F4,
    F5,
    F6,
    Up,
    Right,
    Left,
    Down,
    Symb,
    Num,
    Home,
    Plot,
    Views,
    XtPhiN,
    Vars,
    Apps,
    Abc,
    Backspace,
    Sin,
    Math,
    Tan,
    Ln,
    Log,
    X2,
    Cos,
    LeftBracket,
    RightBracket,
    Division,
    Comma,
    Xy,
    Num8,
    Num9,
    Multiplication,
    Alpha,
    Num7,
    Num5,
    Num6,
    Subtraction,
    Shift,
    Num4,
    Num2,
    Num3,
    Plus,
    Num0,
    Num1,
    Dot,
    Negative,
    Enter,
    On,
    Esc,
    Help,
    Cas,
    Menu,
    Template,
    Eex,
    Space,
    Count,
    None = 0xFF
};

inline constexpr uint32_t kKeyCount = static_cast<uint32_t>(Key::Count);

constexpr size_t to_index(Key key) noexcept {
    return static_cast<size_t>(key);
}

constexpr bool is_valid_key(Key key) noexcept {
    return to_index(key) < kKeyCount;
}

constexpr Key to_key(uint32_t key_id) noexcept {
    return (key_id < kKeyCount) ? static_cast<Key>(key_id) : Key::None;
}

struct KeyEvent {
    Key key;
    bool pressed;
};

namespace input {

bool pop_event(KeyEvent &out);
bool is_key_down(Key key);
inline bool is_key_down(uint32_t key_id) {
    const Key key = to_key(key_id);
    return key != Key::None && is_key_down(key);
}
void drain();

}  // namespace input

}  // namespace pal
}  // namespace flint

/* Logical KEY_* constants. */
constexpr uint32_t KEY_F1             = static_cast<uint32_t>(flint::pal::Key::F1);
constexpr uint32_t KEY_F2             = static_cast<uint32_t>(flint::pal::Key::F2);
constexpr uint32_t KEY_F3             = static_cast<uint32_t>(flint::pal::Key::F3);
constexpr uint32_t KEY_F4             = static_cast<uint32_t>(flint::pal::Key::F4);
constexpr uint32_t KEY_F5             = static_cast<uint32_t>(flint::pal::Key::F5);
constexpr uint32_t KEY_F6             = static_cast<uint32_t>(flint::pal::Key::F6);
constexpr uint32_t KEY_UP             = static_cast<uint32_t>(flint::pal::Key::Up);
constexpr uint32_t KEY_RIGHT          = static_cast<uint32_t>(flint::pal::Key::Right);
constexpr uint32_t KEY_LEFT           = static_cast<uint32_t>(flint::pal::Key::Left);
constexpr uint32_t KEY_DOWN           = static_cast<uint32_t>(flint::pal::Key::Down);
constexpr uint32_t KEY_SYMB           = static_cast<uint32_t>(flint::pal::Key::Symb);
constexpr uint32_t KEY_NUM            = static_cast<uint32_t>(flint::pal::Key::Num);
constexpr uint32_t KEY_HOME           = static_cast<uint32_t>(flint::pal::Key::Home);
constexpr uint32_t KEY_PLOT           = static_cast<uint32_t>(flint::pal::Key::Plot);
constexpr uint32_t KEY_VIEWS          = static_cast<uint32_t>(flint::pal::Key::Views);
constexpr uint32_t KEY_XTPHIN         = static_cast<uint32_t>(flint::pal::Key::XtPhiN);
constexpr uint32_t KEY_VARS           = static_cast<uint32_t>(flint::pal::Key::Vars);
constexpr uint32_t KEY_APPS           = static_cast<uint32_t>(flint::pal::Key::Apps);
constexpr uint32_t KEY_ABC            = static_cast<uint32_t>(flint::pal::Key::Abc);
constexpr uint32_t KEY_BACKSPACE      = static_cast<uint32_t>(flint::pal::Key::Backspace);
constexpr uint32_t KEY_SIN            = static_cast<uint32_t>(flint::pal::Key::Sin);
constexpr uint32_t KEY_MATH           = static_cast<uint32_t>(flint::pal::Key::Math);
constexpr uint32_t KEY_TAN            = static_cast<uint32_t>(flint::pal::Key::Tan);
constexpr uint32_t KEY_LN             = static_cast<uint32_t>(flint::pal::Key::Ln);
constexpr uint32_t KEY_LOG            = static_cast<uint32_t>(flint::pal::Key::Log);
constexpr uint32_t KEY_X2             = static_cast<uint32_t>(flint::pal::Key::X2);
constexpr uint32_t KEY_COS            = static_cast<uint32_t>(flint::pal::Key::Cos);
constexpr uint32_t KEY_LEFTBRACKET    = static_cast<uint32_t>(flint::pal::Key::LeftBracket);
constexpr uint32_t KEY_RIGHTBRACKET   = static_cast<uint32_t>(flint::pal::Key::RightBracket);
constexpr uint32_t KEY_DIVISION       = static_cast<uint32_t>(flint::pal::Key::Division);
constexpr uint32_t KEY_COMMA          = static_cast<uint32_t>(flint::pal::Key::Comma);
constexpr uint32_t KEY_XY             = static_cast<uint32_t>(flint::pal::Key::Xy);
constexpr uint32_t KEY_8              = static_cast<uint32_t>(flint::pal::Key::Num8);
constexpr uint32_t KEY_9              = static_cast<uint32_t>(flint::pal::Key::Num9);
constexpr uint32_t KEY_MULTIPLICATION = static_cast<uint32_t>(flint::pal::Key::Multiplication);
constexpr uint32_t KEY_ALPHA          = static_cast<uint32_t>(flint::pal::Key::Alpha);
constexpr uint32_t KEY_7              = static_cast<uint32_t>(flint::pal::Key::Num7);
constexpr uint32_t KEY_5              = static_cast<uint32_t>(flint::pal::Key::Num5);
constexpr uint32_t KEY_6              = static_cast<uint32_t>(flint::pal::Key::Num6);
constexpr uint32_t KEY_SUBTRACTION    = static_cast<uint32_t>(flint::pal::Key::Subtraction);
constexpr uint32_t KEY_SHIFT          = static_cast<uint32_t>(flint::pal::Key::Shift);
constexpr uint32_t KEY_4              = static_cast<uint32_t>(flint::pal::Key::Num4);
constexpr uint32_t KEY_2              = static_cast<uint32_t>(flint::pal::Key::Num2);
constexpr uint32_t KEY_3              = static_cast<uint32_t>(flint::pal::Key::Num3);
constexpr uint32_t KEY_PLUS           = static_cast<uint32_t>(flint::pal::Key::Plus);
constexpr uint32_t KEY_0              = static_cast<uint32_t>(flint::pal::Key::Num0);
constexpr uint32_t KEY_1              = static_cast<uint32_t>(flint::pal::Key::Num1);
constexpr uint32_t KEY_DOT            = static_cast<uint32_t>(flint::pal::Key::Dot);
constexpr uint32_t KEY_NEGATIVE       = static_cast<uint32_t>(flint::pal::Key::Negative);
constexpr uint32_t KEY_ENTER          = static_cast<uint32_t>(flint::pal::Key::Enter);
constexpr uint32_t KEY_ON             = static_cast<uint32_t>(flint::pal::Key::On);
constexpr uint32_t KEY_ESC            = static_cast<uint32_t>(flint::pal::Key::Esc);
constexpr uint32_t KEY_HELP           = static_cast<uint32_t>(flint::pal::Key::Help);
constexpr uint32_t KEY_CAS            = static_cast<uint32_t>(flint::pal::Key::Cas);
constexpr uint32_t KEY_MENU           = static_cast<uint32_t>(flint::pal::Key::Menu);
constexpr uint32_t KEY_TEMPLATE       = static_cast<uint32_t>(flint::pal::Key::Template);
constexpr uint32_t KEY_EEX            = static_cast<uint32_t>(flint::pal::Key::Eex);
constexpr uint32_t KEY_SPACE          = static_cast<uint32_t>(flint::pal::Key::Space);
