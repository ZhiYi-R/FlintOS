/**
 * @file Ports/Prime/RevC/bootloader/loader_main.cpp
 * @brief HP Prime Rev.C Stage-2 Loader: USB 2.0 RAM-boot (FLS2) + read-only FAT16 dual-boot.
 */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "UI_build_stamp.h"
#include "ff.h"
#include "flint_splash.h"
#include "font_ascii.h"
#include "protocol/FlintHidProtocol.hpp"
#include "s3c2416_regs.hpp"
#include "s3c2416_usb.hpp"
#include "s3c2416_board.hpp"
#include "s3c2416_keypad.hpp"
#include "s3c2416_lcd.hpp"
#include "s3c2416_nand.hpp"
#include "s3c2416_timer.hpp"
#include "s3c2416_uart.hpp"

extern "C" [[noreturn]] void loader_jump_to_os(uint32_t entry_addr);

namespace {

using namespace flint::prime_revc;
using namespace flint::protocol;
using K = flint::pal::Key;

constexpr uint32_t kDramBase   = 0x30000000UL;
constexpr uint32_t kDramLimit  = 0x31C00000UL;  // Stage-2 lives at 0x31C00000..0x31EFFFFF
constexpr uint32_t kLoaderBase = 0x31C00000UL;
constexpr uint32_t kIdentArch  = 0x004A3556UL;  // "V5J\0"
constexpr uint32_t kIdentCpu   = 0x36313432UL;  // "2416"

constexpr uint32_t kNandChunkMax   = 4096U;    // 4 KiB per HID NAND_READ request

// RGB565 ink-on-paper palette matching HP 39GII / FlintOS Prime style
constexpr uint16_t kColBg     = 0xFFFFU;  // #FFFFFF
constexpr uint16_t kColInk    = 0x10A2U;  // #141414
constexpr uint16_t kColMuted  = 0x5AD6U;  // #585858
constexpr uint16_t kColRule   = 0xB596U;  // #B4B4B4
constexpr uint16_t kColPanel  = 0xF79EU;  // #F2F2F2

// Cold-boot splash palette matching Prime Paper & Ink + FlintOS crest navy
constexpr uint16_t kColSplashBg    = FLINTOS_SPLASH_BG;  // #F7F7EF
constexpr uint16_t kColSplashTrack = 0xE71BU;            // #E2E3DA
constexpr uint16_t kColSplashFill  = 0x11AAU;            // #153454

struct PrimePreamble {
    uint32_t entrypoint;
    uint32_t reserved0;
    uint32_t copy_size;
    uint32_t load_addr;
    uint32_t load_size;
    uint32_t cpu_arch;
    uint32_t cpuid;
    uint32_t reserved1;
};

// Static BSS buffers (in 0x31D00000..0x31EBFFFF)
FATFS s_fatfs;
uint8_t s_nand_xfer_buf[kNandChunkMax + sizeof(FhidNandReadRespHdr)];

bool s_nand_ok = false;
bool s_fat_ok = false;
uint32_t s_flintos_size = 0U;
uint32_t s_stock_size = 0U;

// Active FHID OTA transfer state
bool s_ota_active = false;
uint8_t s_ota_target = 0U;
uint32_t s_ota_load_addr = 0U;
uint32_t s_ota_total_size = 0U;
uint32_t s_ota_expected_crc = 0U;
uint32_t s_ota_next_offset = 0U;
uint32_t s_ota_running_crc = 0U;
uint32_t s_ota_next_ui = 0U;
char s_status[48] = "Ready (USB HID)";

bool send_report_cb(const uint8_t report[kFhidReportSize], void *) {
    return usb::write_report(report);
}

void fb_fill(int x0, int y0, int x1, int y1, uint16_t color) {
    uint16_t *fb = lcd::framebuffer();
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= static_cast<int>(lcd::kWidth)) x1 = static_cast<int>(lcd::kWidth) - 1;
    if (y1 >= static_cast<int>(lcd::kHeight)) y1 = static_cast<int>(lcd::kHeight) - 1;
    for (int y = y0; y <= y1; ++y) {
        uint16_t *row = fb + y * lcd::kWidth;
        for (int x = x0; x <= x1; ++x) row[x] = color;
    }
}

void fb_rect(int x0, int y0, int x1, int y1, uint16_t color) {
    fb_fill(x0, y0, x1, y0, color);
    fb_fill(x0, y1, x1, y1, color);
    fb_fill(x0, y0, x0, y1, color);
    fb_fill(x1, y0, x1, y1, color);
}

void fb_draw_char(int x, int y, char ch, bool big, uint16_t fg, uint16_t bg) {
    uint16_t *fb = lcd::framebuffer();
    unsigned char uc = static_cast<unsigned char>(ch);
    if (uc < 32U || uc > 126U) uc = '?';
    const int gw = big ? 8 : 6;
    const int gh = big ? 16 : 12;
    const uint8_t *font = big ? VGA_Ascii_8x16 : orp_Ascii_6x12;
    const uint8_t *glyph = font + (uc - 32U) * static_cast<unsigned>(gh);
    for (int r = 0; r < gh; ++r) {
        const int py = y + r;
        if (py < 0 || py >= static_cast<int>(lcd::kHeight)) continue;
        const uint8_t bits = glyph[r];
        for (int c = 0; c < gw; ++c) {
            const int px = x + c;
            if (px < 0 || px >= static_cast<int>(lcd::kWidth)) continue;
            fb[py * lcd::kWidth + px] = ((bits & (0x80U >> c)) != 0U) ? fg : bg;
        }
    }
}

