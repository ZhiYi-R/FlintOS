/**
 * @file Frontends/prime/PrimeSurfaceApp.cpp
 * @brief HP Prime 320x240 RGB565 Paper & Ink 3D surface plotting frontend.
 */
#include "PrimeSurfaceApp.h"
#include "PrimeDisplay.hpp"

#include "CalcDecimal.h"
#include "SurfaceState.hpp"
#include "UI_Language.h"
#include "input/InputHelpers.hpp"
#include "pal/caps.hpp"
#include "pal/input.hpp"
#include "pal/keymap.hpp"
#include "pal/os.hpp"
#include "pal/power.hpp"
#include "pal/sysinfo.hpp"
#include "pal/touch.hpp"
#include "services/RemoteCalc.hpp"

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

constexpr int kGraphTop = kContentY;       // 22
constexpr int kGraphBottom = kSoftY - 19;  // 193
constexpr int kInfoY = kGraphBottom + 1;   // 194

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

char digitFromKey(flint::pal::Key key) noexcept {
    using K = flint::pal::Key;
    switch (key) {
    case K::Num0: return '0';
    case K::Num1: return '1';
    case K::Num2: return '2';
    case K::Num3: return '3';
    case K::Num4: return '4';
    case K::Num5: return '5';
    case K::Num6: return '6';
    case K::Num7: return '7';
    case K::Num8: return '8';
    case K::Num9: return '9';
    default:      return '\0';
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
            rgb565(31, 95, 214),    // lowest valley: cobalt blue
            rgb565(64, 124, 214),
            rgb565(92, 152, 198),
            rgb565(120, 174, 168),
            rgb565(166, 190, 146),  // mid Z: sage
            rgb565(208, 184, 126),  // warm sand
            rgb565(220, 148, 96),   // ochre
            rgb565(218, 108, 72),   // terracotta
            rgb565(217, 74, 43),    // highest peak: vermilion
        };
        int idx = tone - 6;
        if (idx < 0) idx = 0;
        if (idx > 8) idx = 8;
        return kRamp[idx];
    }

    void face(const Point &a, const Point &b, const Point &c, const Point &d,
              int tone, bool edgeX, bool edgeY) {
        const uint16_t fill = wire ? kColPaper : shadeTone(tone);
        fillTri(a, b, c, fill);
        fillTri(a, c, d, fill);
        const uint16_t ec = wire ? kColInk : kColMuted;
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
    constexpr int bottom = kGraphBottom - 14;
    const int x = left + index * (right - left) / (Side - 1);
    const int y = (height == Hole)
                      ? (kGraphTop + 14)
                      : (bottom - (height * (bottom - top) / 255));
    return Point{static_cast<int16_t>(x), static_cast<int16_t>(y)};
}

