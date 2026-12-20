#include <array>
#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <cstring>

#include "pal/display.hpp"
#include "pal/keymap.hpp"
#include "SystemUI.h"
#include "UI_Chinese.h"
#include "UICore.h"

static int g_draw_calls;
static uint32_t g_last_x0;
static uint32_t g_last_y0;
static uint32_t g_last_x1;
static uint32_t g_last_y1;

static void stub_draw(const uint8_t *buf, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1) {
    assert(buf == flint::pal::display::framebuffer());
    ++g_draw_calls;
    g_last_x0 = x0;
    g_last_y0 = y0;
    g_last_x1 = x1;
    g_last_y1 = y1;
}

static const uint8_t *g_alt_expected_buf;
static int g_alt_draw_calls;
static uint32_t g_alt_x0;
static uint32_t g_alt_y0;
static uint32_t g_alt_x1;
static uint32_t g_alt_y1;

static void alt_stub_draw(const uint8_t *buf, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1) {
    assert(buf == g_alt_expected_buf);
    ++g_alt_draw_calls;
    g_alt_x0 = x0;
    g_alt_y0 = y0;
    g_alt_x1 = x1;
    g_alt_y1 = y1;
}

static uint8_t pixel_nib(int x, int y) {
    const uint8_t *fb = flint::pal::display::framebuffer();
    uint8_t byte = fb[(x >> 1) + y * 128];
    return (x & 1) ? static_cast<uint8_t>(byte & 0x0FU) : static_cast<uint8_t>(byte >> 4);
}

static void test_4bpp_primitives_and_dirty_rect() {
    g_draw_calls = 0;
    UI_Display display(256, 127, stub_draw);
    assert(display.hasBuffer());
    assert(pixel_nib(0, 0) == 0x0F);
    assert(pixel_nib(255, 126) == 0x0F);

    display.draw_rect(5, 10, 12, 8, UI_COL_INK, UI_COL_PILL_BG);
    assert(g_draw_calls == 1);
    assert(g_last_x0 == 5); // host DisplaySpec uses flush_x_align == 1
    assert(g_last_y0 == 10);
    assert(g_last_x1 == 16);
    assert(g_last_y1 == 17);
    assert(pixel_nib(5, 10) == (UI_COL_INK >> 4));
    assert(pixel_nib(8, 13) == (UI_COL_PILL_BG >> 4));
    assert(pixel_nib(4, 10) == 0x0F);

    // Verify ST7586 flush_x_align == 3 snapping via DisplaySpec NTTP
    static constexpr flint::pal::DisplaySpec kSt7586Spec{
        .width         = 256,
        .height        = 127,
        .format        = flint::pal::PixelFormat::Gray4bpp,
        .flush_x_align = 3,
    };
    static_assert(kSt7586Spec.valid());
    std::array<uint8_t, kSt7586Spec.framebuffer_bytes()> st_fb{};
    g_alt_expected_buf = st_fb.data();
    g_alt_draw_calls = 0;
    UI_DisplayBase<kSt7586Spec> st_display(256, 127, alt_stub_draw, st_fb.data());
    st_display.draw_rect(5, 10, 12, 8, UI_COL_INK, UI_COL_PILL_BG);
    assert(g_alt_draw_calls == 1);
    assert(g_alt_x0 == 3);
    assert(g_alt_y0 == 10);
    assert(g_alt_x1 == 16);
    assert(g_alt_y1 == 17);
}

static void test_bilingual_measure_and_clip() {
    UI_Display display(256, 127, stub_draw);
    assert(display.measure_text_px("Apps", 12) == 24);
    assert(display.measure_text_px("Apps", 16) == 32);
    assert(display.measure_text_px(UI_TAB_APPS_CN, 12) == 24);
    assert(display.measure_text_px(UI_TAB_APPS_CN, 16) == 32);
    assert(display.measure_text_px("A" UI_TAB_SET_CN "1", 12) == 6 + 24 + 6);

    // Clipping long ASCII + Chinese text stays inside clip box
    display.clear(UI_COL_WHITE);
    display.setClip(10, 20, 69, 35);
    display.draw_text_clipped(10, 20, 42, 12, UI_COL_INK, -1,
                              UI_TAB_SYS_CN UI_TAB_SET_CN " ExtraLongLabel");
    display.resetClip();

    for (int y = 20; y <= 35; ++y) {
        assert(pixel_nib(9, y) == 0x0F);
        assert(pixel_nib(70, y) == 0x0F);
    }
}

