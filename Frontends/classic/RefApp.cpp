/**
 * @file Frontends/classic/RefApp.cpp
 * @brief Classic 256x127 / 131x64 frontend for standalone Engineering Reference App.
 */

#include "RefApp.h"
#include "CalcEE.h"
#include "RefState.hpp"
#include "UICore.h"
#include "UI_Language.h"
#include "input/InputHelpers.hpp"
#include "pal/caps.hpp"
#include "pal/input.hpp"
#include "pal/os.hpp"
#include "pal/power.hpp"
#include "pal/sysinfo.hpp"
#include "services/AppHandoff.hpp"
#include "services/RemoteCalc.hpp"
#include "ui/KeyText.hpp"

#include <new>
#include <stdio.h>

extern "C" void SystemNotifyUserActivity(void);
extern "C" bool SystemCheckAutoPowerOff(void);
extern "C" void UI_OOM(void);

namespace {

using namespace flint::ref;

static constexpr bool kIsMono1 =
    (flint::pal::caps().display.format == flint::pal::PixelFormat::Mono1bpp);
static constexpr bool kCompact = flint::pal::caps().display.compact;

enum {
    kTopH  = UI_TOPBAR_H,
    kBodyY = UI_CONTENT_Y,
    kSoftY = UI_SOFTKEY_Y,
    kSoftH = UI_SOFTKEY_H,
    kBodyH = kSoftY - kBodyY,
    kW     = LCD_PIX_W,
};

void drawSoftkeys(UI_Display *d,
                  const char *s0, const char *s1, const char *s2,
                  const char *s3, const char *s4, const char *s5,
                  int active = -1) noexcept {
    const char *lbl[6] = {s0, s1, s2, s3, s4, s5};
    d->draw_rect(0, kSoftY, kW, kSoftH, -1, UI_COL_SURFACE);
    d->draw_hline(0, kW - 1, kSoftY, UI_COL_BORDER);
    for (int i = 0; i < 6; ++i) {
        const int x0 = (i * kW) / 6;
        const int x1 = ((i + 1) * kW) / 6;
        const int w = x1 - x0;
        const bool sel = (i == active);
        if (sel) d->draw_rect(x0 + 1, kSoftY + 1, w - 2, kSoftH - 2, -1, UI_COL_INK);
        if (i > 0) d->draw_vline(x0, kSoftY + 1, kSoftY + kSoftH - 1, UI_COL_BORDER);
        if (lbl[i] && lbl[i][0]) {
            const bool zh = UI_Display::hasNonAscii(lbl[i]) && !kCompact;
            const uint8_t fs = zh ? 12 : 8;
            const int ty = kSoftY + ((kSoftH - fs) > 0 ? (kSoftH - fs) / 2 : 0) + (zh ? 0 : 1);
            d->setClip(x0 + 1, kSoftY + 1, x1 - 2, kSoftY + kSoftH - 1);
            d->draw_text_centered(x0 + 1, ty, w - 2, fs, sel ? UI_COL_WHITE : UI_COL_INK, -1, lbl[i]);
            d->resetClip();
        }
    }
}

void drawTopBar(UI_Display *d, const RefState &st, const flint::input::StickyModifier &mod) noexcept {
    d->draw_rect(0, 0, kW, kTopH, -1, UI_COL_INK);
    const int ty = kCompact ? 0 : 3;
    d->draw_text_raw(kCompact ? 2 : 4, ty, 8, UI_COL_WHITE, -1, "REF");
    const bool zh = st.chinese && !kCompact;
    int tx = kCompact ? 22 : 28;
    for (int i = 0; i < 4; ++i) {
        const auto t = static_cast<RefTab>(i);
        const char *lbl = RefState::tab_label(t, zh);
        const uint8_t fs = (zh && UI_Display::hasNonAscii(lbl)) ? 12 : 8;
        const int lw = d->measure_text_px(lbl, fs) + (kCompact ? 3 : 6);
        const bool cur = (st.tab == t);
        if (cur) {
            d->draw_rect(tx, 1, lw, kTopH - 2, -1, UI_COL_WHITE);
            d->draw_text_raw(tx + (kCompact ? 1 : 3), (fs == 12) ? 1 : ty, fs, UI_COL_INK, -1, lbl);
        } else {
            d->draw_text_raw(tx + (kCompact ? 1 : 3), (fs == 12) ? 1 : ty, fs,
                             kIsMono1 ? UI_COL_WHITE : UI_COL_SURFACE, -1, lbl);
        }
        tx += lw + 1;
    }
    if (mod.has_shift()) d->draw_text_raw(kW - 16, ty, 8, UI_COL_WHITE, -1, "SH");
}

template <size_t N, size_t Cap>
void drawFormRows(UI_Display *d, const flint::ui::FormState<N, Cap> &form,
                  const char *const *labels, int y0, int max_rows, int lbl_w) noexcept {
    const int row_h = kCompact ? 11 : 13;
    const int val_x = lbl_w + 4;
    const int val_w = kW - val_x - 3;
    for (int r = 0; r < max_rows; ++r) {
        const uint8_t idx = static_cast<uint8_t>(form.scroll + r);
        if (idx >= form.count) break;
        const int y = y0 + r * row_h;
        const bool foc = (idx == form.focus);
        d->draw_text_clipped(3, y + (kCompact ? 1 : 2), lbl_w, 8, UI_COL_INK, -1, labels[idx]);
        d->draw_rect(val_x, y, val_w, row_h - 1, foc ? UI_COL_INK : UI_COL_BORDER, UI_COL_WHITE);
        const char *txt = form.field(idx);
        const int vis_c = (val_w - 6) / 6;
        int off = (foc && form.cursor > vis_c) ? (form.cursor - vis_c) : 0;
        d->setClip(val_x + 2, y + 1, val_x + val_w - 3, y + row_h - 2);
        d->draw_text_clipped(val_x + 3, y + (kCompact ? 1 : 2), val_w - 6, 8, UI_COL_INK, -1, txt + off);
        if (foc) {
            const int cx = val_x + 3 + (static_cast<int>(form.cursor) - off) * 6;
            if (cx >= val_x + 2 && cx <= val_x + val_w - 3) d->draw_vline(cx, y + 1, y + row_h - 3, UI_COL_INK);
        }
        d->resetClip();
    }
}

void drawBase(UI_Display *d, RefState &st) noexcept {
    const bool zh = st.chinese;
    char hdr[48];
    snprintf(hdr, sizeof(hdr), "Base/Bit [%s] Op: %s",
             RefState::width_label(st.b_width), RefState::bitop_label(st.b_op));
    d->draw_text_clipped(4, kBodyY + 1, kW - 8, 8, UI_COL_INK, -1, hdr);

    const char *labels[2] = {"A", "B"};
    const int fy = kBodyY + 11;
    drawFormRows(d, st.b_form, labels, fy, 2, 16);

    const int ry = fy + 2 * (kCompact ? 11 : 13) + 2;
    const int rh = kSoftY - ry - 1;
    if (rh >= 12) {
        d->draw_rect(2, ry, kW - 4, rh, UI_COL_BORDER, UI_COL_SURFACE);
        char l1[64]{}, l2[64]{}, l3[64]{};
        if (st.b_valid) {
            if (width_signed(st.b_width)) {
                snprintf(l1, sizeof(l1), "DEC=%lld  (U=%llu)",
                         static_cast<long long>(st.b_res_s), static_cast<unsigned long long>(st.b_res_u));
            } else {
                snprintf(l1, sizeof(l1), "DEC=%llu  (S=%lld)",
                         static_cast<unsigned long long>(st.b_res_u), static_cast<long long>(st.b_res_s));
            }
            snprintf(l2, sizeof(l2), "HEX=0x%llX  OCT=0o%llo",
                     static_cast<unsigned long long>(st.b_res_u), static_cast<unsigned long long>(st.b_res_u));
            char bin[48];
            format_grouped_bin(st.b_res_u, width_bits(st.b_width), bin, sizeof(bin));
            snprintf(l3, sizeof(l3), "BIN=%s", bin);
        } else {
            snprintf(l1, sizeof(l1), "Syntax: 255, 0xFF, 0b1010, 0o377");
        }
        d->draw_text_clipped(5, ry + 2, kW - 10, 8, UI_COL_INK, -1, l1);
        if (rh >= 21 && l2[0]) d->draw_text_clipped(5, ry + 12, kW - 10, 8, UI_COL_TEXT, -1, l2);
        if (rh >= 31 && l3[0]) d->draw_text_clipped(5, ry + 22, kW - 10, 8, UI_COL_MUTED, -1, l3);
    }
    drawSoftkeys(d, RefState::width_label(st.b_width), RefState::bitop_label(st.b_op),
                 "0x", zh ? "清空" : "Clr", "->Calc", zh ? "主页" : "Home");
}

void drawIeee(UI_Display *d, RefState &st) noexcept {
    const bool zh = st.chinese;
    if (!st.i_uart_mode) {
        d->draw_text_clipped(4, kBodyY + 1, kW - 8, 8, UI_COL_INK, -1, "IEEE-754 Single (Float32 / 0xHex):");
        const char *lbl[1] = {"Val"};
        drawFormRows(d, st.i_fp_form, lbl, kBodyY + 12, 1, 24);
        const int ry = kBodyY + 28;
        const int rh = kSoftY - ry - 1;
        d->draw_rect(2, ry, kW - 4, rh, UI_COL_BORDER, UI_COL_SURFACE);
        if (st.i_fp_valid) {
            const Ieee32Info &f = st.i_fp_info;
            char l1[64], l2[64], l3[64];
            snprintf(l1, sizeof(l1), "HEX = 0x%08lX  [%s]", static_cast<unsigned long>(f.bits), f.cls);
            snprintf(l2, sizeof(l2), "Val = %.8g", static_cast<double>(f.val));
            snprintf(l3, sizeof(l3), "S=%u  E=%u(%+d)  M=0x%06lX",
                     static_cast<unsigned>(f.sign), static_cast<unsigned>(f.exp_raw),
                     f.exp_unbiased, static_cast<unsigned long>(f.mant));
            d->draw_text_clipped(5, ry + 3, kW - 10, 8, UI_COL_INK, -1, l1);
            if (rh >= 22) d->draw_text_clipped(5, ry + 14, kW - 10, 8, UI_COL_TEXT, -1, l2);
            if (rh >= 34) d->draw_text_clipped(5, ry + 25, kW - 10, 8, UI_COL_MUTED, -1, l3);
        } else {
            d->draw_text_clipped(5, ry + 3, kW - 10, 8, UI_COL_MUTED, -1, "Enter float (3.14) or 0x40490FDB");
        }
        drawSoftkeys(d, "UART", "0x", "", zh ? "清空" : "Clr", "->Calc", zh ? "主页" : "Home");
        return;
    }

    d->draw_text_clipped(4, kBodyY + 1, kW - 8, 8, UI_COL_INK, -1, "UART / Timer Clock Divider:");
    const char *lbl[3] = {"Fclk", "Target", "Ovs"};
    const int vis = kCompact ? 2 : 3;
    st.i_uart_form.ensure_visible(static_cast<uint8_t>(vis));
    drawFormRows(d, st.i_uart_form, lbl, kBodyY + 11, vis, 38);
    const int ry = kBodyY + 11 + vis * (kCompact ? 11 : 13) + 2;
    const int rh = kSoftY - ry - 1;
    if (rh >= 12) {
        d->draw_rect(2, ry, kW - 4, rh, UI_COL_BORDER, UI_COL_SURFACE);
        if (st.i_uart_valid) {
            char l1[64], l2[64];
            snprintf(l1, sizeof(l1), "DIV = %lu (0x%lX)  Err = %+.3f%%",
                     static_cast<unsigned long>(st.i_uart_div),
                     static_cast<unsigned long>(st.i_uart_div), st.i_uart_err_pct);
            snprintf(l2, sizeof(l2), "Actual = %.6g Hz/bps", st.i_uart_actual);
            d->draw_text_clipped(5, ry + 2, kW - 10, 8, UI_COL_INK, -1, l1);
            if (rh >= 22) d->draw_text_clipped(5, ry + 12, kW - 10, 8, UI_COL_TEXT, -1, l2);
        }
    }
    drawSoftkeys(d, "FP32", "", "", zh ? "清空" : "Clr", "->Calc", zh ? "主页" : "Home");
}

void drawDbUnit(UI_Display *d, RefState &st) noexcept {
    const bool zh = st.chinese;
    const char *hdr = RefState::db_tool_label(st.u_tool, zh && !kCompact);
    d->draw_text_clipped(4, kBodyY + 1, kW - 8, (UI_Display::hasNonAscii(hdr) && !kCompact) ? 12 : 8, UI_COL_INK, -1, hdr);

    const char *labels[2]{};
    if (st.u_tool == DbTool::RfPower)     { labels[0] = "dBm";  labels[1] = "Z0"; }
    else if (st.u_tool == DbTool::Wave)   { labels[0] = "Freq"; labels[1] = "eps_r"; }
    else if (st.u_tool == DbTool::DbGain) { labels[0] = "Lin";  labels[1] = "dB"; }
    else                                  { labels[0] = "DegC"; labels[1] = "Ang"; }

    const int fy = kBodyY + (kCompact ? 10 : 14);
    drawFormRows(d, st.u_form, labels, fy, 2, 34);
    const int ry = fy + 2 * (kCompact ? 11 : 13) + 2;
    const int rh = kSoftY - ry - 1;
    if (rh >= 12) {
        d->draw_rect(2, ry, kW - 4, rh, UI_COL_BORDER, UI_COL_SURFACE);
        char l1[64]{}, l2[64]{}, l3[64]{};
        if (st.u_valid) {
            if (st.u_tool == DbTool::RfPower) {
                char ps[20], vs[20], vp[20];
                calcEeFormatEngScalar(st.u_v0, ps, sizeof(ps));
                calcEeFormatEngScalar(st.u_v1, vs, sizeof(vs));
                calcEeFormatEngScalar(st.u_v2, vp, sizeof(vp));
                snprintf(l1, sizeof(l1), "P = %sW   Vrms = %sV", ps, vs);
                snprintf(l2, sizeof(l2), "Vpp = %sV   %.2f dBuV", vp, st.u_v3);
            } else if (st.u_tool == DbTool::Wave) {
                char l0[20], l2s[20], l4s[20];
                calcEeFormatEngScalar(st.u_v0, l0, sizeof(l0));
                calcEeFormatEngScalar(st.u_v1, l2s, sizeof(l2s));
                calcEeFormatEngScalar(st.u_v2, l4s, sizeof(l4s));
                snprintf(l1, sizeof(l1), "lam = %sm   lam/2 = %sm", l0, l2s);
                snprintf(l2, sizeof(l2), "lam/4 = %sm", l4s);
                snprintf(l3, sizeof(l3), "vp = %.4g m/s", st.u_v3);
            } else if (st.u_tool == DbTool::DbGain) {
                snprintf(l1, sizeof(l1), "20log=%.3fdB  10log=%.3fdB", st.u_v0, st.u_v1);
                snprintf(l2, sizeof(l2), "invAv=%.5g  invAp=%.5g", st.u_v2, st.u_v3);
            } else {
                snprintf(l1, sizeof(l1), "K = %.4g K   F = %.4g F", st.u_v0, st.u_v1);
                snprintf(l2, sizeof(l2), "deg->rad=%.5g  rad->deg=%.5g", st.u_v2, st.u_v3);
            }
        }
        d->draw_text_clipped(5, ry + 2, kW - 10, 8, UI_COL_INK, -1, l1);
        if (rh >= 21 && l2[0]) d->draw_text_clipped(5, ry + 12, kW - 10, 8, UI_COL_TEXT, -1, l2);
        if (rh >= 31 && l3[0]) d->draw_text_clipped(5, ry + 22, kW - 10, 8, UI_COL_MUTED, -1, l3);
    }
    drawSoftkeys(d, zh ? "工具" : "Tool", "", "", zh ? "清空" : "Clr", "->Calc", zh ? "主页" : "Home");
}

void drawConsts(UI_Display *d, RefState &st) noexcept {
    const bool zh = st.chinese;
    const int n = ee_const_count();
    const int row_h = kCompact ? 10 : 14;
    const int vis = (kBodyH - 2) / row_h;
    if (st.c_sel < st.c_scroll) st.c_scroll = st.c_sel;
    if (st.c_sel >= st.c_scroll + vis) st.c_scroll = st.c_sel - vis + 1;
    char line[64];
    for (int r = 0; r < vis; ++r) {
        const int idx = st.c_scroll + r;
        if (idx >= n) break;
        const EeConstEntry &e = kEeConsts[idx];
        const int y = kBodyY + 1 + r * row_h;
        const bool sel = (idx == st.c_sel);
        if (sel) d->draw_rect(2, y, kW - 4, row_h - 1, -1, UI_COL_INK);
        snprintf(line, sizeof(line), "%-5s %s %s", e.sym, e.val_str, e.unit);
        d->draw_text_clipped(4, y + (row_h - 8) / 2, kW - 8, 8, sel ? UI_COL_WHITE : UI_COL_INK, -1, line);
    }
    drawSoftkeys(d, "", "", "", "", "->Calc", zh ? "主页" : "Home", 4);
}

void renderRef(UI_Display *d, RefState &st, const flint::input::StickyModifier &mod) noexcept {
    d->beginFrame();
    d->clear(UI_COL_WHITE);
    drawTopBar(d, st, mod);
    switch (st.tab) {
    case RefTab::Base:   drawBase(d, st);   break;
    case RefTab::Ieee:   drawIeee(d, st);   break;
    case RefTab::DbUnit: drawDbUnit(d, st); break;
    case RefTab::Const:  drawConsts(d, st); break;
    default: break;
    }
    if (st.tab_picker_open) {
        const int mw = kCompact ? (kW - 10) : 204;
        const int mh = 46;
        const int mx = (kW - mw) / 2, my = (LCD_PIX_H - mh) / 2;
        d->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        d->draw_rect(mx + 1, my + 1, mw - 2, 11, -1, UI_COL_INK);
        d->draw_text_centered(mx + 2, my + 2, mw - 4, 8, UI_COL_WHITE, -1, "Ref Views (1-4)");
        const int cw = (mw - 10) / 4;
        for (int i = 0; i < 4; ++i) {
            const int cx = mx + 4 + i * cw;
            const bool sel = (st.tab_picker_sel == static_cast<uint8_t>(i));
            d->draw_round_rect(cx, my + 15, cw - 2, mh - 18, sel ? UI_COL_INK : UI_COL_BORDER,
                               sel ? UI_COL_INK : UI_COL_SURFACE);
            d->draw_text_centered(cx + 1, my + mh - 16, cw - 4, 8, sel ? UI_COL_WHITE : UI_COL_INK, -1,
                                  RefState::tab_label(static_cast<RefTab>(i), false));
        }
    }
    d->endFrame();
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

    if (st.tab_picker_open) {
        if (key == K::Views || key == K::Esc || key == K::On || key == K::F6) { st.tab_picker_open = false; st.dirty = true; return; }
        if (key == K::Left && st.tab_picker_sel > 0U) { --st.tab_picker_sel; st.dirty = true; return; }
        if (key == K::Right && st.tab_picker_sel < 3U) { ++st.tab_picker_sel; st.dirty = true; return; }
        if (key == K::Enter || key == K::F1) { st.open_tab(static_cast<RefTab>(st.tab_picker_sel)); return; }
        const int d = flint::ui::key_to_digit(key);
        if (d >= 1 && d <= 4) { st.open_tab(static_cast<RefTab>(d - 1)); return; }
        return;
    }
    if (key == K::Views) { st.tab_picker_open = true; st.tab_picker_sel = static_cast<uint8_t>(st.tab); st.dirty = true; return; }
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

    // Tab 3: Const
    if (key == K::Up && st.c_sel > 0) { --st.c_sel; st.dirty = true; }
    else if (key == K::Down && st.c_sel + 1 < ee_const_count()) { ++st.c_sel; st.dirty = true; }
    else if (key == K::Enter || key == K::F5) { (void)st.const_send_to_calc(); }
    else if (key == K::F6 || key == K::On || key == K::Esc) { st.exit_state = RefExit::Home; }
}

}  // namespace

