/**
 * @file Frontends/prime/PrimeSurfaceApp.cpp
 * @brief HP Prime 320x240 RGB565 3D surface plotting frontend in authentic 39GII style.
 */
#include "PrimeSurfaceApp.h"
#include "PrimeDisplay.hpp"

#include "CalcDecimal.h"
#include "SurfaceState.hpp"
#include "UI_Language.h"
#include "input/InputHelpers.hpp"
#include "pal/input.hpp"
#include "pal/keymap.hpp"
#include "pal/os.hpp"
#include "pal/power.hpp"
#include "pal/sysinfo.hpp"
#include "pal/touch.hpp"

#include <math.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern "C" void SystemNotifyUserActivity(void);
extern "C" bool SystemCheckAutoPowerOff(void);

namespace {

using namespace flint::prime;
using flint::surface::SurfaceCmdKind;
using flint::surface::SurfaceCommand;
using flint::surface::SurfaceExit;
using flint::surface::SurfaceNotice;
using flint::surface::SurfaceState;
using ::surface::Camera;
using ::surface::Hole;
using ::surface::Mesh;
using ::surface::Point;
using ::surface::Projection;
using ::surface::Side;

constexpr int kGraphTop = kContentY;
constexpr int kGraphBottom = kSoftY - 17;  // leave crisp 16px readout strip above softkeys
constexpr int kInfoY = kGraphBottom + 1;

const char *noticeText(SurfaceNotice n) noexcept {
    switch (n) {
    case SurfaceNotice::SyntaxError: return ui_tr("Check syntax, nesting or size", "请检查语法、嵌套深度或长度");
    case SurfaceNotice::NoSurface:   return ui_tr("No drawable cells in this range", "当前范围内无有效曲面面片");
    case SurfaceNotice::ExprFull:    return ui_tr("Expression full", "表达式已满");
    case SurfaceNotice::Cancelled:   return ui_tr("Cancelled", "已取消");
    case SurfaceNotice::HomeHint:    return ui_tr("HOME: return to menu", "按 HOME 返回主菜单");
    case SurfaceNotice::None:
    default:                         return nullptr;
    }
}

struct ScientificPainter {
    PrimeDisplay *disp;
    bool wire;

    void fillTri(Point p0, Point p1, Point p2, uint16_t col) {
        if (p1.y < p0.y) { const Point t = p0; p0 = p1; p1 = t; }
        if (p2.y < p0.y) { const Point t = p0; p0 = p2; p2 = t; }
        if (p2.y < p1.y) { const Point t = p1; p1 = p2; p2 = t; }
        const int total_h = p2.y - p0.y;
        if (total_h <= 0) return;
        for (int y = p0.y; y <= p2.y; ++y) {
            const bool second = (y > p1.y) || (p1.y == p0.y);
            const int seg_h = second ? (p2.y - p1.y) : (p1.y - p0.y);
            if (seg_h <= 0) continue;
            const int x_a = p0.x + (p2.x - p0.x) * (y - p0.y) / total_h;
            const int x_b = second
                                ? (p1.x + (p2.x - p1.x) * (y - p1.y) / seg_h)
                                : (p0.x + (p1.x - p0.x) * (y - p0.y) / seg_h);
            disp->drawHLine(x_a, x_b, y, col);
        }
    }

    static uint16_t shadeTone(int tone) noexcept {
        // SurfacePlot.h encodes elevation tone as 6..14 (0 = hole).
        static constexpr uint16_t kRamp[9] = {
            rgb565(64, 96, 140),    // lowest valley: deep slate blue
            rgb565(82, 122, 160),   // slate blue
            rgb565(96, 148, 168),   // steel cyan
            rgb565(118, 168, 152),  // muted teal
            rgb565(156, 182, 138),  // muted sage (mid Z)
            rgb565(198, 182, 122),  // warm sand
            rgb565(204, 154, 102),  // ochre
            rgb565(190, 118, 88),   // muted sienna
            rgb565(166, 86, 78),    // highest peak: terracotta
        };
        int idx = tone - 6;
        if (idx < 0) idx = 0;
        if (idx > 8) idx = 8;
        return kRamp[idx];
    }

