/**
 * @file Frontends/classic/SurfaceApp.cpp
 * @brief Classic 256x127 / 131x64 frontend driving flint::surface::SurfaceState.
 */
#include "SurfaceApp.h"
#include "SurfaceState.hpp"
#include "CalcDecimal.h"
#include "SystemUI.h"
#include "UICore.h"
#include "UI_Language.h"
#include "input/InputHelpers.hpp"
#include "pal/pal.hpp"
#include "services/RemoteCalc.hpp"
#include <new>

extern "C" void SystemNotifyUserActivity(void);
extern "C" bool SystemCheckAutoPowerOff(void);
extern "C" volatile bool UIForceRefresh;

namespace {

using flint::surface::Camera;
using flint::surface::ExprBytes;
using flint::surface::Half;
using flint::surface::Hole;
using flint::surface::Mesh;
using flint::surface::Point;
using flint::surface::Projection;
using flint::surface::Side;
using flint::surface::SurfaceCmdKind;
using flint::surface::SurfaceCommand;
using flint::surface::SurfaceContext;
using flint::surface::SurfaceExit;
using flint::surface::SurfaceNotice;
using flint::surface::SurfaceState;
using flint::surface::SurfaceStepResult;

static constexpr bool kIsMono1 =
    (flint::pal::caps().display.format == flint::pal::PixelFormat::Mono1bpp);
static constexpr bool kCompact = flint::pal::caps().display.compact;

enum {
    GraphTop = UI_CONTENT_Y,
    GraphBottom = UI_SOFTKEY_Y - (kCompact ? 9 : 13),
    DisplayRight = LCD_PIX_W - 1
};

const char *noticeText(SurfaceNotice notice) {
    switch (notice) {
    case SurfaceNotice::SyntaxError: return ui_tr("Check syntax, nesting or size", "请检查语法、嵌套深度或长度");
    case SurfaceNotice::NoSurface:   return ui_tr("No drawable cells in this range", "当前范围内无有效曲面面片");
    case SurfaceNotice::ExprFull:    return ui_tr("Expression full", "表达式已满");
    case SurfaceNotice::Cancelled:   return ui_tr("Cancelled", "已取消");
    case SurfaceNotice::HomeHint:    return ui_tr("HOME: return to menu", "按 HOME 返回主菜单");
    case SurfaceNotice::None:
    default:                         return nullptr;
    }
}

struct Reciprocals {
    uint16_t q16[195]{};
    constexpr Reciprocals() {
        for (unsigned d = 2; d < 195; ++d) q16[d] = 65536U / d;
    }
};

struct Painter {
    UI_Display::RasterBatch &pixels;
    bool lines, mustClip;

    static inline CALC_PLOT_OPT_O2 int slope(int dx, int d) {
        static constexpr Reciprocals reciprocals;
        const int n = dx * 256;
        if (d == 1) return n;
        const unsigned mag = n < 0 ? -n : n;
        if (unsigned(d) >= 195 || mag >= 65536U) return n / d;
        unsigned q = (mag * reciprocals.q16[d]) >> 16;
        q += (mag - q * d >= unsigned(d));
        return n < 0 ? -int(q) : int(q);
    }

    static inline int lower(int a, int b) { return a < b ? a : b; }
    static inline int upper(int a, int b) { return a > b ? a : b; }

    struct Triangle {
        int first, last, middle;
        int edge, side, step, delta, start, tail;
        CALC_PLOT_ARM_O2 void init(const Point &pa, const Point &pb, const Point &pc) {
            int ax = pa.x, ay = pa.y, bx = pb.x, by = pb.y, cx = pc.x, cy = pc.y;
            auto exchange = [](int &x, int &y) { int t = x; x = y; y = t; };
            if (ay > by) { exchange(ax, bx); exchange(ay, by); }
            if (by > cy) { exchange(bx, cx); exchange(by, cy); }
            if (ay > by) { exchange(ax, bx); exchange(ay, by); }
            first = upper(ay, GraphTop);
            last = lower(cy, GraphBottom);
            if (first > last) return;
            if (ay == cy) {
                middle = GraphBottom + 1;
                edge = lower(ax, lower(bx, cx)) * 256 - 128;
                side = upper(ax, upper(bx, cx)) * 256 - 128;
                step = delta = 0;
                return;
            }
            step = slope(cx - ax, cy - ay);
            edge = ax * 256 + (first - ay) * step;
            middle = by;
            start = bx * 256;
            tail = by < cy ? slope(cx - bx, cy - by) : 0;
            if (first < by) {
                delta = slope(bx - ax, by - ay);
                side = ax * 256 + (first - ay) * delta;
            } else {
                delta = tail;
                side = start + (first - by) * delta;
            }
        }
        inline CALC_PLOT_OPT_O2 void row(int y, int &lo, int &hi) {
            if (y == middle) { side = start; delta = tail; }
            const int a = (edge + 128) / 256, b = (side + 128) / 256;
            edge += step;
            side += delta;
            lo = lower(a, b);
            hi = upper(a, b);
        }
    };

    CALC_PLOT_ARM_O2 void fill(const Point &a, const Point &b, const Point &c,
                               const Point &e, int shade) {
        Triangle u, v;
        u.init(a, b, c);
        v.init(a, c, e);
        const int first = lower(u.first, v.first), last = upper(u.last, v.last);
        for (int y = first; y <= last; ++y) {
            int lo, hi;
            if (y >= u.first && y <= u.last) {
                u.row(y, lo, hi);
                if (y >= v.first && y <= v.last) {
                    int l, h;
                    v.row(y, l, h);
                    if (l <= hi + 1 && lo <= h + 1) { lo = lower(lo, l); hi = upper(hi, h); }
                    else pixels.span(l, h, y, shade);
                }
            } else if (y >= v.first && y <= v.last) v.row(y, lo, hi);
            else continue;
            pixels.span(lo, hi, y, shade);
        }
    }