void drawTopBar(PrimeDisplay *disp, const SurfaceState &st, const flint::input::StickyModifier &mod) {
    disp->fillRect(0, kTopY, kW, kTopH, kColPaper);
    disp->drawHLine(0, kW - 1, kTopY + kTopH - 1, kColBorder);

    disp->drawPill(6, kTopY + 3, 28, 16, kColAccent, -1, kColWhite, 12U, "3D", false);

    int rx = kW - 8;
    const uint32_t sec = flint::pal::power::rtc_get_sec();
    char cbuf[12];
    snprintf(cbuf, sizeof(cbuf), "%02lu:%02lu",
             static_cast<unsigned long>((sec / 3600U) % 24U),
             static_cast<unsigned long>((sec / 60U) % 60U));
    rx -= disp->measureTextPx(cbuf, 12U);
    disp->drawTextRaw(rx, kTopY + 5, 12U, kColInk, -1, cbuf);

    if constexpr (flint::pal::caps().has_battery) {
        const auto batt = flint::pal::power::battery_status();
        const uint32_t pct = batt.external_power ? 100U : batteryPercentFromMv(batt.mv);
        rx -= 8;
        rx -= 18;
        disp->drawBatteryIcon(rx, kTopY + 6, pct, batt.external_power, batt.low_battery);
    }

    rx -= 8;
    const int rad_w = disp->measureTextPx("RAD", 12U);
    rx -= rad_w;
    disp->drawTextRaw(rx, kTopY + 5, 12U, kColMuted, -1, "RAD");

    if (mod.has_alpha()) {
        rx -= 26;
        disp->drawPill(rx, kTopY + 3, 22, 16, kColAccentSoft, kColAccentBorder,
                       kColAccent, 8U, mod.alpha() == flint::input::AlphaMode::Upper ? "AZ" : "az", true);
    }
    if (mod.has_shift()) {
        rx -= 26;
        disp->drawPill(rx, kTopY + 3, 22, 16,
                       config_get_grayscale() ? kColInk : kColShift,
                       -1, kColWhite, 8U, "SH", false);
    }

    const int tx = 40;
    const int max_tw = rx - 6 - tx;
    if (max_tw <= 8) return;
    if (st.help()) {
        disp->drawTextClippedBold(tx, kTopY + 5, max_tw, 12, kColInk,
                                  st.section() ? ui_tr("Slice controls", "截面切片操作")
                                               : ui_tr("Surface controls", "3D 曲面操作"));
    } else if (st.section()) {
        char val[32], title[64];
        const int fixed = st.along_y() ? st.col() : st.row();
        calc_decimal::format(val, Mesh::axis(fixed, st.mesh().span), 4);
        snprintf(title, sizeof(title), "%s %s",
                 st.along_y() ? ui_tr("Y-Z slice x=", "Y-Z 切片 x=")
                              : ui_tr("X-Z slice y=", "X-Z 切片 y="), val);
        disp->drawTextClippedBold(tx, kTopY + 5, max_tw, 12, kColInk, title);
    } else if (st.editing()) {
        disp->drawTextClippedBold(tx, kTopY + 5, max_tw, 12, kColInk,
                                  ui_tr("Edit surface", "编辑 3D 曲面"));
    } else if (st.mesh().busy) {
        char title[80];
        snprintf(title, sizeof(title), "z = %s", st.mesh().next.text);
        disp->drawTextClipped(tx, kTopY + 5, max_tw, 12, kColInk, -1, title);
    } else {
        char title[80];
        snprintf(title, sizeof(title), "z = %s", st.mesh().shown.text);
        disp->drawTextClipped(tx, kTopY + 5, max_tw, 12, kColInk, -1, title);
    }
}

void drawInfoStrip(PrimeDisplay *disp, const SurfaceState &st) {
    disp->fillRect(0, kInfoY, kW, kSoftY - kInfoY, kColPaper);
    disp->drawHLine(0, kW - 1, kInfoY - 1, kColBorder);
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
        disp->drawTextClipped(8, kInfoY + 3, kW - 16, 12, kColInk, -1, buf);
    } else {
        const Camera &view = st.view();
        char angle[32];
        snprintf(angle, sizeof(angle), "A%d E%d %d%%",
                 view.azimuth * 15, view.elevation * 15, view.zoom * 25);
        disp->drawTextRaw(8, kInfoY + 3, 12, kColInk, -1, angle);
        disp->drawTextRight(kW - 8, kInfoY + 3, 12, kColMuted, -1, st.limits());
    }
}