void fb_draw_text(int x, int y, const char *s, bool big, uint16_t fg, uint16_t bg) {
    const int adv = big ? 8 : 6;
    while (*s) {
        fb_draw_char(x, y, *s++, big, fg, bg);
        x += adv;
    }
}

void set_status(const char *msg) {
    strncpy(s_status, msg, sizeof(s_status) - 1U);
    s_status[sizeof(s_status) - 1U] = '\0';
}

void draw_progress(uint32_t done, uint32_t total, const char *label) {
    constexpr int bx0 = 12, by0 = 178, bx1 = 307, by1 = 198;
    fb_fill(bx0, by0 - 15, bx1, by1, kColBg);
    fb_draw_text(bx0, by0 - 14, label, false, kColInk, kColBg);

    fb_rect(bx0, by0, bx1, by1, kColInk);
    if (total > 0U) {
        uint32_t fill_w = static_cast<uint32_t>(
            (static_cast<uint64_t>(done) * static_cast<uint64_t>(bx1 - bx0 - 3)) / total);
        if (fill_w > static_cast<uint32_t>(bx1 - bx0 - 3)) {
            fill_w = static_cast<uint32_t>(bx1 - bx0 - 3);
        }
        if (fill_w > 0U) {
            fb_fill(bx0 + 2, by0 + 2, bx0 + 2 + static_cast<int>(fill_w) - 1, by1 - 2, kColInk);
        }
    }
    char pct_buf[24];
    const uint32_t pct = (total > 0U) ? static_cast<uint32_t>((static_cast<uint64_t>(done) * 100ULL) / total) : 0U;
    snprintf(pct_buf, sizeof(pct_buf), "%lu%%", static_cast<unsigned long>(pct));
    fb_draw_text(bx1 - static_cast<int>(strlen(pct_buf)) * 6, by0 - 14, pct_buf, false, kColMuted, kColBg);
    lcd::flush_rect(bx0, by0 - 15, bx1, by1);
}

void fb_draw_splash_logo() {
    const int x0 = (static_cast<int>(lcd::kWidth) - FLINTOS_SPLASH_W) / 2;
    const int y0 = 74;
    uint16_t *fb = lcd::framebuffer();
    for (int r = 0; r < FLINTOS_SPLASH_H; ++r) {
        uint16_t *dst = fb + (y0 + r) * lcd::kWidth + x0;
        const uint8_t *src = kFlintSplashPixels + r * FLINTOS_SPLASH_W;
        for (int c = 0; c < FLINTOS_SPLASH_W; ++c) {
            const uint8_t idx = src[c];
            dst[c] = (idx < FLINTOS_SPLASH_PAL_LEN) ? kFlintSplashPalette[idx] : kColSplashBg;
        }
    }
}

void draw_splash_progress(uint32_t permille, bool flush_now = true) {
    constexpr int px = 76;
    constexpr int py = 152;
    constexpr int pw = 168;
    constexpr int ph = 6;
    static constexpr uint8_t kInsets[ph] = {2U, 1U, 0U, 0U, 1U, 2U};

    if (permille > 1000U) permille = 1000U;
    const int fill_w = static_cast<int>((permille * static_cast<uint32_t>(pw) + 500U) / 1000U);

    uint16_t *fb = lcd::framebuffer();
    for (int r = 0; r < ph; ++r) {
        const int in = kInsets[r];
        const int fill_right_in = (fill_w >= 6 && fill_w < pw) ? in : 0;
        uint16_t *row = fb + (py + r) * lcd::kWidth + px;
        for (int col = 0; col < pw; ++col) {
            if (col < in || col >= pw - in) {
                row[col] = kColSplashBg;
            } else if (col < fill_w - fill_right_in) {
                row[col] = kColSplashFill;
            } else {
                row[col] = kColSplashTrack;
            }
        }
    }
    if (flush_now) {
        lcd::flush_rect(px, py, px + pw - 1, py + ph - 1);
    }
}

void render_splash(uint32_t permille) {
    fb_fill(0, 0, static_cast<int>(lcd::kWidth) - 1, static_cast<int>(lcd::kHeight) - 1, kColSplashBg);
    fb_draw_splash_logo();
    draw_splash_progress(permille, false);
    lcd::flush_rect(0, 0, lcd::kWidth - 1U, lcd::kHeight - 1U);
}