    CALC_PLOT_OPT_O2 void fillDithered(const Point &a, const Point &b, const Point &c,
                                       const Point &e, int tone) {
        static constexpr uint8_t bayer[2][2] = {{0, 2}, {3, 1}};
        const int level = (tone - 6) / 2;
        auto ditherSpan = [&](int lo, int hi, int y) {
            if (lo < 0) lo = 0;
            if (hi > DisplayRight) hi = DisplayRight;
            const uint8_t *row_b = bayer[y & 1];
            for (int x = lo; x <= hi; ++x) {
                pixels.span(x, x, y, (level > row_b[x & 1]) ? UI_COL_WHITE : UI_COL_INK);
            }
        };
        Triangle u, v;
        u.init(a, b, c);
        v.init(a, c, e);
        const int first = lower(u.first, v.first), last = upper(u.last, v.last);
        for (int y = first; y <= last; ++y) {
            int lo, hi;
            if (y >= u.first && y <= u.last) {
                u.row(y, lo, hi);
                if (y >= v.first && y <= v.last) {
                    int l, h;
                    v.row(y, l, h);
                    if (l <= hi + 1 && lo <= h + 1) { lo = lower(lo, l); hi = upper(hi, h); }
                    else ditherSpan(l, h, y);
                }
            } else if (y >= v.first && y <= v.last) v.row(y, lo, hi);
            else continue;
            ditherSpan(lo, hi, y);
        }
    }

