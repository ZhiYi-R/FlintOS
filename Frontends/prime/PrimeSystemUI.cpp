/**
 * @file Frontends/prime/PrimeSystemUI.cpp
 * @brief HP Prime 320x240 RGB565 Paper & Ink desktop UI with complete touch interaction.
 */
#include "PrimeUI.h"
#include "PrimeCalcApp.h"
#include "PrimeDisplay.hpp"
#include "PrimeEeApp.h"
#include "PrimeSolverApp.h"
#include "PrimeMatrixApp.h"
#include "PrimeSurfaceApp.h"

#include "SystemConfig.h"
#include "UI_Language.h"
#include "UI_build_stamp.h"
#include "flint_emblem.h"
#include "flint_splash.h"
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
#include "services/AppHandoff.hpp"
#include "services/RemoteCalc.hpp"
#include "system/SystemState.hpp"
#include "timestamp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

volatile bool UIForceRefresh = false;

namespace {

using namespace flint::prime;
using flint::input::AlphaMode;
using flint::sys::FmEntry;
using flint::sys::FmNotice;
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
static TouchTracker g_touch;
static uint8_t g_dirty = flint::sys::kDirtyFull;
static bool g_cursor_visible = true;
static uint32_t g_cursor_toggle_ms = 0U;
static int g_set_prev_x0[8]{};
static int g_set_prev_x1[8]{};
static int g_set_next_x0[8]{};
static int g_set_next_x1[8]{};

// Paper & Ink terminal buffer at crisp 6x12 font inside 312x182 card.
constexpr int kTermCols = 50;
constexpr int kTermRows = 13;
static char g_term_buf[kTermRows][kTermCols + 1]{};
static int g_term_cx = 0;
static int g_term_cy = 0;
static bool g_term_inited = false;
static char g_term_in[80]{};
static int g_term_in_len = 0;

// Paper & Ink 2x4 touch card grid geometry (content y=22..211).
constexpr int kGridCols  = 4;
constexpr int kGridX0    = 7;
constexpr int kGridY0    = 28;
constexpr int kCardW     = 72;
constexpr int kCardH     = 82;
constexpr int kGapX      = 6;
constexpr int kGapY      = 8;

// Standardized row geometries for Files & Settings.
constexpr int kListRowH    = 26;
constexpr int kFilesY0     = kContentY + 4;
constexpr int kSettingsY0  = kContentY + 4;

// Touch item encoding in TouchTracker::pressed_item.
constexpr int kItemHomeBase   = 100;  // + 0..7
constexpr int kItemFileBase   = 200;  // + visible row
constexpr int kItemSetBase    = 300;  // + visible row
constexpr int kItemConfirmBtn = 400;  // + 1=Cancel, 2=Confirm

static const char *desktopTitle(Page p) noexcept {
    switch (p) {
    case Page::Apps:  return ui_tr("Apps", "应用");
    case Page::Files: return ui_tr("Files", "文件");
    case Page::Term:  return ui_tr("Terminal", "终端");
    case Page::Sys:   return ui_tr("System", "系统");
    case Page::Set:   return ui_tr("Settings", "设置");
    case Page::Info:  return ui_tr("About", "关于");
    default:          return UI_APP_TITLE;
    }
}

static const char *desktopChipLabel(Page p) noexcept {
    switch (p) {
    case Page::Files: return ui_tr("FILES", "文件");
    case Page::Term:  return ui_tr("TERM", "终端");
    case Page::Sys:   return ui_tr("SYS", "系统");
    case Page::Set:   return ui_tr("SET", "设置");
    case Page::Info:  return ui_tr("ABOUT", "关于");
    default:          return "APPS";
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
    g_disp.fillRect(0, kTopY, kW, kTopH - 1, kColPaper);
    g_disp.drawHLine(0, kW - 1, kTopY + kTopH - 1, kColBorder);

    // Right-to-left status cluster in crisp 12px font.
    int rx = kW - 8;
    char hm[8];
    SystemState::format_time_hm(hm, sizeof(hm));
    rx -= g_disp.measureTextPx(hm, 12U);
    g_disp.drawTextRaw(rx, kTopY + 5, 12U, kColInk, -1, hm);

    if constexpr (flint::pal::caps().has_battery) {
        const auto batt = flint::pal::power::battery_status();
        char bbuf[16];
        uint32_t pct = 0U;
        if (batt.external_power) {
            snprintf(bbuf, sizeof(bbuf), "USB");
            pct = 100U;
        } else {
            pct = batteryPercentFromMv(batt.mv);
            snprintf(bbuf, sizeof(bbuf), "%lu%%", static_cast<unsigned long>(pct));
        }
        rx -= 10;
        rx -= 18;
        g_disp.drawBatteryIcon(rx, kTopY + 6, pct, batt.external_power, batt.low_battery);
        rx -= 4;
        rx -= g_disp.measureTextPx(bbuf, 12U);
        g_disp.drawTextRaw(rx, kTopY + 5, 12U, batt.low_battery ? kColDanger : kColInk, -1, bbuf);
    }

    if (g_sys.page() == Page::Apps) {
        const char *ang = config_get_calc_deg() ? "DEG" : "RAD";
        rx -= 10;
        rx -= g_disp.measureTextPx(ang, 12U);
        g_disp.drawTextRaw(rx, kTopY + 5, 12U, kColInk, -1, ang);
    }

    if constexpr (flint::pal::caps().has_swap) {
        flint::pal::sysinfo::MemStats mem{};
        flint::pal::sysinfo::get_mem_stats(mem);
        if (mem.swap_enabled) {
            rx -= 8;
            rx -= g_disp.measureTextPx("SWP", 12U);
            g_disp.drawTextRaw(rx, kTopY + 5, 12U, kColMuted, -1, "SWP");
        }
    }

    if constexpr (flint::pal::caps().has_power_save) {
        const char ps = config_get_power_save();
        if (ps == 'S' || ps == 'L') {
            rx -= 8;
            char ps_s[2] = {ps, '\0'};
            rx -= 6;
            g_disp.drawTextRaw(rx, kTopY + 5, 12U, kColMuted, -1, ps_s);
        }
    }

    if (g_mod.has_alpha()) {
        rx -= 26;
        g_disp.drawPill(rx, kTopY + 3, 22, 16, kColAccentSoft, kColAccentBorder,
                        kColAccent, 8U, g_mod.alpha() == AlphaMode::Upper ? "AZ" : "az", true);
    }
    if (g_mod.has_shift()) {
        rx -= 26;
        g_disp.drawPill(rx, kTopY + 3, 22, 16,
                        config_get_grayscale() ? kColInk : kColShift,
                        -1, kColWhite, 8U, "SH", true);
    }

    // Left title: crest + bold wordmark on Home, cobalt page chip + breadcrumb elsewhere.
    const int max_title_w = rx - 14;
    if (max_title_w > 24) {
        if (g_sys.page() == Page::Apps) {
            if (max_title_w >= FLINTOS_EMBLEM16_W + 62) {
                g_disp.drawEmblem4bpp(6, kTopY + 3, FLINTOS_EMBLEM16_W, FLINTOS_EMBLEM16_H, kFlintEmblem16_4bpp);
                g_disp.drawTextBold(6 + FLINTOS_EMBLEM16_W + 4, kTopY + 3, 16U, kColInk, "FlintOS");
            } else {
                g_disp.drawTextBold(8, kTopY + 3, 16U, kColInk, "FlintOS");
            }
        } else {
            const char *chip = desktopChipLabel(g_sys.page());
            const int cw = g_disp.measureTextPx(chip, 12U) + 12;
            g_disp.drawPill(6, kTopY + 3, cw, 16, kColAccent, -1, kColWhite, 12U, chip, true);
            if (g_sys.page() == Page::Files) {
                char escaped[64];
                const char *sub = g_sys.viewer_active()
                                      ? displayFilePath(g_sys.viewer_name(), escaped, sizeof(escaped))
                                      : displayFilePath(g_sys.fm_path(), escaped, sizeof(escaped));
                const int sx = 6 + cw + 8;
                if (rx - sx > 16 && sub && sub[0]) {
                    g_disp.drawTextClipped(sx, kTopY + 5, rx - sx - 4, 12U, kColMuted, -1, sub);
                }
            }
        }
    }
    g_disp.resetClip();
}

void drawDesktopSoftkeys() {
    const char *labels[6] = {"", "", "", "", "", ""};
    int active_idx = -1;
    int danger_idx = -1;

    if (g_sys.has_pending_delete()) {
        labels[4] = ui_tr("Delete", "删除");
        labels[5] = ui_tr("Cancel", "取消");
        active_idx = 4;
        danger_idx = 4;
    } else if (g_sys.page() == Page::Apps) {
        labels[0] = ui_tr("Open", "打开");
        labels[1] = UI_TAB_FILES;
        labels[2] = UI_TAB_TERM;
        labels[3] = UI_TAB_SYS;
        labels[4] = UI_TAB_SET;
        labels[5] = UI_TAB_INFO;
        active_idx = 0;
    } else if (g_sys.page() == Page::Files && g_sys.viewer_active()) {
        labels[0] = UI_SK_TOP;
        labels[1] = UI_SK_PGUP;
        labels[2] = UI_SK_PGDN;
        labels[5] = UI_SK_BACK;
    } else if (g_sys.page() == Page::Files) {
        labels[0] = ui_tr("Open", "打开");
        labels[1] = ui_tr("Up", "上级");
        labels[2] = ui_tr("Del", "删除");
        labels[5] = ui_tr("Home", "主页");
        danger_idx = 2;
    } else if (g_sys.page() == Page::Term) {
        labels[0] = "help";
        labels[1] = "ls";
        labels[2] = "free";
        labels[3] = ui_tr("Clr", "清屏");
        labels[5] = ui_tr("Home", "主页");
    } else if (g_sys.page() == Page::Sys) {
        labels[0] = ui_tr("Refr", "刷新");
        labels[4] = ui_tr("Set", "设置");
        labels[5] = ui_tr("Home", "主页");
    } else if (g_sys.page() == Page::Set && g_sys.clock_edit_mode()) {
        labels[0] = "-";
        labels[1] = "+";
        labels[2] = "<";
        labels[3] = ">";
        labels[5] = UI_SK_DONE;
        active_idx = 5;
    } else if (g_sys.page() == Page::Set) {
        labels[0] = "<";
        labels[1] = ">";
        labels[5] = ui_tr("Home", "主页");
    } else if (g_sys.page() == Page::Info) {
        labels[4] = ui_tr("Set", "设置");
        labels[5] = ui_tr("Home", "主页");
    }

    g_disp.drawSoftkeyBar(labels, active_idx, false, g_touch.pressed_softkey, danger_idx);
}

void drawPrimeAppArt(int cx, int cy, int idx, uint16_t fg, uint16_t axis_fg) {
    switch (idx) {
    case 0: {  // Calc: sine curve
        static constexpr int8_t kWave[13] = {0, -7, -11, -13, -11, -7, 0, 7, 11, 13, 11, 7, 0};
        g_disp.drawHLine(cx - 18, cx + 18, cy, axis_fg);
        g_disp.drawVLine(cx, cy - 13, cy + 13, axis_fg);
        for (int i = 0; i < 12; ++i) {
            g_disp.drawLineThick(cx - 18 + 3 * i, cy + kWave[i],
                                 cx - 15 + 3 * i, cy + kWave[i + 1], fg);
        }
        break;
    }
    case 1:  // 3D Plot: isometric saddle
        for (int i = -2; i <= 2; ++i) {
            for (int j = -2; j <= 1; ++j) {
                const int px = cx + 4 * (i - j);
                const int ph = cy + 2 * (i + j);
                const int a = (i * i - j * j);
                const int b = a - (2 * j + 1);
                g_disp.drawLine(px, ph + a, px - 4, ph + 2 + b, fg);
                g_disp.drawLine(2 * cx - px, ph - a, 2 * cx - px + 4, ph + 2 - b, fg);
            }
        }
        break;
    case 2:  // EE Lab: resistor zig-zag
        g_disp.drawHLine(cx - 18, cx - 12, cy, fg);
        g_disp.drawLineThick(cx - 12, cy, cx - 8, cy - 8, fg);
        g_disp.drawLineThick(cx - 8, cy - 8, cx - 3, cy + 8, fg);
        g_disp.drawLineThick(cx - 3, cy + 8, cx + 3, cy - 8, fg);
        g_disp.drawLineThick(cx + 3, cy - 8, cx + 8, cy + 8, fg);
        g_disp.drawLineThick(cx + 8, cy + 8, cx + 12, cy, fg);
        g_disp.drawHLine(cx + 12, cx + 18, cy, fg);
        break;
    case 3:  // Solver: root crossing axis
        g_disp.drawHLine(cx - 18, cx + 18, cy + 2, axis_fg);
        g_disp.drawLineThick(cx - 15, cy + 12, cx, cy + 2, fg);
        g_disp.drawLineThick(cx, cy + 2, cx + 15, cy - 11, fg);
        g_disp.fillRect(cx - 2, cy, 5, 5, fg);
        break;
    case 4:  // Matrix: [ 2x2 ]
        g_disp.drawVLine(cx - 13, cy - 11, cy + 11, fg);
        g_disp.drawHLine(cx - 13, cx - 8, cy - 11, fg);
        g_disp.drawHLine(cx - 13, cx - 8, cy + 11, fg);
        g_disp.drawVLine(cx + 13, cy - 11, cy + 11, fg);
        g_disp.drawHLine(cx + 8, cx + 13, cy - 11, fg);
        g_disp.drawHLine(cx + 8, cx + 13, cy + 11, fg);
        g_disp.fillRect(cx - 6, cy - 6, 4, 4, fg);
        g_disp.fillRect(cx + 2, cy - 6, 4, 4, fg);
        g_disp.fillRect(cx - 6, cy + 2, 4, 4, fg);
        g_disp.fillRect(cx + 2, cy + 2, 4, 4, fg);
        break;
    case 5: {  // Prob: Gaussian bell
        static constexpr int8_t kBell[13] = {8, 8, 7, 4, -2, -9, -12, -9, -2, 4, 7, 8, 8};
        g_disp.drawHLine(cx - 18, cx + 18, cy + 9, axis_fg);
        for (int i = 0; i < 12; ++i) {
            g_disp.drawLineThick(cx - 18 + 3 * i, cy + kBell[i],
                                 cx - 15 + 3 * i, cy + kBell[i + 1], fg);
        }
        break;
    }
    case 6:  // Ref: ruler / register ticks
        g_disp.drawRoundRectR(cx - 15, cy - 6, 30, 12, 2, fg, -1);
        g_disp.drawVLine(cx - 8, cy - 6, cy, fg);
        g_disp.drawVLine(cx, cy - 6, cy + 2, fg);
        g_disp.drawVLine(cx + 8, cy - 6, cy, fg);
        break;
    case 7:  // Files: folder
        g_disp.drawIcon16(cx - 8, cy - 8, IconId::Folder, fg);
        break;
    default:
        break;
    }
}

void drawAppsContent() {
    g_disp.fillRect(0, kContentY, kW, kContentH, kColPaper);

    const char *titles[8] = {
        UI_APP_CALC,   UI_APP_3D,   UI_APP_EE,   UI_APP_SOLVER,
        UI_APP_MATRIX, UI_APP_PROB, UI_APP_REF,  UI_APP_FILES,
    };
    const char *subs[8] = {
        config_get_calc_approx() ? ui_tr("CAS / dec", "符号/近似") : ui_tr("CAS / exact", "符号/精确"),
        UI_APPS_SUB_3D,
        UI_APP_SUB_EE,
        UI_APP_SUB_SOLVER,
        UI_APP_SUB_MATRIX,
        UI_APP_SUB_PROB,
        UI_APP_SUB_REF,
        UI_APP_SUB_FILES,
    };
    static constexpr uint16_t kIconAccents[8] = {
        kColAccent, kColCurve[3], kColCurve[1], kColCurve[2],
        kColAccent, kColCurve[2], kColShift,    kColInk,
    };

    for (int i = 0; i < 8; ++i) {
        const int col = i % kGridCols;
        const int row = i / kGridCols;
        const int cx = kGridX0 + col * (kCardW + kGapX);
        const int cy = kGridY0 + row * (kCardH + kGapY);
        const bool selected = (g_sys.home_sel() == i);
        const bool pressed = (g_touch.pressed_item == kItemHomeBase + i);
        const uint16_t bg = selected ? (pressed ? kColAccentDark : kColAccent)
                                     : (pressed ? kColPressed : kColWhite);
        const uint16_t border = selected ? bg : kColBorder;
        const uint16_t title_fg = selected ? kColWhite : kColInk;
        const uint16_t sub_fg = selected ? kColAccentSoft : kColMuted;
        const uint16_t art_fg = selected ? kColWhite : kIconAccents[i];
        const uint16_t axis_fg = selected ? kColAccentBorder : kColBorderStrong;

        g_disp.drawRoundRectR(cx, cy, kCardW, kCardH, 4, border, bg);

        char dig[2] = {static_cast<char>('1' + i), '\0'};
        g_disp.drawPill(cx + 4, cy + 4, 13, 12,
                        selected ? kColAccentDark : kColPillBg, -1,
                        selected ? kColWhite : kColMuted, 8U, dig, true);

        drawPrimeAppArt(cx + kCardW / 2, cy + 31, i, art_fg, axis_fg);

        g_disp.drawTextCentered(cx + 2, cy + 50, kCardW - 4, 12U, title_fg, -1, titles[i]);
        g_disp.drawTextCentered(cx + 2, cy + 66, kCardW - 4, 8U, sub_fg, -1, subs[i]);
    }
}

void drawViewerContent() {
    g_disp.fillRect(0, kContentY, kW, kContentH, kColPaper);
    g_disp.drawRoundRectR(4, kContentY + 4, kW - 8, kContentH - 8, 4, kColBorder, kColWhite);

    const char *verr = viewerErrorText(g_sys.viewer_error());
    if (verr) {
        g_disp.drawTextCentered(12, kContentY + (kContentH - 12) / 2, kW - 24, 12U, kColDanger, -1, verr);
        return;
    }
    const char *vbuf = g_sys.viewer_buf();
    const uint16_t *line_ofs = g_sys.viewer_line_ofs();
    const uint32_t line_count = g_sys.viewer_line_count();
    if (line_count == 0U || !vbuf || !line_ofs) {
        g_disp.drawTextCentered(12, kContentY + (kContentH - 12) / 2, kW - 24, 12U, kColMuted, -1, UI_VIEWER_EMPTY);
        return;
    }

    const uint32_t vlen = g_sys.viewer_len();
    const uint32_t vtop = g_sys.viewer_top();
    const uint32_t vfsz = g_sys.viewer_file_size();
    const bool truncated = (vfsz > SystemState::kViewerMaxBytes);
    const uint32_t vis = truncated ? g_sys.viewport().viewer_truncated_lines
                                   : g_sys.viewport().viewer_visible_lines;
    constexpr int line_h = 13;

    g_disp.setClip(8, kContentY + 8, kW - 14, kSoftY - (truncated ? 26 : 8));
    for (uint32_t r = 0U; r < vis; ++r) {
        const uint32_t li = vtop + r;
        if (li >= line_count) break;
        const uint32_t ofs = line_ofs[li];
        uint32_t end = line_ofs[li + 1U];
        if (end > vlen) end = vlen;

        int x = 10;
        const int y = kContentY + 10 + static_cast<int>(r) * line_h;
        for (uint32_t p = ofs; p < end && x < kW - 16; ++p) {
            unsigned char ch = static_cast<unsigned char>(vbuf[p]);
            if (ch == '\r' || ch == '\n') break;
            if (ch == '\t') ch = ' ';
            else if (ch < 0x20U || ch > 0x7EU) ch = '.';
            g_disp.drawCharAscii(x, y, static_cast<char>(ch), 12U, kColText, -1);
            x += 6;
        }
    }
    g_disp.resetClip();

    if (truncated) {
        char tbuf[64], fsz[16];
        SystemState::format_human_size(vfsz, fsz, sizeof(fsz));
        snprintf(tbuf, sizeof(tbuf), UI_VIEWER_PREVIEW_FMT, fsz);
        g_disp.fillRect(6, kSoftY - 24, kW - 12, 18, kColSurface);
        g_disp.drawHLine(6, kW - 7, kSoftY - 24, kColBorder);
        g_disp.drawTextCentered(10, kSoftY - 21, kW - 20, 12U, kColMuted, -1, tbuf);
    }
    if (line_count > vis) {
        g_disp.drawScrollbar(kW - 10, kContentY + 10, kContentH - (truncated ? 38 : 20), line_count, vis, vtop);
    }
}

void syncFilesViewport() {
    auto vp = g_sys.viewport();
    const bool has_notice = (fmNoticeText(g_sys.fm_notice()) != nullptr) && (g_sys.fm_count() > 0U);
    const uint16_t want = has_notice ? 6U : 7U;
    if (vp.files_visible_rows != want) {
        vp.files_visible_rows = want;
        g_sys.set_viewport(vp);
    }
}

void drawFilesContent() {
    if (g_sys.viewer_active()) {
        drawViewerContent();
        return;
    }
    syncFilesViewport();

    g_disp.fillRect(0, kContentY, kW, kContentH, kColPaper);

    const uint32_t count = g_sys.fm_count();
    const uint32_t sel = g_sys.fm_sel();
    const uint32_t scroll = g_sys.fm_scroll();
    const FmEntry *entries = g_sys.fm_entries();
    const char *notice = fmNoticeText(g_sys.fm_notice());
    const uint32_t vis = g_sys.viewport().files_visible_rows;

    if (!flint::pal::fs::is_mounted()) {
        g_disp.drawRoundRectR(16, kContentY + 56, kW - 32, 68, 4, kColBorder, kColWhite);
        g_disp.drawTextCentered(24, kContentY + 84, kW - 48, 12U, kColMuted, -1, UI_FILES_NO_FS);
        return;
    }
    if (notice && count > 0U) {
        g_disp.drawRoundRectR(6, kContentY + 3, kW - 12, 18, 3, kColDanger, kColDangerSoft);
        g_disp.drawTextClipped(12, kContentY + 6, kW - 24, 12U, kColDanger, -1, notice);
    }
    if (count == 0U || !entries) {
        g_disp.drawRoundRectR(16, kContentY + 56, kW - 32, 68, 4, kColBorder, kColWhite);
        g_disp.drawTextCentered(24, kContentY + 84, kW - 48, 12U,
                                notice ? kColDanger : kColMuted, -1,
                                notice ? notice : UI_FILES_EMPTY);
        return;
    }

    const bool has_sb = (count > vis);
    const int row_x = 6;
    const int row_w = has_sb ? (kW - 18) : (kW - 12);
    const int y0 = (notice ? (kFilesY0 + 20) : kFilesY0);
    const uint32_t draw_vis = vis;

    for (uint32_t r = 0U; r < draw_vis; ++r) {
        const uint32_t idx = scroll + r;
        if (idx >= count) break;
        const int ry = y0 + static_cast<int>(r) * kListRowH;
        const bool selected = (idx == sel);
        const bool pressed = (g_touch.pressed_item == kItemFileBase + static_cast<int>(r));

        const uint16_t bg = pressed ? kColPressed : (selected ? kColAccentSoft : kColWhite);
        const uint16_t border = selected ? kColAccentBorder : kColBorder;
        g_disp.drawRoundRectR(row_x, ry, row_w, kListRowH - 2, 3, border, bg);
        if (selected) {
            g_disp.fillRect(row_x, ry + 3, 3, kListRowH - 8, kColAccent);
        }

        const FmEntry &e = entries[idx];
        g_disp.drawIcon16(row_x + 8, ry + 4, e.is_dir ? IconId::Folder : IconId::File,
                          e.is_dir ? kColAccent : kColMuted);

        int name_right = row_x + row_w - 8;
        if (e.is_dir) {
            g_disp.drawIcon16(row_x + row_w - 20, ry + 4, IconId::ChevronRight,
                              selected ? kColAccent : kColMuted);
            name_right -= 18;
        } else {
            char sz[16];
            SystemState::format_human_size(e.size, sz, sizeof(sz));
            const int sw = g_disp.measureTextPx(sz, 12U);
            g_disp.drawTextRight(row_x + row_w - 8, ry + 6, 12U, kColMuted, -1, sz);
            name_right -= sw + 10;
        }
        const int name_x = row_x + 30;
        if (name_right > name_x + 12 && e.name) {
            char escaped[64];
            g_disp.drawTextClipped(name_x, ry + 6, name_right - name_x, 12U,
                                   kColInk, -1, displayFilePath(e.name, escaped, sizeof(escaped)));
        }
    }
    if (has_sb) {
        g_disp.drawScrollbar(kW - 7, y0, static_cast<int>(draw_vis) * kListRowH - 2,
                             count, draw_vis, scroll);
    }
}

void drawTermContent() {
    initTerm();
    g_disp.fillRect(0, kContentY, kW, kContentH, kColPaper);
    g_disp.drawRoundRectR(4, kContentY + 4, kW - 8, kContentH - 8, 4, kColBorder, kColWhite);

    constexpr int x0 = 10;
    constexpr int y0 = kContentY + 10;
    constexpr int lh = 13;
    g_disp.setClip(6, kContentY + 6, kW - 7, kSoftY - 7);
    for (int r = 0; r < kTermRows; ++r) {
        if (g_term_buf[r][0] != '\0') {
            g_disp.drawTextRaw(x0, y0 + r * lh, 12U, kColText, -1, g_term_buf[r]);
        }
    }
    if (g_cursor_visible && g_term_cy < kTermRows && g_term_cx <= kTermCols) {
        const int cx = x0 + g_term_cx * 6;
        const int cy = y0 + g_term_cy * lh;
        g_disp.fillRect(cx, cy + 1, 2, 10, kColAccent);
    }
    g_disp.resetClip();
}

void drawMetricBlock(int y, const char *label, const char *val_str, uint32_t pct) {
    g_disp.drawTextBold(18, y, 12U, kColInk, label);
    g_disp.drawTextRight(kW - 18, y, 12U, kColMuted, -1, val_str);
    g_disp.drawProgressBar(18, y + 16, kW - 36, 8, pct);
}

void drawSysContent() {
    g_disp.fillRect(0, kContentY, kW, kContentH, kColPaper);
    flint::pal::sysinfo::MemStats mem{};
    flint::pal::sysinfo::get_mem_stats(mem);

    // Top metric card
    g_disp.drawRoundRectR(8, 28, kW - 16, 108, 4, kColBorder, kColWhite);

    char vbuf[40];
    uint32_t ram_pct = 0U;
    if (mem.heap_total_bytes > 0U) {
        const uint32_t used = mem.heap_used_bytes / 1024U;
        const uint32_t tot = mem.heap_total_bytes / 1024U;
        ram_pct = tot ? (used * 100U / tot) : 0U;
        snprintf(vbuf, sizeof(vbuf), "%lu / %lu KB",
                 static_cast<unsigned long>(used), static_cast<unsigned long>(tot));
    } else {
        snprintf(vbuf, sizeof(vbuf), "%s", capNA());
    }
    drawMetricBlock(38, UI_SYS_RAM, vbuf, ram_pct);

    uint32_t zpct = 0U;
    if constexpr (flint::pal::caps().has_zram) {
        const uint32_t ztot = mem.zram_total_bytes / 1024U;
        const uint32_t zused = mem.zram_used_bytes / 1024U;
        zpct = ztot ? (zused * 100U / ztot) : 0U;
        snprintf(vbuf, sizeof(vbuf), "%lu / %lu KB (%.2f)",
                 static_cast<unsigned long>(zused), static_cast<unsigned long>(ztot),
                 static_cast<double>(mem.zram_comp_rate));
    } else {
        snprintf(vbuf, sizeof(vbuf), "%s", capNA());
    }
    drawMetricBlock(70, UI_SYS_ZRAM, vbuf, zpct);

    uint32_t dpct = 0U;
    if (g_sys.sys_disk_valid() && g_sys.sys_disk_total_kb() > 0U) {
        const uint32_t used_kb = g_sys.sys_disk_used_kb();
        const uint32_t total_kb = g_sys.sys_disk_total_kb();
        dpct = static_cast<uint32_t>((static_cast<uint64_t>(used_kb) * 100ULL) / total_kb);
        snprintf(vbuf, sizeof(vbuf), "%lu.%lu / %lu.%lu MB",
                 static_cast<unsigned long>(used_kb / 1024U),
                 static_cast<unsigned long>(((used_kb % 1024U) * 10U) / 1024U),
                 static_cast<unsigned long>(total_kb / 1024U),
                 static_cast<unsigned long>(((total_kb % 1024U) * 10U) / 1024U));
    } else {
        snprintf(vbuf, sizeof(vbuf), "%s", UI_SYS_NA);
    }
    drawMetricBlock(102, UI_SYS_DISK, vbuf, dpct);

    // Bottom 2x2 hardware info card
    g_disp.drawRoundRectR(8, 144, kW - 16, 62, 4, kColBorder, kColWhite);
    g_disp.drawVLine(176, 152, 198, kColGrid);
    g_disp.drawHLine(16, kW - 17, 175, kColGrid);

    const auto drawKv = [&](int x, int max_w, int y, const char *k, const char *v, bool is_na) {
        char kbuf[24];
        snprintf(kbuf, sizeof(kbuf), "%s:", k);
        const int kw = g_disp.measureTextPx(kbuf, 12U) + 4;
        g_disp.drawTextRaw(x, y, 12U, kColMuted, -1, kbuf);
        g_disp.drawTextClipped(x + kw, y, max_w - kw, 12U, is_na ? kColMuted : kColInk, -1, v);
    };

    char cpu_str[28];
    const uint32_t mhz = flint::pal::power::cpu_freq_mhz();
    if (mhz > 0U) {
        if constexpr (flint::pal::caps().has_dvfs) {
            const auto st = flint::pal::power::perf_status();
            snprintf(cpu_str, sizeof(cpu_str), "%luMHz P%u",
                     static_cast<unsigned long>(mhz), static_cast<unsigned>(st.level));
        } else {
            snprintf(cpu_str, sizeof(cpu_str), "%lu MHz", static_cast<unsigned long>(mhz));
        }
    } else {
        snprintf(cpu_str, sizeof(cpu_str), "%s", flint::pal::caps().platform_name);
    }
    drawKv(16, 152, 154, UI_SYS_CPU, cpu_str, false);

    char temp_str[16];
    bool temp_na = true;
    if constexpr (flint::pal::caps().has_temp_sensor) {
        snprintf(temp_str, sizeof(temp_str), "%ldC", static_cast<long>(flint::pal::power::core_temp_c()));
        temp_na = false;
    } else {
        snprintf(temp_str, sizeof(temp_str), "%s", capNA());
    }
    drawKv(186, 118, 154, UI_SYS_TEMP, temp_str, temp_na);

    char batt_str[24];
    bool batt_na = true;
    if constexpr (flint::pal::caps().has_battery) {
        const auto batt = flint::pal::power::battery_status();
        if (batt.external_power) snprintf(batt_str, sizeof(batt_str), "USB");
        else {
            snprintf(batt_str, sizeof(batt_str), "%lu%% %lu.%luV",
                     static_cast<unsigned long>(batteryPercentFromMv(batt.mv)),
                     static_cast<unsigned long>(batt.mv / 1000U),
                     static_cast<unsigned long>((batt.mv % 1000U) / 100U));
        }
        batt_na = false;
    } else {
        snprintf(batt_str, sizeof(batt_str), "%s", capNA());
    }
    drawKv(16, 152, 184, UI_SYS_BATT, batt_str, batt_na);

    char hbuf[28] = "";
    const bool has_h = (flint::pal::sysinfo::format_heap_detail(hbuf, sizeof(hbuf)) > 0U);
    drawKv(186, 118, 184, UI_SYS_HEAP, has_h ? hbuf : capNA(), !has_h);
}

void drawStepperValue(int row_slot, int rx_end, int ry, bool focused, bool avail, const char *val) {
    if (!avail) {
        g_disp.drawTextRight(rx_end, ry + 6, 12U, kColMuted, -1, val);
        return;
    }
    if (focused) {
        g_disp.drawIcon16(rx_end - 16, ry + 4, IconId::ArrowRight, kColAccent);
        const int vw = g_disp.measureTextPx(val, 12U);
        const int vx = rx_end - 20 - vw;
        g_disp.drawTextRaw(vx, ry + 6, 12U, kColAccent, -1, val);
        g_disp.drawIcon16(vx - 20, ry + 4, IconId::ArrowLeft, kColAccent);
        if (row_slot >= 0 && row_slot < 8) {
            const int mid = vx + vw / 2;
            g_set_prev_x0[row_slot] = vx - 28;
            g_set_prev_x1[row_slot] = mid;
            g_set_next_x0[row_slot] = mid;
            g_set_next_x1[row_slot] = rx_end + 8;
        }
    } else {
        g_disp.drawTextRight(rx_end, ry + 6, 12U, kColInk, -1, val);
    }
}

void drawSetContent() {
    g_disp.fillRect(0, kContentY, kW, kContentH, kColPaper);
    for (int i = 0; i < 8; ++i) {
        g_set_prev_x0[i] = g_set_prev_x1[i] = g_set_next_x0[i] = g_set_next_x1[i] = -1;
    }

    constexpr int kSetCount = static_cast<int>(SettingRow::Count);
    const char *row_labels[kSetCount] = {
        UI_SET_LANG, UI_SET_PWR, UI_SET_CONTRAST, UI_SET_THEME, UI_SET_AUTOOFF,
        UI_SET_SWAP, UI_SET_AUTO_CAS, UI_SET_CLOCK, UI_SET_CHARGE,
    };

    const int vis = static_cast<int>(g_sys.viewport().settings_visible_rows);
    const int sel = g_sys.set_sel();
    const int scroll = g_sys.set_scroll();
    const bool clock_edit = g_sys.clock_edit_mode();
    const int clock_field = g_sys.clock_edit_field();

    constexpr int row_x = 6;
    constexpr int row_w = kW - 18;
    constexpr int rx_end = row_x + row_w - 8;

    for (int r = 0; r < vis; ++r) {
        const int idx = scroll + r;
        if (idx >= kSetCount) break;
        const int ry = kSettingsY0 + r * kListRowH;
        const bool focused = (idx == sel);
        const bool pressed = (g_touch.pressed_item == kItemSetBase + r);

        const uint16_t bg = pressed ? kColPressed : (focused ? kColAccentSoft : kColWhite);
        const uint16_t border = focused ? kColAccentBorder : kColBorder;
        g_disp.drawRoundRectR(row_x, ry, row_w, kListRowH - 2, 3, border, bg);
        if (focused) {
            g_disp.fillRect(row_x, ry + 3, 3, kListRowH - 8, kColAccent);
        }

        g_disp.drawTextClipped(row_x + 10, ry + 6, 136, 12U, kColInk, -1, row_labels[idx]);

        switch (static_cast<SettingRow>(idx)) {
        case SettingRow::Language:
            drawStepperValue(r, rx_end, ry, focused, true, UI_LANG_NAME);
            break;
        case SettingRow::Power:
            if constexpr (flint::pal::caps().has_power_save) {
                const char ps = config_get_power_save();
                const char *v = (ps == 'S') ? UI_SET_PWR_SAVE
                              : (ps == 'L') ? UI_SET_PWR_LOW : UI_SET_PWR_MAX;
                drawStepperValue(r, rx_end, ry, focused, true, v);
            } else {
                drawStepperValue(r, rx_end, ry, focused, false, capNA());
            }
            break;
        case SettingRow::Contrast:
            if constexpr (flint::pal::caps().has_contrast) {
                char cbuf[16];
                snprintf(cbuf, sizeof(cbuf), "%u%%", static_cast<unsigned>(config_get_contrast()));
                drawStepperValue(r, rx_end, ry, focused, true, cbuf);
            } else {
                drawStepperValue(r, rx_end, ry, focused, false, capNA());
            }
            break;
        case SettingRow::Theme:
            if constexpr (flint::pal::display::kFormat == flint::pal::PixelFormat::Rgb565) {
                drawStepperValue(r, rx_end, ry, focused, true,
                                 config_get_grayscale() ? UI_SET_THEME_GRAY : UI_SET_THEME_COLOR);
            } else {
                drawStepperValue(r, rx_end, ry, focused, false, capNA());
            }
            break;
        case SettingRow::AutoOff:
            if constexpr (flint::pal::caps().has_battery) {
                const uint8_t mins = static_cast<uint8_t>(config_get_auto_off_min());
                char abuf[24];
                if (mins == 0U) snprintf(abuf, sizeof(abuf), "%s", UI_SET_PWR_OFF);
                else snprintf(abuf, sizeof(abuf), UI_SET_AUTOOFF_FMT, static_cast<unsigned>(mins));
                drawStepperValue(r, rx_end, ry, focused, true, abuf);
            } else {
                drawStepperValue(r, rx_end, ry, focused, false, capNA());
            }
            break;
        case SettingRow::MemSwap:
            if constexpr (flint::pal::caps().has_swap) {
                flint::pal::sysinfo::MemStats mem{};
                flint::pal::sysinfo::get_mem_stats(mem);
                g_disp.drawToggle(rx_end - 30, ry + 4, mem.swap_enabled, focused);
                if ((mem.swap_enabled && !config_get_enable_mem_swap()) ||
                    g_sys.swap_reboot_notice_active(flint::pal::os::ticks_ms())) {
                    g_disp.drawTextRight(rx_end - 36, ry + 6, 12U, kColDanger, -1, UI_SET_SWAP_REBOOT);
                }
            } else {
                g_disp.drawTextRight(rx_end, ry + 6, 12U, kColMuted, -1, capNA());
            }
            break;
        case SettingRow::AutoStart: {
            const char *am = (config_get_auto_start() == AUTO_START_CALC)
                                 ? ui_tr("Calc", "计算器") : UI_SET_PWR_OFF;
            drawStepperValue(r, rx_end, ry, focused, true, am);
            break;
        }
        case SettingRow::Clock: {
            const uint32_t sec = flint::pal::power::rtc_get_sec();
            char hh[4], mm[4], ss[4];
            snprintf(hh, sizeof(hh), "%02lu", static_cast<unsigned long>((sec / 3600U) % 24U));
            snprintf(mm, sizeof(mm), "%02lu", static_cast<unsigned long>((sec / 60U) % 60U));
            snprintf(ss, sizeof(ss), "%02lu", static_cast<unsigned long>(sec % 60U));
            const char *parts[3] = {hh, mm, ss};
            int cx = rx_end - 56;
            for (int f = 0; f < 3; ++f) {
                const bool ed = (clock_edit && focused && clock_field == f);
                if (ed) {
                    g_disp.drawPill(cx - 2, ry + 3, 16, 18, kColAccent, -1, kColWhite, 12U, parts[f], true);
                } else {
                    g_disp.drawTextRaw(cx, ry + 6, 12U, focused ? kColAccent : kColInk, -1, parts[f]);
                }
                cx += 13;
                if (f < 2) {
                    g_disp.drawTextRaw(cx, ry + 6, 12U, kColMuted, -1, ":");
                    cx += 7;
                }
            }
            break;
        }
        case SettingRow::UsbCharge:
            if constexpr (flint::pal::caps().has_usb_charge) {
                g_disp.drawToggle(rx_end - 30, ry + 4, config_get_enable_charge(), focused);
            } else if constexpr (!flint::pal::caps().has_battery) {
                g_disp.drawTextRight(rx_end, ry + 6, 12U, kColMuted, -1, capNA());
            } else {
                const char *ltxt = UI_SET_LOCKED_OFF;
                const int lw = g_disp.measureTextPx(ltxt, 12U) + 12;
                g_disp.drawPill(rx_end - lw, ry + 3, lw, 18, kColSurface, kColBorder, kColMuted, 12U, ltxt);
            }
            break;
        default:
            break;
        }
    }
    g_disp.drawScrollbar(kW - 7, kSettingsY0, vis * kListRowH - 2, kSetCount, vis, static_cast<uint32_t>(scroll));
}

void drawInfoContent() {
    g_disp.fillRect(0, kContentY, kW, kContentH, kColPaper);
    const bool zh = ui_is_zh();
    const char *proj = zh ? flint::pal::caps().info_subtitle_zh : flint::pal::caps().info_subtitle_en;
    if (!proj) proj = UI_INFO_PROJECT;

    // Hero card
    g_disp.drawRoundRectR(8, 28, kW - 16, 58, 4, kColBorder, kColWhite);
    g_disp.drawEmblem4bpp(16, 39, FLINTOS_EMBLEM_W, FLINTOS_EMBLEM_H, kFlintEmblem4bpp);
    g_disp.drawVLine(56, 36, 78, kColGrid);

    g_disp.drawTextBold(66, 34, 16U, kColInk, "FlintOS");
    g_disp.drawTextClipped(130, 38, 174, 12U, kColMuted, -1, BUILD_STAMP);
    g_disp.drawTextClipped(66, 53, 142, 12U, kColMuted, -1, _TIMEZ_);
    g_disp.drawTextRight(kW - 16, 53, 12U, kColAccent, -1, "GitHub: ZhiYi-R");
    g_disp.drawTextClipped(66, 68, 238, 12U, kColText, -1, proj);

    // Keycap shortcut card
    g_disp.drawRoundRectR(8, 92, kW - 16, 114, 4, kColBorder, kColWhite);
    const auto &hints = flint::pal::keymap::shortcut_hints();
    const size_t n = flint::pal::keymap::shortcut_hint_count();
    for (size_t i = 0; i < n; ++i) {
        const int y = 98 + static_cast<int>(i) * 21;
        const char *d1 = zh ? hints[i].d1_zh : hints[i].d1_en;
        const char *d2 = zh ? hints[i].d2_zh : hints[i].d2_en;
        g_disp.drawKeycap(14, y, hints[i].k1);
        g_disp.drawTextClipped(68, y + 1, 86, 12U, kColText, -1, d1);
        g_disp.drawKeycap(160, y, hints[i].k2);
        g_disp.drawTextClipped(214, y + 1, 90, 12U, kColText, -1, d2);
    }
}

void renderShutdownFrame(uint32_t scale256) {
    const uint16_t bg = scaleRgb565(kColPaper, scale256);
    g_disp.resetClip();
    g_disp.clear(bg);
    if (scale256 > 0U) {
        g_disp.drawIndexedRgb565((kW - FLINTOS_SPLASH_W) / 2, 74,
                                 FLINTOS_SPLASH_W, FLINTOS_SPLASH_H,
                                 kFlintSplashPalette, FLINTOS_SPLASH_PAL_LEN,
                                 kFlintSplashPixels, scale256);
        constexpr int kRuleW = 44;
        const int rx0 = (kW - kRuleW) / 2;
        g_disp.drawHLine(rx0, rx0 + kRuleW - 1, 144, scaleRgb565(kColBorder, scale256));
        g_disp.drawTextCentered(12, 156, kW - 24, 12U,
                                scaleRgb565(kColMuted, scale256), -1, UI_SHUTDOWN_MSG);
    }
    g_disp.flush();
}

void animateShutdownFade() {
    flint::pal::os::sleep_ms(140);
    static constexpr uint32_t kFadeSteps[] = {
        236U, 206U, 172U, 136U, 100U, 66U, 38U, 18U, 6U, 0U,
    };
    for (uint32_t s : kFadeSteps) {
        renderShutdownFrame(s);
        flint::pal::os::sleep_ms((s == 0U) ? 25U : 20U);
    }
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
        const int pressed_btn = (g_touch.pressed_item == kItemConfirmBtn + 1) ? 1
                              : (g_touch.pressed_item == kItemConfirmBtn + 2) ? 2 : 0;
        g_disp.drawConfirmDialog(
            tgt.is_dir ? UI_DEL_DIR_TITLE : UI_DEL_FILE_TITLE,
            body,
            ui_tr("This cannot be undone.", "此操作无法撤销。"),
            ui_tr("Cancel", "取消"),
            ui_tr("Delete", "删除"),
            true,
            pressed_btn);
        drawDesktopSoftkeys();
    }
    g_disp.flush();
}

void performShutdown() {
    for (;;) {
        renderShutdownFrame(256U);

        const ShutdownStatus st = g_sys.try_sync_and_power_off(animateShutdownFade);
        if (st == ShutdownStatus::Quit || st == ShutdownStatus::WokeFromStandby) {
            g_dirty = flint::sys::kDirtyFull;
            return;
        }

        // Sync failed — real drawn Retry / Cancel buttons.
        const ConfirmDialogLayout dl = ConfirmDialogLayout::make();
        int pressed_btn = 0;
        auto drawSyncDialog = [&]() {
            g_disp.clear(kColPaper);
            g_disp.drawConfirmDialog(
                UI_STORAGE_TITLE,
                UI_SYNC_FAIL_MSG,
                ui_tr("Retry syncing or return.", "重试同步或返回。"),
                ui_tr("Cancel", "取消"),
                ui_tr("Retry", "重试"),
                false,
                pressed_btn);
            g_disp.flush();
        };
        drawSyncDialog();

        bool decided = false;
        while (!decided) {
            flint::pal::KeyEvent kev{};
            if (flint::pal::input::pop_event(kev) && kev.pressed) {
                if (kev.key == flint::pal::Key::Enter) decided = true;
                else if (kev.key == flint::pal::Key::On || kev.key == flint::pal::Key::Esc) {
                    g_dirty = flint::sys::kDirtyFull;
                    return;
                }
            }
            flint::pal::TouchEvent tev{};
            if (flint::pal::touch::pop_event(tev)) {
                const auto hit = dl.hitTest(tev.x, tev.y);
                if (tev.kind == flint::pal::TouchKind::Down) {
                    const int np = (hit == ConfirmDialogLayout::Cancel) ? 1
                                 : (hit == ConfirmDialogLayout::Confirm) ? 2 : 0;
                    if (np != pressed_btn) {
                        pressed_btn = np;
                        drawSyncDialog();
                    }
                } else if (tev.kind == flint::pal::TouchKind::Move) {
                    const int np = (hit == ConfirmDialogLayout::Cancel) ? 1
                                 : (hit == ConfirmDialogLayout::Confirm) ? 2 : 0;
                    if (np != pressed_btn) {
                        pressed_btn = np;
                        drawSyncDialog();
                    }
                } else if (tev.kind == flint::pal::TouchKind::Up) {
                    const int was = pressed_btn;
                    pressed_btn = 0;
                    if (was == 2 && hit == ConfirmDialogLayout::Confirm) {
                        decided = true;
                    } else if ((was == 1 && hit == ConfirmDialogLayout::Cancel) ||
                               hit == ConfirmDialogLayout::Outside) {
                        g_dirty = flint::sys::kDirtyFull;
                        return;
                    } else {
                        drawSyncDialog();
                    }
                }
            }
            flint::pal::os::sleep_ms(16);
        }
    }
}

SideEffect effectForHandoff(flint::services::handoff::AppId target) noexcept {
    using flint::services::handoff::AppId;
    switch (target) {
    case AppId::Calc:      return SideEffect::LaunchCalc;
    case AppId::Surface3D: return SideEffect::LaunchSurface3D;
    case AppId::Ee:        return SideEffect::LaunchEe;
    case AppId::Solver:    return SideEffect::LaunchSolver;
    case AppId::Matrix:    return SideEffect::LaunchMatrix;
    case AppId::Prob:      return SideEffect::LaunchProb;
    case AppId::Ref:       return SideEffect::LaunchRef;
    case AppId::None:
    default:               return SideEffect::None;
    }
}

void showPendingPrimeModal(const char *title) {
    g_disp.drawModalCard(title, UI_APP_PENDING, ui_tr("Press any key", "按任意键返回"));
    flint::pal::input::drain();
    for (;;) {
        flint::pal::sysinfo::poll_events();
        if (flint::pal::power::should_quit()) return;
        flint::pal::KeyEvent ev{};
        if (flint::pal::input::pop_event(ev) && ev.pressed) return;
        flint::pal::TouchEvent te{};
        if (flint::pal::touch::pop_event(te) && te.kind == flint::pal::TouchKind::Up) return;
        flint::pal::os::sleep_ms(16);
    }
}

void launchApp(SideEffect eff) {
    if (eff == SideEffect::RequestShutdown) {
        performShutdown();
        return;
    }
    if (eff == SideEffect::RequestReboot) {
        g_sys.execute_reboot();
        return;
    }

    SideEffect next = eff;
    while (next != SideEffect::None) {
        SideEffect cur = next;
        next = SideEffect::None;
        bool want_shutdown = false;

        if (cur == SideEffect::LaunchCalc) {
            g_sys.prepare_launch_calc();
            const int rc = RunPrimeCalc(&g_disp);
            if (flint::pal::power::should_quit()) return;
            want_shutdown = (rc == 2);
        } else if (cur == SideEffect::LaunchSurface3D) {
            const int rc = RunPrimeSurface(&g_disp);
            if (flint::pal::power::should_quit()) return;
            g_sys.on_return_from_surface();
            if (rc == PRIME_SURFACE_CALC) {
                next = SideEffect::LaunchCalc;
            } else if (rc == PRIME_SURFACE_SHUTDOWN) {
                want_shutdown = true;
            }
        } else if (cur == SideEffect::LaunchEe) {
            const int rc = RunPrimeEe(&g_disp);
            if (flint::pal::power::should_quit()) return;
            g_sys.on_return_from_app();
            if (rc == PRIME_EE_SHUTDOWN) {
                want_shutdown = true;
            }
        } else if (cur == SideEffect::LaunchSolver) {
            const int rc = RunPrimeSolver(&g_disp);
            if (flint::pal::power::should_quit()) return;
            g_sys.on_return_from_app();
            if (rc == PRIME_SOLVER_SHUTDOWN) {
                want_shutdown = true;
            }
        } else if (cur == SideEffect::LaunchMatrix) {
            const int rc = RunPrimeMatrix(&g_disp);
            if (flint::pal::power::should_quit()) return;
            g_sys.on_return_from_app();
            if (rc == PRIME_MATRIX_SHUTDOWN) {
                want_shutdown = true;
            }
        } else if (cur == SideEffect::LaunchProb) {
            showPendingPrimeModal(UI_APP_PROB);
            g_sys.on_return_from_app();
        } else if (cur == SideEffect::LaunchRef) {
            showPendingPrimeModal(UI_APP_REF);
            g_sys.on_return_from_app();
        }

        g_mod.clear_all();
        g_touch.reset();
        if (want_shutdown) {
            flint::services::handoff::clear();
            performShutdown();
            return;
        }
        if (next == SideEffect::None) {
            next = effectForHandoff(flint::services::handoff::peek_target());
        }
    }
    g_dirty = flint::sys::kDirtyFull;
}

void execTermCommandDirect(const char *cmd) {
    initTerm();
    termPuts(cmd);
    termPuts("\n");
    const SideEffect fx = g_sys.exec_term_command(cmd, makeTermOut());
    termPuts("> ");
    g_dirty |= flint::sys::kDirtyContent;
    if (fx != SideEffect::None) launchApp(fx);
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
    syncFilesViewport();
    if (res.effect != SideEffect::None) launchApp(res.effect);
}

void activateHomeItem(int idx) {
    g_sys.set_home_sel(idx);
    applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::Activate)));
}