void drawEdit(PrimeDisplay *disp, const SurfaceState &st, bool shifted, int pressed_sk) {
    const auto &lbl = flint::pal::keymap::labels();
    disp->drawTextBold(12, kContentY + 26, 12, kColInk, "z =");
    const int bx = 42, by = kContentY + 18, bw = kW - 54, bh = 28;
    const bool replace = st.replace();
    disp->drawRoundRectThick(bx, by, bw, bh, 4, kColAccent, replace ? kColAccentSoft : kColWhite);
    disp->drawTextClipped(bx + 8, by + 8, bw - 16, 12, replace ? kColAccentDark : kColInk, -1, st.draft());
    if (!replace) {
        const int cx = bx + 8 + st.caret() * 6;
        if (cx < bx + bw - 6) {
            disp->drawVLine(cx, by + 5, by + bh - 6, kColAccent);
            disp->drawVLine(cx + 1, by + 5, by + bh - 6, kColAccent);
        }
    }

    disp->drawRoundRectR(12, kContentY + 58, kW - 24, 114, 4, kColBorder, kColWhite);
    disp->drawTextClipped(22, kContentY + 70, kW - 44, 12, kColText, -1,
                          replace ? ui_tr("Type to replace; L/R to edit", "输入即替换；按左右键进入微调")
                                  : ui_tr("Arrows: move | Up/Dn: ends", "左右:移动光标 | 上下:跳至首尾"));
    disp->drawTextClipped(22, kContentY + 94, kW - 44, 12, kColMuted, -1,
                          ui_tr("Ex: x*y, x^2, sin(x), sqrt(x+y)", "示例: x*y, x^2, sin(x), sqrt(x+y)"));
    char hint1[64], hint2[64];
    snprintf(hint1, sizeof(hint1), "%s: exp | SH++/-: abs | %s: pi", lbl.exp_combo, lbl.pi_key);
    snprintf(hint2, sizeof(hint2),
             ui_is_zh() ? "弧度制 | %s: 绘图 | %s: 返回" : "Radians | %s: plot | %s: back",
             lbl.enter, lbl.on);
    disp->drawTextClipped(22, kContentY + 118, kW - 44, 8, kColMuted, -1, hint1);
    disp->drawTextClipped(22, kContentY + 140, kW - 44, 12, kColMuted, -1, hint2);

    const char *soft[6] = {"x", "y", shifted ? "abs" : "sqrt",
                           ui_tr("Clear", "清空"), ui_tr("Draw", "绘图"), ui_tr("Back", "返回")};
    disp->drawSoftkeyBar(soft, 4, false, pressed_sk, -1);
}

void drawSection(PrimeDisplay *disp, const SurfaceState &st, int pressed_sk) {
    disp->drawRoundRectR(16, kGraphTop + 8, kW - 32, kGraphBottom - kGraphTop - 16, 4,
                         kColBorder, kColWhite);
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
            disp->drawLineThick(prev_x, prev_y, pt.x, pt.y, kColCurve[0]);
        } else {
            disp->drawPoint(pt.x, pt.y, kColCurve[0]);
            disp->drawPoint(pt.x, pt.y + 1, kColCurve[0]);
        }
        prev_x = pt.x; prev_y = pt.y;
    }

    double x = 0.0, y = 0.0, z = 0.0;
    int h = Hole;
    if (st.eval_traced(x, y, z, h)) {
        const Point pt = sectionPoint(st.along_y() ? st.row() : st.col(), h);
        disp->drawRoundRectR(pt.x - 4, pt.y - 4, 9, 9, 2, kColWhite, kColWhite);
        disp->drawRoundRectR(pt.x - 3, pt.y - 3, 7, 7, 2, kColAccent, kColWhite);
        disp->fillRect(pt.x - 1, pt.y - 1, 3, 3, kColAccent);
    }
    drawInfoStrip(disp, st);
    const char *soft[6] = {
        "X-Z", "Y-Z",
        ui_tr("First", "首点"), ui_tr("Last", "末点"),
        ui_tr("Trace", "追踪"), ui_tr("Back", "返回"),
    };
    disp->drawSoftkeyBar(soft, st.along_y() ? 1 : 0, false, pressed_sk, -1);
}