void render_ui(bool with_progress, uint32_t done = 0U, uint32_t total = 0U) {
    char line[64];
    fb_fill(0, 0, 319, 239, kColBg);

    // Header bar
    fb_fill(0, 0, 319, 23, kColInk);
    fb_draw_text(10, 4, "FlintOS Stage-2 Loader", true, kColBg, kColInk);
    fb_draw_text(274, 6, "Rev.C", false, kColBg, kColInk);

    // System specs card
    fb_fill(10, 32, 309, 108, kColPanel);
    fb_rect(10, 32, 309, 108, kColInk);

    snprintf(line, sizeof(line), "CPU  : %lu / %lu / %lu MHz",
             static_cast<unsigned long>(board::armclk_hz() / 1000000U),
             static_cast<unsigned long>(board::hclk_hz() / 1000000U),
             static_cast<unsigned long>(board::pclk_hz() / 1000000U));
    fb_draw_text(18, 39, line, false, kColInk, kColPanel);

    snprintf(line, sizeof(line), "BAT  : %lu mV%s",
             static_cast<unsigned long>(board::battery_mv()),
             board::usb_vbus_present() ? " (USB)" : "");
    fb_draw_text(18, 53, line, false, kColInk, kColPanel);

    const char *usb_state = !board::usb_vbus_present()
                                ? "No VBUS"
                                : (usb::is_configured()
                                       ? (usb::is_high_speed() ? "HID HS (64B)" : "HID FS (64B)")
                                       : "Enumerating...");
    snprintf(line, sizeof(line), "USB  : %s", usb_state);
    fb_draw_text(18, 67, line, false, kColInk, kColPanel);

    const char *rw_label = nand::is_writable() ? "RW" : "RO";
    snprintf(line, sizeof(line), "NAND : %s (%lu MiB virt, %s)",
             s_nand_ok ? "BFX OK" : "ERR",
             static_cast<unsigned long>(nand::virtual_size_bytes() / (1024U * 1024U)),
             rw_label);
    fb_draw_text(18, 81, line, false, kColInk, kColPanel);

    snprintf(line, sizeof(line), "FAT16: %s",
             s_fat_ok ? (nand::is_writable() ? "Mounted (RW)" : "Mounted (RO)") : "N/A");
    fb_draw_text(18, 94, line, false, kColInk, kColPanel);

    // Boot image inventory
    fb_rect(10, 115, 309, 155, kColRule);
    if (s_flintos_size > 0U) {
        snprintf(line, sizeof(line), "FLINTOS.ROM  : %lu KiB",
                 static_cast<unsigned long>(s_flintos_size / 1024U));
    } else {
        snprintf(line, sizeof(line), "FLINTOS.ROM  : not found");
    }
    fb_draw_text(18, 122, line, false, kColInk, kColBg);

    if (s_stock_size > 0U) {
        snprintf(line, sizeof(line), "STOCK_OS.ROM : %lu KiB",
                 static_cast<unsigned long>(s_stock_size / 1024U));
    } else {
        snprintf(line, sizeof(line), "STOCK_OS.ROM : not found");
    }
    fb_draw_text(18, 138, line, false, kColInk, kColBg);

    if (with_progress) {
        draw_progress(done, total, s_status);
    } else {
        fb_draw_text(12, 174, s_status, false, kColInk, kColBg);
        fb_rect(12, 190, 307, 196, kColRule);
    }

    // Bottom soft-key bar
    fb_fill(0, 214, 319, 214, kColInk);
    fb_fill(0, 215, 319, 239, kColPanel);
    fb_draw_text(10, 221,
                 (s_stock_size > 0U)
                     ? "[Enter] FlintOS  [Esc] Stock  [Bksp] Off"
                     : "[Enter] FlintOS  [Bksp] Off",
                 false, kColInk, kColPanel);

    lcd::flush_rect(0, 0, 319, 239);
}

bool validate_preamble(const PrimePreamble &p, uint32_t max_bytes, uint32_t &out_entry) {
    if (p.cpu_arch != kIdentArch || p.cpuid != kIdentCpu) return false;
    if (p.reserved0 != 0U || p.reserved1 != 0U) return false;
    if (p.load_addr < kDramBase || p.load_addr >= kDramLimit) return false;
    const uint32_t span = kDramLimit - p.load_addr;
    if (p.load_size < 32U || p.load_size > span) return false;
    if (p.copy_size < 32U || p.copy_size > p.load_size) return false;
    if (max_bytes > 0U && p.copy_size > max_bytes) return false;
    if (p.entrypoint < p.load_addr + 32U || p.entrypoint >= p.load_addr + p.copy_size) return false;
    out_entry = p.entrypoint;
    return true;
}

uint32_t probe_rom_size(const char *path) {
    if (!s_fat_ok) return 0U;
    FIL fil;
    if (f_open(&fil, path, FA_READ) != FR_OK) return 0U;
    const uint32_t sz = static_cast<uint32_t>(f_size(&fil));
    f_close(&fil);
    return sz;
}

uint32_t collect_caps() {
    uint32_t caps = kCapInfo | kCapRamBoot | kCapNandRead | kCapNandSelfTest |
                    kCapReboot | kCapPowerOff | kCapRebootBootloader;
    if (usb::is_high_speed()) caps |= kCapUsbHighSpeed;
    if (s_fat_ok) caps |= kCapFatMounted;
    if (s_flintos_size > 0U) caps |= kCapHasFlintOsRom;
    if (s_stock_size > 0U) caps |= kCapHasStockRom;
    if (nand::is_writable()) {
        caps |= kCapNandWritable | kCapOtaFlash | kCapFormatFat;
    }
    return caps;
}