int RunRefApp(UI_Display *disp) {
    if (!disp || !disp->hasBuffer()) return REF_APP_HOME;
    RefState *st = new (std::nothrow) RefState();
    if (!st) { UI_OOM(); return REF_APP_HOME; }

    st->init(ui_is_zh());
    flint::input::StickyModifier mod{};

    while (st->exit_state == RefExit::Running) {
        if (st->dirty) { st->dirty = false; renderRef(disp, *st, mod); }
        flint::pal::sysinfo::poll_events();
        if (flint::pal::power::should_quit()) { st->exit_state = RefExit::Shutdown; break; }
        flint::pal::os::check_ui_suspend_point();
        if (flint::services::remote_calc::has_pending()) {
            flint::services::handoff::send_calc_expr("");
            st->exit_state = RefExit::Handoff;
            break;
        }
        if (SystemCheckAutoPowerOff()) { st->exit_state = RefExit::Shutdown; break; }

        flint::pal::KeyEvent ev{};
        while (st->exit_state == RefExit::Running && flint::pal::input::pop_event(ev)) {
            if (!ev.pressed) continue;
            SystemNotifyUserActivity();
            dispatchKey(*st, ev.key, mod);
        }
        flint::pal::os::sleep_ms(16U);
    }

    const RefExit ex = st->exit_state;
    delete st;
    if (ex == RefExit::Shutdown) return REF_APP_SHUTDOWN;
    if (ex == RefExit::Handoff)  return REF_APP_HANDOFF;
    return REF_APP_HOME;
}