void handleDesktopSoftkey(int sk) {
    if (g_sys.has_pending_delete()) {
        if (sk == 4) g_dirty |= g_sys.commit_delete();
        else if (sk == 5) g_dirty |= g_sys.cancel_delete();
        return;
    }
    if (g_sys.page() == Page::Apps) {
        if (sk == 0) activateHomeItem(g_sys.home_sel());
        else if (sk == 1) applySysResult(g_sys.dispatch(SysCommand::switch_page(Page::Files)));
        else if (sk == 2) applySysResult(g_sys.dispatch(SysCommand::switch_page(Page::Term)));
        else if (sk == 3) applySysResult(g_sys.dispatch(SysCommand::switch_page(Page::Sys)));
        else if (sk == 4) applySysResult(g_sys.dispatch(SysCommand::switch_page(Page::Set)));
        else if (sk == 5) applySysResult(g_sys.dispatch(SysCommand::switch_page(Page::Info)));
    } else if (g_sys.page() == Page::Files && g_sys.viewer_active()) {
        if (sk == 0) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::ViewerTop)));
        else if (sk == 1) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::PageUp)));
        else if (sk == 2) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::PageDown)));
        else if (sk == 5) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::Back)));
    } else if (g_sys.page() == Page::Files) {
        if (sk == 0) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::Activate)));
        else if (sk == 1) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::FilesGoParent)));
        else if (sk == 2) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::FilesDeleteRequest)));
        else if (sk == 5) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::GoHome)));
    } else if (g_sys.page() == Page::Term) {
        if (sk == 0) execTermCommandDirect("help");
        else if (sk == 1) execTermCommandDirect("ls");
        else if (sk == 2) execTermCommandDirect("free");
        else if (sk == 3) execTermCommandDirect("clear");
        else if (sk == 5) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::GoHome)));
    } else if (g_sys.page() == Page::Sys) {
        if (sk == 0) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::Activate)));
        else if (sk == 4) applySysResult(g_sys.dispatch(SysCommand::switch_page(Page::Set)));
        else if (sk == 5) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::GoHome)));
    } else if (g_sys.page() == Page::Set && g_sys.clock_edit_mode()) {
        if (sk == 0) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::ClockDec)));
        else if (sk == 1) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::ClockInc)));
        else if (sk == 2) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::ClockPrevField)));
        else if (sk == 3) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::ClockNextField)));
        else if (sk == 5) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::ClockDone)));
    } else if (g_sys.page() == Page::Set) {
        if (sk == 0) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::SettingsAdjustPrev)));
        else if (sk == 1) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::SettingsAdjustNext)));
        else if (sk == 5) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::GoHome)));
    } else if (g_sys.page() == Page::Info) {
        if (sk == 4) applySysResult(g_sys.dispatch(SysCommand::switch_page(Page::Set)));
        else if (sk == 5) applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::GoHome)));
    }
}

