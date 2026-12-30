/**
 * @file Frontends/prime/PrimeMatrixApp.cpp
 * @brief HP Prime 320x240 RGB565 Paper & Ink touch frontend for standalone Matrix App.
 */

#include "PrimeMatrixApp.h"
#include "MatrixState.hpp"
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
#include <string.h>

extern "C" void SystemNotifyUserActivity(void);
extern "C" bool SystemCheckAutoPowerOff(void);

namespace {

using namespace flint::matrix;
using namespace flint::prime;
using flint::ui::GridMenuState;

void drawTopBar(PrimeDisplay *d, const MatrixState &st, const flint::input::StickyModifier &mod) noexcept {
    d->fillRect(0, kTopY, kW, kTopH, kColPaper);
    d->drawHLine(0, kW - 1, kTopY + kTopH - 1, kColBorder);
    d->drawPill(6, kTopY + 3, 36, 16, kColAccent, -1, kColWhite, 12U, "MAT", true);

    char title[48];
    if (st.view == MatrixView::Slots) {
        snprintf(title, sizeof(title), st.chinese ? "矩阵槽位 M1-M9 (支持复数/符号s)" : "Matrices M1-M9 (Real/Cplx/s)");
    } else if (st.view == MatrixView::Editor) {
        snprintf(title, sizeof(title), "M%u  (%u x %u)%s",
                 static_cast<unsigned>(st.active_slot + 1U),
                 static_cast<unsigned>(st.rows), static_cast<unsigned>(st.cols),
                 st.modified ? " *" : "");
    } else if (st.view == MatrixView::Tools) {
        snprintf(title, sizeof(title), "M%u Tools   (B = M%u)",
                 static_cast<unsigned>(st.active_slot + 1U),
                 static_cast<unsigned>(st.mul_slot + 1U));
    } else {
        snprintf(title, sizeof(title), "M%u  %s",
                 static_cast<unsigned>(st.active_slot + 1U),
                 MatrixState::tool_label(static_cast<int>(st.last_tool), st.chinese));
    }
    d->drawTextClippedBold(48, kTopY + 5, kW - 94, 12U, kColInk, title);

    int rx = kW - 6;
    if (st.is_cas_busy()) {
        rx -= 36;
        d->drawPill(rx, kTopY + 3, 34, 16, kColAccent, -1, kColWhite, 8U, "CAS..", false);
    } else if (mod.has_shift()) {
        rx -= 24;
        d->drawPill(rx, kTopY + 3, 22, 16, kColShift, -1, kColWhite, 8U, "SH", false);
    }
}

void drawSlots(PrimeDisplay *d, const MatrixState &st, int pressed_sk) noexcept {
    const bool zh = st.chinese;
    constexpr int pad = 8;
    const int cw = (kW - pad * 4) / 3;
    const int ch = (kContentH - pad * 4) / 3;
    for (uint8_t idx = 0U; idx < 9U; ++idx) {
        const int r = idx / 3;
        const int c = idx % 3;
        const int x = pad + c * (cw + pad);
        const int y = kContentY + pad + r * (ch + pad);
        const bool sel = (idx == st.slot_grid.sel);
        d->drawRoundRectR(x, y, cw, ch, 6, sel ? kColAccent : kColBorder, sel ? kColAccentSoft : kColWhite);
        char name[8];
        snprintf(name, sizeof(name), "M%u", static_cast<unsigned>(idx + 1U));
        d->drawTextCenteredBold(x + 4, y + 10, cw - 8, 12U, sel ? kColAccent : kColInk, name);
        char sub[16];
        const uint8_t sz = st.slot_sizes[idx];
        if (sz == 0U) snprintf(sub, sizeof(sub), zh ? "空" : "empty");
        else if (sz == 255U) snprintf(sub, sizeof(sub), "CAS");
        else snprintf(sub, sizeof(sub), "%u x %u", static_cast<unsigned>(sz >> 3), static_cast<unsigned>(sz & 7U));
        d->drawTextCentered(x + 4, y + ch - 18, cw - 8, 8U, kColMuted, -1, sub);
    }
    const char *sk[6] = {zh ? "编辑" : "Edit", "", "", "", "", zh ? "主页" : "Home"};
    d->drawSoftkeyBar(sk, 0, false, pressed_sk);
}

void drawEditor(PrimeDisplay *d, const MatrixState &st, int pressed_sk) noexcept {
    const bool zh = st.chinese;
    char hdr[64];
    snprintf(hdr, sizeof(hdr), "Cell [%u,%u] = %s_",
             static_cast<unsigned>(st.cur_r + 1U), static_cast<unsigned>(st.cur_c + 1U),
             st.cells[st.cur_r][st.cur_c]);
    d->drawTextClippedBold(8, kContentY + 5, kW - 16, 12U, kColInk, hdr);

    const int gy0 = kContentY + 24;
    const int cw = (kW - 16) / st.cols;
    const int ch = (kSoftY - gy0 - 8) / st.rows;
    for (uint8_t r = 0U; r < st.rows; ++r) {
        for (uint8_t c = 0U; c < st.cols; ++c) {
            const int x = 8 + c * cw;
            const int y = gy0 + r * ch;
            const bool sel = (r == st.cur_r && c == st.cur_c);
            d->drawRoundRectR(x, y, cw - 3, ch - 3, 4,
                              sel ? kColAccent : kColBorder,
                              sel ? kColAccentSoft : kColWhite);
            d->setClip(x + 3, y + 2, x + cw - 6, y + ch - 5);
            d->drawTextClipped(x + 5, y + (ch - 14) / 2, cw - 10, 12U,
                               sel ? kColAccent : kColInk, -1, st.cells[r][c]);
            d->resetClip();
        }
    }
    const char *sk[6] = {"Row+", "Col+", zh ? "工具" : "Tools", zh ? "保存" : "Save", "->Calc", zh ? "返回" : "Back"};
    d->drawSoftkeyBar(sk, 2, false, pressed_sk);
}

void drawTools(PrimeDisplay *d, const MatrixState &st, int pressed_sk) noexcept {
    const bool zh = st.chinese;
    constexpr int pad = 5;
    const int cw = (kW - pad * 6) / 5;
    const int ch = (kContentH - pad * 3) / 2;
    for (uint8_t i = 0U; i < 10U; ++i) {
        const int r = i / 5;
        const int c = i % 5;
        const int x = pad + c * (cw + pad);
        const int y = kContentY + pad + r * (ch + pad);
        const bool sel = (i == st.tool_grid.sel);
        d->drawRoundRectR(x, y, cw, ch, 6, sel ? kColAccent : kColBorder, sel ? kColAccentSoft : kColWhite);
        char num[3] = {GridMenuState::slot_digit_char(i), '\0', '\0'};
        d->drawPill(x + 4, y + 4, 15, 14, sel ? kColAccent : kColPillBg, -1,
                    sel ? kColWhite : kColMuted, 8U, num, true);
        const char *lbl = MatrixState::tool_label(i, zh);
        const uint8_t fs = hasNonAscii(lbl) ? 12U : 8U;
        d->setClip(x + 2, y + 22, x + cw - 3, y + ch - 4);
        d->drawTextCentered(x + 2, y + ch / 2 + 4, cw - 4, fs, sel ? kColAccent : kColInk, -1, lbl);
        d->resetClip();
    }
    char mb[12];
    snprintf(mb, sizeof(mb), "B=M%u", static_cast<unsigned>(st.mul_slot + 1U));
    const char *sk[6] = {zh ? "执行" : "Run", mb, "", "", "", zh ? "返回" : "Back"};
    d->drawSoftkeyBar(sk, 0, false, pressed_sk);
}

void drawResult(PrimeDisplay *d, const MatrixState &st, int pressed_sk) noexcept {
    const bool zh = st.chinese;
    d->drawRoundRectR(8, kContentY + 8, kW - 16, kContentH - 30, 6, kColBorder, kColWhite);
    const char *txt = st.res_out;
    const int cpl = (kW - 36) / 6;
    const size_t len = strlen(txt);
    for (int l = 0; l < 8; ++l) {
        const size_t off = static_cast<size_t>(l * cpl);
        if (off >= len) break;
        char chunk[56]{};
        size_t cn = len - off;
        if (cn > static_cast<size_t>(cpl)) cn = static_cast<size_t>(cpl);
        if (cn >= sizeof(chunk)) cn = sizeof(chunk) - 1U;
        memcpy(chunk, txt + off, cn);
        chunk[cn] = '\0';
        d->drawTextRaw(16, kContentY + 16 + l * 16, 12U, kColInk, -1, chunk);
    }
    d->drawTextClipped(8, kSoftY - 16, kW - 16, 12U, kColMuted, -1,
                       st.is_cas_busy() ? "Computing... ESC: Cancel" : "F1: Save->M   F3: ->Calc   F4: Bode");
    const char *sk[6] = {"->M", "", "->Calc", "Bode", "", zh ? "返回" : "Back"};
    d->drawSoftkeyBar(sk, 0, false, pressed_sk);
}

void renderPrimeMatrix(PrimeDisplay *d, const MatrixState &st,
                       const flint::input::StickyModifier &mod, int pressed_sk) noexcept {
    d->clear(kColPaper);
    drawTopBar(d, st, mod);
    switch (st.view) {
    case MatrixView::Slots:  drawSlots(d, st, pressed_sk);  break;
    case MatrixView::Editor: drawEditor(d, st, pressed_sk); break;
    case MatrixView::Tools:  drawTools(d, st, pressed_sk);  break;
    case MatrixView::Result: drawResult(d, st, pressed_sk); break;
    }
    if (st.toast[0]) d->drawToast(st.toast);
    d->flush();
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
        if (d >= 1 && d <= 9) { st.slot_grid.set_sel(static_cast<uint8_t>(d - 1)); st.open_slot(static_cast<uint8_t>(d - 1), now_ms); }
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
        const int idx = st.tool_grid.digit_to_index(flint::ui::key_to_digit(key));
        if (idx >= 0) {
            st.tool_grid.set_sel(static_cast<uint8_t>(idx));
            (void)st.run_tool(static_cast<MatrixTool>(idx), now_ms);
        }
        return;
    }