    CALC_PLOT_OPT_O2 void face(const Point &a, const Point &b, const Point &c, const Point &e,
                               int tone, bool lastX, bool lastY) {
        if (mustClip && (upper(upper(a.x, b.x), upper(c.x, e.x)) < -1 ||
                         lower(lower(a.x, b.x), lower(c.x, e.x)) > DisplayRight ||
                         upper(upper(a.y, b.y), upper(c.y, e.y)) < GraphTop ||
                         lower(lower(a.y, b.y), lower(c.y, e.y)) > GraphBottom)) return;
        if constexpr (kIsMono1) {
            if (lines) fill(a, b, c, e, UI_COL_WHITE);
            else fillDithered(a, b, c, e, tone);
        } else {
            fill(a, b, c, e, 17 * tone);
        }
        if (lines) {
            pixels.edge(a.x, a.y, b.x, b.y, UI_COL_INK);
            pixels.edge(a.x, a.y, e.x, e.y, UI_COL_INK);
            if (lastX) pixels.edge(b.x, b.y, c.x, c.y, UI_COL_INK);
            if (lastY) pixels.edge(e.x, e.y, c.x, c.y, UI_COL_INK);
        }
    }
};

CALC_PLOT_ARM_O2 void renderMesh(UI_Display *d, const Mesh &mesh, const Camera &view, bool wire) {
    d->setClip(0, GraphTop, DisplayRight, GraphBottom);
    {
        UI_Display::RasterBatch pixels(*d);
        Painter paint = {pixels, wire, view.zoom > 3};
        paintMesh(mesh, view, paint, LCD_PIX_W, GraphTop, GraphBottom);
    }
    d->resetClip();
}

void drawSoftkeys(UI_Display *d, const char *a, const char *b, const char *c,
                  const char *e, const char *f, const char *g) {
    const char *names[] = {a, b, c, e, f, g};
    d->draw_rect(0, UI_SOFTKEY_Y, LCD_PIX_W, UI_SOFTKEY_H, -1, UI_COL_SURFACE);
    d->draw_hline(0, LCD_PIX_W - 1, UI_SOFTKEY_Y, UI_COL_BORDER);
    for (int i = 0; i < UI_SOFTKEY_COUNT; ++i) {
        int x = i * LCD_PIX_W / UI_SOFTKEY_COUNT;
        if (i) d->draw_vline(x, UI_SOFTKEY_Y + (kCompact ? 1 : 3), LCD_PIX_H - (kCompact ? 2 : 3), UI_COL_BORDER);
        if (names[i] && names[i][0]) {
            const bool zh = UI_Display::hasNonAscii(names[i]);
            const int ty = kCompact ? (zh ? UI_SOFTKEY_Y : UI_SOFTKEY_Y + 1) : (zh ? UI_SOFTKEY_Y + 2 : UI_SOFTKEY_Y + 4);
            d->draw_text_centered(x, ty, LCD_PIX_W / UI_SOFTKEY_COUNT, zh ? 12 : 8, UI_COL_INK, -1, names[i]);
        }
    }
}

Point sectionPoint(int i, int h) {
    if constexpr (!kCompact) {
        return {int16_t(8 + 10 * i), int16_t(h == Hole ? 28 : 32 + ((1024 - h + 16) >> 5))};
    } else {
        const int yTop = GraphTop + 4, yBot = GraphBottom - 4, ySpan = yBot - yTop;
        const int x = 4 + i * (LCD_PIX_W - 8) / (Side - 1);
        const int y = (h == Hole) ? (GraphTop + 2) : (yTop + ((1024 - h) * ySpan + 1024) / 2048);
        return {int16_t(x), int16_t(y)};
    }
}

void paintSection(UI_Display *d, const SurfaceState &st) {
    const Mesh &mesh = st.mesh();
    const int x0 = kCompact ? 4 : 8, x1 = kCompact ? (LCD_PIX_W - 5) : 248;
    const int yTop = kCompact ? (GraphTop + 4) : 32, yBot = kCompact ? (GraphBottom - 4) : 96;
    const int xMid = kCompact ? (LCD_PIX_W / 2) : 128;
    if constexpr (kIsMono1) {
        for (int y = yTop; y <= yBot; y += 2) d->draw_point(xMid, y, UI_COL_INK);
    } else {
        d->draw_vline(xMid, yTop, yBot, UI_COL_BORDER);
    }
    if (mesh.low <= 0 && mesh.high >= 0) {
        const int span = yBot - yTop;
        const int zero = (mesh.high == mesh.low) ? (yTop + span / 2) :
            yTop + int(double(span) * mesh.high / (double(mesh.high) - mesh.low) + 0.5);
        if constexpr (kIsMono1) {
            for (int x = x0; x <= x1; x += 2) d->draw_point(x, zero, UI_COL_INK);
        } else {
            d->draw_hline(x0, x1, zero, UI_COL_BORDER);
        }
    }
    bool any = false;
    Point prev{};
    for (int i = 0; i < Side; ++i) {
        const int h = st.section_height(i);
        if (h == Hole) continue;
        const Point p = sectionPoint(i, h);
        if (i && st.section_height(i - 1) != Hole && st.section_joins(i - 1)) {
            d->draw_line(prev.x, prev.y, p.x, p.y, UI_COL_INK);
        }
        d->draw_rect(p.x - 1, p.y - 1, 3, 3, -1, UI_COL_BLACK);
        any = true;
        prev = p;
    }
    if (!any) {
        d->draw_text_centered(4, kCompact ? ((yTop + yBot) / 2 - 4) : 57, LCD_PIX_W - 8,
                              kCompact ? 8 : 12, UI_COL_INK, UI_COL_WHITE,
                              ui_tr("No points. Up/down: move cut", "当前截面无有效点，上下键移动"));
    }
}

SurfaceCommand translateEditKey(flint::pal::Key key, bool shifted) {
    using K = flint::pal::Key;
    using flint::pal::keymap::CalcAction;
    if (key == K::F6 || key == K::On) return SurfaceCommand::simple(SurfaceCmdKind::EditCancel);
    if (key == K::Enter || key == K::F5 || key == K::Plot) return SurfaceCommand::simple(SurfaceCmdKind::EditSubmit);
    if (key == K::F4) return SurfaceCommand::simple(SurfaceCmdKind::EditClear);
    if (key == K::Backspace) return SurfaceCommand::simple(shifted ? SurfaceCmdKind::EditClear : SurfaceCmdKind::EditBackspace);
    if (key == K::Left) return SurfaceCommand::simple(SurfaceCmdKind::EditCursorLeft);
    if (key == K::Right) return SurfaceCommand::simple(SurfaceCmdKind::EditCursorRight);
    if (key == K::Up) return SurfaceCommand::simple(SurfaceCmdKind::EditCursorHome);
    if (key == K::Down) return SurfaceCommand::simple(SurfaceCmdKind::EditCursorEnd);
    if (key == K::F1) return SurfaceCommand::insert(shifted ? "y" : "x");
    if (key == K::F2 || key == K::Vars) return SurfaceCommand::insert("y");
    if (key == K::F3) return SurfaceCommand::insert(shifted ? "abs(" : "sqrt(");

    if (shifted) {
        switch (flint::pal::keymap::calc_action(key, true)) {
        case CalcAction::ConstE:  return SurfaceCommand::insert("y");
        case CalcAction::Asin:    return SurfaceCommand::insert("asin(");
        case CalcAction::Acos:    return SurfaceCommand::insert("acos(");
        case CalcAction::Atan:    return SurfaceCommand::insert("atan(");
        case CalcAction::Exp:     return SurfaceCommand::insert("exp(");
        case CalcAction::Sqrt:    return SurfaceCommand::insert("sqrt(");
        case CalcAction::ConstPi: return SurfaceCommand::insert("pi");
        default: break;
        }
    }
    switch (flint::pal::keymap::calc_action(key, false)) {
    case CalcAction::Digit0: return SurfaceCommand::insert("0");
    case CalcAction::Digit1: return SurfaceCommand::insert("1");
    case CalcAction::Digit2: return SurfaceCommand::insert("2");
    case CalcAction::Digit3: return SurfaceCommand::insert("3");
    case CalcAction::Digit4: return SurfaceCommand::insert("4");
    case CalcAction::Digit5: return SurfaceCommand::insert("5");
    case CalcAction::Digit6: return SurfaceCommand::insert("6");
    case CalcAction::Digit7: return SurfaceCommand::insert("7");
    case CalcAction::Digit8: return SurfaceCommand::insert("8");
    case CalcAction::Digit9: return SurfaceCommand::insert("9");
    case CalcAction::VarX:   return SurfaceCommand::insert("x");
    case CalcAction::Sin:    return SurfaceCommand::insert("sin(");
    case CalcAction::Cos:    return SurfaceCommand::insert("cos(");
    case CalcAction::Tan:    return SurfaceCommand::insert("tan(");
    case CalcAction::Ln:     return SurfaceCommand::insert("ln(");
    case CalcAction::Log10:  return SurfaceCommand::insert("log10(");
    case CalcAction::Square: return SurfaceCommand::insert("^2");
    case CalcAction::Power:  return SurfaceCommand::insert("^");
    case CalcAction::LParen: return SurfaceCommand::insert("(");
    case CalcAction::RParen: return SurfaceCommand::insert(")");
    case CalcAction::Fraction:
    case CalcAction::ConstPi: return SurfaceCommand::insert("pi");
    case CalcAction::Add:    return SurfaceCommand::insert("+");
    case CalcAction::Negate:
    case CalcAction::Sub:    return SurfaceCommand::insert("-");
    case CalcAction::Mul:    return SurfaceCommand::insert("*");
    case CalcAction::Div:    return SurfaceCommand::insert("/");
    case CalcAction::Dot:    return SurfaceCommand::insert(".");
    default:                 return {};
    }
}

SurfaceCommand translateClassicSurfaceKey(SurfaceContext ctx, flint::pal::Key key,
                                          flint::input::StickyModifier &mod) {
    using K = flint::pal::Key;
    const bool sh = mod.has_shift();

    if (key == K::Home) return SurfaceCommand::simple(SurfaceCmdKind::ExitHome);
    if (key == K::Apps) return SurfaceCommand::simple(SurfaceCmdKind::ExitCalc);
    if (key == K::On && sh) return SurfaceCommand::simple(SurfaceCmdKind::ExitShutdown);
    if (key == K::Shift) {
        mod.toggle_primary_shift();
        return {};
    }

    if (ctx == SurfaceContext::Busy) {
        if (key == K::On || key == K::F6) return SurfaceCommand::simple(SurfaceCmdKind::Cancel);
        return {};
    }
    if (ctx == SurfaceContext::Help) {
        if (kCompact && (key == K::Left || key == K::Right || key == K::Up || key == K::Down)) {
            return SurfaceCommand::simple(SurfaceCmdKind::HelpNextPage);
        }
        return SurfaceCommand::simple(SurfaceCmdKind::HelpClose);
    }
    if (key == K::Math || key == K::Views) {
        return SurfaceCommand::simple(SurfaceCmdKind::OpenHelp);
    }
    if (ctx == SurfaceContext::Edit) {
        return translateEditKey(key, sh);
    }
    if (ctx == SurfaceContext::Section) {
        if (key == K::F5 || key == K::Enter || key == K::Num) return SurfaceCommand::simple(SurfaceCmdKind::SectionToTrace);
        if (key == K::F6 || key == K::On || key == K::Plot) return SurfaceCommand::simple(SurfaceCmdKind::Cancel);
        if (key == K::F1) return SurfaceCommand::simple(SurfaceCmdKind::SectionAxisX);
        if (key == K::F2) return SurfaceCommand::simple(SurfaceCmdKind::SectionAxisY);
        if (key == K::F3) return SurfaceCommand::simple(SurfaceCmdKind::SectionFirst);
        if (key == K::F4) return SurfaceCommand::simple(SurfaceCmdKind::SectionLast);
        if (key == K::Backspace) return SurfaceCommand::simple(SurfaceCmdKind::SectionReset);
        const int8_t dx = static_cast<int8_t>((key == K::Right) - (key == K::Left));
        const int8_t dy = static_cast<int8_t>((key == K::Up) - (key == K::Down));
        if (dx || dy) return SurfaceCommand::move(SurfaceCmdKind::SectionMove, dx, dy);
        return {};
    }

    if (key == K::Plot || (sh && key == K::F5)) {
        return SurfaceCommand::simple(SurfaceCmdKind::ToggleSection);
    }

    int8_t dx = static_cast<int8_t>((key == K::Right) - (key == K::Left));
    int8_t dy = static_cast<int8_t>((key == K::Up) - (key == K::Down));
    if (ctx == SurfaceContext::Graph) {
        if (key == K::Num4 || key == K::Num6) dx = (key == K::Num4) ? -6 : 6;
        if (key == K::Num2 || key == K::Num8) dy = (key == K::Num2) ? -5 : 5;
    }
    if (dx || dy) {
        return (ctx == SurfaceContext::Trace)
                   ? SurfaceCommand::move(SurfaceCmdKind::TraceMove, dx, dy)
                   : SurfaceCommand::move(SurfaceCmdKind::Orbit, dx, dy);
    }
    if (key == K::Plus || key == K::Subtraction) {
        return SurfaceCommand::move(SurfaceCmdKind::Zoom, 0, 0, (key == K::Plus) ? 1 : -1);
    }
    if (key == K::Backspace) return SurfaceCommand::simple(SurfaceCmdKind::ResetView);
    if (key == K::F1 || key == K::Symb) return SurfaceCommand::simple(SurfaceCmdKind::BeginEdit);
    if (key == K::F2) return SurfaceCommand::simple(SurfaceCmdKind::NextDemo);
    if (key == K::F3) return SurfaceCommand::simple(SurfaceCmdKind::ToggleWire);
    if (key == K::F4) return SurfaceCommand::simple(SurfaceCmdKind::CycleRange);
    if (key == K::Enter || key == K::F5 || key == K::Num) return SurfaceCommand::simple(SurfaceCmdKind::ToggleTrace);
    if (key == K::F6 || key == K::On) return SurfaceCommand::simple(SurfaceCmdKind::Cancel);
    return {};
}

struct ClassicSurfaceApp {
    SurfaceState st;
    flint::input::StickyModifier mod;
    bool ui_redraw = true;
    int first_char = 0;
    bool marker = false;
    Point anchor{};
    uint8_t underlay[49]{};
    char readout[42]{};

