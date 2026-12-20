/**
 * @file Frontends/prime/PrimeSystemUI.cpp
 * @brief HP Prime 320x240 RGB565 desktop UI following authentic HP 39GII visual style.
 */
#include "PrimeUI.h"
#include "PrimeCalcApp.h"
#include "PrimeDisplay.hpp"
#include "PrimeSurfaceApp.h"

#include "SystemConfig.h"
#include "UI_Language.h"
#include "UI_build_stamp.h"
#include "flint_emblem.h"
#include "input/InputHelpers.hpp"
#include "pal/caps.hpp"
#include "pal/display.hpp"
#include "pal/fs.hpp"
#include "pal/input.hpp"
#include "pal/keymap.hpp"
#include "pal/os.hpp"
#include "pal/power.hpp"
#include "pal/sysinfo.hpp"
#include "pal/touch.hpp"
#include "system/SystemState.hpp"
#include "timestamp.h"

#include <stdio.h>
#include <string.h>

volatile bool UIForceRefresh = false;

namespace {

using namespace flint::prime;
using flint::input::AlphaMode;
using flint::sys::FmEntry;
using flint::sys::FmNotice;
using flint::sys::InputContext;
using flint::sys::Page;
using flint::sys::SettingRow;
using flint::sys::ShutdownStatus;
using flint::sys::SideEffect;
using flint::sys::SysCmdKind;
using flint::sys::SysCommand;
using flint::sys::SystemState;
using flint::sys::ViewerError;

static PrimeDisplay g_disp;
static SystemState g_sys;
static flint::input::StickyModifier g_mod;
static uint8_t g_dirty = flint::sys::kDirtyFull;
static bool g_cursor_visible = true;
static uint32_t g_cursor_toggle_ms = 0U;

// Ink-on-paper terminal buffer matching 39GII SimpShell dimensions scaled to 320x240.
constexpr int kTermCols = 51;
constexpr int kTermRows = 18;
static char g_term_buf[kTermRows][kTermCols + 1]{};
static int g_term_cx = 0;
static int g_term_cy = 0;
static bool g_term_inited = false;
static char g_term_in[80]{};
static int g_term_in_len = 0;

// 2+4 asymmetric 39GII launcher geometry (x=8..311, y=28..203).
constexpr int kBigX = 8;
constexpr int kBigW = 146;
constexpr int kBigH = 84;
constexpr int kRow0Y = 28;
constexpr int kRow1Y = 120;
constexpr int kSmallW = 70;
constexpr int kSmallH = 84;
constexpr int kSmallX0 = 162;
constexpr int kSmallX1 = 240;

static const char *desktopTitle(Page p) noexcept {
    switch (p) {
    case Page::Apps:  return UI_TAB_APPS;
    case Page::Files: return UI_TAB_FILES;
    case Page::Term:  return UI_TAB_TERM;
    case Page::Sys:   return UI_TAB_SYS;
    case Page::Set:   return UI_TAB_SET;
    case Page::Info:  return UI_TAB_INFO;
    default:          return UI_APP_TITLE;
    }
}

static const char *displayFilePath(const char *s, char *out, size_t cap) noexcept {
    if (!s || !out || cap == 0U) return "";
    size_t i = 0U;
    while (*s && i + 1U < cap) {
        const unsigned char ch = static_cast<unsigned char>(*s++);
        out[i++] = (ch >= 0x20U && ch <= 0x7EU) ? static_cast<char>(ch) : '?';
    }
    out[i] = '\0';
    return out;
}

static const char *activeTopTitle(char *escaped, size_t cap) noexcept {
    if (g_sys.page() == Page::Files) {
        if (g_sys.viewer_active()) {
            const char *name = g_sys.viewer_name();
            return displayFilePath((name && *name) ? name : UI_TAB_FILES, escaped, cap);
        }
        const char *path = g_sys.fm_path();
        return displayFilePath((path && *path) ? path : "/", escaped, cap);
    }
    return desktopTitle(g_sys.page());
}

static const char *fmNoticeText(FmNotice n) noexcept {
    switch (n) {
    case FmNotice::Oom:       return UI_FILES_OOM;
    case FmNotice::ReadErr:   return UI_FILES_READ_ERR;
    case FmNotice::PathLong:  return UI_FILES_PATH_LONG;
    case FmNotice::DeleteErr: return UI_FILES_DELETE_ERR;
    default:                  return nullptr;
    }
}

static const char *viewerErrorText(ViewerError err) noexcept {
    switch (err) {
    case ViewerError::ReadErr: return UI_VIEWER_ERR;
    case ViewerError::Oom:     return UI_FILES_OOM;
    default:                   return nullptr;
    }
}

static inline const char *capNA() noexcept {
    return ui_tr("N/A", "无");
}

void termScroll() {
    for (int r = 1; r < kTermRows; ++r) {
        memcpy(g_term_buf[r - 1], g_term_buf[r], kTermCols + 1);
    }
    g_term_buf[kTermRows - 1][0] = '\0';
    g_term_cy = kTermRows - 1;
}

void termClear() {
    for (int r = 0; r < kTermRows; ++r) {
        memset(g_term_buf[r], 0, sizeof(g_term_buf[r]));
    }
    g_term_cx = 0;
    g_term_cy = 0;
}

void termPuts(const char *s) {
    if (!s) return;
    while (*s) {
        const char ch = *s++;
        if (ch == '\r') continue;
        if (ch == '\n') {
            g_term_cx = 0;
            if (++g_term_cy >= kTermRows) termScroll();
            continue;
        }
        if (ch == '\b') {
            if (g_term_cx > 0) {
                --g_term_cx;
                g_term_buf[g_term_cy][g_term_cx] = '\0';
            } else if (g_term_cy > 0) {
                --g_term_cy;
                g_term_cx = static_cast<int>(strlen(g_term_buf[g_term_cy]));
            }
            continue;
        }
        const unsigned char uc = static_cast<unsigned char>(ch);
        if (g_term_cx >= kTermCols) {
            g_term_cx = 0;
            if (++g_term_cy >= kTermRows) termScroll();
        }
        g_term_buf[g_term_cy][g_term_cx++] = (uc >= 0x20U && uc <= 0x7EU) ? ch : '.';
        g_term_buf[g_term_cy][g_term_cx] = '\0';
    }
}

void initTerm() {
    if (g_term_inited) return;
    g_term_inited = true;
    termClear();
    termPuts("FlintOS Terminal\nType 'help' for commands.\n> ");
}

flint::sys::TermOutput makeTermOut() {
    return flint::sys::TermOutput{
        .ctx = nullptr,
        .puts = [](void *, const char *s) { termPuts(s); },
        .clear = [](void *) { termClear(); },
    };
}

void drawTopBar() {
    g_disp.setClip(0, kTopY, kW - 1, kTopY + kTopH - 1);
    g_disp.fillRect(0, kTopY, kW, kTopH, kColInk);

    // Right-to-left status cluster matching 39GII UICore.cpp.
    int rx = kW - 6;
    char hm[8];
    SystemState::format_time_hm(hm, sizeof(hm));
    rx -= g_disp.measureTextPx(hm, 8);
    g_disp.drawTextRaw(rx, kTopY + 6, 8, kColWhite, -1, hm);

    if constexpr (flint::pal::caps().has_battery) {
        rx -= 8;
        const auto batt = flint::pal::power::battery_status();
        char bbuf[16];
        if (batt.external_power) {
            snprintf(bbuf, sizeof(bbuf), "USB");
        } else {
            snprintf(bbuf, sizeof(bbuf), "%lu.%luV",
                     static_cast<unsigned long>(batt.mv / 1000U),
                     static_cast<unsigned long>((batt.mv % 1000U) / 100U));
        }
        rx -= g_disp.measureTextPx(bbuf, 8);
        g_disp.drawTextRaw(rx, kTopY + 6, 8, batt.low_battery ? kColDanger : kColPillBg, -1, bbuf);
    }

    if constexpr (flint::pal::caps().has_swap) {
        flint::pal::sysinfo::MemStats mem{};
        flint::pal::sysinfo::get_mem_stats(mem);
        if (mem.swap_enabled) {
            rx -= 7;
            rx -= g_disp.measureTextPx("SWP", 8);
            g_disp.drawTextRaw(rx, kTopY + 6, 8, kColPillBg, -1, "SWP");
        }
    }

    if constexpr (flint::pal::caps().has_power_save) {
        const char ps = config_get_power_save();
        if (ps == 'S' || ps == 'L') {
            rx -= 7;
            char ps_s[2] = {ps, '\0'};
            rx -= 6;
            g_disp.drawTextRaw(rx, kTopY + 6, 8, kColWhite, -1, ps_s);
        }
    }

    if (g_mod.has_alpha()) {
        rx -= 24;
        g_disp.fillRect(rx, kTopY + 3, 18, 14, kColPillBg);
        g_disp.drawTextCentered(rx, kTopY + 6, 18, 8, kColBlack, -1,
                                g_mod.alpha() == AlphaMode::Upper ? "AZ" : "az");
    }
    if (g_mod.has_shift()) {
        rx -= 24;
        g_disp.fillRect(rx, kTopY + 3, 18, 14, kColShift);
        g_disp.drawTextCentered(rx, kTopY + 6, 18, 8, kColBlack, -1, "SH");
    }

    // Left title clipped cleanly before status cluster.
    const int max_title_w = rx - 12;
    if (max_title_w > 16) {
        char escaped[48];
        const char *title = activeTopTitle(escaped, sizeof(escaped));
        g_disp.drawTextClipped(6, kTopY + 4, max_title_w, 12, kColWhite, -1, title);
        if (g_sys.page() == Page::Apps) {
            const char *vkey = flint::pal::keymap::labels().views;
            const int x = 6 + g_disp.measureTextPx(UI_TAB_APPS, 12) + 14;
            const char *target = desktopTitle(g_sys.last_desktop_page());
            const int label_x = x + g_disp.measureTextPx(vkey, 8) + 6;
            if (label_x + g_disp.measureTextPx(target, 12) <= rx - 6) {
                g_disp.drawTextRaw(x, kTopY + 6, 8, kColPillBg, -1, vkey);
                g_disp.drawTextRaw(label_x, kTopY + 4, 12, kColWhite, -1, target);
            }
        }
    }
    g_disp.resetClip();
}

void drawDesktopSoftkeys() {
    const char *labels[6];
    int active_idx = -1;
    if (g_sys.page() == Page::Files && g_sys.viewer_active()) {
        labels[0] = UI_SK_TOP;
        labels[1] = UI_SK_PGUP;
        labels[2] = UI_SK_PGDN;
        labels[3] = "";
        labels[4] = "";
        labels[5] = UI_SK_BACK;
    } else if (g_sys.page() == Page::Set && g_sys.clock_edit_mode()) {
        labels[0] = "-";
        labels[1] = "+";
        labels[2] = "<";
        labels[3] = ">";
        labels[4] = "";
        labels[5] = UI_SK_DONE;
        active_idx = 5;
    } else {
        for (int i = 0; i < 6; ++i) {
            labels[i] = desktopTitle(static_cast<Page>(i));
        }
        active_idx = static_cast<int>(g_sys.page());
    }
    g_disp.drawSoftkeyBar(labels, active_idx);
}

void drawMicroIcon(int cx, int cy, int tile_idx, uint16_t col) {
    // 20x16 vector icons matching 39GII micro-icon language scaled cleanly for 320x240.
    const int x = cx - 10;
    const int y = cy - 8;
    switch (tile_idx) {
    case 1:  // Folder (Files)
        g_disp.drawRect(x, y + 1, 8, 4, col, col);
        g_disp.drawRoundRect(x, y + 4, 20, 12, col, -1);
        g_disp.drawRoundRect(x + 1, y + 5, 18, 10, col, -1);
        break;
    case 2:  // Terminal >_ (Term)
        g_disp.drawRoundRect(x, y, 20, 16, col, -1);
        g_disp.drawLine(x + 4, y + 4, x + 8, y + 8, col);
        g_disp.drawLine(x + 8, y + 8, x + 4, y + 12, col);
        g_disp.drawLine(x + 5, y + 4, x + 9, y + 8, col);
        g_disp.drawLine(x + 9, y + 8, x + 5, y + 12, col);
        g_disp.drawHLine(x + 10, x + 15, y + 11, col);
        g_disp.drawHLine(x + 10, x + 15, y + 12, col);
        break;
    case 3:  // System Monitor Bars (Sys)
        g_disp.drawRoundRect(x, y, 20, 16, col, -1);
        g_disp.fillRect(x + 4, y + 9, 3, 4, col);
        g_disp.fillRect(x + 9, y + 6, 3, 7, col);
        g_disp.fillRect(x + 14, y + 3, 3, 10, col);
        break;
    case 4:  // Settings Sliders (Set)
        g_disp.drawHLine(x, x + 19, y + 4, col);
        g_disp.drawHLine(x, x + 19, y + 5, col);
        g_disp.fillRect(x + 4, y + 1, 4, 8, col);
        g_disp.drawHLine(x, x + 19, y + 12, col);
        g_disp.drawHLine(x, x + 19, y + 13, col);
        g_disp.fillRect(x + 12, y + 9, 4, 8, col);
        break;
    default:
        break;
    }
}

void drawAppTile(int y, bool surface) {
    const bool selected = (g_sys.home_sel() == (surface ? 3 : 0));
    const uint16_t fg = selected ? kColWhite : kColInk;
    const uint16_t bg = selected ? kColInk : kColSurface;
    const uint16_t border = selected ? kColInk : kColBorder;
    g_disp.drawRoundRect(kBigX, y, kBigW, kBigH, border, bg);

    const int cx = kBigX + 34;
    const int cy = y + kBigH / 2;
    if (surface) {
        // Clean isometric saddle wireframe matching 39GII 3D tile without pinched overlap.
        for (int i = -2; i <= 2; ++i) {
            for (int j = -2; j <= 1; ++j) {
                const int px = cx + 5 * (i - j);
                const int ph = cy + 3 * (i + j);
                const int a = (i * i - j * j);
                const int b = a - (2 * j + 1);
                g_disp.drawLine(px, ph + a, px - 5, ph + 3 + b, fg);
                g_disp.drawLine(2 * cx - px, ph - a, 2 * cx - px + 5, ph + 3 - b, fg);
            }
        }
    } else {
        static constexpr int8_t kWave[13] = {0, -8, -14, -17, -14, -8, 0, 8, 14, 17, 14, 8, 0};
        const uint16_t axis = selected ? kColMuted : kColBorder;
        g_disp.drawHLine(kBigX + 10, kBigX + 58, cy, axis);
        g_disp.drawVLine(cx, y + 18, y + kBigH - 18, axis);
        for (int i = 0; i < 12; ++i) {
            g_disp.drawLine(kBigX + 10 + 4 * i, cy + kWave[i],
                            kBigX + 14 + 4 * i, cy + kWave[i + 1], fg);
            g_disp.drawLine(kBigX + 10 + 4 * i, cy + kWave[i] + 1,
                            kBigX + 14 + 4 * i, cy + kWave[i + 1] + 1, fg);
        }
    }

    const char *title = surface ? UI_APP_3D : UI_APP_CALC;
    char sub_buf[32];
    const char *sub = UI_APPS_SUB_3D;
    if (!surface) {
        if (!ui_is_zh()) {
            snprintf(sub_buf, sizeof(sub_buf), UI_APPS_SUB_CAS_EN, flint::pal::keymap::labels().apps);
            sub = sub_buf;
        } else {
            sub = UI_APPS_SUB_CAS_CN;
        }
    }
    const bool zh_sub = hasNonAscii(sub);
    g_disp.drawTextRaw(kBigX + 66, y + 24, 12, fg, -1, title);
    g_disp.drawTextClipped(kBigX + 66, y + 46, kBigW - 72, zh_sub ? 12 : 8,
                           selected ? kColSurface : kColMuted, -1, sub);
}

void drawAppsContent() {
    g_disp.fillRect(0, kContentY, kW, kContentH, kColWhite);
    drawAppTile(kRow0Y, false);
    drawAppTile(kRow1Y, true);

    const char *tile_labels[4] = {UI_TAB_FILES, UI_TAB_TERM, UI_TAB_SYS, UI_TAB_SET};
    const int tx_col[2] = {kSmallX0, kSmallX1};
    const int ty_row[2] = {kRow0Y, kRow1Y};
    const int sel_map[4] = {1, 2, 4, 5};

    for (int t = 0; t < 4; ++t) {
        const int tx = tx_col[t & 1];
        const int ty = ty_row[t >> 1];
        const bool focused = (g_sys.home_sel() == sel_map[t]);
        const uint16_t fg = focused ? kColWhite : kColText;
        g_disp.drawRoundRect(tx, ty, kSmallW, kSmallH,
                             focused ? kColInk : kColBorder,
                             focused ? kColInk : kColSurface);
        drawMicroIcon(tx + kSmallW / 2, ty + 30, t + 1, fg);
        g_disp.drawTextCentered(tx + 4, ty + 54, kSmallW - 8, 12, fg, -1, tile_labels[t]);
    }
}

void drawViewerContent() {
    g_disp.fillRect(0, kContentY, kW, kContentH, kColWhite);
    const char *verr = viewerErrorText(g_sys.viewer_error());
    if (verr) {
        g_disp.drawTextCentered(8, kContentY + (kContentH - 12) / 2, kW - 16, 12, kColMuted, -1, verr);
        return;
    }
    const char *vbuf = g_sys.viewer_buf();
    const uint16_t *line_ofs = g_sys.viewer_line_ofs();
    const uint32_t line_count = g_sys.viewer_line_count();
    if (line_count == 0U || !vbuf || !line_ofs) {
        g_disp.drawTextCentered(8, kContentY + (kContentH - 12) / 2, kW - 16, 12, kColMuted, -1, UI_VIEWER_EMPTY);
        return;
    }

    const uint32_t vlen = g_sys.viewer_len();
    const uint32_t vtop = g_sys.viewer_top();
    const uint32_t vfsz = g_sys.viewer_file_size();
    const bool truncated = (vfsz > SystemState::kViewerMaxBytes);
    const uint32_t vis = g_sys.viewport().viewer_visible_lines;
    constexpr int line_h = 10;

    for (uint32_t r = 0U; r < vis; ++r) {
        const uint32_t li = vtop + r;
        if (li >= line_count) break;
        const uint32_t ofs = line_ofs[li];
        uint32_t end = line_ofs[li + 1U];
        if (end > vlen) end = vlen;

        int x = 6;
        const int y = kContentY + 6 + static_cast<int>(r) * line_h;
        for (uint32_t p = ofs; p < end && x < kW - 10; ++p) {
            unsigned char ch = static_cast<unsigned char>(vbuf[p]);
            if (ch == '\r' || ch == '\n') break;
            if (ch == '\t') ch = ' ';
            else if (ch < 0x20U || ch > 0x7EU) ch = '.';
            g_disp.drawCharAscii(x, y, static_cast<char>(ch), 8, kColText, -1);
            x += 6;
        }
    }

    if (truncated) {
        char tbuf[64], fsz[16];
        SystemState::format_human_size(vfsz, fsz, sizeof(fsz));
        snprintf(tbuf, sizeof(tbuf), UI_VIEWER_PREVIEW_FMT, fsz);
        g_disp.fillRect(0, kSoftY - 18, kW - 6, 18, kColSurface);
        g_disp.drawHLine(0, kW - 7, kSoftY - 18, kColBorder);
        g_disp.drawTextCentered(4, kSoftY - 15, kW - 14, hasNonAscii(tbuf) ? 12 : 8, kColMuted, -1, tbuf);
    }
    if (line_count > vis) {
        g_disp.drawScrollbar(kW - 5, kContentY + 4, kContentH - 8, line_count, vis, vtop);
    }
}

void drawFilesContent() {
    if (g_sys.viewer_active()) {
        drawViewerContent();
        return;
    }

    g_disp.fillRect(0, kContentY, kW, kContentH, kColWhite);

    // Breadcrumb header bar (18px).
    constexpr int hdr_h = 18;
    constexpr int row_h = 18;
    g_disp.fillRect(0, kContentY, kW, hdr_h - 1, kColSurface);
    g_disp.drawHLine(0, kW - 1, kContentY + hdr_h - 1, kColBorder);

    const uint32_t count = g_sys.fm_count();
    const uint32_t sel = g_sys.fm_sel();
    const uint32_t scroll = g_sys.fm_scroll();
    const FmEntry *entries = g_sys.fm_entries();
    const char *notice = fmNoticeText(g_sys.fm_notice());
    const uint32_t vis = g_sys.viewport().files_visible_rows;

    char cbuf[24];
    snprintf(cbuf, sizeof(cbuf), "%lu %s", static_cast<unsigned long>(count), UI_FILES_ITEMS);
    const uint8_t cf = hasNonAscii(cbuf) ? 12 : 8;
    const int cw = g_disp.measureTextPx(cbuf, cf);
    g_disp.drawTextRaw(kW - 6 - cw, kContentY + (cf == 12 ? 3 : 5), cf, kColMuted, -1, cbuf);
    const int max_pw = kW - 16 - cw;
    if (max_pw > 20) {
        if (count > 0U && notice) {
            g_disp.drawTextClipped(6, kContentY + 3, max_pw, 12, kColText, -1, notice);
        } else {
            char escaped[48];
            const char *pstr = displayFilePath(g_sys.fm_path(), escaped, sizeof(escaped));
            g_disp.drawTextClipped(6, kContentY + 5, max_pw, 8, kColText, -1, pstr);
        }
    }

    if (!flint::pal::fs::is_mounted()) {
        g_disp.drawTextCentered(8, kContentY + hdr_h + 72, kW - 16, 12, kColMuted, -1, UI_FILES_NO_FS);
        return;
    }
    if (count == 0U || !entries) {
        g_disp.drawTextCentered(8, kContentY + hdr_h + 72, kW - 16, 12, kColMuted, -1,
                                notice ? notice : UI_FILES_EMPTY);
        return;
    }

    const bool has_sb = (count > vis);
    const int row_right = has_sb ? (kW - 8) : (kW - 3);
    const int y0 = kContentY + hdr_h + 2;

    for (uint32_t r = 0U; r < vis; ++r) {
        const uint32_t idx = scroll + r;
        if (idx >= count) break;
        const int ry = y0 + static_cast<int>(r) * row_h;
        const bool selected = (idx == sel);
        if (selected) {
            g_disp.drawRoundRect(3, ry, row_right - 3, row_h - 1, kColInk, kColFocusBg);
        } else {
            g_disp.fillRect(0, ry, row_right + 1, row_h - 1, (r & 1U) ? kColAltRow : kColWhite);
        }

        const uint16_t fg = selected ? kColWhite : kColText;
        const uint16_t muted = selected ? kColPillBg : kColMuted;
        const FmEntry &e = entries[idx];
        if (e.is_dir) {
            g_disp.drawTextRaw(8, ry + 5, 8, muted, -1, "[D]");
        }
        int name_right = row_right - 6;
        if (!e.is_dir) {
            char sz[16];
            SystemState::format_human_size(e.size, sz, sizeof(sz));
            const int sw = g_disp.measureTextPx(sz, 8);
            g_disp.drawTextRaw(row_right - 6 - sw, ry + 5, 8, muted, -1, sz);
            name_right -= sw + 10;
        }
        const int name_x = 30;
        if (name_right > name_x + 12 && e.name) {
            char escaped[64];
            g_disp.drawTextClipped(name_x, ry + 3, name_right - name_x, 12, fg, -1,
                                   displayFilePath(e.name, escaped, sizeof(escaped)));
        }
    }
    if (has_sb) {
        g_disp.drawScrollbar(kW - 5, y0, static_cast<int>(vis) * row_h, count, vis, scroll);
    }
}

void drawTermContent() {
    initTerm();
    g_disp.fillRect(0, kContentY, kW, kContentH, kColWhite);
    constexpr int x0 = 6;
    constexpr int y0 = kContentY + 6;
    constexpr int lh = 10;
    for (int r = 0; r < kTermRows; ++r) {
        if (g_term_buf[r][0] != '\0') {
            g_disp.drawTextRaw(x0, y0 + r * lh, 8, kColText, -1, g_term_buf[r]);
        }
    }
    if (g_cursor_visible && g_term_cy < kTermRows && g_term_cx <= kTermCols) {
        const int cx = x0 + g_term_cx * 6;
        const int cy = y0 + g_term_cy * lh;
        g_disp.drawVLine(cx, cy, cy + 8, kColInk);
    }
}

void drawMetricBlock(int y, const char *label, const char *val_str, uint32_t pct) {
    g_disp.drawTextRaw(10, y, 12, kColText, -1, label);
    const bool zh_v = hasNonAscii(val_str);
    const uint8_t vf = zh_v ? 12 : 8;
    g_disp.drawTextRight(kW - 10, y + (zh_v ? 0 : 2), vf, kColMuted, -1, val_str);
    g_disp.drawProgressBar(10, y + 16, kW - 20, 9, pct);
}

void drawSysContent() {
    g_disp.fillRect(0, kContentY, kW, kContentH, kColWhite);
    flint::pal::sysinfo::MemStats mem{};
    flint::pal::sysinfo::get_mem_stats(mem);

    char vbuf[40];
    // 1. RAM
    uint32_t ram_pct = 0U;
    if (mem.heap_total_bytes > 0U) {
        const uint32_t used = mem.heap_used_bytes / 1024U;
        const uint32_t tot = mem.heap_total_bytes / 1024U;
        ram_pct = tot ? (used * 100U / tot) : 0U;
        snprintf(vbuf, sizeof(vbuf), "%lu/%lu KB",
                 static_cast<unsigned long>(used), static_cast<unsigned long>(tot));
    } else {
        snprintf(vbuf, sizeof(vbuf), "%s", capNA());
    }
    drawMetricBlock(kContentY + 14, UI_SYS_RAM, vbuf, ram_pct);

    // 2. ZRAM
    uint32_t zpct = 0U;
    if constexpr (flint::pal::caps().has_zram) {
        const uint32_t ztot = mem.zram_total_bytes / 1024U;
        const uint32_t zused = mem.zram_used_bytes / 1024U;
        zpct = ztot ? (zused * 100U / ztot) : 0U;
        snprintf(vbuf, sizeof(vbuf), "%lu/%lu KB (%.2f)",
                 static_cast<unsigned long>(zused), static_cast<unsigned long>(ztot),
                 static_cast<double>(mem.zram_comp_rate));
    } else {
        snprintf(vbuf, sizeof(vbuf), "%s", capNA());
    }
    drawMetricBlock(kContentY + 54, UI_SYS_ZRAM, vbuf, zpct);

    // 3. Disk
    uint32_t dpct = 0U;
    if (g_sys.sys_disk_valid() && g_sys.sys_disk_total_kb() > 0U) {
        const uint32_t used_kb = g_sys.sys_disk_used_kb();
        const uint32_t total_kb = g_sys.sys_disk_total_kb();
        dpct = static_cast<uint32_t>((static_cast<uint64_t>(used_kb) * 100ULL) / total_kb);
        snprintf(vbuf, sizeof(vbuf), "%lu.%lu/%lu.%lu MB",
                 static_cast<unsigned long>(used_kb / 1024U),
                 static_cast<unsigned long>(((used_kb % 1024U) * 10U) / 1024U),
                 static_cast<unsigned long>(total_kb / 1024U),
                 static_cast<unsigned long>(((total_kb % 1024U) * 10U) / 1024U));
    } else {
        snprintf(vbuf, sizeof(vbuf), "%s", UI_SYS_NA);
    }
    drawMetricBlock(kContentY + 94, UI_SYS_DISK, vbuf, dpct);

    // 4. Bottom 2-row hardware strip: aligned 2-column grid with crisp 1px divider & consistent N/A gray.
    g_disp.drawRoundRect(8, 152, kW - 16, 56, kColBorder, kColSurface);
    g_disp.drawVLine(176, 160, 200, kColBorder);

    const auto drawKv = [&](int x, int max_w, int y, const char *k, const char *v, bool is_na) {
        char kbuf[24];
        snprintf(kbuf, sizeof(kbuf), "%s: ", k);
        const bool zh_k = hasNonAscii(kbuf);
        const uint8_t kf = zh_k ? 12 : 8;
        const int kw = g_disp.measureTextPx(kbuf, kf);
        g_disp.drawTextRaw(x, y, kf, kColText, -1, kbuf);
        const bool zh_v = hasNonAscii(v);
        const uint8_t vf = zh_v ? 12 : 8;
        g_disp.drawTextClipped(x + kw, y, max_w - kw, vf, is_na ? kColMuted : kColText, -1, v);
    };

    char cpu_str[28];
    const uint32_t mhz = flint::pal::power::cpu_freq_mhz();
    const bool cpu_na = false;
    if (mhz > 0U) {
        if constexpr (flint::pal::caps().has_dvfs) {
            const auto st = flint::pal::power::perf_status();
            snprintf(cpu_str, sizeof(cpu_str), "%lu MHz P%u",
                     static_cast<unsigned long>(mhz), static_cast<unsigned>(st.level));
        } else {
            snprintf(cpu_str, sizeof(cpu_str), "%lu MHz", static_cast<unsigned long>(mhz));
        }
    } else {
        snprintf(cpu_str, sizeof(cpu_str), "%s", flint::pal::caps().platform_name);
    }
    drawKv(16, 154, 163, UI_SYS_CPU, cpu_str, cpu_na);

    char temp_str[16];
    bool temp_na = true;
    if constexpr (flint::pal::caps().has_temp_sensor) {
        snprintf(temp_str, sizeof(temp_str), "%ldC", static_cast<long>(flint::pal::power::core_temp_c()));
        temp_na = false;
    } else {
        snprintf(temp_str, sizeof(temp_str), "%s", capNA());
    }
    drawKv(186, 118, 163, UI_SYS_TEMP, temp_str, temp_na);

    char batt_str[20];
    bool batt_na = true;
    if constexpr (flint::pal::caps().has_battery) {
        const auto batt = flint::pal::power::battery_status();
        if (batt.external_power) snprintf(batt_str, sizeof(batt_str), "USB");
        else snprintf(batt_str, sizeof(batt_str), "%lu mV", static_cast<unsigned long>(batt.mv));
        batt_na = false;
    } else {
        snprintf(batt_str, sizeof(batt_str), "%s", capNA());
    }
    drawKv(16, 154, 185, UI_SYS_BATT, batt_str, batt_na);

    char hbuf[28] = "";
    const bool has_h = (flint::pal::sysinfo::format_heap_detail(hbuf, sizeof(hbuf)) > 0U);
    drawKv(186, 118, 185, UI_SYS_HEAP, has_h ? hbuf : capNA(), !has_h);
}

void drawSetContent() {
    g_disp.fillRect(0, kContentY, kW, kContentH, kColWhite);

    constexpr int kSetCount = static_cast<int>(SettingRow::Count);
    const char *row_labels[kSetCount] = {
        UI_SET_LANG, UI_SET_PWR, UI_SET_CONTRAST, UI_SET_AUTOOFF,
        UI_SET_SWAP, UI_SET_AUTO_CAS, UI_SET_CLOCK, UI_SET_CHARGE,
    };

    const int vis = static_cast<int>(g_sys.viewport().settings_visible_rows);
    const int sel = g_sys.set_sel();
    const int scroll = g_sys.set_scroll();
    const bool clock_edit = g_sys.clock_edit_mode();
    const int clock_field = g_sys.clock_edit_field();

    constexpr int row_x = 6;
    constexpr int row_w = kW - 16;
    constexpr int row_h = 22;
    constexpr int y0 = kContentY + 10;
    constexpr int rx_end = row_x + row_w - 8;

    for (int r = 0; r < vis; ++r) {
        const int idx = scroll + r;
        if (idx >= kSetCount) break;
        const int ry = y0 + r * row_h;
        const bool focused = (idx == sel);

        if (focused) {
            g_disp.drawRoundRect(row_x, ry, row_w, row_h - 1, kColInk, kColFocusBg);
        } else if (r + 1 < vis) {
            g_disp.drawHLine(row_x + 6, row_x + row_w - 6, ry + row_h - 1, kColSurface);
        }

        const uint16_t fg = focused ? kColWhite : kColText;
        const uint16_t muted = focused ? kColPillBg : kColMuted;
        g_disp.drawTextClipped(row_x + 8, ry + 5, 148, 12, fg, -1, row_labels[idx]);

        switch (static_cast<SettingRow>(idx)) {
        case SettingRow::Language:
            g_disp.drawTextRight(rx_end, ry + 5, 12, fg, -1, UI_LANG_NAME);
            break;
        case SettingRow::Power:
            if constexpr (flint::pal::caps().has_power_save) {
                const char ps = config_get_power_save();
                const char *v = (ps == 'S') ? UI_SET_PWR_SAVE
                              : (ps == 'L') ? UI_SET_PWR_LOW : UI_SET_PWR_MAX;
                g_disp.drawTextRight(rx_end, ry + 5, 12, fg, -1, v);
            } else {
                g_disp.drawTextRight(rx_end, ry + 5, 12, muted, -1, capNA());
            }
            break;
        case SettingRow::Contrast:
            if constexpr (flint::pal::caps().has_contrast) {
                char cbuf[16];
                snprintf(cbuf, sizeof(cbuf), "%u", static_cast<unsigned>(config_get_contrast()));
                g_disp.drawTextRight(rx_end, ry + 5, 12, fg, -1, cbuf);
            } else {
                g_disp.drawTextRight(rx_end, ry + 5, 12, muted, -1, capNA());
            }
            break;
        case SettingRow::AutoOff:
            if constexpr (flint::pal::caps().has_battery) {
                const uint8_t mins = static_cast<uint8_t>(config_get_auto_off_min());
                char abuf[24];
                if (mins == 0U) snprintf(abuf, sizeof(abuf), "%s", UI_SET_PWR_OFF);
                else snprintf(abuf, sizeof(abuf), UI_SET_AUTOOFF_FMT, static_cast<unsigned>(mins));
                g_disp.drawTextRight(rx_end, ry + 5, 12, fg, -1, abuf);
            } else {
                g_disp.drawTextRight(rx_end, ry + 5, 12, muted, -1, capNA());
            }
            break;
        case SettingRow::MemSwap:
            if constexpr (flint::pal::caps().has_swap) {
                flint::pal::sysinfo::MemStats mem{};
                flint::pal::sysinfo::get_mem_stats(mem);
                g_disp.drawToggle(rx_end - 22, ry + 5, mem.swap_enabled, focused);
                if ((mem.swap_enabled && !config_get_enable_mem_swap()) ||
                    g_sys.swap_reboot_notice_active(flint::pal::os::ticks_ms())) {
                    g_disp.drawTextRight(rx_end - 28, ry + 5, 12, muted, -1, UI_SET_SWAP_REBOOT);
                }
            } else {
                g_disp.drawTextRight(rx_end, ry + 5, 12, muted, -1, capNA());
            }
            break;
        case SettingRow::AutoStart: {
            const char *am = (config_get_auto_start() == AUTO_START_CALC) ? UI_APP_CALC : UI_SET_PWR_OFF;
            g_disp.drawTextRight(rx_end, ry + 5, 12, fg, -1, am);
            break;
        }
        case SettingRow::Clock: {
            const uint32_t sec = flint::pal::power::rtc_get_sec();
            char hh[4], mm[4], ss[4];
            snprintf(hh, sizeof(hh), "%02lu", static_cast<unsigned long>((sec / 3600U) % 24U));
            snprintf(mm, sizeof(mm), "%02lu", static_cast<unsigned long>((sec / 60U) % 60U));
            snprintf(ss, sizeof(ss), "%02lu", static_cast<unsigned long>(sec % 60U));
            const char *parts[3] = {hh, mm, ss};
            int cx = rx_end - 48;
            for (int f = 0; f < 3; ++f) {
                const bool ed = (clock_edit && focused && clock_field == f);
                if (ed) {
                    g_disp.drawRoundRect(cx - 1, ry + 3, 14, 16, kColWhite, kColWhite);
                    g_disp.drawTextRaw(cx, ry + 5, 12, kColInk, -1, parts[f]);
                } else {
                    g_disp.drawTextRaw(cx, ry + 5, 12, fg, -1, parts[f]);
                }
                cx += 12;
                if (f < 2) {
                    g_disp.drawTextRaw(cx, ry + 5, 12, muted, -1, ":");
                    cx += 6;
                }
            }
            break;
        }
        case SettingRow::UsbCharge:
            if constexpr (flint::pal::caps().has_usb_charge) {
                g_disp.drawToggle(rx_end - 22, ry + 5, config_get_enable_charge(), focused);
            } else if constexpr (!flint::pal::caps().has_battery) {
                g_disp.drawTextRight(rx_end, ry + 5, 12, muted, -1, capNA());
            } else {
                const char *ltxt = UI_SET_LOCKED_OFF;
                const uint8_t lf = hasNonAscii(ltxt) ? 12 : 8;
                const int lw = g_disp.measureTextPx(ltxt, lf);
                const int pw = lw + 10;
                const int px = rx_end - pw;
                g_disp.drawRoundRect(px, ry + 3, pw, 16,
                                     focused ? kColPillBg : kColBorder,
                                     focused ? kColInk : kColSurface);
                g_disp.drawTextRaw(px + 5, ry + (lf == 12 ? 5 : 7), lf,
                                   focused ? kColPillBg : kColMuted, -1, ltxt);
            }
            break;
        default:
            break;
        }
    }
    g_disp.drawScrollbar(kW - 5, y0, vis * row_h, kSetCount, vis, static_cast<uint32_t>(scroll));
}

void drawInfoContent() {
    g_disp.fillRect(0, kContentY, kW, kContentH, kColWhite);
    const bool zh = ui_is_zh();
    const char *proj = zh ? flint::pal::caps().info_subtitle_zh : flint::pal::caps().info_subtitle_en;
    if (!proj) proj = UI_INFO_PROJECT;

    g_disp.drawEmblem4bpp(16, 36, FLINTOS_EMBLEM_W, FLINTOS_EMBLEM_H, kFlintEmblem4bpp);
    g_disp.drawVLine(56, 32, 72, kColBorder);

    g_disp.drawTextRaw(66, 31, 12, kColInk, -1, "FlintOS");
    g_disp.drawTextClipped(118, 34, 192, 8, kColMuted, -1, BUILD_STAMP);
    g_disp.drawTextClipped(66, 48, 244, 8, kColMuted, -1, _TIMEZ_);
    g_disp.drawTextClipped(66, 60, 244, hasNonAscii(proj) ? 12 : 8, kColText, -1, proj);

    // 2-column quick-reference shortcut card matching 39GII UICore.cpp.
    g_disp.drawRoundRect(8, 84, kW - 16, 124, kColBorder, kColSurface);
    const auto &hints = flint::pal::keymap::shortcut_hints();
    const size_t n = flint::pal::keymap::shortcut_hint_count();
    for (size_t i = 0; i < n; ++i) {
        const int y = 96 + static_cast<int>(i) * 22;
        const char *d1 = zh ? hints[i].d1_zh : hints[i].d1_en;
        const char *d2 = zh ? hints[i].d2_zh : hints[i].d2_en;
        g_disp.drawTextRaw(16, y + 2, 8, kColInk, -1, hints[i].k1);
        g_disp.drawTextClipped(66, y, 86, zh ? 12 : 8, kColMuted, -1, d1);
        g_disp.drawTextRaw(164, y + 2, 8, kColInk, -1, hints[i].k2);
        g_disp.drawTextClipped(214, y, 88, zh ? 12 : 8, kColMuted, -1, d2);
    }
}

void drawPowerSymbol(int cx, int cy) {
    for (int dy = -12; dy <= 12; ++dy) {
        for (int dx = -12; dx <= 12; ++dx) {
            const int d2 = dx * dx + dy * dy;
            if (d2 >= 90 && d2 <= 144 && !(dy < 0 && dx >= -4 && dx <= 4)) {
                g_disp.drawPoint(cx + dx, cy + dy, kColInk);
            }
        }
    }
    g_disp.fillRect(cx - 1, cy - 12, 3, 12, kColInk);
}

void renderCurrent() {
    if (g_dirty & flint::sys::kDirtyTopBar) {
        drawTopBar();
    }
    if (g_dirty & flint::sys::kDirtyContent) {
        switch (g_sys.page()) {
        case Page::Apps:  drawAppsContent(); break;
        case Page::Files: drawFilesContent(); break;
        case Page::Term:  drawTermContent(); break;
        case Page::Sys:   drawSysContent(); break;
        case Page::Set:   drawSetContent(); break;
        case Page::Info:  drawInfoContent(); break;
        default:          drawAppsContent(); break;
        }
    }
    if (g_dirty & flint::sys::kDirtySoftkey) {
        drawDesktopSoftkeys();
    }
    if (g_sys.has_pending_delete()) {
        const auto tgt = g_sys.pending_delete_target();
        char body[96];
        snprintf(body, sizeof(body), "%s?", tgt.name ? tgt.name : "");
        g_disp.drawModalCard(tgt.is_dir ? UI_DEL_DIR_TITLE : UI_DEL_FILE_TITLE,
                             body, UI_DEL_CONFIRM_HINT);
        return;
    }
    g_disp.flush();
}

void performShutdown() {
    for (;;) {
        g_disp.clear(kColWhite);
        drawPowerSymbol(kW / 2, 74);
        g_disp.drawTextCentered(8, 102, kW - 16, 12, kColInk, -1, UI_POWER_OFF_TITLE);
        g_disp.drawTextCentered(8, 124, kW - 16, 12, kColMuted, -1, UI_SHUTDOWN_MSG);
        g_disp.flush();

        const ShutdownStatus st = g_sys.try_sync_and_power_off();
        if (st == ShutdownStatus::Quit || st == ShutdownStatus::WokeFromStandby) {
            g_dirty = flint::sys::kDirtyFull;
            return;
        }

        // Sync failed — let user retry or cancel cleanly.
        g_disp.drawModalCard(UI_STORAGE_TITLE, UI_SYNC_FAIL_MSG, UI_RETRY_CANCEL);
        bool decided = false;
        while (!decided) {
            flint::pal::KeyEvent kev{};
            if (flint::pal::input::pop_event(kev) && kev.pressed) {
                if (kev.key == flint::pal::Key::Enter) decided = true;
                else if (kev.key == flint::pal::Key::On) {
                    g_dirty = flint::sys::kDirtyFull;
                    return;
                }
            }
            flint::pal::TouchEvent tev{};
            if (flint::pal::touch::pop_event(tev) && tev.kind == flint::pal::TouchKind::Down) {
                if (tev.x < kW / 2) decided = true;
                else {
                    g_dirty = flint::sys::kDirtyFull;
                    return;
                }
            }
            flint::pal::os::sleep_ms(16);
        }
    }
}

void launchApp(SideEffect eff) {
    if (eff == SideEffect::LaunchCalc) {
        g_sys.prepare_launch_calc();
        const int rc = RunPrimeCalc(&g_disp);
        if (flint::pal::power::should_quit()) return;
        if (rc == 2) performShutdown();
        g_mod.clear_all();
        g_dirty = flint::sys::kDirtyFull;
    } else if (eff == SideEffect::LaunchSurface3D) {
        const int rc = RunPrimeSurface(&g_disp);
        if (flint::pal::power::should_quit()) return;
        if (rc == PRIME_SURFACE_CALC) {
            launchApp(SideEffect::LaunchCalc);
            return;
        }
        if (rc == PRIME_SURFACE_SHUTDOWN) performShutdown();
        g_sys.on_return_from_surface();
        g_mod.clear_all();
        g_dirty = flint::sys::kDirtyFull;
    } else if (eff == SideEffect::RequestShutdown) {
        performShutdown();
    } else if (eff == SideEffect::RequestReboot) {
        g_sys.execute_reboot();
    }
}

void execTermLine() {
    initTerm();
    char cmd[80];
    memcpy(cmd, g_term_in, sizeof(cmd));
    g_term_in[0] = '\0';
    g_term_in_len = 0;
    termPuts("\n");
    const SideEffect fx = g_sys.exec_term_command(cmd, makeTermOut());
    termPuts("> ");
    g_dirty |= flint::sys::kDirtyContent;
    if (fx != SideEffect::None) launchApp(fx);
}

void applySysResult(const flint::sys::StepResult &res) {
    g_dirty |= res.dirty;
    if (res.clear_modifiers) g_mod.clear_all();
    if (res.effect != SideEffect::None) launchApp(res.effect);
}

void handleTouch(const flint::pal::TouchEvent &te) {
    if (te.kind != flint::pal::TouchKind::Down) return;
    g_sys.notify_user_activity();

    if (g_sys.has_pending_delete()) {
        if (te.x < kW / 2) g_dirty |= g_sys.commit_delete();
        else g_dirty |= g_sys.cancel_delete();
        return;
    }

    const int sk = PrimeDisplay::hitTestSoftkey(te.x, te.y);
    if (sk >= 0) {
        if (g_sys.page() == Page::Files && g_sys.viewer_active()) {
            if (sk == 0) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::ViewerTop)));
            else if (sk == 1) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::PageUp)));
            else if (sk == 2) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::PageDown)));
            else if (sk == 5) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::Back)));
        } else if (g_sys.page() == Page::Set && g_sys.clock_edit_mode()) {
            if (sk == 0) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::ClockDec)));
            else if (sk == 1) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::ClockInc)));
            else if (sk == 2) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::ClockPrevField)));
            else if (sk == 3) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::ClockNextField)));
            else if (sk == 5) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::ClockDone)));
        } else {
            applySysResult(g_sys.dispatch(SysCommand::switch_page(static_cast<Page>(sk))));
        }
        return;
    }

    if (g_sys.page() == Page::Apps) {
        if (te.x >= kBigX && te.x < kBigX + kBigW) {
            if (te.y >= kRow0Y && te.y < kRow0Y + kBigH) {
                launchApp(SideEffect::LaunchCalc);
                return;
            }
            if (te.y >= kRow1Y && te.y < kRow1Y + kBigH) {
                launchApp(SideEffect::LaunchSurface3D);
                return;
            }
        }
        const int tx_col[2] = {kSmallX0, kSmallX1};
        const int ty_row[2] = {kRow0Y, kRow1Y};
        const Page pages[4] = {Page::Files, Page::Term, Page::Sys, Page::Set};
        for (int t = 0; t < 4; ++t) {
            const int tx = tx_col[t & 1];
            const int ty = ty_row[t >> 1];
            if (te.x >= tx && te.x < tx + kSmallW && te.y >= ty && te.y < ty + kSmallH) {
                applySysResult(g_sys.dispatch(SysCommand::switch_page(pages[t])));
                return;
            }
        }
    } else if (g_sys.page() == Page::Files && !g_sys.viewer_active()) {
        constexpr int y0 = kContentY + 20;
        constexpr int row_h = 18;
        if (te.y >= y0 && te.y < kSoftY) {
            const uint32_t row = static_cast<uint32_t>((te.y - y0) / row_h);
            const uint32_t target = g_sys.fm_scroll() + row;
            if (target < g_sys.fm_count()) {
                if (target == g_sys.fm_sel()) {
                    applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::Activate)));
                } else {
                    while (g_sys.fm_sel() < target) g_sys.dispatch(SysCommand::simple(SysCmdKind::NavDown));
                    while (g_sys.fm_sel() > target) g_sys.dispatch(SysCommand::simple(SysCmdKind::NavUp));
                    g_dirty |= flint::sys::kDirtyContent;
                }
            }
        }
    } else if (g_sys.page() == Page::Set) {
        constexpr int y0 = kContentY + 10;
        constexpr int row_h = 22;
        if (te.y >= y0 && te.y < kSoftY) {
            const int row = (te.y - y0) / row_h;
            if (row >= 0 && row < static_cast<int>(g_sys.viewport().settings_visible_rows)) {
                const int target = g_sys.set_scroll() + row;
                if (target < static_cast<int>(SettingRow::Count)) {
                    while (g_sys.set_sel() < target) g_sys.dispatch(SysCommand::simple(SysCmdKind::NavDown));
                    while (g_sys.set_sel() > target) g_sys.dispatch(SysCommand::simple(SysCmdKind::NavUp));
                    if (target == static_cast<int>(SettingRow::Clock)) {
                        applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::Activate)));
                    } else {
                        applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::SettingsAdjustNext)));
                    }
                }
            }
        }
    }
}