    void face(const Point &a, const Point &b, const Point &c, const Point &d,
              int tone, bool edgeX, bool edgeY) {
        // Fill white in wireframe mode for clean painter's-algorithm hidden-line removal.
        const uint16_t fill = wire ? kColWhite : shadeTone(tone);
        fillTri(a, b, c, fill);
        fillTri(a, c, d, fill);
        const uint16_t ec = wire ? kColInk : rgb565(64, 64, 64);
        disp->drawLine(a.x, a.y, b.x, b.y, ec);
        disp->drawLine(a.x, a.y, d.x, d.y, ec);
        if (edgeX) disp->drawLine(b.x, b.y, c.x, c.y, ec);
        if (edgeY) disp->drawLine(d.x, d.y, c.x, c.y, ec);
    }
};

Point sectionPoint(int index, int height) noexcept {
    constexpr int left = 24;
    constexpr int right = kW - 24;
    constexpr int top = kGraphTop + 26;
    constexpr int bottom = kGraphBottom - 12;
    const int x = left + index * (right - left) / (Side - 1);
    const int y = (height == Hole)
                      ? (kGraphTop + 12)
                      : (bottom - (height * (bottom - top) / 255));
    return Point{static_cast<int16_t>(x), static_cast<int16_t>(y)};
}

void drawTopBar(PrimeDisplay *disp, const SurfaceState &st, bool shifted) {
    disp->fillRect(0, kTopY, kW, kTopH, kColInk);
    disp->drawTextRaw(6, kTopY + 6, 8, kColWhite, -1, "3D");
    const char *rt = shifted ? "SH  RAD" : "RAD";
    const int rt_x = kW - disp->measureTextPx(rt, 8) - 6;
    if (shifted) {
        disp->fillRect(rt_x - 2, kTopY + 3, 18, 14, kColShift);
        disp->drawTextCentered(rt_x - 2, kTopY + 6, 18, 8, kColBlack, -1, "SH");
        disp->drawTextRaw(rt_x + 20, kTopY + 6, 8, kColPillBg, -1, "RAD");
    } else {
        disp->drawTextRaw(rt_x, kTopY + 6, 8, kColPillBg, -1, rt);
    }
    const int max_tw = rt_x - 34;
    if (st.help()) {
        disp->drawTextClipped(26, kTopY + 4, max_tw, 12, kColWhite, -1,
                              st.section() ? ui_tr("Slice controls", "截面切片操作")
                                           : ui_tr("Surface controls", "3D 曲面操作"));
    } else if (st.section()) {
        char val[32], title[64];
        const int fixed = st.along_y() ? st.col() : st.row();
        calc_decimal::format(val, Mesh::axis(fixed, st.mesh().span), 4);
        snprintf(title, sizeof(title), "%s %s",
                 st.along_y() ? ui_tr("Y-Z slice x=", "Y-Z 切片 x=")
                              : ui_tr("X-Z slice y=", "X-Z 切片 y="), val);
        disp->drawTextClipped(26, kTopY + 4, max_tw, hasNonAscii(title) ? 12 : 8, kColWhite, -1, title);
    } else if (st.editing()) {
        disp->drawTextClipped(26, kTopY + 4, max_tw, 12, kColWhite, -1, ui_tr("Edit surface", "编辑 3D 曲面"));
    } else if (st.mesh().busy) {
        disp->drawTextClipped(26, kTopY + 6, max_tw, 8, kColWhite, -1, st.mesh().next.text);
    } else {
        disp->drawTextRaw(26, kTopY + 6, 8, kColSurface, -1, "z=");
        disp->drawTextClipped(38, kTopY + 6, max_tw - 12, 8, kColWhite, -1, st.mesh().shown.text);
    }
}

void drawInfoStrip(PrimeDisplay *disp, const SurfaceState &st) {
    disp->fillRect(0, kInfoY, kW, kSoftY - kInfoY, kColWhite);
    disp->drawHLine(0, kW - 1, kInfoY - 1, kColGrid);
    if (st.trace() || st.section()) {
        double x = 0.0, y = 0.0, z = 0.0;
        int h = Hole;
        const bool valid = st.eval_traced(x, y, z, h);
        char xs[32], ys[32], zs[32], buf[112];
        calc_decimal::format(xs, x, 4);
        calc_decimal::format(ys, y, 4);
        if (valid) calc_decimal::format(zs, z, 6);
        snprintf(buf, sizeof(buf), "x=%s  y=%s  z=%s",
                 xs, ys, valid ? zs : ui_tr("undefined", "无定义"));
        disp->drawTextClipped(6, kInfoY + 4, kW - 12, hasNonAscii(buf) ? 12 : 8, kColInk, -1, buf);
    } else {
        const Camera &view = st.view();
        char angle[32];
        snprintf(angle, sizeof(angle), "A%d E%d %d%%",
                 view.azimuth * 15, view.elevation * 15, view.zoom * 25);
        disp->drawTextRaw(6, kInfoY + 4, 8, kColInk, -1, angle);
        disp->drawTextRight(kW - 6, kInfoY + 4, 8, kColMuted, -1, st.limits());
    }
}

void drawEdit(PrimeDisplay *disp, const SurfaceState &st, bool shifted) {
    const auto &lbl = flint::pal::keymap::labels();
    disp->drawTextRaw(12, kContentY + 26, 12, kColInk, -1, "z =");
    const int bx = 40, by = kContentY + 18, bw = kW - 52, bh = 28;
    const bool replace = st.replace();
    disp->drawRect(bx, by, bw, bh, kColInk, replace ? kColFocusBg : kColWhite);
    const uint16_t fg = replace ? kColWhite : kColInk;
    disp->drawTextClipped(bx + 8, by + 8, bw - 16, 12, fg, -1, st.draft());
    if (!replace) {
        const int cx = bx + 8 + st.caret() * 6;
        if (cx < bx + bw - 6) disp->drawVLine(cx, by + 5, by + bh - 6, kColInk);
    }
    const bool zh = ui_is_zh();
    disp->drawTextClipped(14, kContentY + 62, kW - 28, zh ? 12 : 8, kColText, -1,
                          replace ? ui_tr("Type to replace; Left/Right to edit", "输入即替换；按左右键进入微调")
                                  : ui_tr("Arrows: move   UP/DOWN: start/end", "左右:移动光标  上下:跳至首尾"));
    disp->drawTextClipped(14, kContentY + 84, kW - 28, zh ? 12 : 8, kColMuted, -1,
                          ui_tr("Use x*y, x^2, sin(x), sqrt(x+y)", "示例: x*y, x^2, sin(x), sqrt(x+y)"));
    char hint1[64], hint2[64];
    snprintf(hint1, sizeof(hint1), "%s: exp   SH++/-: abs   %s: pi", lbl.exp_combo, lbl.pi_key);
    snprintf(hint2, sizeof(hint2),
             zh ? "弧度制  %s:绘图  %s:返回" : "Use radians.  %s: plot   %s: back",
             lbl.enter, lbl.on);
    disp->drawTextClipped(14, kContentY + 106, kW - 28, 8, kColMuted, -1, hint1);
    disp->drawTextClipped(14, kContentY + 128, kW - 28, zh ? 12 : 8, kColMuted, -1, hint2);

    const char *soft[6] = {"x", "y", shifted ? "abs" : "sqrt",
                           ui_tr("Clear", "清空"), ui_tr("Draw", "绘图"), ui_tr("Back", "返回")};
    disp->drawSoftkeyBar(soft, 4);
}

void drawSection(PrimeDisplay *disp, const SurfaceState &st) {
    disp->drawRect(18, kGraphTop + 10, kW - 36, kGraphBottom - kGraphTop - 16, kColBorder, kColWhite);
    const int zero_y = sectionPoint(0, 128).y;
    disp->drawHLine(24, kW - 24, zero_y, kColGrid);

    int prev_x = -1, prev_y = -1;
    for (int i = 0; i < Side; ++i) {
        const int h = st.section_height(i);
        const Point pt = sectionPoint(i, h);
        if (h == Hole) {
            disp->drawHLine(pt.x - 2, pt.x + 2, pt.y - 1, kColMuted);
            disp->drawPoint(pt.x, pt.y, kColMuted);
            prev_x = -1;
            continue;
        }
        if (prev_x >= 0 && st.section_joins(i)) {
            disp->drawLine(prev_x, prev_y, pt.x, pt.y, kColCurve[0]);
        } else {
            disp->drawPoint(pt.x, pt.y, kColCurve[0]);
        }
        prev_x = pt.x; prev_y = pt.y;
    }

    double x = 0.0, y = 0.0, z = 0.0;
    int h = Hole;
    if (st.eval_traced(x, y, z, h)) {
        const Point pt = sectionPoint(st.along_y() ? st.row() : st.col(), h);
        disp->drawRect(pt.x - 3, pt.y - 3, 7, 7, kColInk, kColWhite);
        disp->drawPoint(pt.x, pt.y, kColInk);
    }
    drawInfoStrip(disp, st);
    const char *soft[6] = {
        st.along_y() ? "X-Z" : "[X-Z]",
        st.along_y() ? "[Y-Z]" : "Y-Z",
        ui_tr("First", "首点"), ui_tr("Last", "末点"),
        ui_tr("Trace", "追踪"), ui_tr("Back", "返回"),
    };
    disp->drawSoftkeyBar(soft, st.along_y() ? 1 : 0);
}

void drawHelp(PrimeDisplay *disp, const SurfaceState &st) {
    const auto &lbl = flint::pal::keymap::labels();
    const bool zh = ui_is_zh();
    char r6[56], r7[56];
    snprintf(r6, sizeof(r6), zh ? "%s:返回 %s:主页 %s:计算" : "%s:back %s:menu %s:Calc", lbl.on, lbl.home, lbl.apps);
    snprintf(r7, sizeof(r7), zh ? "%s: 2D 截面切片  触控栏:追踪/软键" : "%s: 2D slice  Touch bar: Trace/Softkeys", lbl.plot);
    const char *rows_en[8] = {
        "Orbit: Drag/Arrows  Zoom:+/-  BS:reset",
        "4/6: turn 90 deg  2/8: low/high view",
        "Touch bar: Trace (L/R x, U/D y)",
        "Num: XY +/-1..16; Z auto-scaled",
        "Symb: edit  Templ: demo  Menu: mesh/shade",
        "Type * for x*y. Radians.",
        r6, r7,
    };
    const char *rows_zh[8] = {
        "拖拽/方向键:旋转  +/-:缩放  BS:复位",
        "4/6:水平转90度  2/8:最小/大俯仰",
        "触控栏:追踪顶点 (左右改x 上下改y)",
        "Num:量程 +/-1,2,4,8,16  Z轴自动",
        "Symb:编辑  Templ:演示  Menu:网格/着色",
        "乘法请写 * (如 x*y)，固定弧度制",
        r6, r7,
    };
    for (int i = 0; i < 8; ++i) {
        disp->drawTextClipped(14, kContentY + 14 + i * 22, kW - 28, zh ? 12 : 8, kColText, -1,
                              zh ? rows_zh[i] : rows_en[i]);
    }
    const char *soft[6] = {"", "", "", "", "", ui_tr("Close", "关闭")};
    disp->drawSoftkeyBar(soft, 5);
}

void drawSurface(PrimeDisplay *disp, const SurfaceState &st, bool shifted) {
    drawTopBar(disp, st, shifted);
    disp->fillRect(0, kContentY, kW, kContentH, kColWhite);

    if (st.mesh().busy) {
        disp->drawTextCentered(0, kContentY + 56, kW, 12, kColInk, -1,
                               ui_tr("Building 25 x 25 surface", "正在生成 25x25 曲面"));
        disp->drawProgressBar(40, kContentY + 84, kW - 80, 12, static_cast<uint32_t>(100 * st.mesh().row / Side));
        disp->drawTextCentered(0, kContentY + 114, kW, 8, kColMuted, -1,
                               ui_tr("Esc: cancel", "Esc: 取消"));
        const char *soft[6] = {"", "", "", "", "", ui_tr("Cancel", "取消")};
        disp->drawSoftkeyBar(soft, 5);
    } else if (st.help()) {
        drawHelp(disp, st);
    } else if (st.section()) {
        drawSection(disp, st);
    } else if (st.editing()) {
        drawEdit(disp, st, shifted);
    } else if (st.mesh().ready) {
        disp->setClip(0, kGraphTop, kW - 1, kGraphBottom);
        ScientificPainter painter{disp, st.wire()};
        ::surface::paintMesh(st.mesh(), st.view(), painter, kW, kGraphTop + 4, kGraphBottom - 4);
        if (st.trace()) {
            double x = 0.0, y = 0.0, z = 0.0;
            int h = Hole;
            if (st.eval_traced(x, y, z, h)) {
                Projection proj(st.view(), kW, kGraphTop + 4, kGraphBottom - 4);
                const Point pt = proj.point(st.col(), st.row(), h);
                disp->drawRoundRect(pt.x - 4, pt.y - 4, 9, 9, kColBlack, kColWhite);
                disp->fillRect(pt.x - 1, pt.y - 1, 3, 3, kColBlack);
            }
        }
        disp->resetClip();
        drawInfoStrip(disp, st);
        const char *soft[6] = {
            ui_tr("Edit", "编辑"),
            ui_tr("Demo", "演示"),
            st.wire() ? ui_tr("Shade", "着色") : ui_tr("Mesh", "网格"),
            ui_tr("Range", "量程"),
            shifted ? ui_tr("Slice", "切片") : st.trace() ? ui_tr("Orbit", "旋转") : ui_tr("Trace", "追踪"),
            st.trace() ? ui_tr("Back", "返回") : ui_tr("Home", "主页"),
        };
        disp->drawSoftkeyBar(soft, st.trace() ? 4 : -1);
    }

    if (const char *msg = noticeText(st.notice())) {
        disp->fillRect(0, kSoftY - 18, kW, 18, kColInk);
        disp->drawTextClipped(8, kSoftY - 14, kW - 16, hasNonAscii(msg) ? 12 : 8, kColWhite, -1, msg);
    }
    disp->flush();
}

SurfaceCommand translateEditKey(flint::pal::Key key, bool shifted, flint::input::StickyModifier &mod) {
    using K = flint::pal::Key;
    switch (key) {
    case K::Left:      return SurfaceCommand::simple(SurfaceCmdKind::EditCursorLeft);
    case K::Right:     return SurfaceCommand::simple(SurfaceCmdKind::EditCursorRight);
    case K::Up:        return SurfaceCommand::simple(SurfaceCmdKind::EditCursorHome);
    case K::Down:      return SurfaceCommand::simple(SurfaceCmdKind::EditCursorEnd);
    case K::Backspace: return SurfaceCommand::simple(shifted ? SurfaceCmdKind::EditClear : SurfaceCmdKind::EditBackspace);
    case K::Enter:     return SurfaceCommand::simple(SurfaceCmdKind::EditSubmit);
    case K::Esc:
    case K::On:        return SurfaceCommand::simple(SurfaceCmdKind::EditCancel);
    case K::F1:        return SurfaceCommand::insert("x");
    case K::F2:        return SurfaceCommand::insert("y");
    case K::F3:        return SurfaceCommand::insert(shifted ? "abs(" : "sqrt(");
    case K::F4:        return SurfaceCommand::simple(SurfaceCmdKind::EditClear);
    case K::F5:        return SurfaceCommand::simple(SurfaceCmdKind::EditSubmit);
    case K::F6:        return SurfaceCommand::simple(SurfaceCmdKind::EditCancel);
    case K::Plus:      return SurfaceCommand::insert("+");
    case K::Subtraction: return SurfaceCommand::insert("-");
    case K::Multiplication: return SurfaceCommand::insert("*");
    case K::Division:  return SurfaceCommand::insert("/");
    case K::Eex:       return SurfaceCommand::insert("E");
    case K::Space:     return SurfaceCommand::insert(shifted ? "_" : " ");
    case K::Negative:  return SurfaceCommand::insert(shifted ? "abs(" : "-");
    case K::Xy:        return SurfaceCommand::insert("^");
    case K::X2:        return SurfaceCommand::insert(shifted ? "sqrt(" : "^2");
    case K::LeftBracket: return SurfaceCommand::insert("(");
    case K::RightBracket: return SurfaceCommand::insert(")");
    case K::Dot:       return SurfaceCommand::insert(".");
    case K::Sin:       return SurfaceCommand::insert(shifted ? "asin(" : "sin(");
    case K::Cos:       return SurfaceCommand::insert(shifted ? "acos(" : "cos(");
    case K::Tan:       return SurfaceCommand::insert(shifted ? "atan(" : "tan(");
    case K::Ln:        return SurfaceCommand::insert(shifted ? "exp(" : "ln(");
    case K::Log:       return SurfaceCommand::insert(shifted ? "10^(" : "log10(");
    case K::XtPhiN:    return SurfaceCommand::insert("x");
    case K::Abc:       return SurfaceCommand::insert("y");
    case K::Num3:      return SurfaceCommand::insert(shifted ? "pi" : "3");
    default: {
        if (key >= K::Num0 && key <= K::Num9) {
            static char d[2];
            d[0] = static_cast<char>('0' + (static_cast<int>(key) - static_cast<int>(K::Num0)));
            return SurfaceCommand::insert(d);
        }
        if (mod.alpha() != flint::input::AlphaMode::None) {
            const char ch = flint::pal::keymap::alpha_char(key, false);
            if (ch >= 'a' && ch <= 'z') {
                static char s[2];
                s[0] = ch;
                return SurfaceCommand::insert(s);
            }
        }
        return SurfaceCommand::simple(SurfaceCmdKind::None);
    }
    }
}

}  // namespace

