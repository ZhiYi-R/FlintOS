/**
 * @file Ports/sdl2/pal_keymap.hpp
 * @brief Compile-time SDL2 desktop keypad legends, Calc semantic actions, and Info shortcuts.
 *
 * Included by Core/pal/keymap.hpp after flint::pal::keymap::Keymap is defined.
 */
#pragma once

#if defined(FLINT_SDL2_PRIME) && FLINT_SDL2_PRIME
#include "../Prime/RevC/pal/pal_keymap.hpp"
#else

namespace flint::pal::keymap::detail {

consteval Keymap make_sdl2_keymap() {
    Keymap km{};

    // Preserve HP 39GII logical legend mapping for scripted keys and Calc compatibility.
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

    // Info page shortcut card (desktop PC keyboard bindings)
    km.set_hint(0, {"Home",   "Menu",      "主页",     "Tab",   "Calc",      "计算器"});
    km.set_hint(1, {"PgUp",   "Back/Last", "返回/切换", "F1-F6", "Tabs",      "标签页"});
    km.set_hint(2, {"Shift",  "2nd Key",   "第二功能", "A",     "Alpha",     "字母模式"});
    km.set_hint(3, {"Enter",  "Execute",   "确认执行", "Esc",   "Back/On",   "返回/取消"});
    km.set_hint(4, {"Arrows", "Navigate",  "方向导航", "x/s/c", "Math Keys", "数学快捷键"});

    set_hp39_default_labels(km);
    km.labels.home = "Home";
    km.labels.apps = "Tab";
    km.labels.views = "PgUp";
    km.labels.symb = "y";
    km.labels.plot = "p";
    km.labels.num = "n";
    km.labels.vars = "v";
    km.labels.math = "m";
    km.labels.on = "Esc";
    km.labels.shift = "SH";
    km.labels.enter = "Enter";
    km.labels.reboot_hint = "Close window to exit";
    km.labels.modes_combo = "SH+Home";
    km.labels.chars_combo = "SH+v";
    km.labels.cas_combo = "SH+m";
    km.labels.exp_combo = "SH+l";
    km.labels.pi_key = "b";

    km.set_calc_help(0, 0, "y: f1..f4  p: Graph  n: Table",
                           "y:函数  p:绘图  n:数表");
    km.set_calc_help(0, 1, "SH+p: Window   SH+n: Table Setup",
                           "SH+p:窗口   SH+n:数表设置");
    km.set_calc_help(0, 2, "SH+4: M1-M9     SH+7: L1-L9",
                           "SH+4:矩阵 M1-9  SH+7:列表 L1-9");
    km.set_calc_help(0, 3, "SH+v: Chars    SH+m: CAS Tmpl",
                           "SH+v:符号盘  SH+m:CAS模板");
    km.set_calc_help(0, 4, "SH+(:Copy  SH+):Paste  SH+F5:EE Menu",
                           "SH+(:复制 SH+):粘贴 SH+F5:EE公式");
    km.set_calc_help(0, 5, "Home: Menu   PgUp: View   Tab: Calc",
                           "Home:主页 PgUp:视图 Tab:计算");
    km.set_calc_help(1, 0, "Plot: UP/DN switch curve/branch",
                           "绘图: 上下键切换曲线或分支");
    km.set_calc_help(1, 1, "Plot: 1..4 jump Trace to f1..f4",
                           "绘图: 按 1..4 跳转追踪 f1..f4");
    km.set_calc_help(1, 2, "Plot: m=Analysis  SH+F6:Bode/RL/Nyq",
                           "绘图: m 分析  SH+F6 频域图");
    km.set_calc_help(1, 3, "SH+1: :=   SH+(-): abs()  SH++: sum()",
                           "SH+1::=  SH+(-):abs  SH++:sum");
    km.set_calc_help(1, 4, "SH+b: *pi/180   SH+,: Free RAM",
                           "SH+b:转弧度  SH+,:剩余内存");
    km.set_calc_help(1, 5, "SH+a: a-z/A-Z   Esc: Cancel/Clear",
                           "SH+a:小写锁  Esc:取消/清空");

    return km;
}

inline constexpr Keymap kPlatformKeymap = make_sdl2_keymap();

static_assert(kPlatformKeymap.alpha_char(Key::Vars, true) == 'A');
static_assert(kPlatformKeymap.calc_action(Key::Num3, true) == CalcAction::ConstPi);

}  // namespace flint::pal::keymap::detail

#endif  // FLINT_SDL2_PRIME