void send_ota_ack(uint8_t seq, FhidStatus st, uint32_t next_off, uint32_t crc) {
    FhidOtaAckResp ack{};
    ack.status = static_cast<uint8_t>(st);
    ack.next_offset = next_off;
    ack.running_crc32 = crc;
    FhidPacket pkt{};
    const uint8_t flags = static_cast<uint8_t>(
        kFhidFlagFirst | kFhidFlagLast | (st != FhidStatus::Ok ? kFhidFlagError : 0U));
    init_packet(pkt, static_cast<uint8_t>(static_cast<uint8_t>(FhidCmd::OtaData) | kFhidRespBit),
                seq, flags, &ack, sizeof(ack));
    (void)usb::write_report(reinterpret_cast<const uint8_t *>(&pkt));
}

void send_commit_resp(FhidStatus st, uint32_t v0 = 0U, uint32_t v1 = 0U) {
    FhidOtaCommitResp resp{};
    resp.status = static_cast<uint8_t>(st);
    resp.value0 = v0;
    resp.value1 = v1;
    FhidPacket pkt{};
    const uint8_t flags = static_cast<uint8_t>(
        kFhidFlagFirst | kFhidFlagLast | (st != FhidStatus::Ok ? kFhidFlagError : 0U));
    init_packet(pkt, static_cast<uint8_t>(static_cast<uint8_t>(FhidCmd::OtaCommit) | kFhidRespBit),
                0U, flags, &resp, sizeof(resp));
    (void)usb::write_report(reinterpret_cast<const uint8_t *>(&pkt));
}

bool boot_from_fat(const char *path, const char *label,
                   bool use_splash = false, bool splash_already_drawn = false) {
    if (!s_fat_ok) {
        set_status("FAT16 not mounted");
        render_ui(false);
        return false;
    }

    FIL fil;
    if (f_open(&fil, path, FA_READ) != FR_OK) {
        set_status("Open failed");
        render_ui(false);
        return false;
    }

    PrimePreamble pre{};
    UINT br = 0U;
    if (f_read(&fil, &pre, sizeof(pre), &br) != FR_OK || br != sizeof(pre)) {
        f_close(&fil);
        set_status("Preamble read failed");
        render_ui(false);
        return false;
    }

    const uint32_t file_size = static_cast<uint32_t>(f_size(&fil));
    uint32_t entry = 0U;
    if (!validate_preamble(pre, file_size, entry)) {
        f_close(&fil);
        set_status("Invalid ROM preamble");
        render_ui(false);
        return false;
    }

    if (f_lseek(&fil, 0) != FR_OK) {
        f_close(&fil);
        set_status("Seek failed");
        render_ui(false);
        return false;
    }

    set_status(label);
    if (use_splash) {
        if (!splash_already_drawn) {
            render_splash(120U);
        } else {
            draw_splash_progress(120U);
        }
    } else {
        render_ui(true, 0U, pre.copy_size);
    }

    uint8_t *dst = reinterpret_cast<uint8_t *>(pre.load_addr);
    uint32_t done = 0U;
    uint32_t next_ui = 65536U;
    while (done < pre.copy_size) {
        uint32_t chunk = pre.copy_size - done;
        if (chunk > 65536U) chunk = 65536U;
        if (f_read(&fil, dst + done, chunk, &br) != FR_OK || br == 0U) {
            f_close(&fil);
            set_status("ROM read error");
            render_ui(false);
            return false;
        }
        done += br;
        if (done >= next_ui || done == pre.copy_size) {
            if (use_splash) {
                const uint32_t pm = 120U + static_cast<uint32_t>(
                    (static_cast<uint64_t>(done) * 880ULL) / pre.copy_size);
                draw_splash_progress(pm);
            } else {
                draw_progress(done, pre.copy_size, label);
            }
            next_ui = done + 65536U;
        }
    }
    f_close(&fil);

    uart::puts("[S2] Jumping to FAT ROM...\n");
    if (use_splash) {
        draw_splash_progress(1000U);
        usb::shutdown();
    } else {
        usb::shutdown();
        set_status("Booting...");
        render_ui(false);
    }
    loader_jump_to_os(entry);
}