int RunPrimeSurface(flint::prime::PrimeDisplay *disp) {
    if (!disp || !disp->hasBuffer()) return PRIME_SURFACE_HOME;
    void *raw = malloc(sizeof(SurfaceState));
    if (!raw) return PRIME_SURFACE_HOME;

    auto *st = new (raw) SurfaceState();
    st->init();
    flint::input::StickyModifier mod;
    SurfaceExit exit_state = SurfaceExit::Running;
    int last_tx = -1, last_ty = -1, drag_x = 0, drag_y = 0;

    drawSurface(disp, *st, false);

    while (exit_state == SurfaceExit::Running) {
        flint::pal::sysinfo::poll_events();
        if (flint::pal::power::should_quit()) { exit_state = SurfaceExit::Shutdown; break; }
        flint::pal::os::check_ui_suspend_point();

        flint::pal::KeyEvent kev{};
        while (exit_state == SurfaceExit::Running && flint::pal::input::pop_event(kev)) {
            if (!kev.pressed) continue;
            SystemNotifyUserActivity();
            using K = flint::pal::Key;
            if (kev.key == K::Shift) { mod.toggle_primary_shift(); st->clear_dirty(); drawSurface(disp, *st, mod.has_shift()); continue; }
            if (kev.key == K::Alpha) { mod.cycle_alpha(); continue; }
            const bool sh = mod.has_shift();
            if (sh && kev.key == K::On) { exit_state = SurfaceExit::Shutdown; break; }
            if (kev.key == K::Apps || kev.key == K::Cas) { exit_state = SurfaceExit::Calc; break; }

            SurfaceCommand cmd = SurfaceCommand::simple(SurfaceCmdKind::None);
            if (st->editing()) {
                cmd = translateEditKey(kev.key, sh, mod);
                if (sh) mod.consume_shift();
            } else if (st->help()) {
                cmd = SurfaceCommand::simple(SurfaceCmdKind::HelpClose);
            } else {
                switch (kev.key) {
                case K::Left:  cmd = SurfaceCommand::move(st->section() ? SurfaceCmdKind::SectionMove : (st->trace() ? SurfaceCmdKind::TraceMove : SurfaceCmdKind::Orbit), -1, 0); break;
                case K::Right: cmd = SurfaceCommand::move(st->section() ? SurfaceCmdKind::SectionMove : (st->trace() ? SurfaceCmdKind::TraceMove : SurfaceCmdKind::Orbit), 1, 0); break;
                case K::Up:    cmd = SurfaceCommand::move(st->section() ? SurfaceCmdKind::SectionMove : (st->trace() ? SurfaceCmdKind::TraceMove : SurfaceCmdKind::Orbit), 0, -1); break;
                case K::Down:  cmd = SurfaceCommand::move(st->section() ? SurfaceCmdKind::SectionMove : (st->trace() ? SurfaceCmdKind::TraceMove : SurfaceCmdKind::Orbit), 0, 1); break;
                case K::Num4:  cmd = SurfaceCommand::move(SurfaceCmdKind::Orbit, -6, 0); break;
                case K::Num6:  cmd = SurfaceCommand::move(SurfaceCmdKind::Orbit, 6, 0); break;
                case K::Num2:  cmd = SurfaceCommand::move(SurfaceCmdKind::Orbit, 0, -3); break;
                case K::Num8:  cmd = SurfaceCommand::move(SurfaceCmdKind::Orbit, 0, 3); break;
                case K::Plus:  cmd = SurfaceCommand::move(SurfaceCmdKind::Zoom, 0, 0, 1); break;
                case K::Subtraction: cmd = SurfaceCommand::move(SurfaceCmdKind::Zoom, 0, 0, -1); break;
                case K::Backspace: cmd = SurfaceCommand::simple(st->section() ? SurfaceCmdKind::SectionReset : SurfaceCmdKind::ResetView); break;
                case K::Symb:  cmd = SurfaceCommand::simple(SurfaceCmdKind::BeginEdit); break;
                case K::Plot:  cmd = SurfaceCommand::simple(SurfaceCmdKind::ToggleSection); break;
                case K::Num:   cmd = SurfaceCommand::simple(SurfaceCmdKind::CycleRange); break;
                case K::Template: cmd = SurfaceCommand::simple(SurfaceCmdKind::NextDemo); break;
                case K::Menu:  cmd = SurfaceCommand::simple(SurfaceCmdKind::ToggleWire); break;
                case K::Help:
                case K::Math:
                case K::Views: cmd = SurfaceCommand::simple(SurfaceCmdKind::OpenHelp); break;
                case K::F1:    cmd = SurfaceCommand::simple(st->section() ? SurfaceCmdKind::SectionAxisX : SurfaceCmdKind::BeginEdit); break;
                case K::F2:    cmd = SurfaceCommand::simple(st->section() ? SurfaceCmdKind::SectionAxisY : SurfaceCmdKind::NextDemo); break;
                case K::F3:    cmd = SurfaceCommand::simple(st->section() ? SurfaceCmdKind::SectionFirst : SurfaceCmdKind::ToggleWire); break;
                case K::F4:    cmd = SurfaceCommand::simple(st->section() ? SurfaceCmdKind::SectionLast : SurfaceCmdKind::CycleRange); break;
                case K::F5:    cmd = SurfaceCommand::simple(sh ? SurfaceCmdKind::ToggleSection : (st->section() ? SurfaceCmdKind::SectionToTrace : SurfaceCmdKind::ToggleTrace)); break;
                case K::F6:
                case K::Esc:
                case K::On:    cmd = SurfaceCommand::simple(st->section() ? SurfaceCmdKind::ToggleSection : (st->trace() ? SurfaceCmdKind::ToggleTrace : SurfaceCmdKind::ExitHome)); break;
                case K::Home:  cmd = SurfaceCommand::simple(SurfaceCmdKind::ExitHome); break;
                default: break;
                }
                if (sh) mod.consume_shift();
            }
            if (cmd.kind != SurfaceCmdKind::None) {
                exit_state = st->dispatch(cmd).exit;
            }
        }

        flint::pal::TouchEvent tev{};
        while (exit_state == SurfaceExit::Running && flint::pal::touch::pop_event(tev)) {
            SystemNotifyUserActivity();
            if (tev.kind == flint::pal::TouchKind::Down) {
                const int sk = PrimeDisplay::hitTestSoftkey(tev.x, tev.y);
                if (sk >= 0) {
                    if (st->editing()) {
                        const SurfaceCmdKind k[6] = {
                            SurfaceCmdKind::EditInsert, SurfaceCmdKind::EditInsert, SurfaceCmdKind::EditInsert,
                            SurfaceCmdKind::EditClear, SurfaceCmdKind::EditSubmit, SurfaceCmdKind::EditCancel,
                        };
                        const char *t[3] = {"x", "y", mod.has_shift() ? "abs(" : "sqrt("};
                        SurfaceCommand cmd = (sk < 3) ? SurfaceCommand::insert(t[sk]) : SurfaceCommand::simple(k[sk]);
                        exit_state = st->dispatch(cmd).exit;
                    } else if (st->section()) {
                        const SurfaceCmdKind k[6] = {
                            SurfaceCmdKind::SectionAxisX, SurfaceCmdKind::SectionAxisY, SurfaceCmdKind::SectionFirst,
                            SurfaceCmdKind::SectionLast, SurfaceCmdKind::SectionToTrace, SurfaceCmdKind::ToggleSection,
                        };
                        exit_state = st->dispatch(SurfaceCommand::simple(k[sk])).exit;
                    } else {
                        const SurfaceCmdKind k[6] = {
                            SurfaceCmdKind::BeginEdit, SurfaceCmdKind::NextDemo, SurfaceCmdKind::ToggleWire,
                            SurfaceCmdKind::CycleRange, mod.has_shift() ? SurfaceCmdKind::ToggleSection : SurfaceCmdKind::ToggleTrace,
                            st->trace() ? SurfaceCmdKind::ToggleTrace : SurfaceCmdKind::ExitHome,
                        };
                        exit_state = st->dispatch(SurfaceCommand::simple(k[sk])).exit;
                    }
                    last_tx = -1;
                } else {
                    last_tx = tev.x; last_ty = tev.y; drag_x = drag_y = 0;
                }
            } else if (tev.kind == flint::pal::TouchKind::Move && last_tx >= 0 && !st->editing() && !st->section()) {
                drag_x += tev.x - last_tx;
                drag_y += tev.y - last_ty;
                last_tx = tev.x; last_ty = tev.y;
                if (abs(drag_x) >= 16 || abs(drag_y) >= 16) {
                    const int dx = drag_x / 16, dy = drag_y / 16;
                    drag_x -= dx * 16; drag_y -= dy * 16;
                    exit_state = st->dispatch(SurfaceCommand::move(
                        SurfaceCmdKind::Orbit, static_cast<int8_t>(dx), static_cast<int8_t>(dy))).exit;
                }
            } else if (tev.kind == flint::pal::TouchKind::Up) {
                last_tx = -1;
            }
        }

        if (st->mesh().busy) {
            flint::pal::power::ScopedPerfBoost boost(flint::pal::power::PerfHint::Compute);
            st->advance();
        }
        if (st->dirty() != flint::surface::kDirtyNone) {
            st->clear_dirty();
            drawSurface(disp, *st, mod.has_shift());
        }
        if (st->mesh().busy) flint::pal::os::yield_tick();
        else flint::pal::os::sleep_ms(16);
    }

    st->~SurfaceState();
    free(raw);
    return (exit_state == SurfaceExit::Calc) ? PRIME_SURFACE_CALC
         : (exit_state == SurfaceExit::Shutdown) ? PRIME_SURFACE_SHUTDOWN
         : PRIME_SURFACE_HOME;
}
