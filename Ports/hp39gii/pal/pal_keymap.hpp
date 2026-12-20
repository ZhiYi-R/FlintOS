/**
 * @file Ports/hp39gii/pal/pal_keymap.hpp
 * @brief Compile-time HP 39GII keypad legends, Calc semantic actions, and Info shortcuts.
 *
 * Included by Core/pal/keymap.hpp after flint::pal::keymap::Keymap is defined.
 */
#pragma once

namespace flint::pal::keymap::detail {

consteval Keymap make_hp39gii_keymap() {
    Keymap km{};

    // ALPHA legends (HP 39GII physical faceplate)
    km.set_alpha(Key::Vars,           'a');
    km.set_alpha(Key::Math,           'b');
    km.set_alpha(Key::Abc,            'c');
    km.set_alpha(Key::XtPhiN,         'd');
    km.set_alpha(Key::Sin,            'e');
    km.set_alpha(Key::Cos,            'f');
    km.set_alpha(Key::Tan,            'g');
    km.set_alpha(Key::Ln,             'h');
    km.set_alpha(Key::Log,            'i');
    km.set_alpha(Key::X2,             'j');
    km.set_alpha(Key::Xy,             'k');
    km.set_alpha(Key::LeftBracket,    'l');
    km.set_alpha(Key::RightBracket,   'm');
    km.set_alpha(Key::Division,       'n');
    km.set_alpha(Key::Comma,          'o');
    km.set_alpha(Key::Num7,           'p');
    km.set_alpha(Key::Num8,           'q');
    km.set_alpha(Key::Num9,           'r');
    km.set_alpha(Key::Multiplication, 's');
    km.set_alpha(Key::Num4,           't');
    km.set_alpha(Key::Num5,           'u');
    km.set_alpha(Key::Num6,           'v');
    km.set_alpha(Key::Subtraction,    'w');
    km.set_alpha(Key::Num1,           'x');
    km.set_alpha(Key::Num2,           'y');
    km.set_alpha(Key::Num3,           'z');
    km.set_alpha(Key::Plus,           ' ');
    km.set_alpha(Key::Num0,           '"');
    km.set_alpha(Key::Dot,            ':');
    km.set_alpha(Key::Negative,       ';');

    // Terminal key legends (normal, shifted, ALPHA upper, alpha lower)
    km.set_term(Key::Num0,           "0",  "@",  "\"", "\"");
    km.set_term(Key::Num1,           "1",  "$",  "X",  "x");
    km.set_term(Key::Num2,           "2",  "?",  "Y",  "y");
    km.set_term(Key::Num3,           "3",  "%",  "Z",  "z");
    km.set_term(Key::Num4,           "4",  "#",  "T",  "t");
    km.set_term(Key::Num5,           "5",  "[",  "U",  "u");
    km.set_term(Key::Num6,           "6",  "]",  "V",  "v");
    km.set_term(Key::Num7,           "7",  "&",  "P",  "p");
    km.set_term(Key::Num8,           "8",  "{",  "Q",  "q");
    km.set_term(Key::Num9,           "9",  "}",  "R",  "r");
    km.set_term(Key::Vars,           "~",  "`",  "A",  "a");
    km.set_term(Key::Math,           " ",  "$",  "B",  "b");
    km.set_term(Key::Abc,            "'",  "'",  "C",  "c");
    km.set_term(Key::XtPhiN,         "x",  "e",  "D",  "d");
    km.set_term(Key::Backspace,      "\b", "\b", "\b", "\b");
    km.set_term(Key::Sin,            "e",  "E",  "E",  "e");
    km.set_term(Key::Cos,            "f",  "F",  "F",  "f");
    km.set_term(Key::Tan,            "g",  "G",  "G",  "g");
    km.set_term(Key::Ln,             "h",  "H",  "H",  "h");
    km.set_term(Key::Log,            "i",  "I",  "I",  "i");
    km.set_term(Key::X2,             "j",  "J",  "J",  "j");
    km.set_term(Key::Xy,             "^",  "^",  "K",  "k");
    km.set_term(Key::LeftBracket,    "(",  "<",  "L",  "l");
    km.set_term(Key::RightBracket,   ")",  ">",  "M",  "m");
    km.set_term(Key::Division,       "/",  "\\", "N",  "n");
    km.set_term(Key::Comma,          ",",  "`",  "O",  "o");
    km.set_term(Key::Multiplication, "*",  "!",  "S",  "s");
    km.set_term(Key::Subtraction,    "-",  "-",  "W",  "w");
    km.set_term(Key::Plus,           "+",  "+",  " ",  " ");
    km.set_term(Key::Dot,            ".",  "=",  ":",  ":");
    km.set_term(Key::Negative,       "_",  "|",  ";",  ";");
    km.set_term(Key::Enter,          "\n", "\n", "\n", "\n");

    // Calc semantic actions (normal, shifted)
    km.set_calc(Key::Num0,           CalcAction::Digit0,   CalcAction::OpenHelp);
    km.set_calc(Key::Num1,           CalcAction::Digit1,   CalcAction::Assign);
    km.set_calc(Key::Num2,           CalcAction::Digit2,   CalcAction::ConstImagI);
    km.set_calc(Key::Num3,           CalcAction::Digit3,   CalcAction::ConstPi);
    km.set_calc(Key::Num4,           CalcAction::Digit4,   CalcAction::OpenMatrixGrid);
    km.set_calc(Key::Num5,           CalcAction::Digit5,   CalcAction::LBracket);
    km.set_calc(Key::Num6,           CalcAction::Digit6,   CalcAction::RBracket);
    km.set_calc(Key::Num7,           CalcAction::Digit7,   CalcAction::OpenListGrid);
    km.set_calc(Key::Num8,           CalcAction::Digit8,   CalcAction::LBrace);
    km.set_calc(Key::Num9,           CalcAction::Digit9,   CalcAction::RBrace);
    km.set_calc(Key::Dot,            CalcAction::Dot,      CalcAction::Equal);
    km.set_calc(Key::Comma,          CalcAction::Comma,    CalcAction::ShowMem);
    km.set_calc(Key::LeftBracket,    CalcAction::LParen,   CalcAction::Copy);
    km.set_calc(Key::RightBracket,   CalcAction::RParen,   CalcAction::Paste);
    km.set_calc(Key::Plus,           CalcAction::Add,      CalcAction::Sum);
    km.set_calc(Key::Subtraction,    CalcAction::Sub,      CalcAction::Angle);
    km.set_calc(Key::Multiplication, CalcAction::Mul,      CalcAction::Factorial);
    km.set_calc(Key::Division,       CalcAction::Div,      CalcAction::Reciprocal);
    km.set_calc(Key::Abc,            CalcAction::Fraction, CalcAction::DegToRad);
    km.set_calc(Key::X2,             CalcAction::Square,   CalcAction::Sqrt);
    km.set_calc(Key::Xy,             CalcAction::Power,    CalcAction::NthRoot);
    km.set_calc(Key::Sin,            CalcAction::Sin,      CalcAction::Asin);
    km.set_calc(Key::Cos,            CalcAction::Cos,      CalcAction::Acos);
    km.set_calc(Key::Tan,            CalcAction::Tan,      CalcAction::Atan);
    km.set_calc(Key::Ln,             CalcAction::Ln,       CalcAction::Exp);
    km.set_calc(Key::Log,            CalcAction::Log10,    CalcAction::Pow10);
    km.set_calc(Key::XtPhiN,         CalcAction::VarX,     CalcAction::ConstE);
    km.set_calc(Key::Negative,       CalcAction::Negate,   CalcAction::Abs);
    km.set_calc(Key::Vars,           CalcAction::None,     CalcAction::OpenChars);
    km.set_calc(Key::Math,           CalcAction::None,     CalcAction::OpenCas);
    km.set_calc(Key::Enter,          CalcAction::None,     CalcAction::Ans);

    // Info page shortcut card (HP 39GII hardware combos)
    km.set_hint(0, {"HOME",    "Menu",     "主页",     "APPS",   "Calc",     "计算器"});
    km.set_hint(1, {"VIEWS",   "Back/Last","返回/切换","F1-F6",  "Tabs",     "标签页"});
    km.set_hint(2, {"SH+ON",   "Off",      "关机",     "ON++/-", "Contrast", "对比度"});
    km.set_hint(3, {"ON+F5",   "Recovery", "恢复模式", "ON+F6",  "Reboot",   "重启"});
    km.set_hint(4, {"Boot F2", "USB MSC",  "U盘模式",  "USB",    "EDB/CDC",  "EDB/串口"});

    set_hp39_default_labels(km);
    km.labels.reboot_hint = "[ON]+[F6] > Reboot";

    return km;
}

inline constexpr Keymap kPlatformKeymap = make_hp39gii_keymap();

static_assert(kPlatformKeymap.alpha_char(Key::Vars, true) == 'A');
static_assert(kPlatformKeymap.calc_action(Key::Num3, true) == CalcAction::ConstPi);

}  // namespace flint::pal::keymap::detail
