/**
 * @file Frontends/classic/MatrixApp.cpp
 * @brief Classic 256x127 / 131x64 frontend for standalone Matrix App.
 */

#include "MatrixApp.h"
#include "MatrixState.hpp"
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
#include <string.h>

extern "C" void SystemNotifyUserActivity(void);
extern "C" bool SystemCheckAutoPowerOff(void);
extern "C" void UI_OOM(void);

namespace {

using namespace flint::matrix;
using flint::ui::GridMenuState;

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

void drawTopBar(UI_Display *d, const MatrixState &st, const flint::input::StickyModifier &mod) noexcept {
    d->draw_rect(0, 0, kW, kTopH, -1, UI_COL_INK);
    const int ty = kCompact ? 0 : 3;
    char title[40];
    if (st.view == MatrixView::Slots) {
        snprintf(title, sizeof(title), st.chinese && !kCompact ? "矩阵 M1-M9" : "Matrix M1-M9");
    } else if (st.view == MatrixView::Editor) {
        snprintf(title, sizeof(title), "M%u (%ux%u)%s",
                 static_cast<unsigned>(st.active_slot + 1U),
                 static_cast<unsigned>(st.rows), static_cast<unsigned>(st.cols),
                 st.modified ? "*" : "");
    } else if (st.view == MatrixView::Tools) {
        snprintf(title, sizeof(title), "M%u Tools (B=M%u)",
                 static_cast<unsigned>(st.active_slot + 1U),
                 static_cast<unsigned>(st.mul_slot + 1U));
    } else {
        snprintf(title, sizeof(title), "M%u: %s",
                 static_cast<unsigned>(st.active_slot + 1U),
                 MatrixState::tool_label(static_cast<int>(st.last_tool), false));
    }
    const bool zt = UI_Display::hasNonAscii(title) && !kCompact;
    d->draw_text_clipped(4, zt ? 1 : ty, kW - 44, zt ? 12 : 8, UI_COL_WHITE, -1, title);

    char rbuf[12]{};
    if (st.is_cas_busy()) snprintf(rbuf, sizeof(rbuf), "CAS..");
    else if (mod.has_shift()) snprintf(rbuf, sizeof(rbuf), "SH");
    else if (mod.has_alpha()) snprintf(rbuf, sizeof(rbuf), "%s", mod.alpha() == flint::input::AlphaMode::Upper ? "AZ" : "az");
    if (rbuf[0]) d->draw_text_raw(kW - d->measure_text_px(rbuf, 8) - 3, ty, 8, UI_COL_WHITE, -1, rbuf);
}

void drawSlots(UI_Display *d, const MatrixState &st) noexcept {
    const bool zh = st.chinese;
    const int pad = kCompact ? 1 : 3;
    const int cw = (kW - pad * 4) / 3;
    const int ch = (kBodyH - pad * 4) / 3;
    for (uint8_t idx = 0U; idx < 9U; ++idx) {
        const int r = idx / 3;
        const int c = idx % 3;
        const int x = pad + c * (cw + pad);
        const int y = kBodyY + pad + r * (ch + pad);
        const bool sel = (idx == st.slot_grid.sel);
        d->draw_round_rect(x, y, cw, ch, sel ? UI_COL_INK : UI_COL_BORDER, sel ? UI_COL_INK : UI_COL_WHITE);
        char label[20];
        const uint8_t sz = st.slot_sizes[idx];
        if (sz == 0U) snprintf(label, sizeof(label), "M%u  --", static_cast<unsigned>(idx + 1U));
        else if (sz == 255U) snprintf(label, sizeof(label), "M%u CAS", static_cast<unsigned>(idx + 1U));
        else snprintf(label, sizeof(label), "M%u %ux%u", static_cast<unsigned>(idx + 1U),
                      static_cast<unsigned>(sz >> 3), static_cast<unsigned>(sz & 7U));
        d->draw_text_centered(x + 2, y + (ch - 8) / 2, cw - 4, 8, sel ? UI_COL_WHITE : UI_COL_INK, -1, label);
    }
    drawSoftkeys(d, zh ? "打开" : "Edit", "", "", "", "", zh ? "主页" : "Home", 0);
}

void drawEditor(UI_Display *d, const MatrixState &st) noexcept {
    const bool zh = st.chinese;
    char hdr[56];
    snprintf(hdr, sizeof(hdr), "[%u,%u]: %s_",
             static_cast<unsigned>(st.cur_r + 1U), static_cast<unsigned>(st.cur_c + 1U),
             st.cells[st.cur_r][st.cur_c]);
    d->draw_text_clipped(3, kBodyY + 1, kW - 6, 8, UI_COL_INK, -1, hdr);

    const int gy0 = kBodyY + 11;
    const int cw = (kW - 6) / st.cols;
    const int ch = (kSoftY - gy0 - 2) / st.rows;
    for (uint8_t r = 0U; r < st.rows; ++r) {
        for (uint8_t c = 0U; c < st.cols; ++c) {
            const int x = 3 + c * cw;
            const int y = gy0 + r * ch;
            const bool sel = (r == st.cur_r && c == st.cur_c);
            d->draw_rect(x, y, cw - 1, ch - 1,
                         sel ? UI_COL_INK : UI_COL_BORDER,
                         sel ? UI_COL_INK : UI_COL_WHITE);
            d->setClip(x + 1, y + 1, x + cw - 3, y + ch - 2);
            d->draw_text_clipped(x + 2, y + (ch - 8) / 2, cw - 4, 8,
                                 sel ? UI_COL_WHITE : UI_COL_INK, -1, st.cells[r][c]);
            d->resetClip();
        }
    }
    drawSoftkeys(d, "Row+", "Col+", zh ? "工具" : "Tools", zh ? "保存" : "Save", "->Calc", zh ? "返回" : "Back", 2);
}

void drawTools(UI_Display *d, const MatrixState &st) noexcept {
    const bool zh = st.chinese;
    const int pad = kCompact ? 1 : 2;
    const int cw = (kW - pad * 6) / 5;
    const int ch = (kBodyH - pad * 3) / 2;
    for (uint8_t i = 0U; i < 10U; ++i) {
        const int r = i / 5;
        const int c = i % 5;
        const int x = pad + c * (cw + pad);
        const int y = kBodyY + pad + r * (ch + pad);
        const bool sel = (i == st.tool_grid.sel);
        d->draw_round_rect(x, y, cw, ch, sel ? UI_COL_INK : UI_COL_BORDER, sel ? UI_COL_INK : UI_COL_WHITE);
        char num[3] = {GridMenuState::slot_digit_char(i), '\0', '\0'};
        d->draw_text_raw(x + 2, y + 2, 8, sel ? UI_COL_WHITE : UI_COL_MUTED, -1, num);
        const char *lbl = MatrixState::tool_label(i, zh && !kCompact);
        const bool is_zh = UI_Display::hasNonAscii(lbl) && !kCompact;
        const uint8_t fs = is_zh ? 12 : 8;
        d->setClip(x + 1, y + 10, x + cw - 2, y + ch - 2);
        d->draw_text_centered(x + 1, y + (ch - fs) / 2 + 4, cw - 2, fs,
                              sel ? UI_COL_WHITE : UI_COL_INK, -1, lbl);
        d->resetClip();
    }
    char mb[10];
    snprintf(mb, sizeof(mb), "B=M%u", static_cast<unsigned>(st.mul_slot + 1U));
    drawSoftkeys(d, zh ? "执行" : "Run", mb, "", "", "", zh ? "返回" : "Back", 0);
}

void drawResult(UI_Display *d, const MatrixState &st) noexcept {
    const bool zh = st.chinese;
    d->draw_round_rect(3, kBodyY + 3, kW - 6, kSoftY - kBodyY - 16, UI_COL_INK, UI_COL_WHITE);
    const char *txt = st.res_out;
    const int cpl = (kW - 14) / 6;
    const size_t len = strlen(txt);
    const int max_lines = kCompact ? 3 : 6;
    for (int l = 0; l < max_lines; ++l) {
        const size_t off = static_cast<size_t>(l * cpl);
        if (off >= len) break;
        char chunk[48]{};
        size_t cn = len - off;
        if (cn > static_cast<size_t>(cpl)) cn = static_cast<size_t>(cpl);
        if (cn >= sizeof(chunk)) cn = sizeof(chunk) - 1U;
        memcpy(chunk, txt + off, cn);
        chunk[cn] = '\0';
        d->draw_text_raw(7, kBodyY + 7 + l * 10, 8, UI_COL_INK, -1, chunk);
    }
    d->draw_text_clipped(4, kSoftY - 11, kW - 8, 8, UI_COL_MUTED, -1,
                         st.is_cas_busy() ? "Computing... ON:Cancel" : "F1:Save->M  F3:->Calc  F4:Bode");
    drawSoftkeys(d, "->M", "", "->Calc", "Bode", "", zh ? "返回" : "Back", 0);
}

void renderMatrix(UI_Display *d, const MatrixState &st, const flint::input::StickyModifier &mod) noexcept {
    d->beginFrame();
    d->clear(UI_COL_WHITE);
    drawTopBar(d, st, mod);
    switch (st.view) {
    case MatrixView::Slots:  drawSlots(d, st);  break;
    case MatrixView::Editor: drawEditor(d, st); break;
    case MatrixView::Tools:  drawTools(d, st);  break;
    case MatrixView::Result: drawResult(d, st); break;
    }
    if (st.toast[0]) {
        const int tw = d->measure_text_px(st.toast, 8) + 10;
        const int bw = (tw < kW - 12) ? tw : (kW - 12);
        d->draw_round_rect((kW - bw) / 2, kSoftY - 15, bw, 12, UI_COL_INK, UI_COL_INK);
        d->draw_text_centered((kW - bw) / 2 + 2, kSoftY - 13, bw - 4, 8, UI_COL_WHITE, -1, st.toast);
    }
    d->endFrame();
}

void dispatchKey(MatrixState &st, flint::pal::Key key,
                 flint::input::StickyModifier &mod, uint32_t now_ms) noexcept {
    using K = flint::pal::Key;
    if (key == K::Shift) { mod.toggle_primary_shift(); st.dirty = true; return; }
    if (key == K::Alpha) { mod.cycle_alpha(); st.dirty = true; return; }
    const bool sh = mod.has_shift();
    if (sh && key == K::On) { st.exit_state = MatrixExit::Shutdown; return; }
    if (key == K::Home) { st.exit_state = MatrixExit::Home; return; }
    if (st.is_cas_busy() && (key == K::On || key == K::Esc)) { st.cancel_cas(now_ms); return; }

    if (st.view == MatrixView::Slots) {
        switch (key) {
        case K::Left:  if (st.slot_grid.move_left()) st.dirty = true; return;
        case K::Right: if (st.slot_grid.move_right()) st.dirty = true; return;
        case K::Up:    if (st.slot_grid.move_up()) st.dirty = true; return;
        case K::Down:  if (st.slot_grid.move_down()) st.dirty = true; return;
        case K::Enter: case K::F1: st.open_slot(st.slot_grid.sel, now_ms); return;
        case K::F6: case K::On: case K::Esc: st.exit_state = MatrixExit::Home; return;
        default: break;
        }
        const int d = flint::ui::key_to_digit(key);
        if (d >= 1 && d <= 9) {
            st.slot_grid.set_sel(static_cast<uint8_t>(d - 1));
            st.open_slot(static_cast<uint8_t>(d - 1), now_ms);
        }
        return;
    }

    if (st.view == MatrixView::Editor) {
        switch (key) {
        case K::Up:    if (st.cur_r > 0U) { --st.cur_r; st.dirty = true; } return;
        case K::Down:  if (st.cur_r + 1U < st.rows) { ++st.cur_r; st.dirty = true; } return;
        case K::Left:  if (st.cur_c > 0U) { --st.cur_c; st.dirty = true; } return;
        case K::Right: if (st.cur_c + 1U < st.cols) { ++st.cur_c; st.dirty = true; } return;
        case K::Backspace: st.backspace(); return;
        case K::F1: st.resize(sh ? -1 : +1, 0); if (sh) mod.consume_shift(); return;
        case K::F2: st.resize(0, sh ? -1 : +1); if (sh) mod.consume_shift(); return;
        case K::F3: case K::Views: case K::Enter: st.view = MatrixView::Tools; st.dirty = true; return;
        case K::F4: (void)st.save_slot(now_ms); return;
        case K::F5: (void)st.send_to_calc(false); return;
        case K::F6: case K::On: case K::Esc: st.view = MatrixView::Slots; st.dirty = true; return;
        default: break;
        }
        char scratch[4]{};
        bool csh = false;
        const char *txt = flint::ui::key_to_form_text(key, mod, scratch, &csh);
        if (txt) { st.insert_text(txt); if (csh) mod.consume_shift(); }
        return;
    }

    if (st.view == MatrixView::Tools) {
        switch (key) {
        case K::Left:  if (st.tool_grid.move_left()) st.dirty = true; return;
        case K::Right: if (st.tool_grid.move_right()) st.dirty = true; return;
        case K::Up:    if (st.tool_grid.move_up()) st.dirty = true; return;
        case K::Down:  if (st.tool_grid.move_down()) st.dirty = true; return;
        case K::Enter: case K::F1: (void)st.run_tool(static_cast<MatrixTool>(st.tool_grid.sel), now_ms); return;
        case K::F2: st.mul_slot = static_cast<uint8_t>((st.mul_slot + 1U) % 9U); st.dirty = true; return;
        case K::F6: case K::On: case K::Esc: st.view = MatrixView::Editor; st.dirty = true; return;
        default: break;
        }
        const int d = flint::ui::key_to_digit(key);
        const int idx = st.tool_grid.digit_to_index(d);
        if (idx >= 0) {
            st.tool_grid.set_sel(static_cast<uint8_t>(idx));
            (void)st.run_tool(static_cast<MatrixTool>(idx), now_ms);
        }
        return;
    }

    // Result view
    if (key == K::F1) {
        const uint8_t dst = static_cast<uint8_t>((st.active_slot + 1U) % 9U);
        (void)st.save_result_to_slot(dst, now_ms);
    } else if (key == K::F3) {
        (void)st.send_to_calc(true);
    } else if (key == K::F4) {
        (void)st.send_result_to_bode(now_ms);
    } else if (key == K::F6 || key == K::On || key == K::Esc) {
        st.view = MatrixView::Tools;
        st.dirty = true;
    }
}

}  // namespace