void handleKey(flint::pal::Key key, bool is_repeat) {
    using K = flint::pal::Key;
    g_sys.notify_user_activity();

    if (!is_repeat && key == K::Shift) {
        g_mod.toggle_primary_shift();
        g_dirty |= flint::sys::kDirtyTopBar;
        return;
    }
    if (!is_repeat && key == K::Alpha) {
        if (g_mod.has_shift()) g_mod.toggle_lower_alpha();
        else g_mod.cycle_alpha();
        g_dirty |= flint::sys::kDirtyTopBar;
        return;
    }
    if (!is_repeat && g_mod.has_shift() && key == K::On) {
        g_mod.consume_shift();
        performShutdown();
        return;
    }

    if (g_sys.has_pending_delete()) {
        if (key == K::Enter || key == K::F1) g_dirty |= g_sys.commit_delete();
        else if (key == K::On || key == K::Esc || key == K::F6) g_dirty |= g_sys.cancel_delete();
        return;
    }

    // Global desktop switching shortcuts.
    if (!is_repeat && (key == K::Apps || key == K::Cas) && g_sys.page() != Page::Term) {
        launchApp(SideEffect::LaunchCalc);
        return;
    }
    if (!is_repeat && key == K::Help && g_sys.page() != Page::Term) {
        applySysResult(g_sys.dispatch(SysCommand::switch_page(Page::Info)));
        return;
    }
    if (!is_repeat && key == K::Menu && g_sys.page() != Page::Term) {
        applySysResult(g_sys.dispatch(SysCommand::switch_page(Page::Set)));
        return;
    }
    if (!is_repeat && key == K::Views) {
        if (g_sys.page() == Page::Apps) {
            applySysResult(g_sys.dispatch(SysCommand::switch_page(g_sys.last_desktop_page())));
        } else {
            applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::GoHome)));
        }
        return;
    }

    if (g_sys.page() == Page::Term) {
        initTerm();
        const auto sh = g_mod.has_shift() ? flint::pal::display::ShiftState::Primary
                                          : flint::pal::display::ShiftState::None;
        const auto al = (g_mod.alpha() == AlphaMode::Upper) ? flint::pal::display::AlphaState::Upper
                      : (g_mod.alpha() == AlphaMode::Lower) ? flint::pal::display::AlphaState::Lower
                                                            : flint::pal::display::AlphaState::None;
        // Check alpha-mode character keys before F1..F6 tab switches (for physical Prime P/Space keys).
        if (al != flint::pal::display::AlphaState::None && sh == flint::pal::display::ShiftState::None) {
            const char ach = flint::pal::keymap::alpha_char(key, al == flint::pal::display::AlphaState::Upper);
            if (ach != 0) {
                if (g_term_in_len + 1 < static_cast<int>(sizeof(g_term_in))) {
                    g_term_in[g_term_in_len++] = ach;
                    g_term_in[g_term_in_len] = '\0';
                    char s[2] = {ach, '\0'};
                    termPuts(s);
                    g_dirty |= flint::sys::kDirtyContent;
                }
                return;
            }
        }
        if (!is_repeat && key >= K::F1 && key <= K::F6) {
            applySysResult(g_sys.dispatch(SysCommand::switch_page(
                static_cast<Page>(static_cast<int>(key) - static_cast<int>(K::F1)))));
            return;
        }
        if (!is_repeat && key == K::Home) {
            applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::GoHome)));
            return;
        }
        if (!is_repeat && key == K::Enter) {
            execTermLine();
            return;
        }
        if (key == K::Backspace && g_term_in_len > 0) {
            g_term_in[--g_term_in_len] = '\0';
            termPuts("\b");
            g_dirty |= flint::sys::kDirtyContent;
            return;
        }
        bool consume_shift = false;
        const char *txt = flint::pal::keymap::term_text(key, sh, al, &consume_shift);
        if (txt && txt[0] && txt[0] != '\b' && txt[0] != '\n') {
            const size_t add = strlen(txt);
            if (g_term_in_len + static_cast<int>(add) < static_cast<int>(sizeof(g_term_in))) {
                memcpy(g_term_in + g_term_in_len, txt, add + 1U);
                g_term_in_len += static_cast<int>(add);
                termPuts(txt);
                g_dirty |= flint::sys::kDirtyContent;
            }
            if (consume_shift) {
                g_mod.consume_shift();
                g_dirty |= flint::sys::kDirtyTopBar;
            }
        }
        return;
    }

    // Files viewer & Clock edit softkeys.
    if (g_sys.page() == Page::Files && g_sys.viewer_active() && key >= K::F1 && key <= K::F6) {
        if (key == K::F1) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::ViewerTop)));
        else if (key == K::F2) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::PageUp)));
        else if (key == K::F3) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::PageDown)));
        else if (key == K::F6) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::Back)));
        return;
    }
    if (g_sys.page() == Page::Set && g_sys.clock_edit_mode()) {
        if (key == K::F1 || key == K::Down)  applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::ClockDec)));
        else if (key == K::F2 || key == K::Up) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::ClockInc)));
        else if (key == K::F3 || key == K::Left) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::ClockPrevField)));
        else if (key == K::F4 || key == K::Right) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::ClockNextField)));
        else if (key == K::F6 || key == K::Enter || key == K::On || key == K::Esc) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::ClockDone)));
        return;
    }

    SysCommand cmd = SysCommand::simple(SysCmdKind::None);
    switch (key) {
    case K::Up:        cmd = SysCommand::simple(SysCmdKind::NavUp); break;
    case K::Down:      cmd = SysCommand::simple(SysCmdKind::NavDown); break;
    case K::Left:      cmd = SysCommand::simple(g_sys.page() == Page::Set ? SysCmdKind::SettingsAdjustPrev : SysCmdKind::NavLeft); break;
    case K::Right:     cmd = SysCommand::simple(g_sys.page() == Page::Set ? SysCmdKind::SettingsAdjustNext : SysCmdKind::NavRight); break;
    case K::Enter:     cmd = SysCommand::simple(SysCmdKind::Activate); break;
    case K::Home:      cmd = SysCommand::simple(SysCmdKind::GoHome); break;
    case K::On:
    case K::Esc:       cmd = SysCommand::simple(SysCmdKind::Back); break;
    case K::Backspace: cmd = SysCommand::simple(g_sys.page() == Page::Files ? SysCmdKind::FilesDeleteRequest : SysCmdKind::Back); break;
    case K::F1: case K::F2: case K::F3: case K::F4: case K::F5: case K::F6:
        cmd = SysCommand::switch_page(static_cast<Page>(static_cast<int>(key) - static_cast<int>(K::F1)));
        break;
    case K::Num1: if (g_sys.page() == Page::Apps) cmd = SysCommand::simple(SysCmdKind::LaunchCalc); break;
    case K::Num2: if (g_sys.page() == Page::Apps) cmd = SysCommand::simple(SysCmdKind::LaunchSurface3D); break;
    case K::Num3: if (g_sys.page() == Page::Apps) cmd = SysCommand::switch_page(Page::Files); break;
    case K::Num4: if (g_sys.page() == Page::Apps) cmd = SysCommand::switch_page(Page::Term); break;
    case K::Num5: if (g_sys.page() == Page::Apps) cmd = SysCommand::switch_page(Page::Set); break;
    case K::Num6: if (g_sys.page() == Page::Apps) cmd = SysCommand::switch_page(Page::Info); break;
    default: break;
    }

    if (cmd.kind != SysCmdKind::None) {
        applySysResult(g_sys.dispatch(cmd));
    }
}