static void test_cjk_12x12_aa_and_16x16_rendering() {
    UI_Display display(256, 127, stub_draw);
    display.clear(UI_COL_WHITE);
    display.draw_text_raw(4, 4, 12, UI_COL_INK, -1, UI_TAB_APPS_CN);

    int dark_pixels = 0;
    int aa_pixels = 0;
    for (int y = 4; y < 16; ++y) {
        for (int x = 4; x < 28; ++x) {
            uint8_t n = pixel_nib(x, y);
            if (n < 0x0F) {
                ++dark_pixels;
                if (n > (UI_COL_INK >> 4)) {
                    ++aa_pixels;
                }
            }
        }
    }
    assert(dark_pixels > 20);
    assert(aa_pixels > 0); // 12x12 4bpp anti-aliased glyph produces intermediate grays

    // Light ink on dark pill background
    display.draw_rect(40, 4, 32, 14, -1, UI_COL_INK);
    display.draw_text_raw(44, 5, 12, UI_COL_WHITE, -1, UI_TAB_SET_CN);
    int light_pixels = 0;
    for (int y = 5; y < 17; ++y) {
        for (int x = 44; x < 68; ++x) {
            if (pixel_nib(x, y) > (UI_COL_INK >> 4)) {
                ++light_pixels;
            }
        }
    }
    assert(light_pixels > 20);

    // 16x16 1bpp CJK rendering
    display.clear(UI_COL_WHITE);
    display.draw_text_raw(8, 30, 16, UI_COL_INK, -1, UI_TAB_INFO_CN);
    int ink16 = 0;
    for (int y = 30; y < 46; ++y) {
        for (int x = 8; x < 40; ++x) {
            if (pixel_nib(x, y) == (UI_COL_INK >> 4)) {
                ++ink16;
            }
        }
    }
    assert(ink16 > 30);
}

static void test_modal_card_and_shell() {
    UI_Display display(256, 127, stub_draw);
    UI_Modal::drawCard(&display, UI_DEL_FILE_TITLE_CN, "notes.txt", UI_DEL_CONFIRM_HINT_CN);
    UI_Modal::drawCard(&display, "Delete File", "notes.txt", "[ENTER]Delete  [VIEWS]Cancel");

    SimpShell shell(&display);
    shell.puts("FlintOS host test\nline 2\n");
    shell.refresh();
}

