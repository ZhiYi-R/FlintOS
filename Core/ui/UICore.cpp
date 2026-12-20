/**
 * @file System/UI/Core/UICore.cpp
 * @brief Modern 4bpp bilingual desktop UI (Apps, Files+Viewer, Term, Sys, Set, Info)
 */

#include "SystemUI.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pal/pal.hpp"

#include "UICore.h"
#include "UI_Config.h"
#include "UI_Language.h"
#include "UI_build_stamp.h"
#include "flint_emblem.h"
#include "SystemConfig.h"
#include "timestamp.h"
#include "calc/CalcApp.h"
#include "surface/SurfaceApp.h"

#ifdef __cplusplus
extern "C" {
#endif

enum UIPage {
    PAGE_APPS  = 0,
    PAGE_FILES = 1,
    PAGE_TERM  = 2,
    PAGE_SYS   = 3,
    PAGE_SET   = 4,
    PAGE_INFO  = 5,
    PAGE_COUNT = 6
};

static constexpr bool kCompact = flint::pal::display::kCompact;
static constexpr bool kIsMono1 = (flint::pal::display::kFormat == flint::pal::PixelFormat::Mono1bpp);
static constexpr uint8_t kDarkSubCol = kIsMono1 ? UI_COL_WHITE : UI_COL_BORDER;
static constexpr auto kContrast = flint::pal::display::kSpec.contrast;

static constexpr uint32_t FM_PATH_MAX          = 2048U;
static constexpr uint32_t FM_VISIBLE_ROWS      = kCompact ? 4U : 5U;
static constexpr uint32_t FM_MAX_ENTRIES       = 256U;
static constexpr uint32_t FM_NAME_ARENA_BYTES  = 4096U;
static constexpr uint32_t VIEWER_MAX_BYTES     = 4096U;
static constexpr uint32_t VIEWER_COLS          = 40U;
static constexpr uint32_t VIEWER_VISIBLE_LINES = 11U;

enum SettingRow {
    SET_LANGUAGE = 0,
    SET_POWER,
    SET_CONTRAST,
    SET_AUTO_OFF,
    SET_MEM_SWAP,
    SET_AUTO_START,
    SET_CLOCK,
    SET_USB_CHARGE,
    SET_ITEM_COUNT
};
static constexpr int SET_VISIBLE_ROWS = kCompact ? 4 : 5;

UI_Display *uidisp = NULL;
SimpShell *console = NULL;
volatile bool UIForceRefresh = false;

static int curPage = PAGE_APPS;
static int lastDesktopPage = PAGE_INFO; /* VIEWS target on Apps */
static int home_sel = 0; /* row-major: Calc, Files, Term / 3D, Sys, Set */
static int set_sel = 0;
static int set_scroll = 0;
static bool clock_edit_mode = false;
static int clock_edit_field = 0; /* 0=HH, 1=MM, 2=SS */
static uint32_t swap_reboot_notice_until = 0U;

static int alpha = 0; /* 0=off, 1=A..Z, 2=a..z */
static int shift = 0; /* 0=off, 1=shift */

/* Auto-power-off & low-battery protection state */
static uint32_t g_last_activity_ms = 0U;
static uint8_t g_low_batt_secs = 0U;

/* Terminal 4-entry command history */
static constexpr int TERM_HIST_MAX = 4;
static char term_hist[TERM_HIST_MAX][80];
static int term_hist_count = 0;
static int term_hist_pos = -1;

void SystemNotifyUserActivity(void) {
    g_last_activity_ms = flint::pal::os::ticks_ms();
    if constexpr (flint::pal::caps().has_dvfs) {
        flint::pal::power::perf_pulse_interactive();
    }
}

bool SystemCheckAutoPowerOff(void) {
    if constexpr (!flint::pal::caps().has_battery) {
        return false;
    } else {
        const auto batt = flint::pal::power::battery_status();
        /* Low-battery protection: board-reported low_battery sustained for 15 s */
        if (batt.low_battery) {
            if (++g_low_batt_secs >= 15U) {
                return true;
            }
        } else {
            g_low_batt_secs = 0U;
        }

        /* Idle timeout: full power-off on battery, in-place display-off standby on external power */
        uint32_t mins = static_cast<uint32_t>(config_get_auto_off_min());
        if (mins > 0U) {
            uint32_t idle_ms = flint::pal::os::ticks_ms() - g_last_activity_ms;
            if (idle_ms >= mins * 60000U) {
                if (!batt.external_power) {
                    return true;
                }
                config_flush_if_dirty();
                (void)flint::pal::fs::sync_storage();
                if (flint::pal::power::standby()) {
                    flint::pal::input::drain();
                    SystemNotifyUserActivity();
                    g_low_batt_secs = 0U;
                }
            }
        }
        return false;
    }
}

/* Cached FATFS disk stats for Sys dashboard */
static uint32_t sys_disk_total_kb = 0U;
static uint32_t sys_disk_used_kb = 0U;
static bool sys_disk_valid = false;

/* File Manager state (heap-allocated while on PAGE_FILES, freed on exit) */
struct FmEntry {
    char *name;
    uint32_t size;
    bool is_dir;
};

static char *fm_path_buf = NULL;
static const char *fm_notice = NULL;
static FmEntry *fm_entries = NULL;
static char *fm_name_arena = NULL;
static uint32_t fm_count = 0U;
static uint32_t fm_sel = 0U;
static uint32_t fm_scroll = 0U;

/* Built-in Text Viewer state (heap-allocated only while open) */
static bool viewer_active = false;
static char *viewer_buf = NULL;
static uint32_t viewer_len = 0U;
static uint32_t viewer_file_size = 0U;
static uint16_t *viewer_line_ofs = NULL;
static uint32_t viewer_line_count = 0U;
static uint32_t viewer_top = 0U;
static char viewer_name[64];
static const char *viewer_error = NULL;

/* Forward declarations */
void UI_Suspend(void);
void UI_Resume(void);
void UI_Refrush(void);
static void renderFullUI(void);
static void renderContent(void);
static void drawTopBar(void);
static void drawSoftkeyBar(void);
static void drawPageApps(void);
static void drawPageFiles(void);
static void drawPageViewer(void);
static void drawPageSys(void);
static void drawPageSet(void);
static void drawPageInfo(void);
static void initConsole(void);
static void freeFileManager(void);
static void closeFileViewer(void);
static void openFileManager(void);
static void switchPage(int newPage, bool redraw = true);
static void performShutdown(void);
static void clearDesktopModifiers(void);
static void UI_keyScanner(void *arg);

/* ============================================================================
 * Utility Helpers
 * ============================================================================ */

static void drainKeyFifo(void) {
    flint::pal::input::drain();
}

static uint32_t waitModalKey(void) {
    drainKeyFifo();
    for (;;) {
        flint::pal::sysinfo::poll_events();
        if (flint::pal::power::should_quit()) {
            return KEY_VIEWS;
        }
        flint::pal::os::check_ui_suspend_point();
        flint::pal::KeyEvent ev{};
        if (flint::pal::input::pop_event(ev) && ev.pressed) {
            while (flint::pal::input::is_key_down(ev.key)) {
                flint::pal::sysinfo::poll_events();
                if (flint::pal::power::should_quit()) {
                    return KEY_VIEWS;
                }
                flint::pal::os::sleep_ms(15);
            }
            drainKeyFifo();
            return static_cast<uint32_t>(ev.key);
        }
        flint::pal::os::sleep_ms(15);
    }
}

static void refreshIndicator(void) {
    if constexpr (flint::pal::caps().has_indicators) {
        using namespace flint::pal::display;
        IndicatorState state{};
        if (alpha == 1) state.alpha = AlphaState::Upper;
        else if (alpha == 2) state.alpha = AlphaState::Lower;

        if (shift == 1) state.shift = ShiftState::Primary;
        else if (shift == 2) state.shift = ShiftState::Secondary;

        set_indicators(state);
    }
}

static void getTimeStrHMS(char *s, size_t max_len) {
    uint32_t sec = flint::pal::power::rtc_get_sec();
    snprintf(s, max_len, "%02lu:%02lu:%02lu",
             static_cast<unsigned long>((sec / 3600U) % 24U),
             static_cast<unsigned long>((sec / 60U) % 60U),
             static_cast<unsigned long>(sec % 60U));
}

static void getTimeStrHM(char *s, size_t max_len) {
    uint32_t sec = flint::pal::power::rtc_get_sec();
    snprintf(s, max_len, "%02lu:%02lu",
             static_cast<unsigned long>((sec / 3600U) % 24U),
             static_cast<unsigned long>((sec / 60U) % 60U));
}

static void adjustClockField(int field, int delta) {
    uint32_t sec = flint::pal::power::rtc_get_sec();
    uint32_t days = sec / 86400U;
    int hh = static_cast<int>((sec / 3600U) % 24U);
    int mm = static_cast<int>((sec / 60U) % 60U);
    int ss = static_cast<int>(sec % 60U);

    if (field == 0) {
        hh = (hh + delta + 24) % 24;
    } else if (field == 1) {
        mm = (mm + delta + 60) % 60;
    } else {
        ss = (ss + delta + 60) % 60;
    }

    uint32_t new_sec = days * 86400U + static_cast<uint32_t>(hh) * 3600U +
                       static_cast<uint32_t>(mm) * 60U + static_cast<uint32_t>(ss);
    flint::pal::power::rtc_set_sec(new_sec);
}

static void formatHumanSize(uint32_t bytes, char *out, size_t max_len) {
    if (bytes < 1024U) {
        snprintf(out, max_len, "%luB", static_cast<unsigned long>(bytes));
    } else if (bytes < 1024U * 1024U) {
        uint32_t kb = bytes / 1024U;
        if (kb < 100U) {
            uint32_t tenth = ((bytes % 1024U) * 10U) / 1024U;
            snprintf(out, max_len, "%lu.%luK", static_cast<unsigned long>(kb), static_cast<unsigned long>(tenth));
        } else {
            snprintf(out, max_len, "%luK", static_cast<unsigned long>(kb));
        }
    } else {
        uint32_t mb = bytes / (1024U * 1024U);
        uint32_t tenth = ((bytes % (1024U * 1024U)) * 10U) / (1024U * 1024U);
        snprintf(out, max_len, "%lu.%luM", static_cast<unsigned long>(mb), static_cast<unsigned long>(tenth));
    }
}

static int ciStrCmp(const char *a, const char *b) {
    if (a == NULL) return (b == NULL) ? 0 : -1;
    if (b == NULL) return 1;
    while (*a != '\0' && *b != '\0') {
        int ca = tolower(static_cast<unsigned char>(*a));
        int cb = tolower(static_cast<unsigned char>(*b));
        if (ca != cb) return ca - cb;
        a++;
        b++;
    }
    return tolower(static_cast<unsigned char>(*a)) - tolower(static_cast<unsigned char>(*b));
}

static void sysRefreshDisk(void) {
    flint::pal::fs::SpaceInfo info{};
    if (flint::pal::fs::get_space(info) == flint::pal::fs::Status::Ok) {
        sys_disk_total_kb = info.total_kb;
        sys_disk_used_kb = (info.total_kb >= info.free_kb) ? (info.total_kb - info.free_kb) : 0U;
        sys_disk_valid = true;
    } else {
        sys_disk_total_kb = 0U;
        sys_disk_used_kb = 0U;
        sys_disk_valid = false;
    }
}

static void launchCalc(void) {
    /* Release file buffers before allocating Calc and always return to Apps. */
    home_sel = 0;
    switchPage(PAGE_APPS, false);
    config_flush_if_dirty();
    drainKeyFifo();
    int ret = RunNativeCalc(uidisp);
    if (flint::pal::power::should_quit()) {
        return;
    }
    drainKeyFifo();
    shift = 0;
    alpha = 0;
    refreshIndicator();
    if (ret == CALC_EXIT_SHUTDOWN) {
        performShutdown();
        return;
    }
    renderFullUI();
}

/* ============================================================================
 * Emergency OOM & Crash Screens (Zero Heap Allocations!)
 * ============================================================================ */

static void __puts_emerg(const char *s, int x0, int line, uint8_t fsize) {
    if (uidisp == NULL || s == NULL) return;
    const int adv = (fsize == 16U) ? 8 : 6;
    const int line_h = kCompact ? 9 : 16;
    const int y0 = kCompact ? 6 : 16;
    const int max_chars = (LCD_PIX_W - x0 - 4) / adv;
    for (int i = 0; i < max_chars && s[i] != '\0'; i++) {
        uidisp->draw_char_ascii(x0 + i * adv, y0 + line * line_h, s[i], fsize, UI_COL_WHITE, UI_COL_BLACK);
    }
}

static void fmt_hex_line(char *out, const char *pfx1, uint32_t v1, const char *pfx2, uint32_t v2) {
    static const char hex[] = "0123456789ABCDEF";
    size_t pos = 0U;
    while (*pfx1 != '\0') out[pos++] = *pfx1++;
    for (int sh = 28; sh >= 0; sh -= 4) out[pos++] = hex[(v1 >> sh) & 0xFU];
    while (*pfx2 != '\0') out[pos++] = *pfx2++;
    for (int sh = 28; sh >= 0; sh -= 4) out[pos++] = hex[(v2 >> sh) & 0xFU];
    out[pos] = '\0';
}

void UI_CrashScreen(const char *desc, const char *task, uint32_t pc, uint32_t lr) {
    if (uidisp == NULL) {
        return;
    }
    const int pad = kCompact ? 2 : 8;
    const int x0 = kCompact ? 6 : 16;
    const uint8_t hdr_f = kCompact ? 8 : 16;
    const uint8_t body_f = kCompact ? 8 : 12;
    uidisp->emergencyBuffer();
    uidisp->draw_box(0, 0, LCD_PIX_W - 1, LCD_PIX_H - 1, UI_COL_BORDER, UI_COL_BORDER);
    uidisp->draw_box(pad, pad, LCD_PIX_W - 1 - pad, LCD_PIX_H - 1 - pad, UI_COL_BLACK, UI_COL_BLACK);
    __puts_emerg("!!System Crash!!", x0, 0, hdr_f);
    if (desc != NULL && desc[0] != '\0') {
        __puts_emerg(desc, x0, kCompact ? 1 : 2, body_f);
    }
    if (task != NULL && task[0] != '\0') {
        char tbuf[32];
        tbuf[0] = 'T'; tbuf[1] = 'a'; tbuf[2] = 's'; tbuf[3] = 'k'; tbuf[4] = ':';
        size_t i = 0U;
        while (i < sizeof(tbuf) - 6U && task[i] != '\0') {
            tbuf[5U + i] = task[i];
            i++;
        }
        tbuf[5U + i] = '\0';
        __puts_emerg(tbuf, x0, kCompact ? 2 : 3, body_f);
    }
    char rbuf[32];
    fmt_hex_line(rbuf, "PC:", pc, " LR:", lr);
    __puts_emerg(rbuf, x0, kCompact ? 3 : 4, body_f);
    __puts_emerg(flint::pal::keymap::reboot_hint(), x0, kCompact ? 4 : 5, body_f);
}

void UI_OOM(void) {
    if (uidisp == NULL) {
        return;
    }
    const int pad = kCompact ? 2 : 8;
    const int x0 = kCompact ? 6 : 24;
    const uint8_t hdr_f = kCompact ? 8 : 16;
    const uint8_t body_f = kCompact ? 8 : 12;
    uidisp->emergencyBuffer();
    uidisp->draw_box(0, 0, LCD_PIX_W - 1, LCD_PIX_H - 1, UI_COL_BORDER, UI_COL_BORDER);
    uidisp->draw_box(pad, pad, LCD_PIX_W - 1 - pad, LCD_PIX_H - 1 - pad, UI_COL_BLACK, UI_COL_BLACK);
    if constexpr (!kCompact) {
        uidisp->draw_box(LCD_PIX_W - 42, 16, LCD_PIX_W - 28, 80, UI_COL_MUTED, UI_COL_MUTED);
        uidisp->draw_box(LCD_PIX_W - 42, 96, LCD_PIX_W - 28, 108, UI_COL_MUTED, UI_COL_MUTED);
    }
    __puts_emerg("!!Out of Memory!!", x0, 0, hdr_f);
    if constexpr (flint::pal::caps().has_swap) {
        __puts_emerg("Enable Mem Swap or use", x0, kCompact ? 2 : 2, body_f);
        __puts_emerg("memory compression.", x0, kCompact ? 3 : 3, body_f);
    } else {
        __puts_emerg("Free memory & restart.", x0, kCompact ? 2 : 2, body_f);
    }
    __puts_emerg(flint::pal::keymap::reboot_hint(), x0, kCompact ? 4 : 5, body_f);
}

/* ============================================================================
 * Public Lifecycle Hooks
 * ============================================================================ */

void UI_Refrush(void) {
    renderFullUI();
}

void UI_Suspend(void) {
    if (uidisp != NULL) {
        uidisp->releaseBuffer();
    }
}

void UI_Resume(void) {
    if (uidisp != NULL) {
        uidisp->restoreBuffer();
    }
    drainKeyFifo();
}

/* ============================================================================
 * Unified Chrome: Top Status Bar & Bottom Softkey Bar
 * ============================================================================ */

static const char *desktopTitle(int page) {
    switch (page) {
    case PAGE_APPS:  return UI_TAB_APPS;
    case PAGE_FILES: return UI_TAB_FILES;
    case PAGE_TERM:  return UI_TAB_TERM;
    case PAGE_SYS:   return UI_TAB_SYS;
    case PAGE_SET:   return UI_TAB_SET;
    case PAGE_INFO:  return UI_TAB_INFO;
    default:         return UI_APP_TITLE;
    }
}

/* Escape non-printable/unknown bytes for display only; FatFs keeps original bytes. */
static const char *displayFilePath(const char *path, char (&out)[48]) {
    static const char hex[] = "0123456789ABCDEF";
    size_t len = 0;
    while (*path != '\0' && len < sizeof(out) - 4U) {
        const unsigned char ch = static_cast<unsigned char>(*path);
        if (ch >= 0x20U && ch <= 0x7EU && ch != '\\') {
            out[len++] = static_cast<char>(ch);
            ++path;
        } else if (ch >= 0x80U) {
            const char *next = path;
            uint32_t cp = cjkfont::utf8_next(next);
            size_t seq = static_cast<size_t>(next - path);
            if (seq > 1U && cjkfont::glyph_index(cp) >= 0 && len + seq < sizeof(out)) {
                memcpy(out + len, path, seq);
                len += seq;
                path = next;
            } else {
                out[len++] = '\\';
                out[len++] = 'x';
                out[len++] = hex[ch >> 4];
                out[len++] = hex[ch & 15U];
                ++path;
            }
        } else {
            out[len++] = '\\';
            out[len++] = 'x';
            out[len++] = hex[ch >> 4];
            out[len++] = hex[ch & 15U];
            ++path;
        }
    }
    out[len] = '\0';
    return out;
}

static const char *activeTopTitle(char (&escaped)[48]) {
    if (curPage == PAGE_FILES) {
        const char *path = (viewer_active && viewer_name[0] != '\0') ? viewer_name : fm_path_buf;
        return displayFilePath((path != NULL && *path != '\0') ? path : "/", escaped);
    }
    return desktopTitle(curPage);
}

static void drawTopBar(void) {
    if (uidisp == NULL || !uidisp->hasBuffer()) return;

    uidisp->beginFrame();
    uidisp->setClip(0, UI_TOPBAR_Y, LCD_PIX_W - 1, UI_TOPBAR_Y + UI_TOPBAR_H - 1);
    uidisp->draw_box(0, UI_TOPBAR_Y, LCD_PIX_W - 1, UI_TOPBAR_Y + UI_TOPBAR_H - 1, -1, UI_COL_INK);

    /* Right-to-left status cluster */
    const int ty8 = kCompact ? UI_TOPBAR_Y : (UI_TOPBAR_Y + 3);
    int rx = LCD_PIX_W - (kCompact ? 2 : 5);

    char hm[8];
    getTimeStrHM(hm, sizeof(hm));
    int hm_w = uidisp->measure_text_px(hm, 8);
    rx -= hm_w;
    uidisp->draw_text_raw(rx, ty8, 8, UI_COL_WHITE, -1, hm);

    if constexpr (flint::pal::caps().has_battery) {
        rx -= (kCompact ? 4 : 6);
        const auto batt = flint::pal::power::battery_status();
        char bat[12];
        if (batt.external_power) {
            snprintf(bat, sizeof(bat), "USB");
        } else {
            snprintf(bat, sizeof(bat), "%lu.%luV",
                     static_cast<unsigned long>(batt.mv / 1000U),
                     static_cast<unsigned long>((batt.mv % 1000U) / 100U));
        }
        int bat_w = uidisp->measure_text_px(bat, 8);
        rx -= bat_w;
        uidisp->draw_text_raw(rx, ty8, 8, kIsMono1 ? UI_COL_WHITE : UI_COL_PILL_BG, -1, bat);
    }

    if constexpr (flint::pal::caps().has_swap) {
        flint::pal::sysinfo::MemStats mem{};
        flint::pal::sysinfo::get_mem_stats(mem);
        if (mem.swap_enabled) {
            rx -= 5;
            int swp_w = uidisp->measure_text_px("SWP", 8);
            rx -= swp_w;
            uidisp->draw_text_raw(rx, ty8, 8, kDarkSubCol, -1, "SWP");
        }
    }

    if constexpr (flint::pal::caps().has_power_save) {
        char ps = config_get_power_save();
        if (ps == 'S' || ps == 'L') {
            rx -= 5;
            char ps_s[2] = { ps, '\0' };
            rx -= 6;
            uidisp->draw_text_raw(rx, ty8, 8, UI_COL_WHITE, -1, ps_s);
        }
    }

    /* Left title clipped cleanly before status cluster */
    const int title_x = kCompact ? 2 : 5;
    int max_title_w = rx - (kCompact ? 4 : 10);
    if (max_title_w > 12) {
        char escaped[48];
        const char *title = activeTopTitle(escaped);
        if constexpr (kCompact) {
            const uint8_t tf = UI_Display::hasNonAscii(title) ? 12 : 8;
            uidisp->draw_text_clipped(title_x, UI_TOPBAR_Y, max_title_w, tf, UI_COL_WHITE, -1, title);
        } else {
            int ty = ui_is_zh() && curPage != PAGE_FILES ? (UI_TOPBAR_Y + 1) : UI_TOPBAR_Y;
            uidisp->draw_text_clipped(title_x, ty, max_title_w, 12, UI_COL_WHITE, -1, title);
            if (curPage == PAGE_APPS) {
                const char *vkey = flint::pal::keymap::labels().views;
                int x = 5 + uidisp->measure_text_px(UI_TAB_APPS, 12) + 12;
                const char *target = desktopTitle(lastDesktopPage);
                int label_x = x + uidisp->measure_text_px(vkey, 8) + 5;
                if (label_x + uidisp->measure_text_px(target, 12) <= rx - 5) {
                    uidisp->draw_text_raw(x, UI_TOPBAR_Y + 3, 8, kDarkSubCol, -1, vkey);
                    uidisp->draw_text_raw(label_x, ty, 12, UI_COL_WHITE, -1, target);
                }
            }
        }
    }

    uidisp->resetClip();
    uidisp->endFrame();
}

static void drawSoftkeyBar(void) {
    if (uidisp == NULL || !uidisp->hasBuffer()) return;

    const char *labels[UI_SOFTKEY_COUNT];
    int active_idx = -1;

    if (curPage == PAGE_FILES && viewer_active) {
        labels[0] = UI_SK_TOP;
        labels[1] = UI_SK_PGUP;
        labels[2] = UI_SK_PGDN;
        labels[3] = "";
        labels[4] = "";
        labels[5] = UI_SK_BACK;
        active_idx = -1;
    } else if (curPage == PAGE_SET && clock_edit_mode) {
        labels[0] = "-";
        labels[1] = "+";
        labels[2] = "<";
        labels[3] = ">";
        labels[4] = "";
        labels[5] = UI_SK_DONE;
        active_idx = 5;
    } else {
        for (int i = 0; i < UI_SOFTKEY_COUNT; ++i) labels[i] = desktopTitle(i);
        active_idx = curPage;
    }

    uidisp->beginFrame();
    uidisp->setClip(0, UI_SOFTKEY_Y, LCD_PIX_W - 1, LCD_PIX_H - 1);
    uidisp->draw_hline(0, LCD_PIX_W - 1, UI_SOFTKEY_Y, UI_COL_BORDER);

    for (int i = 0; i < UI_SOFTKEY_COUNT; i++) {
        int x0 = (i * LCD_PIX_W) / UI_SOFTKEY_COUNT;
        int x1 = ((i + 1) * LCD_PIX_W) / UI_SOFTKEY_COUNT - 1;
        int w = x1 - x0 + 1;
        bool is_active = (i == active_idx);

        if (is_active) {
            uidisp->draw_box(static_cast<uint32_t>(x0), UI_SOFTKEY_Y, static_cast<uint32_t>(x1), LCD_PIX_H - 1, -1, UI_COL_INK);
        } else {
            uidisp->draw_box(static_cast<uint32_t>(x0), UI_SOFTKEY_Y + 1, static_cast<uint32_t>(x1), LCD_PIX_H - 1, -1, UI_COL_SURFACE);
            if (i + 1 < UI_SOFTKEY_COUNT && (i + 1) != active_idx) {
                uidisp->draw_vline(x1, UI_SOFTKEY_Y + 2, LCD_PIX_H - 2, UI_COL_BORDER);
            }
        }

        if (labels[i] != NULL && labels[i][0] != '\0') {
            uint8_t fg = is_active ? UI_COL_WHITE : UI_COL_TEXT;
            if constexpr (kCompact) {
                const bool z = UI_Display::hasNonAscii(labels[i]);
                uidisp->draw_text_centered(x0 + 1, UI_SOFTKEY_Y + 1, w - 2, z ? 12 : 8, fg, -1, labels[i]);
            } else {
                int ty = UI_Display::hasNonAscii(labels[i]) ? (UI_SOFTKEY_Y + 2) : (UI_SOFTKEY_Y + 1);
                uidisp->draw_text_centered(x0 + 1, ty, w - 2, 12, fg, -1, labels[i]);
            }
        }
    }

    uidisp->resetClip();
    uidisp->endFrame();
}

/* ============================================================================
 * Page 0: Apps (Modern Home Launcher)
 * ============================================================================ */

static void drawMicroIcon(int cx, int cy, int tile_idx, uint8_t col) {
    /* Draw crisp 14x11 vector icon centered around (cx, cy) */
    int x = cx - 7;
    int y = cy - 5;
    switch (tile_idx) {
    case 1: /* Folder (Files) */
        uidisp->draw_rect(x, y, 6, 3, col, col);
        uidisp->draw_round_rect(x, y + 2, 14, 9, col, -1);
        break;
    case 2: /* Terminal >_ (Term) */
        uidisp->draw_round_rect(x, y, 14, 11, col, -1);
        uidisp->draw_point(static_cast<uint32_t>(x + 3), static_cast<uint32_t>(y + 3), col);
        uidisp->draw_point(static_cast<uint32_t>(x + 4), static_cast<uint32_t>(y + 4), col);
        uidisp->draw_point(static_cast<uint32_t>(x + 5), static_cast<uint32_t>(y + 5), col);
        uidisp->draw_point(static_cast<uint32_t>(x + 4), static_cast<uint32_t>(y + 6), col);
        uidisp->draw_point(static_cast<uint32_t>(x + 3), static_cast<uint32_t>(y + 7), col);
        uidisp->draw_hline(x + 7, x + 10, y + 7, col);
        break;
    case 3: /* System Monitor Bars (Sys) */
        uidisp->draw_round_rect(x, y, 14, 11, col, -1);
        uidisp->draw_rect(x + 3, y + 6, 2, 3, -1, col);
        uidisp->draw_rect(x + 6, y + 4, 2, 5, -1, col);
        uidisp->draw_rect(x + 9, y + 2, 2, 7, -1, col);
        break;
    case 4: /* Settings sliders (Set) */
        uidisp->draw_hline(x, x + 13, y + 3, col);
        uidisp->draw_rect(x + 3, y + 1, 3, 5, -1, col);
        uidisp->draw_hline(x, x + 13, y + 8, col);
        uidisp->draw_rect(x + 8, y + 6, 3, 5, -1, col);
        break;
    default:
        break;
    }
}

static void drawAppTile(int y, bool surface) {
    const bool selected = home_sel == (surface ? 3 : 0);
    const uint8_t fg = selected ? UI_COL_WHITE : UI_COL_INK;
    uidisp->draw_round_rect(6, y, 120, 40, selected ? UI_COL_INK : UI_COL_BORDER,
                            selected ? UI_COL_INK : UI_COL_SURFACE);
    if (surface) {
        /* Isometric saddle preview */
        for (int i = -2; i <= 2; ++i) {
            for (int j = -2; j <= 1; ++j) {
                int x = 29 + 4 * (i - j), h = y + 19 + 2 * (i + j);
                int a = i * i - j * j, b = a - 2 * j - 1;
                uidisp->draw_line(static_cast<uint32_t>(x), static_cast<uint32_t>(h + a),
                                  static_cast<uint32_t>(x - 4), static_cast<uint32_t>(h + 2 + b), fg);
                uidisp->draw_line(static_cast<uint32_t>(58 - x), static_cast<uint32_t>(h - a),
                                  static_cast<uint32_t>(62 - x), static_cast<uint32_t>(h + 2 - b), fg);
            }
        }
    } else {
        static const int8_t wave[] = {0, -5, -9, -11, -9, -5, 0, 5, 9, 11, 9, 5, 0};
        uidisp->draw_hline(11, 47, y + 19, UI_COL_BORDER);
        uidisp->draw_vline(29, y + 6, y + 32, UI_COL_BORDER);
        for (int i = 0; i < 12; ++i) {
            uidisp->draw_line(static_cast<uint32_t>(11 + 3 * i), static_cast<uint32_t>(y + 19 + wave[i]),
                              static_cast<uint32_t>(14 + 3 * i), static_cast<uint32_t>(y + 19 + wave[i + 1]), fg);
        }
    }
    const char *title = surface ? UI_APP_3D : UI_APP_CALC;
    char sub_buf[24];
    const char *sub = UI_APPS_SUB_3D;
    if (!surface) {
        if (!ui_is_zh()) {
            snprintf(sub_buf, sizeof(sub_buf), UI_APPS_SUB_CAS_EN, flint::pal::keymap::labels().apps);
            sub = sub_buf;
        } else {
            sub = UI_APPS_SUB_CAS_CN;
        }
    }
    const bool zh_sub = UI_Display::hasNonAscii(sub);
    uidisp->draw_text_raw(54, y + (UI_Display::hasNonAscii(title) ? 6 : 6), 12, fg, -1, title);
    uidisp->draw_text_clipped(54, y + (zh_sub ? 22 : 23), 70, zh_sub ? 12 : 8,
                              selected ? UI_COL_SURFACE : UI_COL_MUTED, -1, sub);
}

static void drawPageApps(void) {
    uidisp->beginFrame();
    uidisp->draw_box(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1, -1, UI_COL_WHITE);
    if constexpr (kCompact) {
        const char *labels[6] = {
            UI_APP_CALC, UI_TAB_FILES, UI_TAB_TERM,
            UI_APP_3D,   UI_TAB_SYS,   UI_TAB_SET
        };
        const int cols = 3;
        const int rows = 2;
        const int pad = 2;
        const int tw = (LCD_PIX_W - pad * (cols + 1)) / cols;
        const int th = (UI_CONTENT_H - pad * (rows + 1)) / rows;
        for (int i = 0; i < 6; ++i) {
            const int r = i / cols;
            const int c = i % cols;
            const int tx = pad + c * (tw + pad);
            const int ty = UI_CONTENT_Y + pad + r * (th + pad);
            const bool focused = (home_sel == i);
            const uint8_t fg = focused ? UI_COL_WHITE : UI_COL_TEXT;
            uidisp->draw_round_rect(tx, ty, tw, th, UI_COL_INK, focused ? UI_COL_INK : UI_COL_SURFACE);
            const bool z = UI_Display::hasNonAscii(labels[i]);
            const uint8_t lf = z ? 12 : 8;
            const int ly = ty + ((th - lf) > 0 ? (th - lf) / 2 : 0);
            uidisp->setClip(tx + 1, ty + 1, tx + tw - 2, ty + th - 2);
            uidisp->draw_text_centered(tx + 2, ly, tw - 4, lf, fg, -1, labels[i]);
            uidisp->resetClip();
        }
        uidisp->endFrame();
        return;
    }
    drawAppTile(20, false);
    drawAppTile(65, true);

    /* Right 2x2 Quick Tiles (uniform 6px gutters): Files, Term, Sys, Set */
    const char *tile_labels[4] = { UI_TAB_FILES, UI_TAB_TERM, UI_TAB_SYS, UI_TAB_SET };
    const int tx_col[2] = { 132, 194 };
    const int ty_row[2] = { 20, 65 };
    const int tw = 56, th = 40;

    for (int t = 0; t < 4; t++) {
        int tx = tx_col[t & 1];
        int ty = ty_row[t >> 1];
        bool focused = (home_sel == (t < 2 ? t + 1 : t + 2));
        uint8_t fg = focused ? UI_COL_WHITE : UI_COL_TEXT;

        if (focused) {
            uidisp->draw_round_rect(tx, ty, tw, th, UI_COL_INK, UI_COL_INK);
        } else {
            uidisp->draw_round_rect(tx, ty, tw, th, UI_COL_BORDER, UI_COL_SURFACE);
        }

        drawMicroIcon(tx + tw / 2, ty + 13, t + 1, fg);
        uidisp->setClip(tx + 2, ty + 20, tx + tw - 3, ty + th - 2);
        int ly = UI_Display::hasNonAscii(tile_labels[t]) ? (ty + 23) : (ty + 21);
        uidisp->draw_text_centered(tx + 2, ly, tw - 4, 12, fg, -1, tile_labels[t]);
        uidisp->resetClip();
    }

    uidisp->endFrame();
}

static bool moveHomeFocus(int key) {
    int before = home_sel;
    switch (key) {
    case KEY_RIGHT: if (home_sel % 3 != 2) ++home_sel; break;
    case KEY_LEFT:  if (home_sel % 3 != 0) --home_sel; break;
    case KEY_UP:    if (home_sel >= 3) home_sel -= 3; break;
    case KEY_DOWN:  if (home_sel < 3) home_sel += 3; break;
    case KEY_HOME:  home_sel = 0; break;
    default: break;
    }
    return before != home_sel;
}

void SystemDrawCalcHome(int key, bool cancelling) {
    if (uidisp == NULL || !uidisp->hasBuffer()) return;
    moveHomeFocus(key);
    uidisp->beginFrame();
    uidisp->draw_rect(0, UI_TOPBAR_Y, LCD_PIX_W, UI_TOPBAR_H, -1, UI_COL_INK);
    char top_buf[64];
    char bot_buf[64];
    const char *top_msg = UI_CALC_CANCELLING;
    const char *bot_msg = UI_CALC_WAIT;
    if (!cancelling) {
        snprintf(top_buf, sizeof(top_buf), UI_CALC_RUNNING, flint::pal::keymap::labels().apps);
        snprintf(bot_buf, sizeof(bot_buf), UI_CALC_CANCEL_HINT, flint::pal::keymap::labels().on);
        top_msg = top_buf;
        bot_msg = bot_buf;
    }
    const bool zt = UI_Display::hasNonAscii(top_msg) && !kCompact;
    uidisp->draw_text_clipped(kCompact ? 2 : 5, zt ? (UI_TOPBAR_Y + 1) : (kCompact ? UI_TOPBAR_Y : (UI_TOPBAR_Y + 3)),
                              LCD_PIX_W - (kCompact ? 4 : 10), zt ? 12 : 8, UI_COL_WHITE, -1, top_msg);
    drawPageApps();
    uidisp->draw_rect(0, UI_SOFTKEY_Y, LCD_PIX_W, UI_SOFTKEY_H, -1, UI_COL_SURFACE);
    const bool zb = UI_Display::hasNonAscii(bot_msg) && !kCompact;
    uidisp->draw_text_centered(0, zb ? (UI_SOFTKEY_Y + 2) : (kCompact ? (UI_SOFTKEY_Y + 1) : (UI_SOFTKEY_Y + 4)),
                               LCD_PIX_W, zb ? 12 : 8, UI_COL_INK, -1, bot_msg);
    uidisp->endFrame();
}

/* ============================================================================
 * Page 1: File Manager + Built-in Text Viewer
 * ============================================================================ */

static void freeDirEntries(void) {
    if (fm_entries != NULL) {
        free(fm_entries);
        fm_entries = NULL;
    }
    if (fm_name_arena != NULL) {
        free(fm_name_arena);
        fm_name_arena = NULL;
    }
    fm_count = 0U;
    fm_sel = 0U;
    fm_scroll = 0U;
}

static void closeFileViewer(void) {
    viewer_active = false;
    viewer_error = NULL;
    free(viewer_buf);
    viewer_buf = NULL;
    free(viewer_line_ofs);
    viewer_line_ofs = NULL;
    viewer_len = 0U;
    viewer_file_size = 0U;
    viewer_line_count = 0U;
    viewer_top = 0U;
    viewer_name[0] = '\0';
}

static void freeFileManager(void) {
    closeFileViewer();
    freeDirEntries();
    free(fm_path_buf);
    fm_path_buf = NULL;
    fm_notice = NULL;
}

static void sortDirEntries(void) {
    for (uint32_t i = 1U; i < fm_count; i++) {
        FmEntry key = fm_entries[i];
        uint32_t j = i;
        while (j > 0U) {
            const FmEntry &prev = fm_entries[j - 1U];
            bool swap_needed = false;
            if (key.is_dir != prev.is_dir) {
                swap_needed = key.is_dir;
            } else if (ciStrCmp(key.name, prev.name) < 0) {
                swap_needed = true;
            }
            if (!swap_needed) break;
            fm_entries[j] = fm_entries[j - 1U];
            j--;
        }
        fm_entries[j] = key;
    }
}

static void refreshDir(void) {
    freeDirEntries();
    fm_notice = NULL;
    if (fm_path_buf == NULL || !flint::pal::fs::is_mounted()) {
        return;
    }

    flint::pal::fs::Entry *fno = static_cast<flint::pal::fs::Entry *>(malloc(sizeof(flint::pal::fs::Entry)));
    fm_entries = static_cast<FmEntry *>(malloc(FM_MAX_ENTRIES * sizeof(FmEntry)));
    fm_name_arena = static_cast<char *>(malloc(FM_NAME_ARENA_BYTES));
    if (fno == NULL || fm_entries == NULL || fm_name_arena == NULL) {
        free(fno);
        freeDirEntries();
        fm_notice = UI_FILES_OOM;
        return;
    }

    size_t arena_pos = 0U;
    flint::pal::fs::Dir dir{};
    flint::pal::fs::Status res = flint::pal::fs::opendir(dir, fm_path_buf);
    if (res == flint::pal::fs::Status::Ok) {
        while (fm_count < FM_MAX_ENTRIES) {
            bool has_entry = false;
            res = flint::pal::fs::readdir(dir, *fno, &has_entry);
            if (res != flint::pal::fs::Status::Ok || !has_entry || fno->name[0] == '\0') {
                break;
            }
            size_t nlen = strlen(fno->name);
            if (arena_pos + nlen + 1U > FM_NAME_ARENA_BYTES) {
                break;
            }
            char *name = fm_name_arena + arena_pos;
            memcpy(name, fno->name, nlen + 1U);
            arena_pos += nlen + 1U;
            fm_entries[fm_count++] = {name, fno->size, fno->is_dir};
        }
        flint::pal::fs::Status close_res = flint::pal::fs::closedir(dir);
        if (res == flint::pal::fs::Status::Ok) {
            res = close_res;
        }
    }
    if (res != flint::pal::fs::Status::Ok) {
        fm_notice = UI_FILES_READ_ERR;
    }

    free(fno);
    if (fm_count == 0U) {
        freeDirEntries();
    } else {
        sortDirEntries();
    }
}

static void openFileManager(void) {
    freeFileManager();
    fm_path_buf = static_cast<char *>(malloc(FM_PATH_MAX));
    if (fm_path_buf == NULL) {
        fm_notice = UI_FILES_OOM;
        return;
    }

    fm_path_buf[0] = '/';
    fm_path_buf[1] = '\0';
    refreshDir();
}

static uint32_t viewerVisibleLines(void) {
    bool truncated = (viewer_file_size > VIEWER_MAX_BYTES);
    constexpr uint32_t line_h = 8U;
    uint32_t avail_h = truncated ? (UI_CONTENT_H - 14U) : (UI_CONTENT_H - 6U);
    uint32_t vis = avail_h / line_h;
    return (vis > 0U) ? vis : 1U;
}

static uint32_t viewerAdvanceLine(uint32_t pos) {
    const uint32_t max_px = static_cast<uint32_t>(LCD_PIX_W - 12);
    uint32_t px = 0U;
    while (pos < viewer_len) {
        unsigned char ch = static_cast<unsigned char>(viewer_buf[pos]);
        if (ch == '\r') {
            pos++;
            if (pos < viewer_len && viewer_buf[pos] == '\n') {
                pos++;
            }
            break;
        }
        if (ch == '\n') {
            pos++;
            break;
        }
        if (px > 0U && px + 6U > max_px) {
            break;
        }
        pos++;
        px += 6U;
    }
    return pos;
}

static bool viewerBuildLineIndex(void) {
    uint32_t lines = 0U;
    uint32_t pos = 0U;
    while (pos < viewer_len) {
        lines++;
        pos = viewerAdvanceLine(pos);
    }

    viewer_line_ofs = static_cast<uint16_t *>(malloc((lines + 1U) * sizeof(uint16_t)));
    if (viewer_line_ofs == NULL) {
        return false;
    }

    uint32_t idx = 0U;
    pos = 0U;
    while (pos < viewer_len && idx < lines) {
        viewer_line_ofs[idx++] = static_cast<uint16_t>(pos);
        pos = viewerAdvanceLine(pos);
    }
    viewer_line_ofs[idx] = static_cast<uint16_t>(viewer_len);
    viewer_line_count = idx;
    return true;
}

static void openFileViewer(const char *full_path, const char *display_name) {
    closeFileViewer();
    viewer_active = true;

    if (display_name != NULL) {
        strncpy(viewer_name, display_name, sizeof(viewer_name) - 1U);
        viewer_name[sizeof(viewer_name) - 1U] = '\0';
    }

    flint::pal::fs::File fp{};
    uint32_t bytes_read = 0U;
    flint::pal::fs::Status res = flint::pal::fs::open(fp, full_path, flint::pal::fs::OpenMode::Read);
    if (res == flint::pal::fs::Status::Ok) {
        viewer_file_size = flint::pal::fs::size(fp);
        uint32_t to_read = (viewer_file_size > VIEWER_MAX_BYTES) ? VIEWER_MAX_BYTES : viewer_file_size;
        if (to_read > 0U) {
            viewer_buf = static_cast<char *>(malloc(to_read + 1U));
            res = (viewer_buf != NULL) ? flint::pal::fs::read(fp, viewer_buf, to_read, &bytes_read)
                                       : flint::pal::fs::Status::IoError;
        }
        flint::pal::fs::Status close_res = flint::pal::fs::close(fp);
        if (res == flint::pal::fs::Status::Ok) {
            res = close_res;
        }
    }

    if (res != flint::pal::fs::Status::Ok) {
        free(viewer_buf);
        viewer_buf = NULL;
        viewer_error = UI_VIEWER_ERR;
        return;
    }
    if (bytes_read == 0U) {
        free(viewer_buf);
        viewer_buf = NULL;
        return;
    }

    viewer_len = static_cast<uint32_t>(bytes_read);
    viewer_buf[viewer_len] = '\0';
    if (!viewerBuildLineIndex()) {
        free(viewer_buf);
        viewer_buf = NULL;
        viewer_len = 0U;
        viewer_error = UI_FILES_OOM;
    }
}

static void drawPageViewer(void) {
    uidisp->beginFrame();
    uidisp->draw_box(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1, -1, UI_COL_WHITE);

    if (viewer_error != NULL) {
        const uint8_t ef = kCompact ? 8 : 12;
        uidisp->draw_text_centered(4, UI_CONTENT_Y + (UI_CONTENT_H - ef) / 2, LCD_PIX_W - 8, ef, UI_COL_MUTED, -1, viewer_error);
        uidisp->endFrame();
        return;
    }
    if (viewer_line_count == 0U || viewer_buf == NULL || viewer_line_ofs == NULL) {
        const uint8_t ef = kCompact ? 8 : 12;
        uidisp->draw_text_centered(4, UI_CONTENT_Y + (UI_CONTENT_H - ef) / 2, LCD_PIX_W - 8, ef, UI_COL_MUTED, -1, UI_VIEWER_EMPTY);
        uidisp->endFrame();
        return;
    }

    bool truncated = (viewer_file_size > VIEWER_MAX_BYTES);
    constexpr uint32_t line_h = 8U;
    uint32_t vis_lines = viewerVisibleLines();

    const int start_y = UI_CONTENT_Y + 3;
    for (uint32_t r = 0U; r < vis_lines; r++) {
        uint32_t li = viewer_top + r;
        if (li >= viewer_line_count) break;
        uint32_t ofs = viewer_line_ofs[li];
        uint32_t end = viewer_line_ofs[li + 1U];
        if (end > viewer_len) end = viewer_len;

        int x = 4;
        int y = start_y + static_cast<int>(r * line_h);
        int max_x = LCD_PIX_W - 8;
        for (uint32_t p = ofs; p < end && x < max_x; p++) {
            unsigned char ch = static_cast<unsigned char>(viewer_buf[p]);
            if (ch == '\r' || ch == '\n') break;
            if (ch == '\t') {
                ch = ' ';
            } else if (ch < 0x20U || ch > 0x7EU) {
                ch = '.';
            }
            uidisp->draw_char_ascii(x, y, static_cast<char>(ch), 8, UI_COL_TEXT, -1);
            x += 6;
        }
    }

    if (truncated) {
        char tbuf[64];
        char fsz[16];
        formatHumanSize(viewer_file_size, fsz, sizeof(fsz));
        snprintf(tbuf, sizeof(tbuf), UI_VIEWER_PREVIEW_FMT, fsz);
        const bool zh_t = UI_Display::hasNonAscii(tbuf);
        const int bar_h = zh_t ? 14 : 11;
        uidisp->draw_box(0, UI_CONTENT_Y + UI_CONTENT_H - bar_h, LCD_PIX_W - 7,
                         UI_CONTENT_Y + UI_CONTENT_H - 1, -1, UI_COL_SURFACE);
        uidisp->draw_text_centered(2, UI_CONTENT_Y + UI_CONTENT_H - (zh_t ? 13 : 10),
                                   LCD_PIX_W - 10, zh_t ? 12 : 8, UI_COL_MUTED, -1, tbuf);
    }

    if (viewer_line_count > vis_lines) {
        uidisp->draw_scrollbar(LCD_PIX_W - 5, UI_CONTENT_Y + 4, UI_CONTENT_H - 8,
                               viewer_line_count, vis_lines, viewer_top);
    }

    uidisp->endFrame();
}

static void drawPageFiles(void) {
    if (viewer_active) {
        drawPageViewer();
        return;
    }

    uidisp->beginFrame();
    uidisp->draw_box(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1, -1, UI_COL_WHITE);

    /* Compact breadcrumb bar */
    const int hdr_h = kCompact ? 9 : 15;
    const int row_h = kCompact ? 9 : 16;
    const uint8_t row_f = kCompact ? 8 : 12;
    uidisp->draw_box(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + hdr_h - 2, -1, UI_COL_SURFACE);
    uidisp->draw_hline(0, LCD_PIX_W - 1, UI_CONTENT_Y + hdr_h - 1, UI_COL_BORDER);

    char count_buf[24];
    snprintf(count_buf, sizeof(count_buf), "%lu %s", static_cast<unsigned long>(fm_count), UI_FILES_ITEMS);
    const bool zh_count = UI_Display::hasNonAscii(count_buf);
    const uint8_t count_font = (zh_count && !kCompact) ? 12 : 8;
    int cw = uidisp->measure_text_px(count_buf, count_font);
    uidisp->setClip(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + hdr_h - 2);
    uidisp->draw_text_raw(LCD_PIX_W - (kCompact ? 2 : 5) - cw,
                          UI_CONTENT_Y + (kCompact ? 0 : (zh_count ? 1 : 3)),
                          count_font, UI_COL_MUTED, -1, count_buf);
    int max_path_w = LCD_PIX_W - (kCompact ? 6 : 14) - cw;
    if (max_path_w > 20) {
        if (fm_count > 0U && fm_notice != NULL) {
            uidisp->draw_text_clipped(kCompact ? 2 : 5, UI_CONTENT_Y + (kCompact ? 0 : 1),
                                      max_path_w, row_f, UI_COL_TEXT, -1, fm_notice);
        } else {
            char escaped[48];
            const char *pstr = displayFilePath(fm_path_buf != NULL ? fm_path_buf : "/", escaped);
            const bool zh_path = UI_Display::hasNonAscii(pstr);
            const uint8_t pf = (zh_path && !kCompact) ? 12 : 8;
            uidisp->draw_text_clipped(kCompact ? 2 : 5,
                                      UI_CONTENT_Y + (kCompact ? 0 : (zh_path ? 1 : 3)),
                                      max_path_w, pf, UI_COL_TEXT, -1, pstr);
        }
    }
    uidisp->resetClip();

    if (!flint::pal::fs::is_mounted()) {
        uidisp->draw_text_centered(4, UI_CONTENT_Y + hdr_h + (UI_CONTENT_H - hdr_h - row_f) / 2,
                                   LCD_PIX_W - 8, row_f, UI_COL_MUTED, -1, UI_FILES_NO_FS);
        uidisp->endFrame();
        return;
    }

    if (fm_count == 0U || fm_entries == NULL) {
        const char *message = (fm_notice != NULL) ? fm_notice : UI_FILES_EMPTY;
        uidisp->draw_text_centered(4, UI_CONTENT_Y + hdr_h + (UI_CONTENT_H - hdr_h - row_f) / 2,
                                   LCD_PIX_W - 8, row_f, UI_COL_MUTED, -1, message);
        uidisp->endFrame();
        return;
    }

    bool has_sb = (fm_count > FM_VISIBLE_ROWS);
    int row_right = has_sb ? (LCD_PIX_W - (kCompact ? 5 : 8)) : (LCD_PIX_W - 2);
    const int list_y0 = UI_CONTENT_Y + hdr_h;

    for (uint32_t r = 0U; r < FM_VISIBLE_ROWS; r++) {
        uint32_t idx = fm_scroll + r;
        if (idx >= fm_count) break;
        int ry = list_y0 + static_cast<int>(r * static_cast<uint32_t>(row_h));
        bool selected = (idx == fm_sel);

        if (selected) {
            uidisp->draw_round_rect(kCompact ? 1 : 2, ry, row_right - (kCompact ? 1 : 2), row_h - 1, UI_COL_INK, UI_COL_FOCUS_BG);
        } else {
            uint8_t bg = (r & 1U) ? UI_COL_ALT_ROW : UI_COL_WHITE;
            uidisp->draw_box(0, static_cast<uint32_t>(ry), static_cast<uint32_t>(row_right), static_cast<uint32_t>(ry + row_h - 1), -1, bg);
        }

        uint8_t fg = selected ? UI_COL_WHITE : UI_COL_TEXT;
        uint8_t muted = selected ? (kIsMono1 ? UI_COL_WHITE : UI_COL_PILL_BG) : UI_COL_MUTED;
        const int ty_off = kCompact ? 0 : 4;

        const FmEntry &e = fm_entries[idx];
        if (e.is_dir) {
            uidisp->draw_text_raw(kCompact ? 2 : 6, ry + ty_off, 8, muted, -1, kCompact ? "D" : "[D]");
        }

        int name_right = row_right - (kCompact ? 2 : 5);
        if (!e.is_dir) {
            char sz_buf[16];
            formatHumanSize(e.size, sz_buf, sizeof(sz_buf));
            int sw = uidisp->measure_text_px(sz_buf, 8);
            uidisp->draw_text_raw(row_right - (kCompact ? 2 : 5) - sw, ry + ty_off, 8, muted, -1, sz_buf);
            name_right = row_right - (kCompact ? 5 : 10) - sw;
        }

        int name_x = kCompact ? 10 : 26;
        int max_nw = name_right - name_x;
        if (max_nw > 12 && e.name != NULL) {
            uidisp->setClip(name_x, ry, name_right, ry + row_h - 1);
            char escaped[48];
            uidisp->draw_text_clipped(name_x, ry + (kCompact ? 0 : 1), max_nw, row_f, fg, -1,
                                      displayFilePath(e.name, escaped));
            uidisp->resetClip();
        }
    }

    if (has_sb) {
        uidisp->draw_scrollbar(LCD_PIX_W - (kCompact ? 4 : 5), list_y0 + 1,
                               static_cast<int>(FM_VISIBLE_ROWS) * row_h - 2,
                               fm_count, FM_VISIBLE_ROWS, fm_scroll);
    }

    uidisp->endFrame();
}

static void fmEnsureVisible(void) {
    if (fm_count == 0U) {
        fm_sel = 0U;
        fm_scroll = 0U;
        return;
    }
    if (fm_sel >= fm_count) {
        fm_sel = fm_count - 1U;
    }
    if (fm_sel < fm_scroll) {
        fm_scroll = fm_sel;
    } else if (fm_sel >= fm_scroll + FM_VISIBLE_ROWS) {
        fm_scroll = fm_sel - FM_VISIBLE_ROWS + 1U;
    }
    if (fm_count > FM_VISIBLE_ROWS) {
        uint32_t max_sc = fm_count - FM_VISIBLE_ROWS;
        if (fm_scroll > max_sc) fm_scroll = max_sc;
    } else {
        fm_scroll = 0U;
    }
}

static bool fmGoParent(void) {
    if (fm_path_buf == NULL || fm_path_buf[1] == '\0') {
        return false;
    }

    fm_path_buf[strlen(fm_path_buf) - 1U] = '\0';
    strrchr(fm_path_buf, '/')[1] = '\0';
    refreshDir();
    return true;
}

static bool fmAppendPath(const char *name, size_t path_len, bool directory) {
    size_t name_len = strlen(name);
    if (name_len + (directory ? 2U : 1U) > FM_PATH_MAX - path_len) {
        fm_notice = UI_FILES_PATH_LONG;
        drawPageFiles();
        return false;
    }
    memcpy(fm_path_buf + path_len, name, name_len);
    path_len += name_len;
    if (directory) {
        fm_path_buf[path_len++] = '/';
    }
    fm_path_buf[path_len] = '\0';
    return true;
}

static void fmActivateSelected(void) {
    if (fm_count == 0U && fm_notice != NULL) {
        if (fm_path_buf == NULL) {
            openFileManager();
        } else {
            refreshDir();
        }
        renderFullUI();
        return;
    }
    if (fm_count == 0U || fm_entries == NULL || fm_sel >= fm_count || fm_path_buf == NULL) {
        return;
    }
    const FmEntry &entry = fm_entries[fm_sel];
    if (entry.name == NULL || entry.name[0] == '\0') {
        return;
    }

    size_t path_len = strlen(fm_path_buf);
    if (!fmAppendPath(entry.name, path_len, entry.is_dir)) {
        return;
    }
    if (entry.is_dir) {
        refreshDir();
    } else {
        fm_notice = NULL;
        openFileViewer(fm_path_buf, entry.name);
        fm_path_buf[path_len] = '\0';
    }
    renderFullUI();
}

static void fmDeleteSelected(void) {
    if (fm_count == 0U || fm_entries == NULL || fm_sel >= fm_count || fm_path_buf == NULL) {
        return;
    }
    const FmEntry &entry = fm_entries[fm_sel];
    if (entry.name == NULL || entry.name[0] == '\0' ||
        strcmp(entry.name, ".") == 0 || strcmp(entry.name, "..") == 0) {
        return;
    }

    size_t path_len = strlen(fm_path_buf);
    if (!fmAppendPath(entry.name, path_len, false)) {
        return;
    }

    const char *title = entry.is_dir ? UI_DEL_DIR_TITLE : UI_DEL_FILE_TITLE;
    char escaped[48];
    char hint_buf[48];
    snprintf(hint_buf, sizeof(hint_buf), UI_DEL_CONFIRM_HINT,
             flint::pal::keymap::labels().enter, flint::pal::keymap::labels().views);
    UI_Modal::drawCard(uidisp, title, displayFilePath(entry.name, escaped), hint_buf);
    if (waitModalKey() != KEY_ENTER) {
        fm_path_buf[path_len] = '\0';
        renderFullUI();
        return;
    }

    UI_Modal::drawCard(uidisp, title, UI_WAIT_TEXT, NULL);
    flint::pal::fs::Status res = entry.is_dir
        ? flint::pal::fs::remove_recursive(fm_path_buf)
        : flint::pal::fs::remove(fm_path_buf);
    fm_path_buf[path_len] = '\0';
    sys_disk_valid = false;

    uint32_t old_sel = fm_sel;
    refreshDir();
    fm_sel = old_sel;
    fmEnsureVisible();
    if (res != flint::pal::fs::Status::Ok && fm_notice == NULL) {
        fm_notice = UI_FILES_DELETE_ERR;
    }
    renderFullUI();
}

/* ============================================================================
 * Page 2: Term (Interactive Console)
 * ============================================================================ */

static void normalizeTermPath(const char *arg, char *out, size_t max_len) {
    if (out == NULL || max_len < 2U) return;
    if (arg == NULL || arg[0] == '\0') {
        out[0] = '/';
        out[1] = '\0';
        return;
    }
    size_t pos = 0U;
    if (arg[0] != '/') {
        out[pos++] = '/';
    }
    size_t alen = strlen(arg);
    if (pos + alen >= max_len) {
        alen = (max_len - 1U) - pos;
    }
    memcpy(out + pos, arg, alen);
    pos += alen;
    while (pos > 1U && out[pos - 1U] == '/') {
        pos--;
    }
    out[pos] = '\0';
}

static void termExecCommand(SimpShell *sh, const char *cmdline) {
    if (sh == NULL || cmdline == NULL) return;

    while (*cmdline == ' ' || *cmdline == '\t') cmdline++;
    if (*cmdline == '\0') return;

    if (term_hist_count == 0 || strcmp(term_hist[term_hist_count - 1], cmdline) != 0) {
        if (term_hist_count >= TERM_HIST_MAX) {
            memmove(&term_hist[0], &term_hist[1], (TERM_HIST_MAX - 1) * sizeof(term_hist[0]));
            term_hist_count = TERM_HIST_MAX - 1;
        }
        strncpy(term_hist[term_hist_count], cmdline, sizeof(term_hist[0]) - 1U);
        term_hist[term_hist_count][sizeof(term_hist[0]) - 1U] = '\0';
        term_hist_count++;
    }
    term_hist_pos = -1;

    char cmd[24];
    size_t clen = 0U;
    while (cmdline[clen] != '\0' && cmdline[clen] != ' ' && cmdline[clen] != '\t' && clen + 1U < sizeof(cmd)) {
        cmd[clen] = cmdline[clen];
        clen++;
    }
    cmd[clen] = '\0';

    const char *arg = cmdline + clen;
    while (*arg == ' ' || *arg == '\t') arg++;
    char argbuf[64];
    size_t alen = strlen(arg);
    while (alen > 0U && (arg[alen - 1U] == ' ' || arg[alen - 1U] == '\t')) alen--;
    if (alen >= sizeof(argbuf)) alen = sizeof(argbuf) - 1U;
    memcpy(argbuf, arg, alen);
    argbuf[alen] = '\0';

    if (strcmp(cmd, "off") == 0) {
        sh->puts("Syncing & powering off...\n");
        performShutdown();
        return;
    }
    if (strcmp(cmd, "reboot") == 0) {
        sh->puts("Syncing & rebooting...\n");
        config_flush_if_dirty();
        (void)flint::pal::fs::sync_storage();
        flint::pal::os::sleep_ms(150);
        flint::pal::power::reboot();
        return;
    }

    if (uidisp != NULL) uidisp->beginFrame();

    if (strcmp(cmd, "help") == 0) {
        sh->puts("help clear ver free sys ps df\n"
                 "ls [dir]  cat <file>  rm <path>\n"
                 "sync  reboot  off\n");
    } else if (strcmp(cmd, "ps") == 0) {
        flint::pal::os::print_task_stats();
        sh->printf("Tasks: %lu (stats -> UART)\n", static_cast<unsigned long>(flint::pal::os::task_count()));
    } else if (strcmp(cmd, "clear") == 0) {
        sh->clear();
    } else if (strcmp(cmd, "ver") == 0) {
        sh->printf("FlintOS %s\n%s\n", BUILD_STAMP, _TIMEZ_);
    } else if (strcmp(cmd, "free") == 0) {
        flint::pal::sysinfo::MemStats mem{};
        flint::pal::sysinfo::get_mem_stats(mem);
        sh->printf("RAM:  %lu/%lu KB\n",
                   static_cast<unsigned long>(mem.heap_used_bytes / 1024U),
                   static_cast<unsigned long>(mem.heap_total_bytes / 1024U));
        if constexpr (flint::pal::caps().has_zram) {
            uint32_t ztot_kb = mem.zram_total_bytes / 1024U;
            uint32_t zused_kb = mem.zram_used_bytes / 1024U;
            sh->printf("ZRAM: %lu/%lu KB (%.2f)\n",
                       static_cast<unsigned long>(zused_kb), static_cast<unsigned long>(ztot_kb),
                       static_cast<double>(mem.zram_comp_rate));
        } else {
            sh->puts("ZRAM: N/A\n");
        }
        if constexpr (flint::pal::caps().has_swap) {
            char hbuf[24];
            if (flint::pal::sysinfo::format_heap_detail(hbuf, sizeof(hbuf)) > 0U) {
                sh->printf("Heap: %s swap:%s\n", hbuf, mem.swap_enabled ? "on" : "off");
            } else {
                sh->printf("Swap: %s\n", mem.swap_enabled ? "on" : "off");
            }
        } else {
            sh->printf("Platform: %s\n", flint::pal::caps().platform_name);
        }
    } else if (strcmp(cmd, "sys") == 0) {
        const char *ps_str = "N/A";
        if constexpr (flint::pal::caps().has_power_save) {
            char ps = config_get_power_save();
            ps_str = (ps == 'S') ? "Auto" : ((ps == 'L') ? "Eco" : "Max");
        }
        char hms[12];
        getTimeStrHMS(hms, sizeof(hms));
        if constexpr (flint::pal::caps().has_dvfs) {
            uint32_t mhz = flint::pal::power::cpu_freq_mhz();
            auto st = flint::pal::power::perf_status();
            char detail[24];
            detail[0] = '\0';
            flint::pal::power::format_perf_detail(detail, sizeof(detail));
            sh->printf("CPU: %lu MHz (P%u/%u %u%%)\n",
                       static_cast<unsigned long>(mhz),
                       static_cast<unsigned>(st.level),
                       static_cast<unsigned>(st.max_level),
                       static_cast<unsigned>(st.busy_pct));
            if (detail[0] != '\0') {
                sh->printf("Pwr: %s (%s)\n", ps_str, detail);
            } else {
                sh->printf("Pwr: %s\n", ps_str);
            }
        } else {
            uint32_t mhz = flint::pal::power::cpu_freq_mhz();
            if (mhz > 0U) {
                sh->printf("CPU: %lu MHz  Pwr: %s\n",
                           static_cast<unsigned long>(mhz), ps_str);
            } else {
                sh->printf("CPU: %s  Pwr: %s\n",
                           flint::pal::caps().platform_name, ps_str);
            }
        }

        char temp_s[12];
        if constexpr (flint::pal::caps().has_temp_sensor) {
            snprintf(temp_s, sizeof(temp_s), "%ld C",
                     static_cast<long>(flint::pal::power::core_temp_c()));
        } else {
            snprintf(temp_s, sizeof(temp_s), "N/A");
        }
        char batt_s[16];
        if constexpr (!flint::pal::caps().has_battery) {
            snprintf(batt_s, sizeof(batt_s), "N/A");
        } else {
            const auto batt = flint::pal::power::battery_status();
            if (batt.external_power) {
                snprintf(batt_s, sizeof(batt_s), "USB");
            } else {
                snprintf(batt_s, sizeof(batt_s), "%lu mV", static_cast<unsigned long>(batt.mv));
            }
        }
        sh->printf("Temp: %s  Batt: %s\n", temp_s, batt_s);
        sh->printf("Time: %s\n", hms);
    } else if (strcmp(cmd, "df") == 0) {
        if (!flint::pal::fs::is_mounted()) {
            sh->puts("FS not mounted\n");
        } else {
            flint::pal::fs::SpaceInfo info{};
            if (flint::pal::fs::get_space(info) == flint::pal::fs::Status::Ok) {
                uint32_t used = (info.total_kb >= info.free_kb) ? (info.total_kb - info.free_kb) : 0U;
                sh->printf("Used: %lu/%lu KB (%lu free)\n",
                           static_cast<unsigned long>(used), static_cast<unsigned long>(info.total_kb),
                           static_cast<unsigned long>(info.free_kb));
            } else {
                sh->puts("df failed\n");
            }
        }
    } else if (strcmp(cmd, "ls") == 0) {
        if (!flint::pal::fs::is_mounted()) {
            sh->puts("FS not mounted\n");
        } else {
            char lpath[80];
            normalizeTermPath(argbuf, lpath, sizeof(lpath));
            flint::pal::fs::Dir dir{};
            flint::pal::fs::Entry *fno = static_cast<flint::pal::fs::Entry *>(malloc(sizeof(flint::pal::fs::Entry)));
            if (fno == NULL) {
                sh->puts("OOM\n");
            } else if (flint::pal::fs::opendir(dir, lpath) != flint::pal::fs::Status::Ok) {
                sh->printf("ls: cannot open %s\n", lpath);
            } else {
                uint32_t n = 0U;
                bool has_entry = false;
                while (flint::pal::fs::readdir(dir, *fno, &has_entry) == flint::pal::fs::Status::Ok &&
                       has_entry && fno->name[0] != '\0') {
                    if (fno->is_dir) {
                        sh->printf("[D] %.36s\n", fno->name);
                    } else {
                        char sz[12];
                        formatHumanSize(fno->size, sz, sizeof(sz));
                        sh->printf("    %-28.28s %7s\n", fno->name, sz);
                    }
                    n++;
                    if (n >= 64U) {
                        sh->puts("... (truncated)\n");
                        break;
                    }
                }
                if (n == 0U) {
                    sh->puts("(empty)\n");
                }
                (void)flint::pal::fs::closedir(dir);
            }
            free(fno);
        }
    } else if (strcmp(cmd, "cat") == 0) {
        if (argbuf[0] == '\0') {
            sh->puts("usage: cat <path>\n");
        } else if (!flint::pal::fs::is_mounted()) {
            sh->puts("FS not mounted\n");
        } else {
            char fpath[80];
            normalizeTermPath(argbuf, fpath, sizeof(fpath));
            flint::pal::fs::File fp{};
            char *buf = static_cast<char *>(malloc(513U));
            if (buf == NULL) {
                sh->puts("OOM\n");
            } else if (flint::pal::fs::open(fp, fpath, flint::pal::fs::OpenMode::Read) != flint::pal::fs::Status::Ok) {
                sh->printf("cat: cannot open %s\n", fpath);
            } else {
                uint32_t br = 0U;
                flint::pal::fs::Status fr = flint::pal::fs::read(fp, buf, 512U, &br);
                uint32_t fsz = flint::pal::fs::size(fp);
                (void)flint::pal::fs::close(fp);
                if (fr == flint::pal::fs::Status::Ok) {
                    for (uint32_t i = 0U; i < br; i++) {
                        unsigned char ch = static_cast<unsigned char>(buf[i]);
                        if (ch == '\t') buf[i] = ' ';
                        else if (ch != '\n' && ch != '\r' && (ch < 0x20U || ch > 0x7EU)) buf[i] = '.';
                    }
                    buf[br] = '\0';
                    sh->puts(buf);
                    if (br == 0U || buf[br - 1U] != '\n') {
                        sh->puts("\n");
                    }
                    if (fsz > 512U) {
                        sh->printf("... (%lu bytes total)\n", static_cast<unsigned long>(fsz));
                    }
                } else {
                    sh->puts("cat: read error\n");
                }
            }
            free(buf);
        }
    } else if (strcmp(cmd, "rm") == 0) {
        if (argbuf[0] == '\0') {
            sh->puts("usage: rm <path>\n");
        } else if (!flint::pal::fs::is_mounted()) {
            sh->puts("FS not mounted\n");
        } else {
            char *pbuf = static_cast<char *>(malloc(FM_PATH_MAX));
            if (pbuf == NULL) {
                sh->puts("OOM\n");
            } else {
                normalizeTermPath(argbuf, pbuf, FM_PATH_MAX);
                if (strcmp(pbuf, "/") == 0 || strcmp(pbuf, "/.") == 0 || strcmp(pbuf, "/..") == 0) {
                    sh->puts("rm: refused\n");
                } else {
                    flint::pal::fs::Status fr = flint::pal::fs::remove_recursive(pbuf);
                    if (fr == flint::pal::fs::Status::Ok) {
                        sys_disk_valid = false;
                        sh->puts("OK\n");
                    } else {
                        sh->printf("rm: err %d\n", static_cast<int>(fr));
                    }
                }
                free(pbuf);
            }
        }
    } else if (strcmp(cmd, "sync") == 0) {
        config_save();
        if (flint::pal::fs::sync_storage() == flint::pal::fs::Status::Ok) {
            sh->puts("Sync OK\n");
        } else {
            sh->puts("Sync FAILED\n");
        }
    } else {
        sh->printf("Unknown: %s (try 'help')\n", cmd);
    }

    if (uidisp != NULL) uidisp->endFrame();
}

static void initConsole(void) {
    if (console == NULL) {
        console = new SimpShell(uidisp, termExecCommand);
        if (console != NULL) {
            if (uidisp != NULL) uidisp->beginFrame();
            console->puts("FlintOS Terminal\n"
                          "Type 'help' for commands.\n");
            console->prompt();
            if (uidisp != NULL) uidisp->endFrame();
        }
    }
}

/* ============================================================================
 * Page 3: Sys (Live Hardware & Memory Dashboard)
 * ============================================================================ */

static void drawMetricBlock(int y, const char *label, const char *val_str, uint32_t pct, int bar_h) {
    uidisp->setClip(0, y, LCD_PIX_W - 1, y + 15);
    uidisp->draw_text_raw(8, y + 2, 12, UI_COL_TEXT, -1, label);
    const bool zh_v = UI_Display::hasNonAscii(val_str);
    const uint8_t vf = zh_v ? 12 : 8;
    int vw = uidisp->measure_text_px(val_str, vf);
    uidisp->draw_text_raw(LCD_PIX_W - 8 - vw, y + (zh_v ? 2 : 5), vf, UI_COL_MUTED, -1, val_str);
    uidisp->resetClip();
    uidisp->draw_progress_bar(8, y + 16, LCD_PIX_W - 16, bar_h, pct);
}

static inline const char *uiCapNA(void) {
    return ui_tr("N/A", "无");
}

static void drawPageSys(void) {
    if (uidisp == NULL || !uidisp->hasBuffer()) return;

    const bool zh = ui_is_zh();
    flint::pal::sysinfo::MemStats mem{};
    flint::pal::sysinfo::get_mem_stats(mem);
    uidisp->beginFrame();
    uidisp->draw_box(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1, -1, UI_COL_WHITE);

    if constexpr (kCompact) {
        char line[48];
        int ly = UI_CONTENT_Y + 2;
        if (mem.heap_total_bytes > 0U) {
            snprintf(line, sizeof(line), "RAM %lu/%luK",
                     static_cast<unsigned long>(mem.heap_used_bytes / 1024U),
                     static_cast<unsigned long>(mem.heap_total_bytes / 1024U));
        } else {
            snprintf(line, sizeof(line), "RAM %luK",
                     static_cast<unsigned long>(mem.heap_used_bytes / 1024U));
        }
        uidisp->draw_text_clipped(3, ly, LCD_PIX_W - 6, 8, UI_COL_TEXT, -1, line);
        ly += 11;
        if (sys_disk_valid && sys_disk_total_kb > 0U) {
            snprintf(line, sizeof(line), "Disk %lu/%luM",
                     static_cast<unsigned long>(sys_disk_used_kb / 1024U),
                     static_cast<unsigned long>(sys_disk_total_kb / 1024U));
        } else {
            snprintf(line, sizeof(line), "Disk N/A");
        }
        uidisp->draw_text_clipped(3, ly, LCD_PIX_W - 6, 8, UI_COL_TEXT, -1, line);
        ly += 11;
        uint32_t mhz = flint::pal::power::cpu_freq_mhz();
        if (mhz > 0U) {
            snprintf(line, sizeof(line), "CPU %luMHz", static_cast<unsigned long>(mhz));
        } else {
            snprintf(line, sizeof(line), "%s", flint::pal::caps().platform_name);
        }
        uidisp->draw_text_clipped(3, ly, LCD_PIX_W - 6, 8, UI_COL_MUTED, -1, line);
        ly += 11;
        if constexpr (flint::pal::caps().has_battery) {
            const auto batt = flint::pal::power::battery_status();
            if (batt.external_power) snprintf(line, sizeof(line), "Pwr USB");
            else snprintf(line, sizeof(line), "Bat %lumV", static_cast<unsigned long>(batt.mv));
        } else {
            snprintf(line, sizeof(line), "Pwr Ext");
        }
        uidisp->draw_text_clipped(3, ly, LCD_PIX_W - 6, 8, UI_COL_MUTED, -1, line);
        uidisp->endFrame();
        return;
    }

    /* 1. RAM */
    char vbuf[36];
    uint32_t ram_pct = 0U;
    if (mem.heap_total_bytes > 0U) {
        uint32_t ram_used = mem.heap_used_bytes / 1024U;
        uint32_t ram_tot = mem.heap_total_bytes / 1024U;
        ram_pct = (ram_tot > 0U) ? ((ram_used * 100U) / ram_tot) : 0U;
        snprintf(vbuf, sizeof(vbuf), "%lu/%lu KB", static_cast<unsigned long>(ram_used), static_cast<unsigned long>(ram_tot));
    } else {
        snprintf(vbuf, sizeof(vbuf), "%s", uiCapNA());
    }
    drawMetricBlock(zh ? 15 : 16, UI_SYS_RAM, vbuf, ram_pct, zh ? 6 : 7);

    /* 2. ZRAM */
    uint32_t zpct = 0U;
    if constexpr (flint::pal::caps().has_zram) {
        uint32_t ztot_kb = mem.zram_total_bytes / 1024U;
        uint32_t zused_kb = mem.zram_used_bytes / 1024U;
        zpct = (ztot_kb > 0U) ? ((zused_kb * 100U) / ztot_kb) : 0U;
        snprintf(vbuf, sizeof(vbuf), "%lu/%lu KB (%.2f)",
                 static_cast<unsigned long>(zused_kb), static_cast<unsigned long>(ztot_kb),
                 static_cast<double>(mem.zram_comp_rate));
    } else {
        snprintf(vbuf, sizeof(vbuf), "%s", uiCapNA());
    }
    drawMetricBlock(zh ? 38 : 40, UI_SYS_ZRAM, vbuf, zpct, zh ? 6 : 7);

    /* 3. Disk */
    uint32_t dpct = 0U;
    if (sys_disk_valid && sys_disk_total_kb > 0U) {
        dpct = static_cast<uint32_t>((static_cast<uint64_t>(sys_disk_used_kb) * 100U) / static_cast<uint64_t>(sys_disk_total_kb));
        uint32_t u_mb = sys_disk_used_kb / 1024U;
        uint32_t u_dec = ((sys_disk_used_kb % 1024U) * 10U) / 1024U;
        uint32_t t_mb = sys_disk_total_kb / 1024U;
        uint32_t t_dec = ((sys_disk_total_kb % 1024U) * 10U) / 1024U;
        snprintf(vbuf, sizeof(vbuf), "%lu.%lu/%lu.%lu MB",
                 static_cast<unsigned long>(u_mb), static_cast<unsigned long>(u_dec),
                 static_cast<unsigned long>(t_mb), static_cast<unsigned long>(t_dec));
    } else {
        snprintf(vbuf, sizeof(vbuf), "%s", UI_SYS_NA);
    }
    drawMetricBlock(zh ? 61 : 64, UI_SYS_DISK, vbuf, dpct, zh ? 5 : 6);

    /* 4. Bottom 2-row hardware strip (EN: y=88..109 h=22, ZH: y=84..110 h=27 for 2x12px) */
    uidisp->draw_round_rect(6, zh ? 84 : 88, LCD_PIX_W - 12, zh ? 27 : 22, UI_COL_BORDER, UI_COL_SURFACE);

    char cpu_str[24];
    uint32_t mhz = flint::pal::power::cpu_freq_mhz();
    if (mhz > 0U) {
        if constexpr (flint::pal::caps().has_dvfs) {
            auto st = flint::pal::power::perf_status();
            if (st.level > 0U) {
                snprintf(cpu_str, sizeof(cpu_str), "%luM P%u",
                         static_cast<unsigned long>(mhz), static_cast<unsigned>(st.level));
            } else {
                snprintf(cpu_str, sizeof(cpu_str), "%lu MHz", static_cast<unsigned long>(mhz));
            }
        } else {
            snprintf(cpu_str, sizeof(cpu_str), "%lu MHz", static_cast<unsigned long>(mhz));
        }
    } else {
        snprintf(cpu_str, sizeof(cpu_str), "%s", flint::pal::caps().platform_name);
    }
    char temp_str[16];
    if constexpr (flint::pal::caps().has_temp_sensor) {
        snprintf(temp_str, sizeof(temp_str), "%ldC", static_cast<long>(flint::pal::power::core_temp_c()));
    } else {
        snprintf(temp_str, sizeof(temp_str), "%s", uiCapNA());
    }
    char hw1[64];
    snprintf(hw1, sizeof(hw1), "%s: %s | %s: %s", UI_SYS_CPU, cpu_str, UI_SYS_TEMP, temp_str);
    uidisp->draw_text_clipped(12, zh ? 85 : 91, LCD_PIX_W - 24, zh ? 12 : 8, UI_COL_TEXT, -1, hw1);

    char batt_str[16];
    if constexpr (!flint::pal::caps().has_battery) {
        snprintf(batt_str, sizeof(batt_str), "%s", uiCapNA());
    } else {
        const auto batt = flint::pal::power::battery_status();
        if (batt.external_power) {
            snprintf(batt_str, sizeof(batt_str), "USB");
        } else {
            snprintf(batt_str, sizeof(batt_str), "%lu mV", static_cast<unsigned long>(batt.mv));
        }
    }
    char hw2[64];
    if constexpr (flint::pal::caps().has_swap) {
        char hbuf[24];
        if (flint::pal::sysinfo::format_heap_detail(hbuf, sizeof(hbuf)) > 0U) {
            snprintf(hw2, sizeof(hw2), "%s: %s | %s: %s",
                     UI_SYS_BATT, batt_str, UI_SYS_HEAP, hbuf);
        } else {
            snprintf(hw2, sizeof(hw2), "%s: %s | %s: %s",
                     UI_SYS_BATT, batt_str, UI_SYS_HEAP, uiCapNA());
        }
    } else {
        snprintf(hw2, sizeof(hw2), "%s: %s | %s: %s",
                 UI_SYS_BATT, batt_str, UI_SYS_HEAP, uiCapNA());
    }
    uidisp->draw_text_clipped(12, zh ? 97 : 100, LCD_PIX_W - 24, zh ? 12 : 8, UI_COL_MUTED, -1, hw2);

    uidisp->endFrame();
}

/* ============================================================================
 * Page 4: Set (Unified Scrollable Settings List)
 * ============================================================================ */

static void setEnsureVisible(void) {
    if (set_sel < 0) set_sel = 0;
    if (set_sel >= SET_ITEM_COUNT) set_sel = SET_ITEM_COUNT - 1;
    if (set_sel < set_scroll) set_scroll = set_sel;
    if (set_sel >= set_scroll + SET_VISIBLE_ROWS) set_scroll = set_sel - SET_VISIBLE_ROWS + 1;
    int max_sc = SET_ITEM_COUNT - SET_VISIBLE_ROWS;
    if (set_scroll < 0) set_scroll = 0;
    if (set_scroll > max_sc) set_scroll = max_sc;
}

static void drawPageSet(void) {
    if (uidisp == NULL || !uidisp->hasBuffer()) return;

    const char *row_labels[SET_ITEM_COUNT] = {
        UI_SET_LANG,
        UI_SET_PWR,
        UI_SET_CONTRAST,
        UI_SET_AUTOOFF,
        UI_SET_SWAP,
        UI_SET_AUTO_CAS,
        UI_SET_CLOCK,
        UI_SET_CHARGE
    };

    uidisp->beginFrame();
    uidisp->draw_box(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1, -1, UI_COL_WHITE);

    const int row_x = kCompact ? 2 : 4;
    const int row_w = LCD_PIX_W - (kCompact ? 8 : 12);
    const int row_h = kCompact ? 11 : 18;
    const int list_y0 = kCompact ? (UI_CONTENT_Y + 1) : 18;
    const uint8_t row_f = kCompact ? 8 : 12;
    const int text_dy = kCompact ? 1 : 2;
    const int rx_end = row_x + row_w - (kCompact ? 3 : 6);
    const int lbl_max_w = kCompact ? (row_w / 2 - 2) : 128;
    const int val_clip_x = kCompact ? (row_x + row_w / 2 - 4) : 126;

    for (int r = 0; r < SET_VISIBLE_ROWS; r++) {
        int idx = set_scroll + r;
        if (idx >= SET_ITEM_COUNT) break;

        int ry = list_y0 + r * row_h;
        bool focused = (idx == set_sel);

        if (focused) {
            uidisp->draw_round_rect(row_x, ry, row_w, row_h - 1, UI_COL_INK, UI_COL_FOCUS_BG);
        } else if (r + 1 < SET_VISIBLE_ROWS) {
            uidisp->draw_hline(row_x + 4, row_x + row_w - 4, ry + row_h - 1, kIsMono1 ? UI_COL_BORDER : UI_COL_SURFACE);
        }

        uint8_t fg = focused ? UI_COL_WHITE : UI_COL_TEXT;
        uint8_t muted = focused ? (kIsMono1 ? UI_COL_WHITE : UI_COL_PILL_BG) : UI_COL_MUTED;

        uidisp->setClip(row_x + 2, ry, val_clip_x + 14, ry + row_h - 2);
        uidisp->draw_text_clipped(row_x + (kCompact ? 3 : 6), ry + text_dy, lbl_max_w, row_f, fg, -1, row_labels[idx]);
        uidisp->resetClip();

        uidisp->setClip(val_clip_x, ry, row_x + row_w - 2, ry + row_h - 2);
        switch (idx) {
        case SET_LANGUAGE: {
            const char *lv = UI_LANG_NAME;
            int vw = uidisp->measure_text_px(lv, row_f);
            uidisp->draw_text_raw(rx_end - vw, ry + text_dy, row_f, fg, -1, lv);
            break;
        }
        case SET_POWER: {
            const char *ps_val = uiCapNA();
            uint8_t col = muted;
            if constexpr (flint::pal::caps().has_power_save) {
                char ps = config_get_power_save();
                ps_val = (ps == 'S') ? UI_SET_PWR_SAVE :
                         ((ps == 'L') ? UI_SET_PWR_LOW : UI_SET_PWR_MAX);
                col = fg;
            }
            int vw = uidisp->measure_text_px(ps_val, row_f);
            uidisp->draw_text_raw(rx_end - vw, ry + text_dy, row_f, col, -1, ps_val);
            break;
        }
        case SET_CONTRAST: {
            char cbuf[16];
            uint8_t col = muted;
            if constexpr (flint::pal::caps().has_contrast) {
                snprintf(cbuf, sizeof(cbuf), "%u", static_cast<unsigned>(config_get_contrast()));
                col = fg;
            } else {
                snprintf(cbuf, sizeof(cbuf), "%s", uiCapNA());
            }
            int vw = uidisp->measure_text_px(cbuf, row_f);
            uidisp->draw_text_raw(rx_end - vw, ry + text_dy, row_f, col, -1, cbuf);
            break;
        }
        case SET_AUTO_OFF: {
            char abuf[24];
            uint8_t col = muted;
            if constexpr (flint::pal::caps().has_battery) {
                uint8_t mins = static_cast<uint8_t>(config_get_auto_off_min());
                if (mins == 0U) {
                    snprintf(abuf, sizeof(abuf), "%s", UI_SET_PWR_OFF);
                } else {
                    snprintf(abuf, sizeof(abuf), UI_SET_AUTOOFF_FMT, static_cast<unsigned>(mins));
                }
                col = fg;
            } else {
                snprintf(abuf, sizeof(abuf), "%s", uiCapNA());
            }
            int vw = uidisp->measure_text_px(abuf, row_f);
            uidisp->draw_text_raw(rx_end - vw, ry + text_dy, row_f, col, -1, abuf);
            break;
        }
        case SET_MEM_SWAP: {
            if constexpr (!flint::pal::caps().has_swap) {
                const char *na = uiCapNA();
                int vw = uidisp->measure_text_px(na, row_f);
                uidisp->draw_text_raw(rx_end - vw, ry + text_dy, row_f, muted, -1, na);
                break;
            } else {
                flint::pal::sysinfo::MemStats mem{};
                flint::pal::sysinfo::get_mem_stats(mem);
                uidisp->draw_toggle(rx_end - 22, ry + 3, mem.swap_enabled, focused);
                bool show_reboot = false;
                if (mem.swap_enabled && !config_get_enable_mem_swap()) {
                    show_reboot = true;
                } else if (swap_reboot_notice_until != 0U &&
                           static_cast<int32_t>(swap_reboot_notice_until - flint::pal::os::ticks_ms()) > 0) {
                    show_reboot = true;
                }
                if (show_reboot) {
                    const char *rb = UI_SET_SWAP_REBOOT;
                    int rw = uidisp->measure_text_px(rb, row_f);
                    uidisp->draw_text_raw(rx_end - 26 - rw, ry + text_dy, row_f, muted, -1, rb);
                }
                break;
            }
        }
        case SET_AUTO_START: {
            int am = config_get_auto_start();
            const char *am_val = (am == AUTO_START_CALC) ? UI_APP_CALC : UI_SET_PWR_OFF;
            int vw = uidisp->measure_text_px(am_val, row_f);
            uidisp->draw_text_raw(rx_end - vw, ry + text_dy, row_f, fg, -1, am_val);
            break;
        }
        case SET_CLOCK: {
            uint32_t sec = flint::pal::power::rtc_get_sec();
            char hh[4], mm[4], ss[4];
            snprintf(hh, sizeof(hh), "%02lu", static_cast<unsigned long>((sec / 3600U) % 24U));
            snprintf(mm, sizeof(mm), "%02lu", static_cast<unsigned long>((sec / 60U) % 60U));
            snprintf(ss, sizeof(ss), "%02lu", static_cast<unsigned long>(sec % 60U));

            const char *parts[3] = { hh, mm, ss };
            int cx = rx_end - 54;
            for (int f = 0; f < 3; f++) {
                bool ed = (clock_edit_mode && focused && clock_edit_field == f);
                if (ed) {
                    uidisp->draw_round_rect(cx, ry + text_dy, 14, row_f + 1, UI_COL_WHITE, UI_COL_WHITE);
                    uidisp->draw_text_raw(cx + 1, ry + text_dy, row_f, UI_COL_INK, -1, parts[f]);
                } else {
                    uidisp->draw_text_raw(cx + 1, ry + text_dy, row_f, fg, -1, parts[f]);
                }
                cx += 14;
                if (f < 2) {
                    uidisp->draw_text_raw(cx, ry + text_dy, row_f, muted, -1, ":");
                    cx += 6;
                }
            }
            break;
        }
        case SET_USB_CHARGE: {
            if constexpr (flint::pal::caps().has_usb_charge) {
                uidisp->draw_toggle(rx_end - 22, ry + 3, config_get_enable_charge(), focused);
            } else {
                const char *ltxt = UI_SET_LOCKED_OFF;
                if constexpr (!flint::pal::caps().has_battery) {
                    ltxt = uiCapNA();
                }
                const bool zh_l = UI_Display::hasNonAscii(ltxt) && !kCompact;
                const uint8_t lf = zh_l ? 12 : 8;
                int lw = uidisp->measure_text_px(ltxt, lf);
                if constexpr (kCompact) {
                    uidisp->draw_text_raw(rx_end - lw, ry + text_dy, 8, muted, -1, ltxt);
                } else {
                    int pw = lw + 8;
                    int px = rx_end - pw;
                    if (focused) {
                        uidisp->draw_round_rect(px, ry + 2, pw, 13, kDarkSubCol, UI_COL_INK);
                        uidisp->draw_text_raw(px + 4, ry + (zh_l ? 2 : 5), lf, kDarkSubCol, -1, ltxt);
                    } else {
                        uidisp->draw_round_rect(px, ry + 2, pw, 13, UI_COL_BORDER, UI_COL_SURFACE);
                        uidisp->draw_text_raw(px + 4, ry + (zh_l ? 2 : 5), lf, UI_COL_MUTED, -1, ltxt);
                    }
                }
            }
            break;
        }
        default:
            break;
        }
        uidisp->resetClip();
    }

    uidisp->draw_scrollbar(LCD_PIX_W - (kCompact ? 4 : 5), list_y0, SET_VISIBLE_ROWS * row_h,
                           SET_ITEM_COUNT, SET_VISIBLE_ROWS, static_cast<uint32_t>(set_scroll));
    uidisp->endFrame();
}

/* ============================================================================
 * Page 5: Info (About & Key Reference)
 * ============================================================================ */

static void drawDeviceEmblem(int x, int y) {
    for (int row = 0; row < FLINTOS_EMBLEM_H; row++) {
        const uint8_t *src = &kFlintEmblem4bpp[row * (FLINTOS_EMBLEM_W / 2)];
        for (int col = 0; col < FLINTOS_EMBLEM_W; col++) {
            uint8_t byte = src[col >> 1];
            uint8_t nib = (col & 1) ? static_cast<uint8_t>(byte & 0x0FU)
                                    : static_cast<uint8_t>(byte >> 4);
            if (nib != 0x0FU) {
                uidisp->draw_point(static_cast<uint32_t>(x + col),
                                   static_cast<uint32_t>(y + row),
                                   static_cast<uint8_t>(nib * 17U));
            }
        }
    }
}

static void drawPowerSymbol(int cx, int cy) {
    for (int dy = -9; dy <= 9; dy++) {
        for (int dx = -9; dx <= 9; dx++) {
            int d2 = dx * dx + dy * dy;
            if (d2 >= 56 && d2 <= 90 && !(dy < 0 && dx >= -3 && dx <= 3)) {
                uidisp->draw_point(static_cast<uint32_t>(cx + dx), static_cast<uint32_t>(cy + dy), UI_COL_INK);
            }
        }
    }
    uidisp->draw_rect(cx - 1, cy - 9, 2, 9, -1, UI_COL_INK);
}

static void drawPageInfo(void) {
    if (uidisp == NULL || !uidisp->hasBuffer()) return;

    const bool zh = ui_is_zh();
    uidisp->beginFrame();
    uidisp->draw_box(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1, -1, UI_COL_WHITE);

    const char *proj = zh ? flint::pal::caps().info_subtitle_zh : flint::pal::caps().info_subtitle_en;
    if (proj == NULL) proj = UI_INFO_PROJECT;

    if constexpr (kCompact) {
        const auto &hints = flint::pal::keymap::shortcut_hints();
        const size_t hint_count = flint::pal::keymap::shortcut_hint_count();
        char hdr[48];
        snprintf(hdr, sizeof(hdr), "FlintOS %s", BUILD_STAMP);
        uidisp->draw_text_clipped(2, UI_CONTENT_Y + 1, LCD_PIX_W - 4, 8, UI_COL_INK, -1, hdr);
        uidisp->draw_text_clipped(2, UI_CONTENT_Y + 10, LCD_PIX_W - 4, 8, UI_COL_MUTED, -1,
                                  UI_Display::hasNonAscii(proj) ? flint::pal::caps().platform_name : proj);
        uidisp->draw_hline(2, LCD_PIX_W - 3, UI_CONTENT_Y + 19, UI_COL_BORDER);
        for (size_t i = 0; i < hint_count && i < 3U; ++i) {
            char row[48];
            snprintf(row, sizeof(row), "%s:%s %s:%s",
                     hints[i].k1, hints[i].d1_en, hints[i].k2, hints[i].d2_en);
            uidisp->draw_text_clipped(2, UI_CONTENT_Y + 21 + static_cast<int>(i) * 8,
                                      LCD_PIX_W - 4, 8, UI_COL_TEXT, -1, row);
        }
        uidisp->endFrame();
        return;
    }

    const int emb_y = zh ? 16 : 18;
    drawDeviceEmblem(12, emb_y);
    uidisp->draw_vline(48, emb_y, emb_y + 29, UI_COL_BORDER);

    uidisp->draw_text_raw(56, zh ? 15 : 17, 12, UI_COL_INK, -1, "FlintOS");
    uidisp->draw_text_clipped(104, zh ? 18 : 20, 146, 8, UI_COL_MUTED, -1, BUILD_STAMP);
    uidisp->draw_text_clipped(56, zh ? 27 : 30, 194, 8, UI_COL_MUTED, -1, _TIMEZ_);
    const bool zh_proj = UI_Display::hasNonAscii(proj);
    uidisp->setClip(56, zh ? 34 : 38, 250, zh ? 47 : 52);
    uidisp->draw_text_clipped(56, zh ? 35 : (zh_proj ? 39 : 40), 194, zh_proj ? 12 : 8, UI_COL_TEXT, -1, proj);
    uidisp->resetClip();

    /* 2-column quick-reference shortcut card (EN: y=55..107 h=53, ZH: y=48..110 h=63 for 5x12px) */
    uidisp->draw_round_rect(6, zh ? 48 : 55, LCD_PIX_W - 12, zh ? 63 : 53, UI_COL_BORDER, UI_COL_SURFACE);

    const auto &hints = flint::pal::keymap::shortcut_hints();
    const size_t hint_count = flint::pal::keymap::shortcut_hint_count();

    for (size_t i = 0; i < hint_count; i++) {
        const char *d1 = zh ? hints[i].d1_zh : hints[i].d1_en;
        const char *d2 = zh ? hints[i].d2_zh : hints[i].d2_en;
        if (zh) {
            int y = 49 + static_cast<int>(i) * 12;
            uidisp->draw_text_raw(10, y + 2, 8, UI_COL_INK, -1, hints[i].k1);
            uidisp->draw_text_clipped(56, y, 70, 12, UI_COL_MUTED, -1, d1);
            uidisp->draw_text_raw(130, y + 2, 8, UI_COL_INK, -1, hints[i].k2);
            uidisp->draw_text_clipped(172, y, 76, 12, UI_COL_MUTED, -1, d2);
        } else {
            int y = 58 + static_cast<int>(i) * 10;
            uidisp->draw_text_raw(12, y, 8, UI_COL_INK, -1, hints[i].k1);
            uidisp->draw_text_raw(60, y, 8, UI_COL_MUTED, -1, d1);
            uidisp->draw_text_raw(130, y, 8, UI_COL_INK, -1, hints[i].k2);
            uidisp->draw_text_raw(178, y, 8, UI_COL_MUTED, -1, d2);
        }
    }

    uidisp->endFrame();
}

/* ============================================================================
 * Master Render & Page Switching
 * ============================================================================ */

static void renderContent(void) {
    if (uidisp == NULL || !uidisp->hasBuffer()) return;

    switch (curPage) {
    case PAGE_APPS:
        drawPageApps();
        break;
    case PAGE_FILES:
        drawPageFiles();
        break;
    case PAGE_TERM:
        if (console != NULL) {
            console->refresh();
        }
        break;
    case PAGE_SYS:
        drawPageSys();
        break;
    case PAGE_SET:
        drawPageSet();
        break;
    case PAGE_INFO:
        drawPageInfo();
        break;
    default:
        break;
    }
}

static void renderFullUI(void) {
    if (uidisp == NULL || !uidisp->hasBuffer()) return;
    uidisp->beginFrame();
    drawTopBar();
    renderContent();
    drawSoftkeyBar();
    uidisp->endFrame();
}

static void clearDesktopModifiers(void) {
    if (alpha || shift) {
        alpha = shift = 0;
        refreshIndicator();
    }
}

static void switchPage(int newPage, bool redraw) {
    if (newPage < 0 || newPage >= PAGE_COUNT) return;

    if (curPage == PAGE_FILES && newPage != PAGE_FILES) {
        freeFileManager();
    }
    if (curPage == PAGE_SET && newPage != PAGE_SET) {
        clock_edit_mode = false;
        config_flush_if_dirty();
    }
    clearDesktopModifiers();
    if (curPage != PAGE_APPS) lastDesktopPage = curPage;
    curPage = newPage;

    if (curPage == PAGE_FILES) {
        openFileManager();
    } else if (curPage == PAGE_TERM) {
        initConsole();
    } else if (curPage == PAGE_SYS) {
        sysRefreshDisk();
    } else if (curPage == PAGE_SET) {
        setEnsureVisible();
    }

    if (redraw) renderFullUI();
}

/* ============================================================================
 * Shutdown Flow with Flash Sync Retry/Error Handling
 * ============================================================================ */

static void performShutdown(void) {
    for (;;) {
        if (uidisp != NULL && uidisp->hasBuffer()) {
            uidisp->beginFrame();
            uidisp->clear(UI_COL_WHITE);
            const int cw = kCompact ? (LCD_PIX_W - 16) : 176;
            const int ch = kCompact ? (LCD_PIX_H - 16) : 78;
            const int cx = (LCD_PIX_W - cw) / 2;
            const int cy = (LCD_PIX_H - ch) / 2;
            if (!kCompact) {
                uidisp->draw_round_rect(cx + 2, cy + 2, cw, ch, -1, UI_COL_BORDER);
            }
            uidisp->draw_round_rect(cx, cy, cw, ch, UI_COL_INK, UI_COL_WHITE);
            drawPowerSymbol(LCD_PIX_W / 2, kCompact ? (cy + ch / 2 - 6) : (cy + 23));
            const uint8_t sf = kCompact ? 8 : 12;
            uidisp->draw_text_centered(cx + 4, kCompact ? (cy + ch - 12) : (cy + 44),
                                       cw - 8, sf, UI_COL_INK, -1, UI_SHUTDOWN_MSG);
            uidisp->endFrame();
        }

        printf("Trig Power Off\n");
        config_flush_if_dirty();

        if (flint::pal::fs::sync_storage() == flint::pal::fs::Status::Ok) {
            flint::pal::os::sleep_ms(250);
            flint::pal::power::power_off();
            if (flint::pal::power::should_quit()) {
                return;
            }
            /* Returned after waking from external-power display-off standby. */
            flint::pal::input::drain();
            SystemNotifyUserActivity();
            g_low_batt_secs = 0U;
            shift = 0;
            alpha = 0;
            refreshIndicator();
            renderFullUI();
            return;
        }

        char retry_hint[48];
        snprintf(retry_hint, sizeof(retry_hint), UI_RETRY_CANCEL,
                 flint::pal::keymap::labels().enter, flint::pal::keymap::labels().views);
        UI_Modal::drawCard(uidisp, UI_POWER_OFF_TITLE, UI_SYNC_FAIL_MSG, retry_hint);
        uint32_t k = waitModalKey();
        if (k != KEY_ENTER) {
            shift = 0;
            alpha = 0;
            refreshIndicator();
            renderFullUI();
            return;
        }
    }
}

/* ============================================================================
 * Settings Input Handler
 * ============================================================================ */

static void handleSettingsAdjust(int dir) {
    switch (set_sel) {
    case SET_LANGUAGE: {
        int cur = config_get_language();
        config_set_language((cur == LANG_CHINESE) ? LANG_ENGLISH : LANG_CHINESE);
        renderFullUI();
        break;
    }
    case SET_POWER: {
        if constexpr (!flint::pal::caps().has_power_save) {
            break;
        } else {
            char ps = config_get_power_save();
            char next_ps = ' ';
            if (dir >= 0) {
                next_ps = (ps == ' ') ? 'S' : ((ps == 'S') ? 'L' : ' ');
            } else {
                next_ps = (ps == ' ') ? 'L' : ((ps == 'L') ? 'S' : ' ');
            }
            config_set_power_save(next_ps);
            flint::pal::power::set_power_policy(
                flint::pal::power::policy_from_config_char(next_ps));
            renderFullUI();
            break;
        }
    }
    case SET_CONTRAST: {
        if constexpr (!flint::pal::caps().has_contrast) {
            break;
        } else {
            int cur = config_get_contrast();
            int next = kContrast.clamp(cur + (dir >= 0 ? kContrast.step : -kContrast.step));
            config_set_contrast(next);
            flint::pal::display::set_contrast(static_cast<uint32_t>(next));
            drawPageSet();
            break;
        }
    }
    case SET_AUTO_OFF: {
        if constexpr (!flint::pal::caps().has_battery) {
            break;
        } else {
            static constexpr uint8_t kAutoOffSteps[4] = { 0, 5, 10, 15 };
            uint8_t cur = static_cast<uint8_t>(config_get_auto_off_min());
            int idx = 0;
            for (int i = 0; i < 4; i++) {
                if (kAutoOffSteps[i] == cur) { idx = i; break; }
            }
            idx = (dir >= 0) ? ((idx + 1) & 3) : ((idx + 3) & 3);
            config_set_auto_off_min(kAutoOffSteps[idx]);
            drawPageSet();
            break;
        }
    }
    case SET_MEM_SWAP: {
        if constexpr (!flint::pal::caps().has_swap) {
            break;
        } else {
            flint::pal::sysinfo::MemStats mem{};
            flint::pal::sysinfo::get_mem_stats(mem);
            if (!mem.swap_enabled) {
                flint::pal::sysinfo::set_swap_enabled(true);
                config_set_enable_mem_swap(true);
                swap_reboot_notice_until = 0U;
            } else if (mem.swap_active) {
                config_set_enable_mem_swap(false);
                swap_reboot_notice_until = flint::pal::os::ticks_ms() + 2500U;
            } else {
                flint::pal::sysinfo::set_swap_enabled(false);
                config_set_enable_mem_swap(false);
                swap_reboot_notice_until = 0U;
            }
            renderFullUI();
            break;
        }
    }
    case SET_AUTO_START: {
        int am = config_get_auto_start();
        config_set_auto_start((am == AUTO_START_CALC) ? AUTO_START_OFF : AUTO_START_CALC);
        drawPageSet();
        break;
    }
    case SET_CLOCK: {
        if constexpr (!flint::pal::caps().has_rtc_write) {
            break;
        } else {
            clock_edit_mode = true;
            clock_edit_field = 0;
            uidisp->beginFrame();
            drawPageSet();
            drawSoftkeyBar();
            uidisp->endFrame();
            break;
        }
    }
    case SET_USB_CHARGE: {
        if constexpr (flint::pal::caps().has_usb_charge) {
            if (config_get_enable_charge()) {
                config_set_enable_charge(false);
                flint::pal::power::set_usb_charge(false);
            } else {
                config_set_enable_charge(true);
                flint::pal::power::set_usb_charge(true);
            }
            renderFullUI();
        } else {
            flint::pal::power::set_usb_charge(false);
        }
        break;
    }
    default:
        break;
    }
}

/* ============================================================================
 * Key Dispatch
 * ============================================================================ */

static void handleTermKey(uint32_t key) {
    if (console == NULL) return;

    if ((key == KEY_UP || key == KEY_DOWN) && term_hist_count > 0) {
        if (key == KEY_UP) {
            if (term_hist_pos < 0) term_hist_pos = term_hist_count - 1;
            else if (term_hist_pos > 0) term_hist_pos--;
        } else {
            if (term_hist_pos >= 0 && term_hist_pos + 1 < term_hist_count) term_hist_pos++;
            else term_hist_pos = -1;
        }
        console->clearInput();
        if (term_hist_pos >= 0 && term_hist_pos < term_hist_count) {
            console->handleInput(term_hist[term_hist_pos]);
        }
        return;
    }

    if (key == KEY_ON || (key == KEY_BACKSPACE && shift != 0)) {
        if (shift != 0) {
            shift = 0;
            refreshIndicator();
        }
        console->clearInput();
        return;
    }
    if (key == KEY_LEFT) {
        if (console->cmd_len > 0U) {
            console->handleInput("\b");
        }
        return;
    }

    using flint::pal::display::AlphaState;
    using flint::pal::display::ShiftState;
    const ShiftState shift_st = (shift != 0) ? ShiftState::Primary : ShiftState::None;
    const AlphaState alpha_st = (alpha == 1) ? AlphaState::Upper
                              : (alpha == 2) ? AlphaState::Lower
                                             : AlphaState::None;
    bool consume_shift = false;
    const char *out = flint::pal::keymap::term_text(key, shift_st, alpha_st, &consume_shift);

    if (consume_shift) {
        shift = 0;
        refreshIndicator();
    }
    if (out != NULL) {
        console->handleInput(out);
    }
}

static void keyMsg(uint32_t key, int state) {
    bool is_trig = (state == KEY_TRIG);
    bool is_rep = (state == KEY_LONG_PRESS);
    if (!is_trig && !is_rep) {
        return;
    }
    SystemNotifyUserActivity();

    if (is_trig && key == KEY_ON && shift != 0) {
        performShutdown();
        return;
    }

    if (is_trig && key == KEY_SHIFT) {
        shift = shift ? 0 : 1;
        refreshIndicator();
        return;
    }
    if (is_trig && key == KEY_ALPHA) {
        alpha = (alpha == 0) ? 2 : ((alpha == 2) ? 1 : 0);
        refreshIndicator();
        return;
    }

    if (is_trig && key == KEY_APPS) {
        launchCalc();
        return;
    }
    if (is_trig && key == KEY_HOME) {
        home_sel = 0;
        switchPage(PAGE_APPS);
        return;
    }

    if (is_trig && key == KEY_VIEWS) {
        clearDesktopModifiers();
        if (curPage == PAGE_FILES && viewer_active) {
            closeFileViewer();
            renderFullUI();
            return;
        }
        if (curPage == PAGE_SET && clock_edit_mode) {
            clock_edit_mode = false;
            uidisp->beginFrame();
            drawPageSet();
            drawSoftkeyBar();
            uidisp->endFrame();
            return;
        }
        if (curPage == PAGE_FILES && fmGoParent()) {
            renderFullUI();
            return;
        }
        switchPage(curPage == PAGE_APPS ? lastDesktopPage : PAGE_APPS);
        return;
    }

    /* ---- Sub-mode 1: Built-in Text Viewer ---- */
    if (curPage == PAGE_FILES && viewer_active) {
        uint32_t vis_lines = viewerVisibleLines();
        uint32_t max_top = (viewer_line_count > vis_lines)
                               ? (viewer_line_count - vis_lines) : 0U;
        switch (key) {
        case KEY_UP:
            if (viewer_top > 0U) {
                viewer_top--;
                drawPageViewer();
            }
            break;
        case KEY_DOWN:
            if (viewer_top < max_top) {
                viewer_top++;
                drawPageViewer();
            }
            break;
        case KEY_F1:
            if (is_trig && viewer_top != 0U) {
                viewer_top = 0U;
                drawPageViewer();
            }
            break;
        case KEY_F2:
        case KEY_SUBTRACTION: {
            uint32_t step = (vis_lines > 1U) ? (vis_lines - 1U) : 1U;
            uint32_t next_top = (viewer_top > step) ? (viewer_top - step) : 0U;
            if (next_top != viewer_top) {
                viewer_top = next_top;
                drawPageViewer();
            }
            break;
        }
        case KEY_F3:
        case KEY_PLUS: {
            uint32_t step = (vis_lines > 1U) ? (vis_lines - 1U) : 1U;
            uint32_t next_top = viewer_top + step;
            if (next_top > max_top) next_top = max_top;
            if (next_top != viewer_top) {
                viewer_top = next_top;
                drawPageViewer();
            }
            break;
        }
        case KEY_F6:
        case KEY_LEFT:
        case KEY_BACKSPACE:
            if (is_trig) {
                closeFileViewer();
                renderFullUI();
            }
            break;
        default:
            break;
        }
        return;
    }

    /* ---- Sub-mode 2: Inline Clock Edit in Settings ---- */
    if (curPage == PAGE_SET && clock_edit_mode) {
        switch (key) {
        case KEY_F1:
        case KEY_DOWN:
        case KEY_SUBTRACTION:
            adjustClockField(clock_edit_field, -1);
            uidisp->beginFrame();
            drawTopBar();
            drawPageSet();
            uidisp->endFrame();
            break;
        case KEY_F2:
        case KEY_UP:
        case KEY_PLUS:
            adjustClockField(clock_edit_field, +1);
            uidisp->beginFrame();
            drawTopBar();
            drawPageSet();
            uidisp->endFrame();
            break;
        case KEY_F3:
        case KEY_LEFT:
            if (is_trig) {
                clock_edit_field = (clock_edit_field + 2) % 3;
                drawPageSet();
            }
            break;
        case KEY_F4:
        case KEY_RIGHT:
            if (is_trig) {
                clock_edit_field = (clock_edit_field + 1) % 3;
                drawPageSet();
            }
            break;
        case KEY_F6:
        case KEY_ENTER:
            if (is_trig) {
                clock_edit_mode = false;
                uidisp->beginFrame();
                drawPageSet();
                drawSoftkeyBar();
                uidisp->endFrame();
            }
            break;
        default:
            break;
        }
        return;
    }

    /* ---- Global Top-Level F1..F6 Direct Tab Switching ---- */
    if (is_trig) {
        switch (key) {
        case KEY_F1: switchPage(PAGE_APPS);  return;
        case KEY_F2: switchPage(PAGE_FILES); return;
        case KEY_F3: switchPage(PAGE_TERM);  return;
        case KEY_F4: switchPage(PAGE_SYS);   return;
        case KEY_F5: switchPage(PAGE_SET);   return;
        case KEY_F6: switchPage(PAGE_INFO);  return;
        default: break;
        }
    }

    /* ---- Page-Specific Input ---- */
    switch (curPage) {
    case PAGE_APPS:
        if (!is_trig) break;
        switch (key) {
        case KEY_RIGHT: case KEY_LEFT: case KEY_DOWN: case KEY_UP:
            if (moveHomeFocus(key)) drawPageApps();
            break;
        case KEY_3:
        case KEY_ENTER:
            if (key == KEY_3 || home_sel == 3) {
                clearDesktopModifiers();
                drainKeyFifo();
                int ret = RunSurfaceApp(uidisp);
                if (flint::pal::power::should_quit()) {
                    return;
                }
                drainKeyFifo();
                home_sel = 0;
                refreshIndicator();
                if (ret == SURFACE_CALC) launchCalc();
                else if (ret == SURFACE_SHUTDOWN) performShutdown();
                else renderFullUI();
            } else if (home_sel == 0) {
                launchCalc();
            } else {
                /* home_sel: 1->PAGE_FILES, 2->PAGE_TERM, 4->PAGE_SYS, 5->PAGE_SET */
                switchPage(home_sel < 3 ? home_sel : home_sel - 1);
            }
            break;
        default:
            break;
        }
        break;

    case PAGE_FILES:
        switch (key) {
        case KEY_UP:
            if (fm_count > 0U && fm_sel > 0U) {
                fm_sel--;
                fmEnsureVisible();
                drawPageFiles();
            }
            break;
        case KEY_DOWN:
            if (fm_count > 0U && fm_sel + 1U < fm_count) {
                fm_sel++;
                fmEnsureVisible();
                drawPageFiles();
            }
            break;
        case KEY_SUBTRACTION:
            if (fm_count > 0U && fm_sel > 0U) {
                fm_sel = (fm_sel > FM_VISIBLE_ROWS) ? (fm_sel - FM_VISIBLE_ROWS) : 0U;
                fmEnsureVisible();
                drawPageFiles();
            }
            break;
        case KEY_PLUS:
            if (fm_count > 0U && fm_sel + 1U < fm_count) {
                fm_sel += FM_VISIBLE_ROWS;
                if (fm_sel >= fm_count) fm_sel = fm_count - 1U;
                fmEnsureVisible();
                drawPageFiles();
            }
            break;
        case KEY_LEFT:
            if (is_trig && fmGoParent()) {
                renderFullUI();
            }
            break;
        case KEY_RIGHT:
        case KEY_ENTER:
            if (is_trig) {
                fmActivateSelected();
            }
            break;
        case KEY_BACKSPACE:
            if (is_trig) {
                shift = 0;
                refreshIndicator();
                fmDeleteSelected();
            }
            break;
        default:
            break;
        }
        break;

    case PAGE_TERM:
        if (is_trig || (is_rep && key == KEY_BACKSPACE)) {
            handleTermKey(key);
        }
        break;

    case PAGE_SYS:
        if (is_trig && key == KEY_ENTER) {
            sysRefreshDisk();
            drawPageSys();
        }
        break;

    case PAGE_SET:
        switch (key) {
        case KEY_UP:
            if (set_sel > 0) {
                set_sel--;
                setEnsureVisible();
                drawPageSet();
            }
            break;
        case KEY_DOWN:
            if (set_sel + 1 < SET_ITEM_COUNT) {
                set_sel++;
                setEnsureVisible();
                drawPageSet();
            }
            break;
        case KEY_ENTER:
        case KEY_RIGHT:
            if (is_trig) {
                handleSettingsAdjust(+1);
            }
            break;
        case KEY_LEFT:
            if (is_trig) {
                handleSettingsAdjust(-1);
            }
            break;
        default:
            break;
        }
        break;

    case PAGE_INFO:
    default:
        break;
    }
}

/* ============================================================================
 * Boot Filesystem Check
 * ============================================================================ */

static uint32_t waitForFsKey(bool can_format) {
    drainKeyFifo();
    while (flint::pal::input::is_key_down(flint::pal::Key::Enter) ||
           flint::pal::input::is_key_down(flint::pal::Key::F6) ||
           flint::pal::input::is_key_down(flint::pal::Key::F2)) {
        flint::pal::sysinfo::poll_events();
        if (flint::pal::power::should_quit()) return KEY_F6;
        flint::pal::os::sleep_ms(15);
    }
    drainKeyFifo();

    for (;;) {
        flint::pal::sysinfo::poll_events();
        if (flint::pal::power::should_quit()) return KEY_F6;
        flint::pal::KeyEvent ev{};
        if (flint::pal::input::pop_event(ev) && ev.pressed) {
            uint32_t key = static_cast<uint32_t>(ev.key);
            if (key == KEY_ENTER || key == KEY_F6 || (can_format && key == KEY_F2)) {
                while (flint::pal::input::is_key_down(ev.key)) {
                    flint::pal::sysinfo::poll_events();
                    if (flint::pal::power::should_quit()) return KEY_F6;
                    flint::pal::os::sleep_ms(15);
                }
                drainKeyFifo();
                return key;
            }
        }
        flint::pal::os::sleep_ms(15);
    }
}

static void checkFS(void) {
    if (flint::pal::fs::is_mounted()) {
        return;
    }

    flint::pal::fs::Status fres = flint::pal::fs::Status::Ok;
    for (;;) {
        fres = flint::pal::fs::mount();
        if (fres == flint::pal::fs::Status::Ok) {
            return;
        }

        bool can_format = false;
        if constexpr (flint::pal::caps().has_storage_format) {
            can_format = (fres == flint::pal::fs::Status::NoFilesystem);
        }
        if (uidisp != NULL && uidisp->hasBuffer()) {
            uidisp->beginFrame();
            uidisp->clear(UI_COL_WHITE);
            uidisp->draw_box(0, 0, LCD_PIX_W - 1, UI_TOPBAR_H - 1, -1, UI_COL_INK);
            const uint8_t fs_f = kCompact ? 8 : 12;
            const int card_x = kCompact ? 4 : 8;
            const int card_y = UI_TOPBAR_H + (kCompact ? 3 : 8);
            const int card_w = LCD_PIX_W - card_x * 2;
            const int card_h = LCD_PIX_H - card_y - (kCompact ? 3 : 11);
            uidisp->draw_text_raw(kCompact ? 2 : 5, kCompact ? UI_TOPBAR_Y : (ui_is_zh() ? 1 : 0),
                                  fs_f, UI_COL_WHITE, -1, UI_STORAGE_TITLE);

            uidisp->draw_round_rect(card_x, card_y, card_w, card_h, UI_COL_BORDER, UI_COL_SURFACE);
            if (can_format) {
                uidisp->draw_text_clipped(card_x + (kCompact ? 4 : 8), card_y + (kCompact ? 4 : 8),
                                          card_w - 8, fs_f, UI_COL_INK, -1, UI_FS_UNINIT);
                uidisp->draw_text_clipped(card_x + (kCompact ? 4 : 8), card_y + (kCompact ? 14 : 24),
                                          card_w - 8, fs_f, UI_COL_TEXT, -1, UI_FS_PRESS_FMT);
            } else {
                uidisp->draw_printf(card_x + (kCompact ? 4 : 8), card_y + (kCompact ? 10 : 16),
                                    fs_f, UI_COL_INK, -1, UI_FS_MOUNT_ERR, static_cast<int>(fres));
            }
            const int div_y = card_y + card_h - (kCompact ? 14 : 26);
            uidisp->draw_hline(card_x + 4, card_x + card_w - 5, div_y, UI_COL_BORDER);
            char hint[48];
            snprintf(hint, sizeof(hint), UI_FS_RETRY_SKIP, flint::pal::keymap::labels().enter);
            if (UI_Display::hasNonAscii(hint) && !kCompact) {
                uidisp->draw_text_centered(card_x + 4, div_y + 5, card_w - 8, 12, UI_COL_MUTED, -1, hint);
            } else {
                uidisp->draw_text_centered(card_x + 4, div_y + (kCompact ? 3 : 7), card_w - 8, 8, UI_COL_MUTED, -1, hint);
            }
            uidisp->endFrame();
        }

        uint32_t key = waitForFsKey(can_format);
        if (key == KEY_F6) {
            return;
        }
        if (key == KEY_F2 && can_format) {
            break;
        }
    }

    if constexpr (flint::pal::caps().has_storage_format) {
        if (uidisp != NULL && uidisp->hasBuffer()) {
            uidisp->beginFrame();
            uidisp->clear(UI_COL_WHITE);
            uidisp->draw_box(0, 0, LCD_PIX_W - 1, UI_TOPBAR_H - 1, -1, UI_COL_INK);
            uidisp->draw_text_raw(kCompact ? 2 : 5, kCompact ? UI_TOPBAR_Y : (ui_is_zh() ? 1 : 0),
                                  kCompact ? 8 : 12, UI_COL_WHITE, -1, UI_STORAGE_TITLE);
            const int fh = kCompact ? 28 : 56;
            const int fy = (LCD_PIX_H - fh) / 2;
            uidisp->draw_round_rect(kCompact ? 8 : 20, fy, LCD_PIX_W - (kCompact ? 16 : 40), fh, UI_COL_BORDER, UI_COL_SURFACE);
            uidisp->draw_text_centered(kCompact ? 10 : 24, fy + (fh - (kCompact ? 8 : 12)) / 2,
                                       LCD_PIX_W - (kCompact ? 20 : 48), kCompact ? 8 : 12, UI_COL_INK, -1, UI_FS_FORMATTING);
            uidisp->endFrame();
        }

        fres = flint::pal::fs::format();
        if (fres != flint::pal::fs::Status::Ok) {
            char ebuf[36];
            snprintf(ebuf, sizeof(ebuf), UI_FS_FMT_FAIL, static_cast<int>(fres));
            UI_Modal::drawCard(uidisp, UI_STORAGE_MODAL, ebuf, NULL);
            flint::pal::os::sleep_ms(1500);
            return;
        }
    }
}

/* ============================================================================
 * Main UI Task & FIFO Key Scanner with Smooth Key-Repeat
 * ============================================================================ */

static bool isRepeatableKey(uint32_t key) {
    if (key == KEY_UP || key == KEY_DOWN || key == KEY_LEFT || key == KEY_RIGHT ||
        key == KEY_BACKSPACE || key == KEY_PLUS || key == KEY_SUBTRACTION) {
        return true;
    }
    if (curPage == PAGE_SET && clock_edit_mode && (key == KEY_F1 || key == KEY_F2)) {
        return true;
    }
    return false;
}

void UI_Task(void *arg) {
    (void)arg;

    uidisp = new UI_Display(LCD_PIX_W, LCD_PIX_H, flint::pal::display::flush_rect);

    checkFS();
    config_init();
    g_last_activity_ms = flint::pal::os::ticks_ms();

    if constexpr (flint::pal::caps().has_contrast) {
        flint::pal::display::set_contrast(static_cast<uint32_t>(config_get_contrast()));
    }
    if constexpr (flint::pal::caps().has_power_save) {
        flint::pal::power::set_power_policy(
            flint::pal::power::policy_from_config_char(config_get_power_save()));
    }
    if constexpr (flint::pal::caps().has_usb_charge) {
        flint::pal::power::set_usb_charge(config_get_enable_charge());
    } else {
        flint::pal::power::set_usb_charge(false);
    }

    if constexpr (flint::pal::caps().has_swap) {
        if (config_get_enable_mem_swap()) {
            flint::pal::sysinfo::set_swap_enabled(true);
        }
    }

    bool rendered = false;
    int boot_app = config_get_auto_start();
    flint::pal::sysinfo::poll_events();
    if (boot_app == AUTO_START_CALC &&
        !flint::pal::input::is_key_down(flint::pal::Key::Home) &&
        !flint::pal::input::is_key_down(flint::pal::Key::Views)) {
        launchCalc();
        rendered = true;
    }

    if (!rendered && !flint::pal::power::should_quit()) {
        drainKeyFifo();
        renderFullUI();
    }
    if (!flint::pal::power::should_quit()) {
        UI_keyScanner(NULL);
    }
}

static void UI_keyScanner(void *arg) {
    (void)arg;
    uint32_t held_key = 0xFFFFU;
    uint32_t next_repeat_ms = 0U;
    uint32_t last_sec = flint::pal::power::rtc_get_sec();
    uint32_t last_hm = (last_sec / 60U) % 1440U;
    uint32_t last_batt_dv = 0U;
    if constexpr (flint::pal::caps().has_battery) {
        const auto batt = flint::pal::power::battery_status();
        last_batt_dv = batt.external_power ? 0U : (batt.mv / 100U);
    }
    uint32_t last_blink_ms = flint::pal::os::ticks_ms();

    for (;;) {
        flint::pal::sysinfo::poll_events();
        if (flint::pal::power::should_quit()) {
            break;
        }
        flint::pal::os::check_ui_suspend_point();

        if (UIForceRefresh) {
            UIForceRefresh = false;
            held_key = 0xFFFFU;
            if (curPage == PAGE_SYS) {
                sysRefreshDisk();
            }
            renderFullUI();
        }

        flint::pal::KeyEvent ev{};
        while (flint::pal::input::pop_event(ev)) {
            uint32_t key = static_cast<uint32_t>(ev.key);
            if (ev.pressed) {
                keyMsg(key, KEY_TRIG);
                if (flint::pal::power::should_quit()) {
                    return;
                }
                if (isRepeatableKey(key)) {
                    held_key = key;
                    next_repeat_ms = flint::pal::os::ticks_ms() + 260U;
                } else {
                    held_key = 0xFFFFU;
                }
            } else {
                if (key == held_key) {
                    held_key = 0xFFFFU;
                }
            }
        }

        if (held_key != 0xFFFFU) {
            if (flint::pal::input::is_key_down(held_key)) {
                uint32_t now = flint::pal::os::ticks_ms();
                if (static_cast<int32_t>(now - next_repeat_ms) >= 0) {
                    next_repeat_ms = now + 55U;
                    keyMsg(held_key, KEY_LONG_PRESS);
                }
            } else {
                held_key = 0xFFFFU;
            }
        }

        uint32_t now_ms = flint::pal::os::ticks_ms();
        if (curPage == PAGE_TERM && console != NULL &&
            static_cast<uint32_t>(now_ms - last_blink_ms) >= 500U) {
            last_blink_ms = now_ms;
            console->toggleCursor();
        }

        uint32_t cur_sec = flint::pal::power::rtc_get_sec();
        if (cur_sec != last_sec) {
            last_sec = cur_sec;
            if (SystemCheckAutoPowerOff()) {
                performShutdown();
                continue;
            }

            uint32_t cur_hm = (cur_sec / 60U) % 1440U;
            uint32_t cur_dv = 0U;
            if constexpr (flint::pal::caps().has_battery) {
                const auto batt = flint::pal::power::battery_status();
                cur_dv = batt.external_power ? 0U : (batt.mv / 100U);
            }
            bool top_dirty = (cur_hm != last_hm || cur_dv != last_batt_dv);
            if (top_dirty) {
                last_hm = cur_hm;
                last_batt_dv = cur_dv;
            }

            bool set_clock_vis = (curPage == PAGE_SET && SET_CLOCK >= set_scroll &&
                                  SET_CLOCK < set_scroll + SET_VISIBLE_ROWS);
            bool swap_expired = (curPage == PAGE_SET && swap_reboot_notice_until != 0U &&
                                 static_cast<int32_t>(now_ms - swap_reboot_notice_until) >= 0);
            if (swap_expired) {
                swap_reboot_notice_until = 0U;
            }

            if ((top_dirty || curPage == PAGE_SYS || set_clock_vis || swap_expired) &&
                uidisp != NULL && uidisp->hasBuffer()) {
                uidisp->beginFrame();
                if (top_dirty) {
                    drawTopBar();
                }
                if (curPage == PAGE_SYS) {
                    drawPageSys();
                } else if (set_clock_vis || swap_expired) {
                    drawPageSet();
                }
                uidisp->endFrame();
            }
        }

        flint::pal::os::sleep_ms(10);
    }
}

#ifdef __cplusplus
}
#endif