void drawHelp(PrimeDisplay *disp, int pressed_sk) {
    const auto &lbl = flint::pal::keymap::labels();
    const bool zh = ui_is_zh();
    char r6[64], r7[64];
    snprintf(r6, sizeof(r6), zh ? "%s:返回  %s:主页  %s:计算" : "%s:back  %s:menu  %s:Calc",
             lbl.on, lbl.home, lbl.apps);
    snprintf(r7, sizeof(r7), zh ? "%s: 2D 截面切片  底部栏: 追踪/软键" : "%s: 2D slice  Bar: Trace/Softkeys",
             lbl.plot);
    const char *rows_en[8] = {
        "Orbit: Drag/Arrows  Zoom:+/-  BS:reset",
        "4/6: turn 90 deg  2/8: low/high view",
        "Bar: Trace (L/R x, U/D y)",
        "Num: XY +/-1..16; Z auto-scaled",
        "Symb: edit  Templ: demo  Menu: mesh/shade",
        "Type * for x*y. Radians.",
        r6, r7,
    };
    const char *rows_zh[8] = {
        "拖拽/方向键:旋转  +/-:缩放  BS:复位",
        "4/6:水平转90度  2/8:最小/大俯仰",
        "底部栏:追踪顶点 (左右改x 上下改y)",
        "Num:量程 +/-1,2,4,8,16  Z轴自动",
        "Symb:编辑  Templ:演示  Menu:网格/着色",
        "乘法请写 * (如 x*y)，固定弧度制",
        r6, r7,
    };
    disp->drawRoundRectR(10, kContentY + 6, kW - 20, kContentH - 12, 4, kColBorderStrong, kColWhite);
    for (int i = 0; i < 8; ++i) {
        disp->drawTextClipped(18, kContentY + 14 + i * 21, kW - 36, zh ? 12 : 8, kColText, -1,
                              zh ? rows_zh[i] : rows_en[i]);
    }
    const char *soft[6] = {"", "", "", "", "", ui_tr("Close", "关闭")};
    disp->drawSoftkeyBar(soft, -1, false, pressed_sk, -1);
}

void drawSurface(PrimeDisplay *disp, const SurfaceState &st, const flint::input::StickyModifier &mod, int pressed_sk) {
    const bool shifted = mod.has_shift();
    drawTopBar(disp, st, mod);
    disp->fillRect(0, kContentY, kW, kContentH, kColPaper);

    if (st.mesh().busy) {
        const int cw = 256, ch = 104;
        const int cx = (kW - cw) / 2;
        const int cy = kContentY + (kContentH - ch) / 2;
        disp->drawRoundRectR(cx, cy, cw, ch, 4, kColBorderStrong, kColWhite);
        disp->fillRect(cx + 3, cy + 1, cw - 6, 2, kColAccent);
        disp->drawTextCenteredBold(cx + 12, cy + 20, cw - 24, 12, kColInk,
                                   ui_tr("Building 25 x 25 surface", "正在生成 25x25 曲面"));
        disp->drawProgressBar(cx + 24, cy + 48, cw - 48, 12,
                              static_cast<uint32_t>(100 * st.mesh().row / Side));
        disp->drawTextCentered(cx + 12, cy + 74, cw - 24, 12, kColMuted, -1,
                               ui_tr("Esc to cancel", "按 Esc 取消"));
        const char *soft[6] = {"", "", "", "", "", ui_tr("Cancel", "取消")};
        disp->drawSoftkeyBar(soft, -1, false, pressed_sk, -1);
    } else if (st.help()) {
        drawHelp(disp, pressed_sk);
    } else if (st.section()) {
        drawSection(disp, st, pressed_sk);
    } else if (st.editing()) {
        drawEdit(disp, st, shifted, pressed_sk);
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
                disp->drawRoundRectR(pt.x - 5, pt.y - 5, 11, 11, 2, kColWhite, kColWhite);
                disp->drawRoundRectR(pt.x - 4, pt.y - 4, 9, 9, 2, kColAccent, kColWhite);
                disp->fillRect(pt.x - 1, pt.y - 1, 3, 3, kColAccent);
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
        disp->drawSoftkeyBar(soft, st.trace() ? 4 : -1, false, pressed_sk, -1);
    }

    if (const char *msg = noticeText(st.notice())) {
        disp->drawToast(msg);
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
    case K::LeftBracket: return SurfaceCommand::insert(shifted ? ")" : "(");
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
        const char digit = digitFromKey(key);
        if (digit != '\0') {
            static char d[2];
            d[0] = digit;
            d[1] = '\0';
            return SurfaceCommand::insert(d);
        }
        if (mod.alpha() != flint::input::AlphaMode::None) {
            const char ch = flint::pal::keymap::alpha_char(key, false);
            if (ch >= 'a' && ch <= 'z') {
                static char s[2];
                s[0] = ch;
                s[1] = '\0';
                return SurfaceCommand::insert(s);
            }
        }
        return SurfaceCommand::simple(SurfaceCmdKind::None);
    }
    }
}