static void test_mono1bpp_131x64_hp39gs() {
    static constexpr flint::pal::DisplaySpec kHp39gsSpec{
        .width         = 131,
        .height        = 64,
        .format        = flint::pal::PixelFormat::Mono1bpp,
        .flush_x_align = 1,
        .compact       = true,
        .palette       = flint::pal::kDefaultMono1Palette,
        .layout        = {
            .topbar_y      = 0,
            .topbar_h      = 8,
            .content_y     = 8,
            .content_h     = 46,
            .softkey_y     = 54,
            .softkey_h     = 10,
            .softkey_count = 6,
        },
    };
    static_assert(kHp39gsSpec.valid());
    static_assert(kHp39gsSpec.stride_bytes() == 17U);
    static_assert(kHp39gsSpec.framebuffer_bytes() == 1088U);

    std::array<uint8_t, kHp39gsSpec.framebuffer_bytes()> mono_fb{};
    g_alt_expected_buf = mono_fb.data();
    g_alt_draw_calls = 0;

    UI_DisplayBase<kHp39gsSpec> d(131, 64, alt_stub_draw, mono_fb.data());
    assert(d.hasBuffer());
    assert(d.pixelAt(0, 0) == 255U);
    assert(d.pixelAt(130, 63) == 255U);

    // Intra-byte hline (x=1..3 inside byte 0)
    d.draw_hline(1, 3, 2, 0);
    assert(d.pixelAt(0, 2) == 255U);
    assert(d.pixelAt(1, 2) == 0U);
    assert(d.pixelAt(3, 2) == 0U);
    assert(d.pixelAt(4, 2) == 255U);
    assert(g_alt_draw_calls == 1 && g_alt_x0 == 1 && g_alt_x1 == 3);

    // Multi-byte hline reaching odd right edge x=130
    d.draw_hline(6, 130, 4, 0);
    assert(d.pixelAt(5, 4) == 255U);
    assert(d.pixelAt(6, 4) == 0U);
    assert(d.pixelAt(127, 4) == 0U);
    assert(d.pixelAt(130, 4) == 0U);

    // Rect, vline, diagonal line
    d.draw_rect(10, 10, 8, 6, 0, 255);
    assert(d.pixelAt(10, 10) == 0U && d.pixelAt(17, 15) == 0U && d.pixelAt(12, 12) == 255U);
    d.draw_vline(25, 10, 20, 0);
    assert(d.pixelAt(25, 15) == 0U && d.pixelAt(24, 15) == 255U);
    d.draw_line(0, 50, 10, 60, 0);
    assert(d.pixelAt(0, 50) == 0U && d.pixelAt(5, 55) == 0U && d.pixelAt(10, 60) == 0U);

    // RasterBatch span & edge
    {
        UI_DisplayBase<kHp39gsSpec>::RasterBatch batch(d);
        batch.span(30, 50, 22, 0);
        batch.edge(30, 22, 40, 32, 0);
    }
    assert(d.pixelAt(35, 22) == 0U && d.pixelAt(35, 27) == 0U);

    // ASCII + 12x12 CJK + 16x16 CJK text
    d.clear(255);
    d.draw_text_raw(2, 2, 8, 0, -1, "39gs");
    d.draw_text_raw(2, 12, 12, 0, -1, UI_TAB_APPS_CN);
    d.draw_text_raw(2, 28, 16, 0, -1, UI_TAB_INFO_CN);
    int dark = 0;
    for (int y = 0; y < 44; ++y) {
        for (int x = 0; x < 40; ++x) {
            if (d.pixelAt(x, y) == 0U) ++dark;
        }
    }
    assert(dark > 40);

    // moveScanlines on odd 17-byte stride
    assert(d.moveScanlines(2, 18, 8));
    for (int x = 0; x < 24; ++x) {
        assert(d.pixelAt(x, 18) == d.pixelAt(x, 2));
    }

    // Fast-path 4bpp routines cleanly decline on Mono1bpp
    assert(!d.updateLabel8(0, 0, "a", "b"));
    assert(!d.drawEditorCell(0, 0, 'x', false));

    // ContrastSpec compile-time bounds validation and clamping
    static constexpr flint::pal::ContrastSpec kValidContrast{20, 110, 62, 5};
    static_assert(kValidContrast.valid());
    static_assert(kValidContrast.clamp(10) == 20);
    static_assert(kValidContrast.clamp(62) == 62);
    static_assert(kValidContrast.clamp(150) == 110);
    static constexpr flint::pal::ContrastSpec kBadRange{110, 20, 62, 5};
    static constexpr flint::pal::ContrastSpec kBadStep{20, 110, 62, 0};
    static_assert(!kBadRange.valid());
    static_assert(!kBadStep.valid());

    // Focused+OFF toggle must render both black track and white outline/knob on Mono1bpp
    d.clear(255);
    d.draw_toggle(50, 20, false, true);
    int toggle_black = 0;
    int toggle_white = 0;
    for (int y = 20; y < 31; ++y) {
        for (int x = 50; x < 72; ++x) {
            const uint8_t px = d.pixelAt(x, y);
            if (px == 0U) ++toggle_black;
            else if (px == 255U) ++toggle_white;
        }
    }
    assert(toggle_black > 0 && toggle_white > 0);

    // Scrollbar on Mono1bpp draws dotted rail + thumb (not completely blank or solid)
    d.clear(255);
    d.draw_scrollbar(125, 10, 30, 10, 3, 2);
    int sb_black = 0;
    int sb_white = 0;
    for (int y = 10; y < 40; ++y) {
        for (int x = 125; x < 128; ++x) {
            const uint8_t px = d.pixelAt(x, y);
            if (px == 0U) ++sb_black;
            else if (px == 255U) ++sb_white;
        }
    }
    assert(sb_black > 0 && sb_white > 0);
}