    if (key == K::F1) (void)st.save_result_to_slot(static_cast<uint8_t>((st.active_slot + 1U) % 9U), now_ms);
    else if (key == K::F3) (void)st.send_to_calc(true);
    else if (key == K::F4) (void)st.send_result_to_bode(now_ms);
    else if (key == K::F6 || key == K::On || key == K::Esc) { st.view = MatrixView::Tools; st.dirty = true; }
}

void handleTouchTap(MatrixState &st, int tx, int ty, uint32_t now_ms) noexcept {
    if (ty < kContentY || ty >= kSoftY) return;
    if (st.view == MatrixView::Slots) {
        constexpr int pad = 8;
        const int cw = (kW - pad * 4) / 3;
        const int ch = (kContentH - pad * 4) / 3;
        for (uint8_t idx = 0U; idx < 9U; ++idx) {
            const int x = pad + (idx % 3) * (cw + pad);
            const int y = kContentY + pad + (idx / 3) * (ch + pad);
            if (tx >= x && tx < x + cw && ty >= y && ty < y + ch) {
                st.slot_grid.set_sel(idx);
                st.open_slot(idx, now_ms);
                return;
            }
        }
    } else if (st.view == MatrixView::Editor && ty >= kContentY + 24) {
        const int gy0 = kContentY + 24;
        const int cw = (kW - 16) / st.cols;
        const int ch = (kSoftY - gy0 - 8) / st.rows;
        const int r = (ty - gy0) / ch;
        const int c = (tx - 8) / cw;
        if (r >= 0 && r < st.rows && c >= 0 && c < st.cols) {
            st.cur_r = static_cast<uint8_t>(r);
            st.cur_c = static_cast<uint8_t>(c);
            st.dirty = true;
        }
    } else if (st.view == MatrixView::Tools) {
        constexpr int pad = 5;
        const int cw = (kW - pad * 6) / 5;
        const int ch = (kContentH - pad * 3) / 2;
        for (uint8_t i = 0U; i < 10U; ++i) {
            const int x = pad + (i % 5) * (cw + pad);
            const int y = kContentY + pad + (i / 5) * (ch + pad);
            if (tx >= x && tx < x + cw && ty >= y && ty < y + ch) {
                st.tool_grid.set_sel(i);
                (void)st.run_tool(static_cast<MatrixTool>(i), now_ms);
                return;
            }
        }
    }
}

}  // namespace