SurfaceExit dispatchSurfaceSoftkey(SurfaceState &st, int sk, bool shifted) {
    if (st.mesh().busy) {
        if (sk == 5) return st.dispatch(SurfaceCommand::simple(SurfaceCmdKind::Cancel)).exit;
        return SurfaceExit::Running;
    }
    if (st.help()) {
        if (sk == 5) return st.dispatch(SurfaceCommand::simple(SurfaceCmdKind::HelpClose)).exit;
        return SurfaceExit::Running;
    }
    if (st.editing()) {
        const SurfaceCmdKind k[6] = {
            SurfaceCmdKind::EditInsert, SurfaceCmdKind::EditInsert, SurfaceCmdKind::EditInsert,
            SurfaceCmdKind::EditClear, SurfaceCmdKind::EditSubmit, SurfaceCmdKind::EditCancel,
        };
        const char *t[3] = {"x", "y", shifted ? "abs(" : "sqrt("};
        SurfaceCommand cmd = (sk < 3) ? SurfaceCommand::insert(t[sk]) : SurfaceCommand::simple(k[sk]);
        return st.dispatch(cmd).exit;
    }
    if (st.section()) {
        const SurfaceCmdKind k[6] = {
            SurfaceCmdKind::SectionAxisX, SurfaceCmdKind::SectionAxisY, SurfaceCmdKind::SectionFirst,
            SurfaceCmdKind::SectionLast, SurfaceCmdKind::SectionToTrace, SurfaceCmdKind::ToggleSection,
        };
        return st.dispatch(SurfaceCommand::simple(k[sk])).exit;
    }
    const SurfaceCmdKind k[6] = {
        SurfaceCmdKind::BeginEdit, SurfaceCmdKind::NextDemo, SurfaceCmdKind::ToggleWire,
        SurfaceCmdKind::CycleRange, shifted ? SurfaceCmdKind::ToggleSection : SurfaceCmdKind::ToggleTrace,
        st.trace() ? SurfaceCmdKind::ToggleTrace : SurfaceCmdKind::ExitHome,
    };
    return st.dispatch(SurfaceCommand::simple(k[sk])).exit;
}

}  // namespace