    void drawEdit(UI_Display *d) {
        const auto &lbl = flint::pal::keymap::labels();
        const int bx = kCompact ? 20 : 28;
        const int by = kCompact ? 11 : 18;
        const int bw = LCD_PIX_W - bx - 1;
        const int bh = kCompact ? 14 : 21;
        const int text_y = kCompact ? (by + 3) : 22;
        d->draw_text_raw(kCompact ? 2 : 6, text_y, kCompact ? 8 : 12, UI_COL_INK, -1, "z =");
        enum { Chars = kCompact ? 16 : 33 };
        const int chars_x = bx + (kCompact ? 4 : 11);
        const int caret = st.caret();
        const char *draft = st.draft();
        const bool replace = st.replace();
        if (caret < first_char) first_char = caret;
        if (caret > first_char + Chars) first_char = caret - Chars;
        int n = static_cast<int>(strlen(draft + first_char));
        char screen[Chars + 1];
        const int shown = n < Chars ? n : Chars;
        memcpy(screen, draft + first_char, static_cast<size_t>(shown));
        screen[shown] = 0;
        d->draw_rect(bx, by, bw, bh, UI_COL_INK, replace ? UI_COL_FOCUS_BG : UI_COL_WHITE);
        const int color = replace ? UI_COL_WHITE : UI_COL_INK;
        if constexpr (!kCompact) {
            if (first_char) d->draw_text_raw(bx + 2, text_y, 12, color, -1, "<");
            if (n > shown) d->draw_text_raw(bx + bw - 11, text_y, 12, color, -1, ">");
        }
        d->draw_text_raw(chars_x, text_y, kCompact ? 8 : 12, color, -1, screen);
        if (!replace) d->draw_vline(chars_x + 6 * (caret - first_char), by + 2, by + bh - 3, color);
        const bool zh = ui_is_zh();
        char kbd_hint[56];
        char done_hint[56];
        snprintf(kbd_hint, sizeof(kbd_hint), "%s: exp   SH+F3: abs   %s: pi", lbl.exp_combo, lbl.pi_key);
        snprintf(done_hint, sizeof(done_hint),
                 zh ? "弧度制  %s:绘图  %s:返回" : "Use radians. %s: plot   %s: back",
                 lbl.enter, lbl.on);
        if constexpr (kCompact) {
            d->draw_text_clipped(2, 28, LCD_PIX_W - 4, 8, UI_COL_TEXT, -1,
                                 replace ? "Type replace / L/R edit" : "Arrows: move  BS: del");
            d->draw_text_clipped(2, 37, LCD_PIX_W - 4, 8, UI_COL_MUTED, -1, done_hint);
        } else {
            const uint8_t hf = zh ? 12 : 8;
            const char *h0 = replace ? ui_tr("Type to replace; left/right to edit", "输入即替换；按左右键进入微调")
                                     : ui_tr("Arrows: move   UP/DOWN: start/end", "左右:移动光标  上下:跳至首尾");
            d->draw_text_clipped(7, zh ? 44 : 46, LCD_PIX_W - 10, hf, UI_COL_TEXT, -1, h0);
            d->draw_text_clipped(7, zh ? 57 : 59, LCD_PIX_W - 10, hf, UI_COL_MUTED, -1,
                                 ui_tr("Use x*y, x^2, sin(x), sqrt(x+y)", "示例: x*y, x^2, sin(x), sqrt(x+y)"));
            d->draw_text_clipped(7, 72, LCD_PIX_W - 10, 8, UI_COL_MUTED, -1, kbd_hint);
            d->draw_text_clipped(7, zh ? 83 : 85, LCD_PIX_W - 10, hf, UI_COL_MUTED, -1, done_hint);
        }
        drawSoftkeys(d, "x", "y", mod.has_shift() ? "abs" : "sqrt",
                     ui_tr("Clear", "清空"), ui_tr("Draw", "绘图"), ui_tr("Back", "返回"));
    }