bool isRepeatableKey(flint::pal::Key k) noexcept {
    using K = flint::pal::Key;
    return k == K::Up || k == K::Down || k == K::Left || k == K::Right || k == K::Backspace;
}

}  // namespace

extern "C" {

void SystemNotifyUserActivity(void) {
    g_sys.notify_user_activity();
}

bool SystemCheckAutoPowerOff(void) {
    return g_sys.check_auto_power_off();
}

void SystemDrawCalcHome(uint32_t key, bool cancelling) {
    if (g_sys.page() == Page::Apps) {
        switch (key) {
        case KEY_RIGHT: g_sys.dispatch(SysCommand::simple(SysCmdKind::NavRight)); break;
        case KEY_LEFT:  g_sys.dispatch(SysCommand::simple(SysCmdKind::NavLeft)); break;
        case KEY_UP:    g_sys.dispatch(SysCommand::simple(SysCmdKind::NavUp)); break;
        case KEY_DOWN:  g_sys.dispatch(SysCommand::simple(SysCmdKind::NavDown)); break;
        case KEY_HOME:  g_sys.dispatch(SysCommand::simple(SysCmdKind::HomeResetFocus)); break;
        default: break;
        }
    }
    char top_buf[64], bot_buf[64];
    const char *top_msg = UI_CALC_CANCELLING;
    const char *bot_msg = UI_CALC_WAIT;
    if (!cancelling) {
        snprintf(top_buf, sizeof(top_buf), UI_CALC_RUNNING, flint::pal::keymap::labels().apps);
        snprintf(bot_buf, sizeof(bot_buf), UI_CALC_CANCEL_HINT, flint::pal::keymap::labels().on);
        top_msg = top_buf;
        bot_msg = bot_buf;
    }
    g_disp.fillRect(0, kTopY, kW, kTopH, kColInk);
    g_disp.drawTextClipped(6, kTopY + 4, kW - 12, 12, kColWhite, -1, top_msg);
    drawAppsContent();
    g_disp.fillRect(0, kSoftY, kW, kSoftH, kColSurface);
    g_disp.drawHLine(0, kW - 1, kSoftY, kColBorder);
    g_disp.drawTextCentered(4, kSoftY + 5, kW - 8, 12, kColInk, -1, bot_msg);
    g_disp.flush();
}

void UI_Suspend(void) {}
void UI_Resume(void) { UIForceRefresh = true; }
void UI_Refrush(void) { UIForceRefresh = true; }

void UI_CrashScreen(const char *msg) {
    g_disp.drawModalCard("System Error", msg ? msg : "Crash", flint::pal::keymap::reboot_hint());
}

void UI_OOM(void) {
    g_disp.drawModalCard(UI_FILES_OOM, "Please restart", flint::pal::keymap::reboot_hint());
}

void UI_Task(void *) {
    flint::sys::ViewportMetrics vp{};
    vp.files_visible_rows = 9U;
    vp.settings_visible_rows = 8U;
    vp.viewer_cols = 51U;
    vp.viewer_visible_lines = 18U;
    vp.viewer_truncated_lines = 16U;
    g_sys.set_viewport(vp);
    g_sys.apply_boot_config();
    g_sys.sync_1hz_baseline(flint::pal::power::rtc_get_sec());

    if (g_sys.should_auto_start_calc(false)) {
        launchApp(SideEffect::LaunchCalc);
    }

    flint::input::KeyRepeater<uint32_t, 0xFFFFU> repeater(360U, 70U);
    g_cursor_toggle_ms = flint::pal::os::ticks_ms();
    g_dirty = flint::sys::kDirtyFull;
    renderCurrent();

    while (!flint::pal::power::should_quit()) {
        flint::pal::sysinfo::poll_events();
        flint::pal::os::check_ui_suspend_point();
        if (UIForceRefresh) {
            UIForceRefresh = false;
            g_dirty |= g_sys.on_force_refresh();
        }

        flint::pal::KeyEvent kev{};
        while (flint::pal::input::pop_event(kev)) {
            const uint32_t code = static_cast<uint32_t>(kev.key);
            if (!kev.pressed) {
                repeater.release(code);
                continue;
            }
            handleKey(kev.key, false);
            if (isRepeatableKey(kev.key)) repeater.press(code, flint::pal::os::ticks_ms());
            else repeater.cancel();
        }

        if (repeater.active() &&
            repeater.poll(flint::pal::os::ticks_ms(), flint::pal::input::is_key_down(repeater.held()))) {
            handleKey(static_cast<flint::pal::Key>(repeater.held()), true);
        }

        flint::pal::TouchEvent tev{};
        while (flint::pal::touch::pop_event(tev)) {
            handleTouch(tev);
        }

        const uint32_t now_ms = flint::pal::os::ticks_ms();
        if (g_sys.page() == Page::Term && static_cast<int32_t>(now_ms - g_cursor_toggle_ms) >= 500) {
            g_cursor_toggle_ms = now_ms;
            g_cursor_visible = !g_cursor_visible;
            g_dirty |= flint::sys::kDirtyContent;
        }

        const auto tres = g_sys.tick_1hz(now_ms, flint::pal::power::rtc_get_sec());
        g_dirty |= tres.dirty;
        if (tres.effect != SideEffect::None) launchApp(tres.effect);

        if (flint::pal::power::should_quit()) break;

        if (g_dirty != flint::sys::kDirtyNone) {
            renderCurrent();
            g_dirty = flint::sys::kDirtyNone;
        }
        flint::pal::os::sleep_ms(16);
    }
}

}  // extern "C"
