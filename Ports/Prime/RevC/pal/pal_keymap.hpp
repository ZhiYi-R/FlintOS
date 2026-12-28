/**
 * @file Ports/Prime/RevC/pal/pal_keymap.hpp
 * @brief Compile-time HP Prime Rev.C keypad legends matching printed physical keycaps.
 *
 * Included by Core/pal/keymap.hpp after flint::pal::keymap::Keymap is defined.
 */
#pragma once

namespace flint::pal::keymap::detail {

consteval Keymap make_prime_revc_keymap() {
    Keymap km{};

    // Exact HP Prime G1 / Rev.C printed orange Alpha legends (verified vs Emu_G1_Linux clavier.py).
    km.set_alpha(Key::Vars,           'a');   // A (Vars)
    km.set_alpha(Key::Math,           'b');   // B (Toolbox/Math)
    km.set_alpha(Key::Template,       'c');   // C (Template)
    km.set_alpha(Key::XtPhiN,         'd');   // D (x,t,theta,n)
    km.set_alpha(Key::Abc,            'e');   // E (a b/c)
    km.set_alpha(Key::Xy,             'f');   // F (x^y)
    km.set_alpha(Key::Sin,            'g');   // G (sin)
    km.set_alpha(Key::Cos,            'h');   // H (cos)
    km.set_alpha(Key::Tan,            'i');   // I (tan)
    km.set_alpha(Key::Ln,             'j');   // J (ln)
    km.set_alpha(Key::Log,            'k');   // K (log)
    km.set_alpha(Key::X2,             'l');   // L (x^2)
    km.set_alpha(Key::Negative,       'm');   // M (+/-)
    km.set_alpha(Key::LeftBracket,    'n');   // N (())
    km.set_alpha(Key::Comma,          'o');   // O (,)
    km.set_alpha(Key::Eex,            'p');   // P (EEX)
    km.set_alpha(Key::Num7,           'q');   // Q (7)
    km.set_alpha(Key::Num8,           'r');   // R (8)
    km.set_alpha(Key::Num9,           's');   // S (9)
    km.set_alpha(Key::Division,       't');   // T (/)
    km.set_alpha(Key::Num4,           'u');   // U (4)
    km.set_alpha(Key::Num5,           'v');   // V (5)
    km.set_alpha(Key::Num6,           'w');   // W (6)
    km.set_alpha(Key::Multiplication, 'x');   // X (*)
    km.set_alpha(Key::Num1,           'y');   // Y (1)
    km.set_alpha(Key::Num2,           'z');   // Z (2)
    km.set_alpha(Key::Num3,           '#');   // # (3)
    km.set_alpha(Key::Subtraction,    ':');   // : (-)
    km.set_alpha(Key::Num0,           '"');   // " (0)
    km.set_alpha(Key::Plus,           ';');   // ; (+)
    km.set_alpha(Key::Space,          ' ');   // Space

    km.set_term(Key::Num0,           "0",  "@",  "\"", "\"");
    km.set_term(Key::Num1,           "1",  "$",  "Y",  "y");
    km.set_term(Key::Num2,           "2",  "i",  "Z",  "z");
    km.set_term(Key::Num3,           "3",  "%",  "#",  "#");
    km.set_term(Key::Num4,           "4",  "[",  "U",  "u");
    km.set_term(Key::Num5,           "5",  "[",  "V",  "v");
    km.set_term(Key::Num6,           "6",  "]",  "W",  "w");
    km.set_term(Key::Num7,           "7",  "&",  "Q",  "q");
    km.set_term(Key::Num8,           "8",  "{",  "R",  "r");
    km.set_term(Key::Num9,           "9",  "}",  "S",  "s");
    km.set_term(Key::Vars,           "~",  "`",  "A",  "a");
    km.set_term(Key::Math,           "?",  "$",  "B",  "b");
    km.set_term(Key::Template,       "\\", "'",  "C",  "c");
    km.set_term(Key::XtPhiN,         "x",  "e",  "D",  "d");
    km.set_term(Key::Abc,            "/",  ">",  "E",  "e");
    km.set_term(Key::Xy,             "^",  "^",  "F",  "f");
    km.set_term(Key::Sin,            "g",  "G",  "G",  "g");
    km.set_term(Key::Cos,            "h",  "H",  "H",  "h");
    km.set_term(Key::Tan,            "i",  "I",  "I",  "i");
    km.set_term(Key::Ln,             "j",  "J",  "J",  "j");
    km.set_term(Key::Log,            "k",  "K",  "K",  "k");
    km.set_term(Key::X2,             "l",  "L",  "L",  "l");
    km.set_term(Key::Negative,       "-",  "|",  "M",  "m");
    km.set_term(Key::LeftBracket,    "(",  ")",  "N",  "n");
    km.set_term(Key::RightBracket,   ")",  nullptr, nullptr, nullptr);
    km.set_term(Key::Comma,          ",",  "`",  "O",  "o");
    km.set_term(Key::Eex,            "E",  ":",  "P",  "p");
    km.set_term(Key::Division,       "/",  "\\", "T",  "t");
    km.set_term(Key::Multiplication, "*",  "!",  "X",  "x");
    km.set_term(Key::Subtraction,    "-",  "_",  ":",  ":");
    km.set_term(Key::Plus,           "+",  "+",  ";",  ";");
    km.set_term(Key::Dot,            ".",  "=",  ".",  ".");
    km.set_term(Key::Space,          " ",  "_",  " ",  " ");
    km.set_term(Key::Backspace,      "\b", "\b", "\b", "\b");
    km.set_term(Key::Enter,          "\n", "\n", "\n", "\n");

    km.set_calc(Key::Num0,           CalcAction::Digit0,      CalcAction::None);
    km.set_calc(Key::Num1,           CalcAction::Digit1,      CalcAction::None);
    km.set_calc(Key::Num2,           CalcAction::Digit2,      CalcAction::ConstImagI);
    km.set_calc(Key::Num3,           CalcAction::Digit3,      CalcAction::ConstPi);
    km.set_calc(Key::Num4,           CalcAction::Digit4,      CalcAction::OpenMatrixGrid);
    km.set_calc(Key::Num5,           CalcAction::Digit5,      CalcAction::BracketPair);
    km.set_calc(Key::Num6,           CalcAction::Digit6,      CalcAction::OpenRelations);
    km.set_calc(Key::Num7,           CalcAction::Digit7,      CalcAction::OpenListGrid);
    km.set_calc(Key::Num8,           CalcAction::Digit8,      CalcAction::BracePair);
    km.set_calc(Key::Num9,           CalcAction::Digit9,      CalcAction::OpenSymbols);
    km.set_calc(Key::Dot,            CalcAction::Dot,         CalcAction::Equal);
    km.set_calc(Key::Comma,          CalcAction::Comma,       CalcAction::None);
    km.set_calc(Key::LeftBracket,    CalcAction::ParenPair,   CalcAction::RParen);
    km.set_calc(Key::RightBracket,   CalcAction::RParen,      CalcAction::RParen);
    km.set_calc(Key::Plus,           CalcAction::Add,         CalcAction::Ans);
    km.set_calc(Key::Subtraction,    CalcAction::Sub,         CalcAction::None);
    km.set_calc(Key::Multiplication, CalcAction::Mul,         CalcAction::Angle);
    km.set_calc(Key::Division,       CalcAction::Div,         CalcAction::Reciprocal);
    km.set_calc(Key::Eex,            CalcAction::SciExp,      CalcAction::Assign);
    km.set_calc(Key::Space,          CalcAction::Space,       CalcAction::Underscore);
    km.set_calc(Key::Abc,            CalcAction::Fraction,    CalcAction::DmsMark);
    km.set_calc(Key::X2,             CalcAction::Square,      CalcAction::Sqrt);
    km.set_calc(Key::Xy,             CalcAction::Power,       CalcAction::NthRoot);
    km.set_calc(Key::Sin,            CalcAction::Sin,         CalcAction::Asin);
    km.set_calc(Key::Cos,            CalcAction::Cos,         CalcAction::Acos);
    km.set_calc(Key::Tan,            CalcAction::Tan,         CalcAction::Atan);
    km.set_calc(Key::Ln,             CalcAction::Ln,          CalcAction::Exp);
    km.set_calc(Key::Log,            CalcAction::Log10,       CalcAction::Pow10);
    km.set_calc(Key::XtPhiN,         CalcAction::VarX,        CalcAction::ConstE);
    km.set_calc(Key::Negative,       CalcAction::Negate,      CalcAction::Abs);
    km.set_calc(Key::Vars,           CalcAction::None,        CalcAction::OpenChars);
    km.set_calc(Key::Math,           CalcAction::None,        CalcAction::ShowMem);
    km.set_calc(Key::Cas,            CalcAction::OpenCas,     CalcAction::None);
    km.set_calc(Key::Views,          CalcAction::None,        CalcAction::Copy);
    km.set_calc(Key::Menu,           CalcAction::None,        CalcAction::Paste);

    // Info page shortcut card (HP Prime Rev.C physical keypad + touch bar)
    km.set_hint(0, {"Home",   "Apps/Menu", "主页",     "CAS",    "CAS Tmpl",  "CAS模板"});
    km.set_hint(1, {"Templ",  "2D Templ",  "2D模板",   "Toolbox","Catalog",   "命令目录"});
    km.set_hint(2, {"View",   "Views/Copy","视图/复制", "Menu",  "Menu/Paste","菜单/粘贴"});
    km.set_hint(3, {"Enter",  "Eval / ~",  "求值/近似", "Esc",   "Back/Clear","返回/清空"});
    km.set_hint(4, {"Symb",   "Functions", "函数编辑", "Plot",   "Graph",     "函数绘图"});

    // Authentic HP Prime G1 / Rev.C labels (no HP 39GII fallback labels)
    km.labels.home = "Home";
    km.labels.apps = "Apps";
    km.labels.views = "View";
    km.labels.symb = "Symb";
    km.labels.plot = "Plot";
    km.labels.num = "Num";
    km.labels.vars = "Vars";
    km.labels.math = "Toolbox";
    km.labels.on = "Esc";
    km.labels.shift = "SH";
    km.labels.enter = "Enter";
    km.labels.reboot_hint = "Reset pinhole / SH+On off";
    km.labels.ee_combo = "SH+Templ";
    km.labels.matrix_combo = "SH+4";
    km.labels.list_combo = "SH+7";
    km.labels.modes_combo = "SH+Home";
    km.labels.chars_combo = "SH+Vars";
    km.labels.cas_combo = "CAS";
    km.labels.copy_combo = "SH+View";
    km.labels.paste_combo = "SH+Menu";
    km.labels.exp_combo = "SH+LN";
    km.labels.pi_key = "SH+3";

    km.set_calc_help(0, 0, "Templ: 2D   CAS: CAS   SH+Templ: EE",
                           "Templ:模板 CAS:CAS SH+Templ:EE");
    km.set_calc_help(0, 1, "SH+View: Copy  SH+Menu: Paste",
                           "SH+View:复制 SH+Menu:粘贴");
    km.set_calc_help(0, 2, "SH+4: Matrix  SH+7: List  SH+5/8: []/{}",
                           "SH+4:矩阵 SH+7:列表 SH+5/8:[]/{}");
    km.set_calc_help(0, 3, "SH+Vars: Chars  SH+Toolbox: RAM",
                           "SH+Vars:符号 SH+Toolbox:内存");
    km.set_calc_help(0, 4, "SH+EEX: :=   SH+Enter: Approx",
                           "SH+EEX::=   SH+Enter:近似");
    km.set_calc_help(0, 5, "Symb: f1..f4  Plot: Graph  Num: Table",
                           "Symb:函数 Plot:绘图 Num:数表");
    km.set_calc_help(1, 0, "Plot: UP/DN curve   1..4 trace f1..f4",
                           "绘图: 上下切曲线 1..4追踪f1..f4");
    km.set_calc_help(1, 1, "Plot: Toolbox=Analysis  SH+Plot=Win",
                           "绘图: Toolbox分析 SH+Plot窗口");
    km.set_calc_help(1, 2, "SH+LN: exp  SH+x^2: sqrt  SH+/-: abs",
                           "SH+LN:exp SH+x^2:sqrt SH+/-:abs");
    km.set_calc_help(1, 3, "SH+3: pi  SH+2: i  SH+,: Pretty  SH++: ans",
                           "SH+3:pi SH+2:i SH+,:排版 SH++:ans");
    km.set_calc_help(1, 4, "Help: This card   SH+Help: EE Menu",
                           "Help:本帮助页 SH+Help:EE公式");
    km.set_calc_help(1, 5, "Esc: Back/SH=Clear  SH+On: Power Off",
                           "Esc:返回/SH清空 SH+On:关机");

    return km;
}

inline constexpr Keymap kPlatformKeymap = make_prime_revc_keymap();

static_assert(kPlatformKeymap.alpha_char(Key::Vars, true) == 'A');
static_assert(kPlatformKeymap.alpha_char(Key::Template, true) == 'C');
static_assert(kPlatformKeymap.alpha_char(Key::Eex, true) == 'P');
static_assert(kPlatformKeymap.alpha_char(Key::Space, true) == ' ');
static_assert(kPlatformKeymap.calc_action(Key::Num3, true) == CalcAction::ConstPi);
static_assert(kPlatformKeymap.calc_action(Key::LeftBracket, false) == CalcAction::ParenPair);
static_assert(kPlatformKeymap.calc_action(Key::LeftBracket, true) == CalcAction::RParen);
static_assert(kPlatformKeymap.calc_action(Key::RightBracket, false) == CalcAction::RParen);
static_assert(kPlatformKeymap.calc_action(Key::Abc, true) == CalcAction::DmsMark);
static_assert(kPlatformKeymap.calc_action(Key::Num6, true) == CalcAction::OpenRelations);
static_assert(kPlatformKeymap.calc_action(Key::Num9, true) == CalcAction::OpenSymbols);
static_assert(kPlatformKeymap.calc_action(Key::Menu, true) == CalcAction::Paste);
static_assert(kPlatformKeymap.calc_action(Key::Views, true) == CalcAction::Copy);

}  // namespace flint::pal::keymap::detail
