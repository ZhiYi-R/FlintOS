#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <cstring>

#include "FreeRTOS.h"
#include "task.h"
#include "sys_llapi.h"
#include "SystemUI.h"
#include "UI_Chinese.h"
#include "UICore.h"

static uint8_t g_shared_ui_buf[128 * 127];
static int g_draw_calls;
static uint32_t g_last_x0;
static uint32_t g_last_y0;
static uint32_t g_last_x1;
static uint32_t g_last_y1;

void vPortFree(void *p) {
    std::free(p);
}

extern "C" uint8_t *SystemGetSharedUiBuffer(void) {
    return g_shared_ui_buf;
}

static void stub_draw(const uint8_t *buf, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1) {
    assert(buf == g_shared_ui_buf);
    ++g_draw_calls;
    g_last_x0 = x0;
    g_last_y0 = y0;
    g_last_x1 = x1;
    g_last_y1 = y1;
}

static uint8_t pixel_nib(int x, int y) {
    uint8_t byte = g_shared_ui_buf[(x >> 1) + y * 128];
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
    assert(g_last_x0 == 3); // snapped down to multiple of 3 for ST7586
    assert(g_last_y0 == 10);
    assert(g_last_x1 == 16);
    assert(g_last_y1 == 17);
    assert(pixel_nib(5, 10) == (UI_COL_INK >> 4));
    assert(pixel_nib(8, 13) == (UI_COL_PILL_BG >> 4));
    assert(pixel_nib(4, 10) == 0x0F);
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

int main() {
    test_4bpp_primitives_and_dirty_rect();
    test_bilingual_measure_and_clip();
    test_cjk_12x12_aa_and_16x16_rendering();
    test_modal_card_and_shell();
}