    void restoreMarker(UI_Display *d) {
        if (marker) {
            d->setClip(0, GraphTop, DisplayRight, GraphBottom);
            d->draw_bmp(reinterpret_cast<const char *>(underlay), anchor.x - 3, anchor.y - 3, 7, 7);
            d->resetClip();
        }
        marker = false;
    }

    void drawTrace(UI_Display *d, bool partial) {
        const bool previous = marker;
        const Point old = anchor;
        if (partial) {
            d->beginFrame();
            restoreMarker(d);
        } else {
            marker = false;
        }
        double x = 0.0, y = 0.0, z = 0.0;
        int height = Hole;
        const bool valid = st.eval_traced(x, y, z, height);
        if (st.section()) anchor = sectionPoint(st.along_y() ? st.row() : st.col(), valid ? height : Hole);
        else if (valid) anchor = Projection(st.view(), LCD_PIX_W, GraphTop, GraphBottom).point(st.col(), st.row(), height);
        marker = (st.section() || valid) && anchor.x >= -3 && anchor.x <= DisplayRight + 3 &&
                 anchor.y >= GraphTop - 3 && anchor.y <= GraphBottom + 3;
        if (marker) {
            if (partial && previous && (abs(old.x - anchor.x) + 7) * (abs(old.y - anchor.y) + 7) > 1024) {
                d->endFrame();
                d->beginFrame();
            }
            for (int py = 0; py < 7; ++py) {
                for (int px = 0; px < 7; ++px) {
                    underlay[py * 7 + px] = d->pixelAt(anchor.x + px - 3, anchor.y + py - 3);
                }
            }
            d->setClip(0, GraphTop, DisplayRight, GraphBottom);
            if (valid) {
                d->draw_round_rect(anchor.x - 3, anchor.y - 3, 7, 7, UI_COL_BLACK, UI_COL_WHITE);
                d->draw_point(anchor.x, anchor.y, UI_COL_BLACK);
            } else {
                d->draw_hline(anchor.x - 2, anchor.x + 2, anchor.y - 1, UI_COL_BLACK);
                d->draw_hline(anchor.x - 1, anchor.x + 1, anchor.y, UI_COL_BLACK);
                d->draw_point(anchor.x, anchor.y + 1, UI_COL_BLACK);
            }
            d->resetClip();
        }
        char xs[32], ys[32], zs[32], buf[64];
        calc_decimal::format(xs, x, 4);
        calc_decimal::format(ys, y, 4);
        if (valid) calc_decimal::format(zs, z, 6);
        int n = 0;
        const char *parts[] = {"x=", xs, " y=", ys, " z=", valid ? zs : ui_tr("undefined", "无定义"),
                               valid && !marker ? ui_tr(" off", " 超界") : ""};
        for (const char *s : parts) {
            while (*s && n < int(sizeof(buf)) - 1) buf[n++] = *s++;
        }
        buf[n] = 0;
        if (partial) {
            d->endFrame();
            d->beginFrame();
        }
        const bool zb = UI_Display::hasNonAscii(buf);
        const int info_y = GraphBottom + (kCompact ? 1 : 2);
        if (zb || !partial || !*readout || n >= int(sizeof(readout)) || !d->updateLabel8(4, info_y, readout, buf)) {
            if (partial) d->draw_rect(0, GraphBottom + 1, LCD_PIX_W, UI_SOFTKEY_Y - GraphBottom - 1, -1, UI_COL_WHITE);
            d->draw_text_clipped(kCompact ? 2 : 4, zb ? GraphBottom + 1 : info_y, LCD_PIX_W - (kCompact ? 4 : 8), zb ? 12 : 8, UI_COL_INK, -1, buf);
        }
        if (!zb && n < int(sizeof(readout))) memcpy(readout, buf, static_cast<size_t>(n + 1));
        else readout[0] = 0;
        if (partial) d->endFrame();
    }