int RunPrimeSurface(flint::prime::PrimeDisplay *disp) {
    if (!disp || !disp->hasBuffer()) return PRIME_SURFACE_HOME;
    void *raw = malloc(sizeof(SurfaceState));
    if (!raw) return PRIME_SURFACE_HOME;

    auto *st = new (raw) SurfaceState();
    st->init();
    flint::input::StickyModifier mod;
    TouchTracker touch;
    SurfaceExit exit_state = SurfaceExit::Running;
    int drag_x = 0, drag_y = 0;
    bool needs_redraw = true;

    while (exit_state == SurfaceExit::Running) {
        if (needs_redraw) {
            st->clear_dirty();
            drawSurface(disp, *st, mod, touch.pressed_softkey);
            needs_redraw = false;
        }

        flint::pal::sysinfo::poll_events();
        if (flint::pal::power::should_quit()) { exit_state = SurfaceExit::Shutdown; break; }
        flint::pal::os::check_ui_suspend_point();
        if (flint::services::remote_calc::has_pending()) { exit_state = SurfaceExit::Calc; break; }

        flint::pal::KeyEvent kev{};
        while (exit_state == SurfaceExit::Running && flint::pal::input::pop_event(kev)) {
            if (!kev.pressed) continue;
            SystemNotifyUserActivity();
            using K = flint::pal::Key;
            if (kev.key == K::Shift) { mod.toggle_primary_shift(); needs_redraw = true; continue; }
            if (kev.key == K::Alpha) { mod.cycle_alpha(); needs_redraw = true; continue; }
            const bool sh = mod.has_shift();
            if (sh && kev.key == K::On) { exit_state = SurfaceExit::Shutdown; break; }
            if (kev.key == K::Apps || kev.key == K::Cas) { exit_state = SurfaceExit::Calc; break; }

            SurfaceCommand cmd = SurfaceCommand::simple(SurfaceCmdKind::None);
            if (st->mesh().busy) {
                if (kev.key == K::F6 || kev.key == K::Esc || kev.key == K::On) {
                    cmd = SurfaceCommand::simple(SurfaceCmdKind::Cancel);
                } else if (kev.key == K::Home) {
                    cmd = SurfaceCommand::simple(SurfaceCmdKind::ExitHome);
                }
                if (sh) mod.consume_shift();
            } else if (st->editing()) {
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
                needs_redraw = true;
            }
        }

        flint::pal::TouchEvent tev{};
        while (exit_state == SurfaceExit::Running && flint::pal::touch::pop_event(tev)) {
            SystemNotifyUserActivity();
            if (tev.kind == flint::pal::TouchKind::Down) {
                touch.reset();
                touch.active = true;
                touch.start_x = touch.last_x = tev.x;
                touch.start_y = touch.last_y = tev.y;
                const int sk = PrimeDisplay::hitTestSoftkey(tev.x, tev.y);
                if (sk >= 0) {
                    touch.pressed_softkey = sk;
                    needs_redraw = true;
                } else {
                    drag_x = drag_y = 0;
                }
            } else if (tev.kind == flint::pal::TouchKind::Move && touch.active) {
                const int dx = tev.x - touch.last_x;
                const int dy = tev.y - touch.last_y;
                touch.last_x = tev.x;
                touch.last_y = tev.y;
                if (touch.pressed_softkey >= 0) {
                    if (abs(tev.x - touch.start_x) > 8 || abs(tev.y - touch.start_y) > 8 ||
                        PrimeDisplay::hitTestSoftkey(tev.x, tev.y) != touch.pressed_softkey) {
                        touch.pressed_softkey = -1;
                        touch.dragging = true;
                        needs_redraw = true;
                    }
                } else if (!st->editing() && !st->section() && !st->help() && !st->mesh().busy &&
                           touch.start_y >= kGraphTop && touch.start_y <= kGraphBottom) {
                    drag_x += dx;
                    drag_y += dy;
                    if (abs(drag_x) >= 14 || abs(drag_y) >= 14) {
                        const int ox = drag_x / 14;
                        const int oy = drag_y / 14;
                        drag_x -= ox * 14;
                        drag_y -= oy * 14;
                        exit_state = st->dispatch(SurfaceCommand::move(
                            SurfaceCmdKind::Orbit, static_cast<int8_t>(ox), static_cast<int8_t>(oy))).exit;
                        needs_redraw = true;
                    }
                }
            } else if (tev.kind == flint::pal::TouchKind::Up) {
                const int was_sk = touch.pressed_softkey;
                const bool was_drag = touch.dragging;
                touch.reset();
                if (was_sk >= 0) {
                    needs_redraw = true;
                    if (!was_drag && PrimeDisplay::hitTestSoftkey(tev.x, tev.y) == was_sk) {
                        const bool sh = mod.has_shift();
                        exit_state = dispatchSurfaceSoftkey(*st, was_sk, sh);
                        if (sh) mod.consume_shift();
                    }
                }
            }
        }

        if (st->mesh().busy) {
            flint::pal::power::ScopedPerfBoost boost(flint::pal::power::PerfHint::Compute);
            st->advance();
        }
        if (st->dirty() != flint::surface::kDirtyNone) {
            needs_redraw = true;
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