int RunMatrixApp(UI_Display *disp) {
    if (!disp || !disp->hasBuffer()) return MATRIX_APP_HOME;
    MatrixState *st = new (std::nothrow) MatrixState();
    if (!st) { UI_OOM(); return MATRIX_APP_HOME; }

    st->init(ui_is_zh());
    flint::input::StickyModifier mod{};

    while (st->exit_state == MatrixExit::Running) {
        st->tick(flint::pal::os::ticks_ms());
        if (st->dirty) {
            st->dirty = false;
            renderMatrix(disp, *st, mod);
        }
        flint::pal::sysinfo::poll_events();
        if (flint::pal::power::should_quit()) { st->exit_state = MatrixExit::Shutdown; break; }
        flint::pal::os::check_ui_suspend_point();
        if (flint::services::remote_calc::has_pending()) {
            flint::services::handoff::send_calc_expr("");
            st->exit_state = MatrixExit::Handoff;
            break;
        }
        if (SystemCheckAutoPowerOff()) { st->exit_state = MatrixExit::Shutdown; break; }

        flint::pal::KeyEvent ev{};
        while (st->exit_state == MatrixExit::Running && flint::pal::input::pop_event(ev)) {
            if (!ev.pressed) continue;
            SystemNotifyUserActivity();
            dispatchKey(*st, ev.key, mod, flint::pal::os::ticks_ms());
        }
        flint::pal::os::sleep_ms(st->is_cas_busy() ? 20U : 16U);
    }

    const MatrixExit ex = st->exit_state;
    st->shutdown_resources();
    delete st;
    if (ex == MatrixExit::Shutdown) return MATRIX_APP_SHUTDOWN;
    if (ex == MatrixExit::Handoff)  return MATRIX_APP_HANDOFF;
    return MATRIX_APP_HOME;
}