    void drawInfo(UI_Display *d) {
        const Camera &view = st.view();
        if (st.trace()) {
            drawTrace(d, false);
        } else if constexpr (kCompact) {
            char combined[40];
            snprintf(combined, sizeof(combined), "A%d E%d %d%% +/-%d",
                     view.azimuth * 15, view.elevation * 15, view.zoom * 25, st.mesh().span);
            d->draw_text_clipped(2, GraphBottom + 1, LCD_PIX_W - 4, 8, UI_COL_INK, -1, combined);
        } else {
            char angle[24];
            snprintf(angle, sizeof(angle), "A%d E%d %d%%", view.azimuth * 15, view.elevation * 15, view.zoom * 25);
            d->draw_text_raw(4, GraphBottom + 2, 8, UI_COL_INK, -1, angle);
            d->draw_text_clipped(92, GraphBottom + 2, LCD_PIX_W - 96, 8, UI_COL_MUTED, -1, st.limits());
        }
    }

    void graphKeys(UI_Display *d) {
        const bool zh = ui_is_zh();
        drawSoftkeys(d,
                     zh ? "编辑" : "Edit",
                     zh ? "演示" : "Demo",
                     st.wire() ? (zh ? "着色" : "Shade") : (zh ? "网格" : "Mesh"),
                     zh ? "量程" : "Range",
                     mod.has_shift() ? (zh ? "切片" : "Slice") : st.trace() ? (zh ? "旋转" : "Orbit") : (zh ? "追踪" : "Trace"),
                     st.trace() ? (zh ? "返回" : "Back") : (zh ? "主页" : "Home"));
    }

