/**
 * @file Frontends/prime/PrimeRefApp.cpp
 * @brief HP Prime 320x240 RGB565 Paper & Ink touch frontend for standalone Ref App.
 */

#include "PrimeRefApp.h"
#include "CalcEE.h"
#include "RefState.hpp"
#include "UI_Language.h"
#include "input/InputHelpers.hpp"
#include "pal/input.hpp"
#include "pal/os.hpp"
#include "pal/power.hpp"
#include "pal/sysinfo.hpp"
#include "pal/touch.hpp"
#include "services/AppHandoff.hpp"
#include "services/RemoteCalc.hpp"
#include "ui/KeyText.hpp"

#include <new>
#include <stdio.h>

extern "C" void SystemNotifyUserActivity(void);
extern "C" bool SystemCheckAutoPowerOff(void);

namespace {

using namespace flint::ref;
using namespace flint::prime;

struct TabPill { int x = 0, w = 0; };
static TabPill g_tabs[4]{};

void drawTopBar(PrimeDisplay *d, const RefState &st, const flint::input::StickyModifier &mod) noexcept {
    d->fillRect(0, kTopY, kW, kTopH, kColPaper);
    d->drawHLine(0, kW - 1, kTopY + kTopH - 1, kColBorder);
    d->drawPill(6, kTopY + 3, 34, 16, kColAccent, -1, kColWhite, 12U, "REF", true);
    int tx = 44;
    for (int i = 0; i < 4; ++i) {
        const auto t = static_cast<RefTab>(i);
        const char *lbl = RefState::tab_label(t, st.chinese);
        const int lw = d->measureTextPx(lbl, 12U) + 10;
        g_tabs[i] = {tx, lw};
        const bool cur = (st.tab == t);
        d->drawPill(tx, kTopY + 3, lw, 16, cur ? kColAccentSoft : kColPaper,
                    cur ? kColAccentBorder : -1, cur ? kColAccent : kColMuted, 12U, lbl, cur);
        tx += lw + 3;
    }
    if (mod.has_shift()) d->drawPill(kW - 28, kTopY + 3, 22, 16, kColShift, -1, kColWhite, 8U, "SH", false);
}

template <size_t N, size_t Cap>
void drawFormRows(PrimeDisplay *d, const flint::ui::FormState<N, Cap> &form,
                  const char *const *labels, int y0, int max_rows, int lbl_w) noexcept {
    constexpr int row_h = 25;
    const int val_x = lbl_w + 10;
    const int val_w = kW - val_x - 8;
    for (int r = 0; r < max_rows; ++r) {
        const uint8_t idx = static_cast<uint8_t>(form.scroll + r);
        if (idx >= form.count) break;
        const int y = y0 + r * row_h;
        const bool foc = (idx == form.focus);
        d->drawTextClipped(8, y + 6, lbl_w, 12U, foc ? kColAccent : kColText, -1, labels[idx]);
        d->drawRoundRectR(val_x, y + 1, val_w, row_h - 4, 4,
                          foc ? kColAccent : kColBorderStrong, foc ? kColWhite : kColSurface);
        const char *txt = form.field(idx);
        const int vis_c = (val_w - 14) / 6;
        int off = (foc && form.cursor > vis_c) ? (form.cursor - vis_c) : 0;
        d->setClip(val_x + 5, y + 3, val_x + val_w - 6, y + row_h - 4);
        d->drawTextClipped(val_x + 6, y + 6, val_w - 12, 12U, kColInk, -1, txt + off);
        if (foc) {
            const int cx = val_x + 6 + (static_cast<int>(form.cursor) - off) * 6;
            if (cx >= val_x + 5 && cx <= val_x + val_w - 6) d->drawVLine(cx, y + 4, y + row_h - 6, kColAccent);
        }
        d->resetClip();
    }
}

void drawBase(PrimeDisplay *d, RefState &st, int pressed_sk) noexcept {
    const bool zh = st.chinese;
    char hdr[56];
    snprintf(hdr, sizeof(hdr), "Base & Bit Ops   [%s]   Op: %s",
             RefState::width_label(st.b_width), RefState::bitop_label(st.b_op));
    d->drawTextClippedBold(8, kContentY + 5, kW - 16, 12U, kColAccent, hdr);
    const char *labels[2] = {"A", "B"};
    drawFormRows(d, st.b_form, labels, kContentY + 24, 2, 24);

    const int ry = kContentY + 80;
    d->drawRoundRectR(8, ry, kW - 16, kSoftY - ry - 6, 6, kColAccentBorder, kColWhite);
    if (st.b_valid) {
        char l1[72], l2[72], l3[72], bin[48];
        if (width_signed(st.b_width)) {
            snprintf(l1, sizeof(l1), "DEC = %lld   (Unsigned: %llu)",
                     static_cast<long long>(st.b_res_s), static_cast<unsigned long long>(st.b_res_u));
        } else {
            snprintf(l1, sizeof(l1), "DEC = %llu   (Signed: %lld)",
                     static_cast<unsigned long long>(st.b_res_u), static_cast<long long>(st.b_res_s));
        }
        snprintf(l2, sizeof(l2), "HEX = 0x%llX     OCT = 0o%llo",
                 static_cast<unsigned long long>(st.b_res_u), static_cast<unsigned long long>(st.b_res_u));
        format_grouped_bin(st.b_res_u, width_bits(st.b_width), bin, sizeof(bin));
        snprintf(l3, sizeof(l3), "BIN = %s", bin);
        d->drawTextClipped(14, ry + 10, kW - 28, 12U, kColInk, -1, l1);
        d->drawTextClipped(14, ry + 30, kW - 28, 12U, kColText, -1, l2);
        d->drawTextClipped(14, ry + 50, kW - 28, 8U, kColMuted, -1, l3);
    } else {
        d->drawTextClipped(14, ry + 14, kW - 28, 12U, kColMuted, -1, "Syntax: 255, 0xFF, 0b1010, 0o377");
    }
    const char *sk[6] = {RefState::width_label(st.b_width), RefState::bitop_label(st.b_op),
                         "0x", zh ? "清空" : "Clr", "->Calc", zh ? "主页" : "Home"};
    d->drawSoftkeyBar(sk, -1, false, pressed_sk);
}

void drawIeee(PrimeDisplay *d, RefState &st, int pressed_sk) noexcept {
    const bool zh = st.chinese;
    if (!st.i_uart_mode) {
        d->drawTextClippedBold(8, kContentY + 5, kW - 16, 12U, kColAccent, "IEEE-754 Single Precision (Float32 / 0xHex)");
        const char *lbl[1] = {"Value"};
        drawFormRows(d, st.i_fp_form, lbl, kContentY + 26, 1, 46);
        const int ry = kContentY + 60;
        d->drawRoundRectR(8, ry, kW - 16, kSoftY - ry - 6, 6, kColAccentBorder, kColWhite);
        if (st.i_fp_valid) {
            const Ieee32Info &f = st.i_fp_info;
            char l1[72], l2[72], l3[72];
            snprintf(l1, sizeof(l1), "HEX = 0x%08lX     Class: %s", static_cast<unsigned long>(f.bits), f.cls);
            snprintf(l2, sizeof(l2), "Float = %.9g", static_cast<double>(f.val));
            snprintf(l3, sizeof(l3), "Sign=%u   Exp=%u (%+d)   Mant=0x%06lX",
                     static_cast<unsigned>(f.sign), static_cast<unsigned>(f.exp_raw),
                     f.exp_unbiased, static_cast<unsigned long>(f.mant));
            d->drawTextClipped(14, ry + 12, kW - 28, 12U, kColInk, -1, l1);
            d->drawTextClipped(14, ry + 34, kW - 28, 12U, kColText, -1, l2);
            d->drawTextClipped(14, ry + 56, kW - 28, 12U, kColMuted, -1, l3);
        }
        const char *sk[6] = {"UART", "0x", "", zh ? "清空" : "Clr", "->Calc", zh ? "主页" : "Home"};
        d->drawSoftkeyBar(sk, -1, false, pressed_sk);
        return;
    }

    d->drawTextClippedBold(8, kContentY + 5, kW - 16, 12U, kColAccent, "UART / Timer Clock Divider Calculator");
    const char *lbl[3] = {"F_clk", "Target", "Ovs"};
    drawFormRows(d, st.i_uart_form, lbl, kContentY + 24, 3, 52);
    const int ry = kContentY + 106;
    d->drawRoundRectR(8, ry, kW - 16, kSoftY - ry - 6, 6, kColAccentBorder, kColWhite);
    if (st.i_uart_valid) {
        char l1[72], l2[72];
        snprintf(l1, sizeof(l1), "DIV = %lu (0x%lX)    Error = %+.4f%%",
                 static_cast<unsigned long>(st.i_uart_div),
                 static_cast<unsigned long>(st.i_uart_div), st.i_uart_err_pct);
        snprintf(l2, sizeof(l2), "Actual Freq/Baud = %.7g", st.i_uart_actual);
        d->drawTextClipped(14, ry + 10, kW - 28, 12U, kColInk, -1, l1);
        d->drawTextClipped(14, ry + 32, kW - 28, 12U, kColText, -1, l2);
    }
    const char *sk[6] = {"FP32", "", "", zh ? "清空" : "Clr", "->Calc", zh ? "主页" : "Home"};
    d->drawSoftkeyBar(sk, -1, false, pressed_sk);
}

void drawDbUnit(PrimeDisplay *d, RefState &st, int pressed_sk) noexcept {
    const bool zh = st.chinese;
    d->drawTextClippedBold(8, kContentY + 5, kW - 16, 12U, kColAccent, RefState::db_tool_label(st.u_tool, zh));
    const char *labels[2]{};
    if (st.u_tool == DbTool::RfPower)     { labels[0] = "dBm";  labels[1] = "Z0 (Ohm)"; }
    else if (st.u_tool == DbTool::Wave)   { labels[0] = "Freq"; labels[1] = "eps_r"; }
    else if (st.u_tool == DbTool::DbGain) { labels[0] = "Lin";  labels[1] = "dB"; }
    else                                  { labels[0] = "DegC"; labels[1] = "Angle"; }
    drawFormRows(d, st.u_form, labels, kContentY + 24, 2, 62);

    const int ry = kContentY + 80;
    d->drawRoundRectR(8, ry, kW - 16, kSoftY - ry - 6, 6, kColAccentBorder, kColWhite);
    char l1[72]{}, l2[72]{}, l3[72]{};
    if (st.u_valid) {
        if (st.u_tool == DbTool::RfPower) {
            char ps[20], vs[20], vp[20];
            calcEeFormatEngScalar(st.u_v0, ps, sizeof(ps));
            calcEeFormatEngScalar(st.u_v1, vs, sizeof(vs));
            calcEeFormatEngScalar(st.u_v2, vp, sizeof(vp));
            snprintf(l1, sizeof(l1), "Power = %sW     Vrms = %sV", ps, vs);
            snprintf(l2, sizeof(l2), "Vpp = %sV     Level = %.2f dBuV", vp, st.u_v3);
        } else if (st.u_tool == DbTool::Wave) {
            char l0[20], l2s[20], l4s[20];
            calcEeFormatEngScalar(st.u_v0, l0, sizeof(l0));
            calcEeFormatEngScalar(st.u_v1, l2s, sizeof(l2s));
            calcEeFormatEngScalar(st.u_v2, l4s, sizeof(l4s));
            snprintf(l1, sizeof(l1), "lambda = %sm     lam/2 = %sm", l0, l2s);
            snprintf(l2, sizeof(l2), "lam/4 = %sm", l4s);
            snprintf(l3, sizeof(l3), "Phase velocity vp = %.5g m/s", st.u_v3);
        } else if (st.u_tool == DbTool::DbGain) {
            snprintf(l1, sizeof(l1), "20*log10(A) = %.4f dB    10*log10(P) = %.4f dB", st.u_v0, st.u_v1);
            snprintf(l2, sizeof(l2), "10^(dB/20) = %.6g     10^(dB/10) = %.6g", st.u_v2, st.u_v3);
        } else {
            snprintf(l1, sizeof(l1), "Kelvin = %.5g K     Fahrenheit = %.5g F", st.u_v0, st.u_v1);
            snprintf(l2, sizeof(l2), "deg->rad = %.6g     rad->deg = %.6g", st.u_v2, st.u_v3);
        }
    }
    d->drawTextClipped(14, ry + 10, kW - 28, 12U, kColInk, -1, l1);
    if (l2[0]) d->drawTextClipped(14, ry + 32, kW - 28, 12U, kColText, -1, l2);
    if (l3[0]) d->drawTextClipped(14, ry + 54, kW - 28, 12U, kColMuted, -1, l3);

    const char *sk[6] = {zh ? "工具" : "Tool", "", "", zh ? "清空" : "Clr", "->Calc", zh ? "主页" : "Home"};
    d->drawSoftkeyBar(sk, 0, false, pressed_sk);
}

void drawConsts(PrimeDisplay *d, RefState &st, int pressed_sk) noexcept {
    const bool zh = st.chinese;
    const int n = ee_const_count();
    constexpr int row_h = 22;
    const int vis = (kContentH - 8) / row_h;
    if (st.c_sel < st.c_scroll) st.c_scroll = st.c_sel;
    if (st.c_sel >= st.c_scroll + vis) st.c_scroll = st.c_sel - vis + 1;
    char right[40];
    for (int r = 0; r < vis; ++r) {
        const int idx = st.c_scroll + r;
        if (idx >= n) break;
        const EeConstEntry &e = kEeConsts[idx];
        const int y = kContentY + 4 + r * row_h;
        const bool sel = (idx == st.c_sel);
        d->drawRoundRectR(8, y, kW - 16, row_h - 2, 4,
                          sel ? kColAccentBorder : kColPaper,
                          sel ? kColAccentSoft : ((r & 1) ? kColAltRow : kColWhite));
        d->drawTextClipped(14, y + 4, 130, 12U, sel ? kColAccent : kColInk, -1,
                           zh ? e.name_zh : e.name_en);
        snprintf(right, sizeof(right), "%s %s", e.val_str, e.unit);
        d->drawTextRight(kW - 14, y + 6, 8U, sel ? kColAccent : kColMuted, -1, right);
    }
    const char *sk[6] = {"", "", "", "", "->Calc", zh ? "主页" : "Home"};
    d->drawSoftkeyBar(sk, 4, false, pressed_sk);
}

void renderPrimeRef(PrimeDisplay *d, RefState &st,
                    const flint::input::StickyModifier &mod, int pressed_sk) noexcept {
    d->clear(kColPaper);
    drawTopBar(d, st, mod);
    switch (st.tab) {
    case RefTab::Base:   drawBase(d, st, pressed_sk);   break;
    case RefTab::Ieee:   drawIeee(d, st, pressed_sk);   break;
    case RefTab::DbUnit: drawDbUnit(d, st, pressed_sk); break;
    case RefTab::Const:  drawConsts(d, st, pressed_sk); break;
    default: break;
    }
    d->flush();
}

template <size_t N, size_t Cap>
bool handleFormKey(flint::ui::FormState<N, Cap> &form, flint::pal::Key key,
                   flint::input::StickyModifier &mod, uint8_t vis_rows, bool &edited) noexcept {
    using K = flint::pal::Key;
    edited = false;
    switch (key) {
    case K::Up:        return form.focus_up(vis_rows);
    case K::Down:      return form.focus_down(vis_rows);
    case K::Left:      return form.cursor_left();
    case K::Right:     return form.cursor_right();
    case K::Backspace: edited = form.backspace(); return true;
    default: break;
    }
    char scratch[4]{};
    bool csh = false;
    const char *txt = flint::ui::key_to_form_text(key, mod, scratch, &csh);
    if (txt) { edited = form.insert(txt); if (csh) mod.consume_shift(); return true; }
    return false;
}

void dispatchKey(RefState &st, flint::pal::Key key, flint::input::StickyModifier &mod) noexcept {
    using K = flint::pal::Key;
    if (key == K::Shift) { mod.toggle_primary_shift(); st.dirty = true; return; }
    if (key == K::Alpha) { mod.cycle_alpha(); st.dirty = true; return; }
    const bool sh = mod.has_shift();
    if (sh && key == K::On) { st.exit_state = RefExit::Shutdown; return; }
    if (key == K::Home) { st.exit_state = RefExit::Home; return; }
    if (key == K::Views) { st.open_tab(static_cast<RefTab>((static_cast<uint8_t>(st.tab) + 1U) % 4U)); return; }
    if (sh && (key == K::F1 || key == K::F2 || key == K::F3 || key == K::F4)) {
        const uint8_t idx = (key == K::F1) ? 0U : (key == K::F2) ? 1U : (key == K::F3) ? 2U : 3U;
        mod.consume_shift();
        st.open_tab(static_cast<RefTab>(idx));
        return;
    }

    if (st.tab == RefTab::Base) {
        if (key == K::F1) { st.b_width = static_cast<BitWidth>((static_cast<uint8_t>(st.b_width) + 1U) % static_cast<uint8_t>(BitWidth::Count)); st.base_recompute(); st.dirty = true; return; }
        if (key == K::F2) { st.b_op = static_cast<BitOp>((static_cast<uint8_t>(st.b_op) + 1U) % static_cast<uint8_t>(BitOp::Count)); st.base_recompute(); st.dirty = true; return; }
        if (key == K::F3) { st.b_form.insert("0x"); st.base_recompute(); st.dirty = true; return; }
        if (key == K::F4) { st.b_form.clear_active(); st.base_recompute(); st.dirty = true; return; }
        if (key == K::F5) { (void)st.base_send_to_calc(); return; }
        if (key == K::F6 || key == K::On || key == K::Esc) { st.exit_state = RefExit::Home; return; }
        bool edited = false;
        if (handleFormKey(st.b_form, key, mod, 2U, edited)) { if (edited) st.base_recompute(); st.dirty = true; }
        return;
    }

    if (st.tab == RefTab::Ieee) {
        if (key == K::F1) { st.i_uart_mode = !st.i_uart_mode; st.ieee_recompute(); st.dirty = true; return; }
        if (key == K::F2 && !st.i_uart_mode) { st.i_fp_form.insert("0x"); st.ieee_recompute(); st.dirty = true; return; }
        if (key == K::F4) {
            if (!st.i_uart_mode) st.i_fp_form.clear_active();
            else                 st.i_uart_form.clear_active();
            st.ieee_recompute(); st.dirty = true; return;
        }
        if (key == K::F5) { (void)st.ieee_send_to_calc(); return; }
        if (key == K::F6 || key == K::On || key == K::Esc) { st.exit_state = RefExit::Home; return; }
        bool edited = false;
        if (!st.i_uart_mode) {
            if (handleFormKey(st.i_fp_form, key, mod, 1U, edited)) { if (edited) st.ieee_recompute(); st.dirty = true; }
        } else {
            if (handleFormKey(st.i_uart_form, key, mod, 3U, edited)) { if (edited) st.ieee_recompute(); st.dirty = true; }
        }
        return;
    }

    if (st.tab == RefTab::DbUnit) {
        if (key == K::F1) { st.db_select_tool(static_cast<DbTool>((static_cast<uint8_t>(st.u_tool) + 1U) % static_cast<uint8_t>(DbTool::Count))); return; }
        if (key == K::F4) { st.u_form.clear_active(); st.db_recompute(); st.dirty = true; return; }
        if (key == K::F5) { (void)st.db_send_to_calc(); return; }
        if (key == K::F6 || key == K::On || key == K::Esc) { st.exit_state = RefExit::Home; return; }
        bool edited = false;
        if (handleFormKey(st.u_form, key, mod, 2U, edited)) { if (edited) st.db_recompute(); st.dirty = true; }
        return;
    }

    if (key == K::Up && st.c_sel > 0) { --st.c_sel; st.dirty = true; }
    else if (key == K::Down && st.c_sel + 1 < ee_const_count()) { ++st.c_sel; st.dirty = true; }
    else if (key == K::Enter || key == K::F5) { (void)st.const_send_to_calc(); }
    else if (key == K::F6 || key == K::On || key == K::Esc) { st.exit_state = RefExit::Home; }
}

void handleTouchTap(RefState &st, int tx, int ty) noexcept {
    if (ty >= kTopY && ty < kTopY + kTopH) {
        for (int i = 0; i < 4; ++i) {
            if (tx >= g_tabs[i].x && tx < g_tabs[i].x + g_tabs[i].w) { st.open_tab(static_cast<RefTab>(i)); return; }
        }
        return;
    }
    if (st.tab == RefTab::Base && ty >= kContentY + 24 && ty < kContentY + 76) {
        const uint8_t r = static_cast<uint8_t>((ty - (kContentY + 24)) / 25);
        if (r < 2U) { st.b_form.set_focus(r, 2U); st.dirty = true; }
    } else if (st.tab == RefTab::Ieee && st.i_uart_mode && ty >= kContentY + 24 && ty < kContentY + 100) {
        const uint8_t r = static_cast<uint8_t>((ty - (kContentY + 24)) / 25);
        if (r < 3U) { st.i_uart_form.set_focus(r, 3U); st.dirty = true; }
    } else if (st.tab == RefTab::DbUnit && ty >= kContentY + 24 && ty < kContentY + 76) {
        const uint8_t r = static_cast<uint8_t>((ty - (kContentY + 24)) / 25);
        if (r < 2U) { st.u_form.set_focus(r, 2U); st.dirty = true; }
    } else if (st.tab == RefTab::Const && ty >= kContentY + 4 && ty < kSoftY) {
        const int idx = st.c_scroll + (ty - (kContentY + 4)) / 22;
        if (idx >= 0 && idx < ee_const_count()) {
            if (idx == st.c_sel) (void)st.const_send_to_calc();
            else { st.c_sel = idx; st.dirty = true; }
        }
    }
}

}  // namespace