bool flash_image_and_verify(uint32_t load_addr, uint32_t img_size, uint32_t expected_crc,
                            uint32_t &out_rb_crc, FhidStatus &out_err) {
#ifdef FLINT_PRIME_NAND_RO
    (void)load_addr; (void)img_size; (void)expected_crc;
    out_rb_crc = 0U;
    out_err = FhidStatus::Unsupported;
    return false;
#else
    if (!s_fat_ok || !nand::is_writable()) {
        out_rb_crc = 0U;
        out_err = FhidStatus::IoErr;
        return false;
    }

    FIL fil;
    if (f_open(&fil, "0:/FLINTOS.ROM", FA_CREATE_ALWAYS | FA_WRITE) != FR_OK) {
        set_status("Flash open failed");
        render_ui(false);
        out_err = FhidStatus::IoErr;
        return false;
    }

    set_status("Flashing FLINTOS.ROM...");
    render_ui(true, 0U, img_size);
    const auto *src = reinterpret_cast<const uint8_t *>(load_addr);
    uint32_t done = 0U;
    while (done < img_size) {
        uint32_t chunk = img_size - done;
        if (chunk > 65536U) chunk = 65536U;
        UINT bw = 0U;
        const FRESULT fr = f_write(&fil, src + done, chunk, &bw);
        if (fr != FR_OK || bw != chunk) {
            f_close(&fil);
            set_status("Flash write failed");
            render_ui(false);
            out_err = FhidStatus::IoErr;
            return false;
        }
        done += bw;
        draw_progress(done, img_size, "Flashing FLINTOS.ROM...");
    }

    const FRESULT fr_sync = f_sync(&fil);
    const FRESULT fr_close = f_close(&fil);
    if (fr_sync != FR_OK || fr_close != FR_OK || !nand::sync() || !nand::invalidate_cache()) {
        set_status("Flash sync failed");
        render_ui(false);
        out_err = FhidStatus::IoErr;
        return false;
    }

    if (f_open(&fil, "0:/FLINTOS.ROM", FA_READ) != FR_OK) {
        set_status("Verify open failed");
        render_ui(false);
        out_err = FhidStatus::IoErr;
        return false;
    }
    if (static_cast<uint32_t>(f_size(&fil)) != img_size) {
        f_close(&fil);
        set_status("Verify size mismatch");
        render_ui(false);
        out_err = FhidStatus::IoErr;
        return false;
    }

    set_status("Verifying FLINTOS.ROM...");
    render_ui(true, 0U, img_size);
    uint32_t rb_crc = 0U;
    done = 0U;
    while (done < img_size) {
        uint32_t chunk = img_size - done;
        if (chunk > 4096U) chunk = 4096U;
        UINT br = 0U;
        const FRESULT fr = f_read(&fil, s_nand_xfer_buf, chunk, &br);
        if (fr != FR_OK || br != chunk) {
            f_close(&fil);
            set_status("Verify read failed");
            render_ui(false);
            out_err = FhidStatus::IoErr;
            return false;
        }
        rb_crc = crc32_ieee(rb_crc, s_nand_xfer_buf, br);
        done += br;
        draw_progress(done, img_size, "Verifying FLINTOS.ROM...");
    }
    f_close(&fil);

    out_rb_crc = rb_crc;
    if (expected_crc != 0U && rb_crc != expected_crc) {
        set_status("Verify CRC mismatch");
        render_ui(false);
        out_err = FhidStatus::CrcErr;
        return false;
    }

    s_flintos_size = img_size;
    set_status("FLINTOS.ROM flashed & verified");
    render_ui(true, img_size, img_size);
    out_err = FhidStatus::Ok;
    return true;
#endif
}