int hitTestHomeItem(int x, int y) noexcept {
    for (int i = 0; i < 8; ++i) {
        const int col = i % kGridCols;
        const int row = i / kGridCols;
        const int cx = kGridX0 + col * (kCardW + kGapX);
        const int cy = kGridY0 + row * (kCardH + kGapY);
        if (x >= cx && x < cx + kCardW && y >= cy && y < cy + kCardH) {
            return i;
        }
    }
    return -1;
}

int hitTestFilesRow(int x, int y) noexcept {
    (void)x;
    const bool has_notice = (fmNoticeText(g_sys.fm_notice()) != nullptr && g_sys.fm_count() > 0U);
    const int y0 = has_notice ? (kFilesY0 + 20) : kFilesY0;
    const uint32_t vis = has_notice
                             ? (g_sys.viewport().files_visible_rows > 0U ? g_sys.viewport().files_visible_rows - 1U : 0U)
                             : g_sys.viewport().files_visible_rows;
    if (y < y0 || y >= kSoftY) return -1;
    const int row = (y - y0) / kListRowH;
    if (row < 0 || row >= static_cast<int>(vis)) return -1;
    if (g_sys.fm_scroll() + static_cast<uint32_t>(row) >= g_sys.fm_count()) return -1;
    return row;
}