    void draw(UI_Display *d) {
        const uint8_t dirty = st.dirty();
        st.clear_dirty();
        const bool camera = (dirty & flint::surface::kDirtyCamera) != 0U;
        const bool switched = (dirty & flint::surface::kDirtyTraceSwitch) != 0U;
        const bool full = ui_redraw || (dirty & flint::surface::kDirtyFull) != 0U || (switched && camera);
        ui_redraw = false;

        if (!full && !camera && !st.mesh().busy && (st.section() || st.trace() || switched)) {
            if (switched) readout[0] = 0;
            if (st.section() || st.trace()) {
                drawTrace(d, true);
            } else {
                d->beginFrame();
                restoreMarker(d);
                d->endFrame();
                d->beginFrame();
                d->draw_rect(0, GraphBottom + 1, LCD_PIX_W, UI_SOFTKEY_Y - GraphBottom - 1, -1, UI_COL_WHITE);
                drawInfo(d);
                d->endFrame();
            }
            if (switched) {
                d->beginFrame();
                graphKeys(d);
                d->endFrame();
            }
            return;
        }
        const int pb_x = kCompact ? 12 : 34;
        const int pb_y = kCompact ? 26 : 53;
        const int pb_w = LCD_PIX_W - 2 * pb_x;
        const int pb_h = kCompact ? 7 : 9;
        d->beginFrame();
        if (!full) {
            if (st.mesh().busy) {
                d->draw_progress_bar(pb_x, pb_y, pb_w, pb_h, 100 * st.mesh().row / Side);
            } else if (camera) {
                flint::pal::power::ScopedPerfBoost boost(flint::pal::power::PerfHint::Compute);
                d->draw_rect(0, GraphTop, LCD_PIX_W, UI_SOFTKEY_Y - GraphTop, -1, UI_COL_WHITE);
                renderMesh(d, st.mesh(), st.view(), st.wire());
                drawInfo(d);
            }
            d->endFrame();
            return;
        }
        const auto &lbl = flint::pal::keymap::labels();
        marker = false;
        d->clear(UI_COL_WHITE);
        d->draw_rect(0, 0, LCD_PIX_W, UI_TOPBAR_H, -1, UI_COL_INK);
        const int ty = kCompact ? 0 : 3;
        d->draw_text_raw(kCompact ? 2 : 5, ty, 8, UI_COL_WHITE, -1, "3D");
        const bool sh = mod.has_shift();
        const char *rt = kCompact ? (sh ? "SH" : "RAD") : (sh ? "SH  RAD" : "RAD MATH?");
        const int rt_x = LCD_PIX_W - d->measure_text_px(rt, 8) - 3;
        d->draw_text_raw(rt_x, ty, 8, kIsMono1 ? UI_COL_WHITE : UI_COL_SURFACE, -1, rt);
        const bool zh = ui_is_zh();
        if (st.mesh().busy) {
            const int expr_x = kCompact ? 18 : 25;
            d->draw_text_clipped(expr_x, ty, rt_x - expr_x - 3, 8, UI_COL_WHITE, -1, st.mesh().next.text);
            d->draw_text_centered(0, kCompact ? 13 : 34, LCD_PIX_W, kCompact ? 8 : 12, UI_COL_INK, -1,
                                  zh ? "正在生成 25x25 曲面" : "Building 25 x 25 surface");
            d->draw_progress_bar(pb_x, pb_y, pb_w, pb_h, 100 * st.mesh().row / Side);
            char cancel_hint[40];
            snprintf(cancel_hint, sizeof(cancel_hint), zh ? "按 %s / F6 取消" : "%s / F6: cancel", lbl.on);
            d->draw_text_centered(0, kCompact ? 38 : (zh ? 71 : 73), LCD_PIX_W, kCompact ? 8 : (zh ? 12 : 8),
                                  UI_COL_MUTED, -1, cancel_hint);
            drawSoftkeys(d, "", "", "", "", "", zh ? "取消" : "Cancel");
        } else if (st.help()) {
            char row6_en[48], row7_en[48], cut6_en[48], cut7_en[48];
            char row6_zh[56], row7_zh[56], cut6_zh[56], cut7_zh[56];
            snprintf(row6_en, sizeof(row6_en), "%s:back %s:menu %s:Calc", lbl.on, lbl.home, lbl.apps);
            snprintf(row7_en, sizeof(row7_en), "%s: slice through traced point", lbl.plot);
            snprintf(cut6_en, sizeof(cut6_en), "F6:back %s:menu %s:Calc", lbl.home, lbl.apps);
            snprintf(cut7_en, sizeof(cut7_en), "%s/%s:help  Any:close", lbl.math, lbl.views);
            snprintf(row6_zh, sizeof(row6_zh), "%s:返回 %s:主页 %s:计算", lbl.on, lbl.home, lbl.apps);
            snprintf(row7_zh, sizeof(row7_zh), "%s / SH+F5: 2D 截面切片", lbl.plot);
            snprintf(cut6_zh, sizeof(cut6_zh), "F6:退出 %s:主页 %s:计算", lbl.home, lbl.apps);
            snprintf(cut7_zh, sizeof(cut7_zh), "%s/%s:帮助 任意键关闭", lbl.math, lbl.views);
            const char *rows_en[8] = {"Orbit: arrows  Zoom:+/-  BS:reset",
                "4/6: turn 90 deg  2/8: low/high",
                "F5: trace (L/R x, U/D y)", "F4: XY +/-1..16; Z auto",
                "F1:edit  F2:demo  F3:mesh/shade", "Type * for x*y. Radians.",
                row6_en, row7_en};
            const char *cuts_en[8] = {"F1 X-Z: fix y  F2 Y-Z: fix x",
                "L/R: trace  U/D: move cut",
                "F3/F4: first/last  BS:(0,0)",
                "25 samples; shared Z scale",
                "Top caret = missing sample",
                "F5/ENTER: show point in 3D",
                cut6_en, cut7_en};
            const char *rows_zh[8] = {
                "方向键:旋转  +/-:缩放  BS:复位",
                "4/6:水平转90度  2/8:最小/大俯仰",
                "F5:追踪顶点 (左右改x 上下改y)",
                "F4:量程 +/-1,2,4,8,16  Z轴自动",
                "F1:编辑  F2:演示  F3:网格/着色",
                "乘法请写 * (如 x*y)，固定弧度制",
                row6_zh, row7_zh
            };
            const char *cuts_zh[8] = {
                "F1 X-Z:固定 y   F2 Y-Z:固定 x",
                "左右:沿截面追踪   上下:移动切片",
                "F3/F4:首/末点   BS:回到 (0,0)",
                "25点采样，Z轴比例与3D曲面一致",
                "顶部倒三角表示该点无定义",
                "F5 / ENTER: 携带坐标返回3D追踪",
                cut6_zh, cut7_zh
            };
            const char *htitle = st.section() ? (zh ? "截面切片操作" : "Slice controls")
                                              : (zh ? "3D 曲面操作" : "Surface controls");
            d->draw_text_clipped(kCompact ? 18 : 25, kCompact ? 0 : (zh ? 1 : 3), rt_x - (kCompact ? 20 : 28),
                                 kCompact ? 8 : (zh ? 12 : 8), UI_COL_WHITE, -1, htitle);
            const char *const *lines = st.section() ? (zh ? cuts_zh : cuts_en) : (zh ? rows_zh : rows_en);
            if constexpr (kCompact) {
                const int start = (st.help_page() & 1) ? 4 : 0;
                for (int i = 0; i < 4; ++i) {
                    d->draw_text_clipped(2, UI_CONTENT_Y + 2 + i * 9, LCD_PIX_W - 4, 8, UI_COL_TEXT, -1, lines[start + i]);
                }
                d->draw_text_centered(0, LCD_PIX_H - 9, LCD_PIX_W, 8, UI_COL_MUTED, -1,
                                      (st.help_page() & 1) ? "2/2 Arrows:p1 Other:close" : "1/2 Arrows:p2 Other:close");
            } else {
                for (int i = 0; i < 8; ++i) {
                    d->draw_text_clipped(7, (zh ? 15 : 18) + i * 12, LCD_PIX_W - 10, zh ? 12 : 8, UI_COL_TEXT, -1, lines[i]);
                }
            }
        } else if (st.section()) {
            const int fixed = st.along_y() ? st.col() : st.row();
            char value[32];
            calc_decimal::format(value, Mesh::axis(fixed, st.mesh().span), 4);
            const char *slbl = st.along_y() ? (zh ? "Y-Z 切片 x=" : "Y-Z slice   x=")
                                            : (zh ? "X-Z 切片 y=" : "X-Z slice   y=");
            const uint8_t sf = kCompact ? 8 : (zh ? 12 : 8);
            const int sx = kCompact ? 18 : 25;
            const char *shown_lbl = kCompact ? (st.along_y() ? "YZ x=" : "XZ y=") : slbl;
            d->draw_text_raw(sx, kCompact ? 0 : (zh ? 1 : 3), sf, UI_COL_WHITE, -1, shown_lbl);
            d->draw_text_raw(sx + d->measure_text_px(shown_lbl, sf), ty, 8, UI_COL_WHITE, -1, value);
            if constexpr (!kCompact) {
                d->draw_text_centered(4, 16, LCD_PIX_W - 8, 8, UI_COL_MUTED, -1, st.limits());
            }
            paintSection(d, st);
            drawTrace(d, false);
            drawSoftkeys(d, st.along_y() ? "X-Z" : "[X-Z]", st.along_y() ? "[Y-Z]" : "Y-Z",
                         zh ? "首点" : "First", zh ? "末点" : "Last",
                         zh ? "追踪" : "Trace", zh ? "返回" : "Back");
        } else if (st.editing()) {
            d->draw_text_clipped(kCompact ? 18 : 25, kCompact ? 0 : (zh ? 1 : 3), rt_x - (kCompact ? 20 : 28),
                                 kCompact ? 8 : (zh ? 12 : 8), UI_COL_WHITE, -1,
                                 zh ? "编辑 3D 曲面" : "Edit surface");
            drawEdit(d);
        } else if (st.mesh().ready) {
            const int ex = kCompact ? 18 : 25;
            d->draw_text_raw(ex, ty, 8, kIsMono1 ? UI_COL_WHITE : UI_COL_SURFACE, -1, "z=");
            d->draw_text_clipped(ex + 12, ty, rt_x - (ex + 12) - 3, 8, UI_COL_WHITE, -1, st.mesh().shown.text);
            renderMesh(d, st.mesh(), st.view(), st.wire());
            drawInfo(d);
            graphKeys(d);
        }
        const char *message = noticeText(st.notice());
        if (message != nullptr) {
            const bool zm = !kCompact && UI_Display::hasNonAscii(message);
            const int mh = kCompact ? 10 : 14;
            d->draw_rect(0, UI_SOFTKEY_Y - mh, LCD_PIX_W, mh, -1, UI_COL_INK);
            d->draw_text_clipped(kCompact ? 2 : 5, kCompact ? (UI_SOFTKEY_Y - mh + 1) : (zm ? 99 : 101),
                                 LCD_PIX_W - (kCompact ? 4 : 10), zm ? 12 : 8, UI_COL_WHITE, -1, message);
        }
        d->endFrame();
    }
};

static_assert(sizeof(ClassicSurfaceApp) <= 6 * 1024, "3D heap budget");

}  // namespace