void handle_fhid_packet(const FhidPacket &pkt) {
    const uint8_t cmd = pkt.cmd;
    switch (static_cast<FhidCmd>(cmd)) {
    case FhidCmd::Ping: {
        FhidPingResp resp{};
        resp.status = static_cast<uint8_t>(FhidStatus::Ok);
        resp.model_id = static_cast<uint8_t>(FhidModel::HpPrimeRevC);
        resp.stage = static_cast<uint8_t>(FhidStage::Bootloader);
        resp.proto_ver = kFhidProtoVer16;
        resp.caps = collect_caps();
        FhidPacket out{};
        init_packet(out, static_cast<uint8_t>(cmd | kFhidRespBit), pkt.seq,
                    kFhidFlagFirst | kFhidFlagLast, &resp, sizeof(resp));
        (void)usb::write_report(reinterpret_cast<const uint8_t *>(&out));
        return;
    }

    case FhidCmd::GetInfo: {
        FhidDeviceInfo info{};
        info.proto_ver = kFhidProtoVer16;
        info.model_id = static_cast<uint8_t>(FhidModel::HpPrimeRevC);
        info.stage = static_cast<uint8_t>(FhidStage::Bootloader);
        info.caps = collect_caps();
        info.cpu_hz = board::armclk_hz();
        info.hclk_hz = board::hclk_hz();
        info.pclk_hz = board::pclk_hz();
        info.batt_mv = board::battery_mv();
        info.nand_virt_bytes = nand::virtual_size_bytes();
        info.storage_total_kb = nand::sector_count() / 2U;
        info.flintos_rom_size = s_flintos_size;
        info.stock_rom_size = s_stock_size;
        info.dram_base = kDramBase;
        info.dram_limit = kDramLimit;
        info.loader_base = kLoaderBase;
        copy_cstr(info.fw_version, sizeof(info.fw_version), BUILD_STAMP);
        copy_cstr(info.platform_name, sizeof(info.platform_name), "HP Prime Rev.C");
        (void)send_message_resp(send_report_cb, nullptr, cmd, FhidStatus::Ok, &info, sizeof(info));
        return;
    }

    case FhidCmd::OtaBegin: {
        if (pkt.payload_len < sizeof(FhidOtaBeginReq)) {
            (void)send_status_resp(send_report_cb, nullptr, cmd, pkt.seq, FhidStatus::BadArg);
            return;
        }
        FhidOtaBeginReq req{};
        memcpy(&req, pkt.payload, sizeof(req));
        const uint32_t load_addr = (req.load_addr != 0U) ? req.load_addr : kDramBase;
        if (load_addr < kDramBase || load_addr >= kDramLimit ||
            req.total_size < 32U || req.total_size > (kDramLimit - load_addr)) {
            (void)send_status_resp(send_report_cb, nullptr, cmd, pkt.seq, FhidStatus::BadArg, load_addr, req.total_size);
            return;
        }
#ifdef FLINT_PRIME_NAND_RO
        if (req.target == kOtaTargetFlashOs) {
            (void)send_status_resp(send_report_cb, nullptr, cmd, pkt.seq, FhidStatus::Unsupported);
            return;
        }
#endif
        s_ota_active = true;
        s_ota_target = req.target;
        s_ota_load_addr = load_addr;
        s_ota_total_size = req.total_size;
        s_ota_expected_crc = req.expected_crc32;
        s_ota_next_offset = 0U;
        s_ota_running_crc = 0U;
        s_ota_next_ui = 65536U;
        set_status("Receiving OS over HID...");
        render_ui(true, 0U, s_ota_total_size);
        (void)send_status_resp(send_report_cb, nullptr, cmd, pkt.seq, FhidStatus::Ok, load_addr, s_ota_total_size);
        return;
    }

    case FhidCmd::OtaData: {
        if (!s_ota_active || pkt.payload_len < 4U) {
            send_ota_ack(pkt.seq, FhidStatus::BadArg, s_ota_next_offset, s_ota_running_crc);
            return;
        }
        uint32_t offset = 0U;
        memcpy(&offset, pkt.payload, 4);
        const uint32_t data_len = pkt.payload_len - 4U;
        if (offset != s_ota_next_offset || data_len > (s_ota_total_size - s_ota_next_offset)) {
            send_ota_ack(pkt.seq, FhidStatus::BadArg, s_ota_next_offset, s_ota_running_crc);
            return;
        }
        uint8_t *dst = reinterpret_cast<uint8_t *>(s_ota_load_addr + offset);
        memcpy(dst, pkt.payload + 4, data_len);
        s_ota_running_crc = crc32_ieee(s_ota_running_crc, dst, data_len);
        s_ota_next_offset += data_len;

        if (s_ota_next_offset >= s_ota_next_ui || s_ota_next_offset == s_ota_total_size) {
            draw_progress(s_ota_next_offset, s_ota_total_size, "Receiving OS over HID...");
            s_ota_next_ui = s_ota_next_offset + 65536U;
        }
        if ((pkt.flags & kFhidFlagLast) != 0U || s_ota_next_offset == s_ota_total_size) {
            send_ota_ack(pkt.seq, FhidStatus::Ok, s_ota_next_offset, s_ota_running_crc);
        }
        return;
    }

    case FhidCmd::OtaCommit: {
        if (!s_ota_active || pkt.payload_len < sizeof(FhidOtaCommitReq)) {
            send_commit_resp(FhidStatus::BadArg, s_ota_next_offset, s_ota_total_size);
            return;
        }
        FhidOtaCommitReq req{};
        memcpy(&req, pkt.payload, sizeof(req));
        if (s_ota_next_offset != s_ota_total_size) {
            send_commit_resp(FhidStatus::BadArg, s_ota_next_offset, s_ota_total_size);
            return;
        }
        const uint32_t exp_crc = (req.expected_crc32 != 0U) ? req.expected_crc32 : s_ota_expected_crc;
        if (exp_crc != 0U && exp_crc != s_ota_running_crc) {
            send_commit_resp(FhidStatus::CrcErr, s_ota_running_crc, exp_crc);
            return;
        }

        PrimePreamble pre{};
        memcpy(&pre, reinterpret_cast<const void *>(s_ota_load_addr), sizeof(pre));
        uint32_t valid_entry = 0U;
        if (!validate_preamble(pre, s_ota_total_size, valid_entry)) {
            send_commit_resp(FhidStatus::PreambleErr, pre.load_addr, pre.entrypoint);
            return;
        }
        const uint32_t entry = (req.entry_override != 0U) ? req.entry_override : valid_entry;
        if (entry < pre.load_addr + 32U || entry >= pre.load_addr + pre.copy_size) {
            send_commit_resp(FhidStatus::BadArg, entry, pre.copy_size);
            return;
        }

        s_ota_active = false;
        if (req.action == kOtaCommitBootRam) {
            send_commit_resp(FhidStatus::Ok, entry, s_ota_running_crc);
            usb::flush_tx(100U);
            usb::shutdown();
            set_status("Booting...");
            render_ui(false);
            uart::puts("[S2] Jumping to HID RAM-loaded OS...\n");
            loader_jump_to_os(entry);
        }

        uint32_t rb_crc = 0U;
        FhidStatus err = FhidStatus::Ok;
        if (!flash_image_and_verify(s_ota_load_addr, s_ota_total_size, s_ota_running_crc, rb_crc, err)) {
            send_commit_resp(err, rb_crc, s_ota_running_crc);
            return;
        }

        send_commit_resp(FhidStatus::Ok, rb_crc, s_ota_total_size);
        if (req.action == kOtaCommitFlashAndBoot) {
            usb::flush_tx(100U);
            usb::shutdown();
            uart::puts("[S2] Jumping to flashed OS...\n");
            loader_jump_to_os(entry);
        }
        return;
    }

    case FhidCmd::NandRead: {
        if (pkt.payload_len < sizeof(FhidNandReadReq)) {
            (void)send_status_resp(send_report_cb, nullptr, cmd, pkt.seq, FhidStatus::BadArg);
            return;
        }
        FhidNandReadReq req{};
        memcpy(&req, pkt.payload, sizeof(req));
        if (!s_nand_ok || req.len == 0U || req.len > kNandChunkMax) {
            (void)send_status_resp(send_report_cb, nullptr, cmd, pkt.seq, FhidStatus::BadArg, req.vaddr, req.len);
            return;
        }
        uint8_t *data_dst = s_nand_xfer_buf + sizeof(FhidNandReadRespHdr);
        if (!nand::read_virtual(req.vaddr, req.len, data_dst)) {
            (void)send_status_resp(send_report_cb, nullptr, cmd, pkt.seq, FhidStatus::IoErr, req.vaddr, req.len);
            return;
        }
        FhidNandReadRespHdr hdr{};
        hdr.crc32 = crc32_ieee(0U, data_dst, req.len);
        hdr.len = req.len;
        memcpy(s_nand_xfer_buf, &hdr, sizeof(hdr));
        (void)send_message_resp(send_report_cb, nullptr, cmd, FhidStatus::Ok,
                                s_nand_xfer_buf, sizeof(hdr) + req.len);
        return;
    }

    case FhidCmd::NandSelfTest: {
        nand::NandDiag diag{};
        const bool ok = nand::self_test_tail_block(diag);
        (void)send_message_resp(send_report_cb, nullptr, cmd,
                                ok ? FhidStatus::Ok : FhidStatus::IoErr,
                                &diag, sizeof(diag));
        return;
    }

    case FhidCmd::FormatFat: {
#ifdef FLINT_PRIME_NAND_RO
        (void)send_status_resp(send_report_cb, nullptr, cmd, pkt.seq, FhidStatus::Unsupported);
        return;
#else
        if (pkt.payload_len < sizeof(FhidFormatFatReq)) {
            (void)send_status_resp(send_report_cb, nullptr, cmd, pkt.seq, FhidStatus::BadArg);
            return;
        }
        FhidFormatFatReq req{};
        memcpy(&req, pkt.payload, sizeof(req));
        if (req.magic != kFormatFatMagic) {
            (void)send_status_resp(send_report_cb, nullptr, cmd, pkt.seq, FhidStatus::BadArg, req.magic);
            return;
        }
        if (!s_nand_ok || !nand::is_writable()) {
            (void)send_status_resp(send_report_cb, nullptr, cmd, pkt.seq, FhidStatus::IoErr);
            return;
        }
        set_status("Formatting FAT16...");
        render_ui(false);

        (void)f_mount(nullptr, "0:", 0);
        const MKFS_PARM opt{FM_FAT | FM_SFD, 2U, 0U, 512U, 8192U};
        const FRESULT fr = f_mkfs("0:", &opt, s_nand_xfer_buf, 4096U);
        const bool sync_ok = nand::sync() && nand::invalidate_cache();
        s_fat_ok = (fr == FR_OK) && sync_ok && (f_mount(&s_fatfs, "0:", 1) == FR_OK);
        s_flintos_size = s_fat_ok ? probe_rom_size("0:/FLINTOS.ROM") : 0U;
        s_stock_size = s_fat_ok ? probe_rom_size("0:/STOCK_OS.ROM") : 0U;
        set_status(s_fat_ok ? "FAT16 formatted" : "FAT16 format failed");
        render_ui(false);
        (void)send_status_resp(send_report_cb, nullptr, cmd, pkt.seq,
                               s_fat_ok ? FhidStatus::Ok : FhidStatus::IoErr,
                               static_cast<uint32_t>(fr), nand::sector_count());
        return;
#endif
    }

    case FhidCmd::Reboot:
        (void)send_status_resp(send_report_cb, nullptr, cmd, pkt.seq, FhidStatus::Ok);
        usb::flush_tx(100U);
        usb::shutdown();
        board::reboot();

    case FhidCmd::PowerOff:
        (void)send_status_resp(send_report_cb, nullptr, cmd, pkt.seq, FhidStatus::Ok);
        usb::flush_tx(100U);
        usb::shutdown();
        board::power_off();

    case FhidCmd::RebootBootloader:
        (void)send_status_resp(send_report_cb, nullptr, cmd, pkt.seq, FhidStatus::Ok, 1U);
        return;

    default:
        (void)send_status_resp(send_report_cb, nullptr, cmd, pkt.seq, FhidStatus::Unsupported, cmd);
        return;
    }
}

