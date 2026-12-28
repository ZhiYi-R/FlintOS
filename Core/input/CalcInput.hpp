/**
 * @file Core/input/CalcInput.hpp
 * @brief Hardware-independent semantic calculator actions and events.
 */
#pragma once

#include <stdint.h>

namespace flint::input {

enum class CalcMathAction : uint8_t {
    None = 0,
    Digit0, Digit1, Digit2, Digit3, Digit4,
    Digit5, Digit6, Digit7, Digit8, Digit9,
    Dot, Comma,
    LParen, RParen, ParenPair,
    LBracket, RBracket, BracketPair,
    LBrace, RBrace, BracePair,
    SciExp, Space, Underscore,
    Add, Sub, Mul, Div, Negate,
    Fraction, Square, Power, Sqrt, NthRoot,
    Reciprocal, Factorial,
    Equal, Assign, Angle,
    Sin, Cos, Tan, Asin, Acos, Atan,
    Ln, Exp, Log10, Pow10,
    VarX, ConstE, ConstPi, ConstImagI,
    Abs, Sum, DegToRad, Ans,
    OpenChars, OpenCas, OpenFunc, OpenMatrixGrid, OpenListGrid, OpenHelp,
    Copy, Paste, ShowMem,
    DmsMark, OpenRelations, OpenSymbols,
};

enum class CalcEventKind : uint8_t {
    None = 0,
    RequestShutdown,
    GoHome,
    ReturnToCalc,
    ShowAboutToast,
    CancelOrBack,
    OpenViews,
    OpenHelp,
    OpenModes,
    OpenSymb,
    OpenPlot,
    OpenPlotSetup,
    OpenTable,
    OpenNumSetup,
    OpenSysPlot,
    OpenCatalog,
    OpenPlotAnalysis,
    OpenVars,
    OpenEe,
    OpenTemplates,
    OpenCas,
    OpenFunc,
    OpenMenu,
    OpenPretty,
    NavUp,
    NavDown,
    NavLeft,
    NavRight,
    NavHome,
    NavEnd,
    Confirm,
    ConfirmAlt,
    Backspace,
    ClearInput,
    ZoomIn,
    ZoomOut,
    SoftAction,
    QuickIndex,
    TextChar,
    MathAction,
    InsertMatrixRowOrPairJump,
    InsertMatrixCol,
    PlotPanNorm,
    TraceSetCol,
};

struct CalcEvent {
    CalcEventKind kind = CalcEventKind::None;
    uint8_t arg = 0;
    bool alt = false;
    bool is_repeat = false;
    char ch = 0;
    CalcMathAction math = CalcMathAction::None;
    int16_t dx = 0;
    int16_t dy = 0;

    static constexpr CalcEvent simple(CalcEventKind k, bool alt_flag = false, bool repeat = false) noexcept {
        return CalcEvent{k, 0U, alt_flag, repeat, 0, CalcMathAction::None, 0, 0};
    }

    static constexpr CalcEvent soft(uint8_t slot, bool alt_flag = false, bool repeat = false) noexcept {
        return CalcEvent{CalcEventKind::SoftAction, slot, alt_flag, repeat, 0, CalcMathAction::None, 0, 0};
    }

    static constexpr CalcEvent quick(uint8_t idx, bool alt_flag = false, bool repeat = false) noexcept {
        return CalcEvent{CalcEventKind::QuickIndex, idx, alt_flag, repeat, 0, CalcMathAction::None, 0, 0};
    }

    static constexpr CalcEvent text(char c, bool alt_flag = false, bool repeat = false) noexcept {
        return CalcEvent{CalcEventKind::TextChar, 0U, alt_flag, repeat, c, CalcMathAction::None, 0, 0};
    }

    static constexpr CalcEvent action(CalcMathAction m, bool alt_flag = false, bool repeat = false) noexcept {
        return CalcEvent{CalcEventKind::MathAction, 0U, alt_flag, repeat, 0, m, 0, 0};
    }
};

}  // namespace flint::input