static void test_custom_keymap_hp39gs() {
    using flint::pal::Key;
    using flint::pal::display::AlphaState;
    using flint::pal::display::ShiftState;
    using flint::pal::keymap::CalcAction;
    using flint::pal::keymap::Keymap;

    // Verify active host keymap
    static_assert(flint::pal::keymap::keymap().alpha_char(Key::Vars, true) == 'A');
    static_assert(flint::pal::keymap::keymap().alpha_char(Key::Num3, false) == 'z');
    static_assert(flint::pal::keymap::keymap().calc_action(Key::Num3, true) == CalcAction::ConstPi);
    assert(flint::pal::keymap::alpha_char(KEY_VARS, false) == 'a');
    bool consume = false;
    const char *term = flint::pal::keymap::term_text(KEY_DOT, ShiftState::Primary, AlphaState::None, &consume);
    assert(term != nullptr && std::strcmp(term, "=") == 0 && consume);
    assert(flint::pal::keymap::shortcut_hint_count() >= 1U);

    // Verify an alternate HP 39gs-style keymap compiles and evaluates purely at compile time
    static constexpr Keymap kHp39gsKeymap = []() consteval {
        Keymap km{};
        km.set_alpha(Key::Sin, 'a');
        km.set_term(Key::Dot, ".", "pi", "A", "a");
        km.set_calc(Key::X2, CalcAction::Square, CalcAction::Sqrt);
        km.set_calc(Key::Dot, CalcAction::Dot, CalcAction::ConstPi);
        km.set_hint(0, {"APLET", "Apps", "应用", "HOME", "Home", "主屏"});
        return km;
    }();
    static_assert(kHp39gsKeymap.valid());
    static_assert(kHp39gsKeymap.alpha_char(Key::Sin, false) == 'a');
    static_assert(kHp39gsKeymap.alpha_char(Key::Sin, true) == 'A');
    static_assert(kHp39gsKeymap.calc_action(Key::X2, true) == CalcAction::Sqrt);
    static_assert(kHp39gsKeymap.calc_action(Key::Dot, true) == CalcAction::ConstPi);
    static_assert(kHp39gsKeymap.shortcut_hint_count == 1U);

    bool gs_consume = false;
    const char *gs_term = kHp39gsKeymap.term_text(Key::Dot, ShiftState::Primary, AlphaState::None, &gs_consume);
    assert(gs_term != nullptr && std::strcmp(gs_term, "pi") == 0 && gs_consume);
    assert(std::strcmp(kHp39gsKeymap.shortcut_hints[0].k1, "APLET") == 0);

    // Verify board-configurable UI labels, reboot hint, and runtime calc_help()
    const auto &lbl = flint::pal::keymap::labels();
    assert(lbl.home != nullptr && lbl.home[0] != '\0');
    const char *rb = flint::pal::keymap::reboot_hint();
    assert(rb != nullptr && rb[0] != '\0');
    const auto &help_en = flint::pal::keymap::calc_help(0, false);
    const auto &help_zh = flint::pal::keymap::calc_help(1, true);
    assert(help_en[0] != nullptr && help_en[0][0] != '\0');
    assert(help_zh[0] != nullptr && help_zh[0][0] != '\0');
}

int main() {
    test_4bpp_primitives_and_dirty_rect();
    test_bilingual_measure_and_clip();
    test_cjk_12x12_aa_and_16x16_rendering();
    test_modal_card_and_shell();
    test_mono1bpp_131x64_hp39gs();
    test_custom_keymap_hp39gs();
}