int RunPrimeRef(flint::prime::PrimeDisplay *disp) {
    if (!disp || !disp->hasBuffer()) return PRIME_REF_HOME;
    RefState *st = new (std::nothrow) RefState();
    if (!st) return PRIME_REF_HOME;

    st->init(ui_is_zh());
    flint::input::StickyModifier mod{};
    TouchTracker touch{};

    while (st->exit_state == RefExit::Running) {
        if (st->dirty) { st->dirty = false; renderPrimeRef(disp, *st, mod, touch.pressed_softkey); }
        flint::pal::sysinfo::poll_events();
        if (flint::pal::power::should_quit()) { st->exit_state = RefExit::Shutdown; break; }
        flint::pal::os::check_ui_suspend_point();
        if (flint::services::remote_calc::has_pending()) {
            flint::services::handoff::send_calc_expr("");
            st->exit_state = RefExit::Handoff;
            break;
        }
        if (SystemCheckAutoPowerOff()) { st->exit_state = RefExit::Shutdown; break; }

        flint::pal::KeyEvent kev{};
        while (st->exit_state == RefExit::Running && flint::pal::input::pop_event(kev)) {
            if (!kev.pressed) continue;
            SystemNotifyUserActivity();
            dispatchKey(*st, kev.key, mod);
        }
        flint::pal::TouchEvent tev{};
        while (st->exit_state == RefExit::Running && flint::pal::touch::pop_event(tev)) {
            SystemNotifyUserActivity();
            if (tev.kind == flint::pal::TouchKind::Down) {
                touch.reset(); touch.active = true;
                const int sk = PrimeDisplay::hitTestSoftkey(tev.x, tev.y);
                if (sk >= 0) { touch.pressed_softkey = sk; st->dirty = true; }
            } else if (tev.kind == flint::pal::TouchKind::Up) {
                const int sk = touch.pressed_softkey;
                touch.reset();
                if (sk >= 0) {
                    st->dirty = true;
                    if (PrimeDisplay::hitTestSoftkey(tev.x, tev.y) == sk) {
                        static constexpr flint::pal::Key kSk[6] = {
                            flint::pal::Key::F1, flint::pal::Key::F2, flint::pal::Key::F3,
                            flint::pal::Key::F4, flint::pal::Key::F5, flint::pal::Key::F6,
                        };
                        dispatchKey(*st, kSk[sk], mod);
                    }
                } else {
                    handleTouchTap(*st, tev.x, tev.y);
                }
            }
        }
        flint::pal::os::sleep_ms(16U);
    }

    const RefExit ex = st->exit_state;
    delete st;
    if (ex == RefExit::Shutdown) return PRIME_REF_SHUTDOWN;
    if (ex == RefExit::Handoff)  return PRIME_REF_HANDOFF;
    return PRIME_REF_HOME;
}