int hitTestSettingsRow(int x, int y) noexcept {
    (void)x;
    if (y < kSettingsY0 || y >= kSoftY) return -1;
    const int row = (y - kSettingsY0) / kListRowH;
    if (row < 0 || row >= static_cast<int>(g_sys.viewport().settings_visible_rows)) return -1;
    if (g_sys.set_scroll() + row >= static_cast<int>(SettingRow::Count)) return -1;
    return row;
}

void handleTouch(const flint::pal::TouchEvent &te) {
    g_sys.notify_user_activity();

    if (te.kind == flint::pal::TouchKind::Down) {
        g_touch.reset();
        g_touch.active = true;
        g_touch.start_x = g_touch.last_x = te.x;
        g_touch.start_y = g_touch.last_y = te.y;

        const int sk = PrimeDisplay::hitTestSoftkey(te.x, te.y);
        if (sk >= 0) {
            g_touch.pressed_softkey = sk;
            g_dirty |= flint::sys::kDirtySoftkey;
            return;
        }
        if (g_sys.has_pending_delete()) {
            const auto hit = ConfirmDialogLayout::make().hitTest(te.x, te.y);
            if (hit == ConfirmDialogLayout::Cancel) {
                g_touch.pressed_item = kItemConfirmBtn + 1;
                g_dirty |= flint::sys::kDirtyContent;
            } else if (hit == ConfirmDialogLayout::Confirm) {
                g_touch.pressed_item = kItemConfirmBtn + 2;
                g_dirty |= flint::sys::kDirtyContent;
            }
            return;
        }
        if (g_sys.page() == Page::Apps) {
            const int hi = hitTestHomeItem(te.x, te.y);
            if (hi >= 0) {
                g_touch.pressed_item = kItemHomeBase + hi;
                g_dirty |= flint::sys::kDirtyContent;
            }
        } else if (g_sys.page() == Page::Files && !g_sys.viewer_active()) {
            const int row = hitTestFilesRow(te.x, te.y);
            if (row >= 0) {
                g_touch.pressed_item = kItemFileBase + row;
                g_dirty |= flint::sys::kDirtyContent;
            }
        } else if (g_sys.page() == Page::Set) {
            const int row = hitTestSettingsRow(te.x, te.y);
            if (row >= 0) {
                g_touch.pressed_item = kItemSetBase + row;
                g_dirty |= flint::sys::kDirtyContent;
            }
        }
        return;
    }

    if (te.kind == flint::pal::TouchKind::Move && g_touch.active) {
        const int dx = abs(te.x - g_touch.start_x);
        const int dy = abs(te.y - g_touch.start_y);
        const int step_dy = te.y - g_touch.last_y;
        g_touch.last_x = te.x;
        g_touch.last_y = te.y;

        if (!g_touch.dragging && (dx > 8 || dy > 8)) {
            g_touch.dragging = true;
            if (g_touch.pressed_softkey >= 0) {
                g_touch.pressed_softkey = -1;
                g_dirty |= flint::sys::kDirtySoftkey;
            }
            if (g_touch.pressed_item >= 0) {
                g_touch.pressed_item = -1;
                g_dirty |= flint::sys::kDirtyContent;
            }
        }
        if (g_touch.dragging && !g_sys.has_pending_delete() &&
            (g_sys.page() == Page::Files || g_sys.page() == Page::Set)) {
            g_touch.drag_accum_y += step_dy;
            constexpr int kScrollStep = 24;
            while (g_touch.drag_accum_y <= -kScrollStep) {
                g_touch.drag_accum_y += kScrollStep;
                applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::NavDown)));
            }
            while (g_touch.drag_accum_y >= kScrollStep) {
                g_touch.drag_accum_y -= kScrollStep;
                applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::NavUp)));
            }
        }
        return;
    }

    if (te.kind == flint::pal::TouchKind::Up && g_touch.active) {
        const int was_sk = g_touch.pressed_softkey;
        const int was_item = g_touch.pressed_item;
        const bool was_drag = g_touch.dragging;
        g_touch.reset();
        g_dirty |= flint::sys::kDirtySoftkey | flint::sys::kDirtyContent;

        if (was_drag) return;

        if (was_sk >= 0 && PrimeDisplay::hitTestSoftkey(te.x, te.y) == was_sk) {
            handleDesktopSoftkey(was_sk);
            return;
        }
        if (g_sys.has_pending_delete()) {
            const auto hit = ConfirmDialogLayout::make().hitTest(te.x, te.y);
            if ((was_item == kItemConfirmBtn + 1 && hit == ConfirmDialogLayout::Cancel) ||
                hit == ConfirmDialogLayout::Outside) {
                g_dirty |= g_sys.cancel_delete();
            } else if (was_item == kItemConfirmBtn + 2 && hit == ConfirmDialogLayout::Confirm) {
                g_dirty |= g_sys.commit_delete();
            }
            return;
        }
        if (g_sys.page() == Page::Apps) {
            const int hi = hitTestHomeItem(te.x, te.y);
            if (hi >= 0 && was_item == kItemHomeBase + hi) {
                activateHomeItem(hi);
            }
        } else if (g_sys.page() == Page::Files && !g_sys.viewer_active()) {
            const int row = hitTestFilesRow(te.x, te.y);
            if (row >= 0 && was_item == kItemFileBase + row) {
                const uint32_t target = g_sys.fm_scroll() + static_cast<uint32_t>(row);
                if (target == g_sys.fm_sel()) {
                    applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::Activate)));
                } else {
                    while (g_sys.fm_sel() < target) {
                        const uint32_t prev = g_sys.fm_sel();
                        g_sys.dispatch(SysCommand::simple(SysCmdKind::NavDown));
                        if (g_sys.fm_sel() == prev) break;
                    }
                    while (g_sys.fm_sel() > target) {
                        const uint32_t prev = g_sys.fm_sel();
                        g_sys.dispatch(SysCommand::simple(SysCmdKind::NavUp));
                        if (g_sys.fm_sel() == prev) break;
                    }
                    g_dirty |= flint::sys::kDirtyContent;
                }
            }
        } else if (g_sys.page() == Page::Set) {
            const int row = hitTestSettingsRow(te.x, te.y);
            if (row >= 0 && was_item == kItemSetBase + row) {
                const int target = g_sys.set_scroll() + row;
                if (g_sys.clock_edit_mode()) {
                    if (target == static_cast<int>(SettingRow::Clock)) {
                        if (te.x >= 180 && te.x < 244) {
                            applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::ClockDec)));
                        } else if (te.x >= 244) {
                            applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::ClockInc)));
                        } else {
                            applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::ClockNextField)));
                        }
                    } else {
                        applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::ClockDone)));
                    }
                } else if (target != g_sys.set_sel()) {
                    // First tap selects the row only; guard loop so navigation can never hang.
                    while (g_sys.set_sel() < target) {
                        const int prev = g_sys.set_sel();
                        g_sys.dispatch(SysCommand::simple(SysCmdKind::NavDown));
                        if (g_sys.set_sel() == prev) break;
                    }
                    while (g_sys.set_sel() > target) {
                        const int prev = g_sys.set_sel();
                        g_sys.dispatch(SysCommand::simple(SysCmdKind::NavUp));
                        if (g_sys.set_sel() == prev) break;
                    }
                    g_dirty |= flint::sys::kDirtyContent;
                } else {
                    if (target == static_cast<int>(SettingRow::Clock)) {
                        applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::Activate)));
                    } else if (target == static_cast<int>(SettingRow::MemSwap) ||
                               target == static_cast<int>(SettingRow::UsbCharge)) {
                        if (te.x >= 180) {
                            applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::SettingsAdjustNext)));
                        }
                    } else if (row < 8 && g_set_prev_x0[row] >= 0) {
                        if (te.x >= g_set_prev_x0[row] && te.x < g_set_prev_x1[row]) {
                            applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::SettingsAdjustPrev)));
                        } else if (te.x >= g_set_next_x0[row] && te.x < g_set_next_x1[row]) {
                            applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::SettingsAdjustNext)));
                        }
                    } else if (te.x >= 180 && te.x < 244) {
                        applySysResult(g_sys.dispatch(SysCommand::simple(SysCmdKind::SettingsAdjustPrev)));
                    } else if (te.x >= 244) {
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
        if (key == K::Enter || key == K::F5) g_dirty |= g_sys.commit_delete();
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
            handleDesktopSoftkey(static_cast<int>(key) - static_cast<int>(K::F1));
            return;
        }
        if (!is_repeat && (key == K::Home || key == K::Esc || key == K::On)) {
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

    if (g_sys.page() == Page::Files && g_sys.viewer_active() && key >= K::F1 && key <= K::F6) {
        handleDesktopSoftkey(static_cast<int>(key) - static_cast<int>(K::F1));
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

    if (g_sys.page() == Page::Apps) {
        switch (key) {
        case K::Num1: activateHomeItem(0); return;
        case K::Num2: activateHomeItem(1); return;
        case K::Num3: activateHomeItem(2); return;
        case K::Num4: activateHomeItem(3); return;
        case K::Num5: activateHomeItem(4); return;
        case K::Num6: activateHomeItem(5); return;
        case K::Num7: activateHomeItem(6); return;
        case K::Num8: activateHomeItem(7); return;
        default: break;
        }
    }

    if (key >= K::F1 && key <= K::F6) {
        handleDesktopSoftkey(static_cast<int>(key) - static_cast<int>(K::F1));
        return;
    }

    SysCommand cmd = SysCommand::simple(SysCmdKind::None);
    switch (key) {
    case K::Up:        cmd = SysCommand::simple(SysCmdKind::NavUp); break;
    case K::Down:      cmd = SysCommand::simple(SysCmdKind::NavDown); break;
    case K::Left:      cmd = SysCommand::simple(g_sys.page() == Page::Set ? SysCmdKind::SettingsAdjustPrev : SysCmdKind::NavLeft); break;
    case K::Right:     cmd = SysCommand::simple(g_sys.page() == Page::Set ? SysCmdKind::SettingsAdjustNext : SysCmdKind::NavRight); break;
    case K::Enter:     cmd = SysCommand::simple(SysCmdKind::Activate); break;
    case K::Home:
        cmd = SysCommand::simple(SysCmdKind::GoHome);
        break;
    case K::On:
    case K::Esc:
        cmd = SysCommand::simple(SysCmdKind::Back);
        break;
    case K::Backspace:
        cmd = SysCommand::simple(g_sys.page() == Page::Files ? SysCmdKind::FilesDeleteRequest : SysCmdKind::Back);
        break;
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
        if (key == KEY_RIGHT) (void)g_sys.dispatch(SysCommand::simple(SysCmdKind::NavRight));
        else if (key == KEY_LEFT) (void)g_sys.dispatch(SysCommand::simple(SysCmdKind::NavLeft));
        else if (key == KEY_UP) (void)g_sys.dispatch(SysCommand::simple(SysCmdKind::NavUp));
        else if (key == KEY_DOWN) (void)g_sys.dispatch(SysCommand::simple(SysCmdKind::NavDown));
        else if (key == KEY_HOME) (void)g_sys.dispatch(SysCommand::simple(SysCmdKind::HomeResetFocus));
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
    g_disp.fillRect(0, kTopY, kW, kTopH - 1, kColPaper);
    g_disp.drawHLine(0, kW - 1, kTopY + kTopH - 1, kColBorder);
    g_disp.fillRect(0, kTopY + kTopH - 2, kW, 2, cancelling ? kColDanger : kColAccent);
    g_disp.drawTextClippedBold(8, kTopY + 5, kW - 16, 12U, kColInk, top_msg);
    drawAppsContent();
    g_disp.fillRect(0, kSoftY, kW, kSoftH, kColWhite);
    g_disp.drawHLine(0, kW - 1, kSoftY, kColBorder);
    g_disp.drawTextCentered(6, kSoftY + 8, kW - 12, 12U, cancelling ? kColDanger : kColInk, -1, bot_msg);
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
    vp.files_visible_rows = 7U;
    vp.settings_visible_rows = 7U;
    vp.viewer_cols = 50U;
    vp.viewer_visible_lines = 13U;
    vp.viewer_truncated_lines = 11U;
    g_sys.set_viewport(vp);
    config_init();
    g_sys.apply_boot_config();
    uint32_t last_sec = flint::pal::power::rtc_get_sec();
    g_sys.sync_1hz_baseline(last_sec);

    if (g_sys.should_auto_start_calc(false)) {
        launchApp(SideEffect::LaunchCalc);
        if (flint::pal::power::should_quit()) return;
    }

    flint::input::KeyRepeater<uint32_t, 0xFFFFU> repeater(360U, 70U);
    g_cursor_toggle_ms = flint::pal::os::ticks_ms();
    g_dirty = flint::sys::kDirtyFull;
    renderCurrent();

    while (!flint::pal::power::should_quit()) {
        flint::pal::sysinfo::poll_events();
        flint::pal::os::check_ui_suspend_point();
        if (flint::services::remote_calc::has_pending()) {
            launchApp(SideEffect::LaunchCalc);
            g_dirty = flint::sys::kDirtyFull;
            continue;
        }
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

        const uint32_t cur_sec = flint::pal::power::rtc_get_sec();
        if (cur_sec != last_sec) {
            last_sec = cur_sec;
            bool woke = false;
            const auto tres = g_sys.tick_1hz(now_ms, cur_sec, &woke);
            if (woke) {
                flint::pal::input::drain();
                flint::pal::touch::drain();
            }
            g_dirty |= tres.dirty;
            if (tres.effect != SideEffect::None) launchApp(tres.effect);
        }

        if (flint::pal::power::should_quit()) break;

        if (g_dirty != flint::sys::kDirtyNone) {
            renderCurrent();
            g_dirty = flint::sys::kDirtyNone;
        }
        flint::pal::os::sleep_ms(16);
    }
}

}  // extern "C"