void process_key(const flint::pal::KeyEvent &ev) {
    if (!ev.pressed) return;
    switch (ev.key) {
    case K::Enter:
        if (s_flintos_size > 0U) {
            (void)boot_from_fat("0:/FLINTOS.ROM", "Loading FLINTOS.ROM...", true, false);
        }
        break;
    case K::Esc:
    case K::On:
        if (s_stock_size > 0U) {
            (void)boot_from_fat("0:/STOCK_OS.ROM", "Loading STOCK_OS.ROM...", false, false);
        }
        break;
    case K::Home:
        usb::shutdown();
        board::reboot();
    case K::Backspace:
        usb::shutdown();
        board::power_off();
    default:
        break;
    }
}

}  // namespace

extern "C" void loader_main(void) {
    board::init();
    uart::init(115200U);
    uart::puts("\nFlintOS HP Prime Rev.C Stage-2 Loader\n");

    timer::init();
    lcd::init();
    keypad::init();

    // Check boot-time held keys and stay-in-BL flag before NAND init so cold boot opens straight onto splash.
    keypad::scan();
    const bool esc_held = keypad::is_key_down(K::Esc) || keypad::is_key_down(K::On);
    const bool menu_held = keypad::is_key_down(K::Symb) || keypad::is_key_down(K::Apps);
    keypad::drain();

    const bool stay_in_bl = (regs::INFORM3 == kStayInBlMagic);
    regs::INFORM3 = 0U;

    bool splash_mode = !esc_held && !menu_held && !stay_in_bl;
    if (splash_mode) {
        render_splash(0U);
    }

    s_nand_ok = nand::init();
    if (splash_mode && s_nand_ok) {
        draw_splash_progress(50U);
    }
    if (s_nand_ok) {
        s_fat_ok = (f_mount(&s_fatfs, "0:", 1) == FR_OK);
    }
    if (s_fat_ok) {
        s_flintos_size = probe_rom_size("0:/FLINTOS.ROM");
        s_stock_size = probe_rom_size("0:/STOCK_OS.ROM");
    }
    if (splash_mode && s_flintos_size > 0U) {
        draw_splash_progress(100U);
    }

    if (esc_held && s_stock_size > 0U) {
        (void)boot_from_fat("0:/STOCK_OS.ROM", "Loading STOCK_OS.ROM...", false, false);
    }

    const bool vbus = board::usb_vbus_present();
    if (!vbus && splash_mode && s_flintos_size > 0U) {
        if (!boot_from_fat("0:/FLINTOS.ROM", "Loading FLINTOS.ROM...", true, true)) {
            splash_mode = false;
        }
    }

    if (vbus) {
        usb::init(usb::Mode::Stage2Loader);
    }

    // If VBUS is connected and FLINTOS.ROM exists without menu key held, wait 1.5s for USB host on splash.
    bool auto_boot_armed = vbus && splash_mode && (s_flintos_size > 0U);
    if (!auto_boot_armed) {
        splash_mode = false;
        board::set_led_rgb(true, false, false);
        render_ui(false);
    }

    uint32_t idle_ticks = 0U;
    bool prev_cfg = false;
    bool prev_hs = false;
    bool prev_vbus = vbus;

    uint8_t report[kFhidReportSize]{};

    auto enter_loader_ui = [&]() {
        auto_boot_armed = false;
        if (splash_mode) {
            splash_mode = false;
            board::set_led_rgb(!usb::is_configured(), usb::is_configured(), false);
            render_ui(false);
        }
    };

    for (;;) {
        const bool cur_vbus = board::usb_vbus_present();
        if (cur_vbus != prev_vbus) {
            prev_vbus = cur_vbus;
            if (cur_vbus) usb::init(usb::Mode::Stage2Loader);
            else          usb::shutdown();
            s_ota_active = false;
            if (!cur_vbus && auto_boot_armed) {
                auto_boot_armed = false;
                if (!boot_from_fat("0:/FLINTOS.ROM", "Loading FLINTOS.ROM...", true, true)) {
                    enter_loader_ui();
                }
            } else if (!splash_mode) {
                render_ui(false);
            }
        }

        if (cur_vbus) {
            usb::poll_events();
            const bool cfg = usb::is_configured();
            const bool hs = usb::is_high_speed();
            if (cfg != prev_cfg || hs != prev_hs) {
                prev_cfg = cfg;
                prev_hs = hs;
                if (cfg) {
                    if (!splash_mode) board::set_led_rgb(false, true, false);
                    set_status("USB HID Ready");
                }
                if (!splash_mode) {
                    render_ui(false);
                }
            }

            if (cfg) {
                while (usb::try_read_report(report)) {
                    FhidPacket pkt{};
                    if (!parse_packet(report, pkt)) continue;
                    enter_loader_ui();
                    handle_fhid_packet(pkt);
                }
            }
        }

        if ((idle_ticks & 0x3FFU) == 0U) {
            keypad::scan();
            flint::pal::KeyEvent ev{};
            while (keypad::pop_event(ev)) {
                if (auto_boot_armed) {
                    if (!ev.pressed) continue;
                    if (ev.key == K::Enter) {
                        auto_boot_armed = false;
                        if (!boot_from_fat("0:/FLINTOS.ROM", "Loading FLINTOS.ROM...", true, true)) {
                            enter_loader_ui();
                        }
                        continue;
                    }
                    if (ev.key == K::Backspace) {
                        usb::shutdown();
                        board::power_off();
                    }
                    enter_loader_ui();
                }
                process_key(ev);
            }
        }

        if (auto_boot_armed) {
            if (idle_ticks > 150000U) {
                auto_boot_armed = false;
                if (!boot_from_fat("0:/FLINTOS.ROM", "Loading FLINTOS.ROM...", true, true)) {
                    enter_loader_ui();
                }
            } else if (idle_ticks > 0U && (idle_ticks % 30000U) == 0U) {
                draw_splash_progress(100U + (idle_ticks * 20U) / 150000U);
            }
        }

        ++idle_ticks;
    }
}