int RunPrimeMatrix(flint::prime::PrimeDisplay *disp) {
    if (!disp || !disp->hasBuffer()) return PRIME_MATRIX_HOME;
    MatrixState *st = new (std::nothrow) MatrixState();
    if (!st) return PRIME_MATRIX_HOME;

    st->init(ui_is_zh());
    flint::input::StickyModifier mod{};
    TouchTracker touch{};

    while (st->exit_state == MatrixExit::Running) {
        st->tick(flint::pal::os::ticks_ms());
        if (st->dirty) {
            st->dirty = false;
            renderPrimeMatrix(disp, *st, mod, touch.pressed_softkey);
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

        flint::pal::KeyEvent kev{};
        while (st->exit_state == MatrixExit::Running && flint::pal::input::pop_event(kev)) {
            if (!kev.pressed) continue;
            SystemNotifyUserActivity();
            dispatchKey(*st, kev.key, mod, flint::pal::os::ticks_ms());
        }
        flint::pal::TouchEvent tev{};
        while (st->exit_state == MatrixExit::Running && flint::pal::touch::pop_event(tev)) {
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
                        dispatchKey(*st, kSk[sk], mod, flint::pal::os::ticks_ms());
                    }
                } else {
                    handleTouchTap(*st, tev.x, tev.y, flint::pal::os::ticks_ms());
                }
            }
        }
        flint::pal::os::sleep_ms(st->is_cas_busy() ? 20U : 16U);
    }

    const MatrixExit ex = st->exit_state;
    st->shutdown_resources();
    delete st;
    if (ex == MatrixExit::Shutdown) return PRIME_MATRIX_SHUTDOWN;
    if (ex == MatrixExit::Handoff)  return PRIME_MATRIX_HANDOFF;
    return PRIME_MATRIX_HOME;
}