int RunSurfaceApp(UI_Display *display) {
    if (!display || !display->hasBuffer()) return SURFACE_HOME;
    void *raw = malloc(sizeof(ClassicSurfaceApp));
    if (!raw) {
        UI_Modal::drawCard(display, UI_APP_3D,
                           ui_tr("Out of memory", "内存不足"),
                           ui_tr("Returning...", "正在返回..."));
        flint::pal::os::sleep_ms(900);
        return SURFACE_HOME;
    }
    ClassicSurfaceApp *app = new (raw) ClassicSurfaceApp();
    app->st.init();
    flint::input::KeyRepeater<flint::pal::Key, flint::pal::Key::None> repeater(260U, 75U);
    // Auto-off polls on OS time, not raw RTC changes, so a stalled RTC cannot
    // keep the 3D app alive past the idle limit.
    uint32_t last_1hz_ms = flint::pal::os::ticks_ms();
    flint::surface::SurfaceExit exit_state = flint::surface::SurfaceExit::Running;

    while (exit_state == flint::surface::SurfaceExit::Running) {
        flint::pal::sysinfo::poll_events();
        if (flint::pal::power::should_quit()) { exit_state = flint::surface::SurfaceExit::Shutdown; break; }
        flint::pal::os::check_ui_suspend_point();
        if (flint::services::remote_calc::has_pending()) { exit_state = flint::surface::SurfaceExit::Calc; break; }
        if (UIForceRefresh) {
            UIForceRefresh = false;
            app->ui_redraw = true;
            repeater.cancel();
        }
        flint::pal::KeyEvent kev{};
        while (exit_state == flint::surface::SurfaceExit::Running && flint::pal::input::pop_event(kev)) {
            if (!kev.pressed) {
                repeater.release(kev.key);
                continue;
            }
            SystemNotifyUserActivity();
            const bool had_shift = app->mod.has_shift();
            const SurfaceCommand cmd = translateClassicSurfaceKey(app->st.context(), kev.key, app->mod);
            if (cmd.kind == SurfaceCmdKind::None) {
                if (app->mod.has_shift() != had_shift) app->ui_redraw = true;
                repeater.cancel();
                continue;
            }
            const SurfaceStepResult r = app->st.dispatch(cmd);
            if (r.clear_shift && app->mod.consume_shift()) app->ui_redraw = true;
            exit_state = r.exit;
            using K = flint::pal::Key;
            const bool repeatable = (kev.key == K::Up || kev.key == K::Down ||
                                     kev.key == K::Left || kev.key == K::Right ||
                                     (app->st.editing() && kev.key == K::Backspace)) && !app->st.mesh().busy;
            if (repeatable) repeater.press(kev.key, flint::pal::os::ticks_ms());
            else repeater.cancel();
        }
        if (exit_state != flint::surface::SurfaceExit::Running) break;
        if (repeater.active()) {
            const flint::pal::Key held = repeater.held();
            if (repeater.poll(flint::pal::os::ticks_ms(), flint::pal::input::is_key_down(held))) {
                SystemNotifyUserActivity();
                const SurfaceCommand cmd = translateClassicSurfaceKey(app->st.context(), held, app->mod);
                if (cmd.kind != SurfaceCmdKind::None) {
                    const SurfaceStepResult r = app->st.dispatch(cmd);
                    if (r.clear_shift && app->mod.consume_shift()) app->ui_redraw = true;
                    exit_state = r.exit;
                }
            }
        }
        if (app->st.mesh().busy) {
            flint::pal::power::ScopedPerfBoost boost(flint::pal::power::PerfHint::Compute);
            app->st.advance();
        }
        if (app->ui_redraw || app->st.dirty() != flint::surface::kDirtyNone) {
            app->draw(display);
        }
        const uint32_t now_ms = flint::pal::os::ticks_ms();
        if (static_cast<uint32_t>(now_ms - last_1hz_ms) >= 1000U) {
            last_1hz_ms = now_ms;
            if (SystemCheckAutoPowerOff()) { exit_state = flint::surface::SurfaceExit::Shutdown; break; }
        }
        if (app->st.mesh().busy) flint::pal::os::yield_tick();
        else flint::pal::os::sleep_ms(10);
    }

    app->~ClassicSurfaceApp();
    free(raw);
    return (exit_state == flint::surface::SurfaceExit::Calc) ? SURFACE_CALC
         : (exit_state == flint::surface::SurfaceExit::Shutdown) ? SURFACE_SHUTDOWN
         : SURFACE_HOME;
}
