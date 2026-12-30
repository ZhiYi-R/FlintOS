/**
 * @file Ports/hp39gii/bootloader/drivers/display/display_up.cpp
 * @brief Display graphics and operation-queue implementation.
 */

#include "FreeRTOS.h"
#include "event_groups.h"
#include "queue.h"
#include "semphr.h"
#include "task.h"

#include <stdint.h>
#include <string.h>

#include "debug.h"
#include "display_up.hpp"
#include "stmp_lcdif.hpp"
#include "stmp_power.hpp"
#include "font_ascii.h"

namespace {
constexpr uint32_t kDispScreenWidth = 256u;
constexpr uint32_t kDispScreenHeight = 127u;
constexpr uint32_t kDispFontWidth = 8u;
constexpr uint32_t kDispFontHeight = 16u;
constexpr TickType_t kDispBlockTimeout = pdMS_TO_TICKS(1000);

enum DispOpa {
    DISPOPA_CLEAN,
    DISPOPA_FLUSH_AREA,
    DISPOPA_FLUSH_AREA_4BPP,
    DISPOPA_PUT_CHAR,
    DISPOPA_PUT_STR,
    DISPOPA_HLINE,
    DISPOPA_VLINE,
    DISPOPA_BOX,
    DISPOPA_FILL_BOX,
    DISPOPA_SET_INDICATE,
    DISPOPA_SET_CONTRAST,
    DISPOPA_SET_SLEEP,
    DISPOPA_POWER_OFF,
    DISPOPA_READ_VRAM
};

struct DisplayOpaQueue_t {
    DispOpa opa;
    uint32_t parNum;
    uint32_t pars[6];
};

inline uint32_t disp_glyph_index(char c) {
    unsigned char uc = static_cast<unsigned char>(c);
    if (uc < 0x20u || uc > 0x7Eu) {
        uc = static_cast<unsigned char>(' ');
    }
    return static_cast<uint32_t>(uc - 0x20u);
}

void innerDispHLine(uint32_t x0, uint32_t x1, uint32_t y, uint8_t c) {
    if (x1 < x0 || x1 >= kDispScreenWidth || y >= kDispScreenHeight) {
        return;
    }
    Lcdif::fillArea(x0, y, x1, y, c);
}

void innerDispVLine(uint32_t y0, uint32_t y1, uint32_t x, uint8_t c) {
    if (y1 < y0 || y1 >= kDispScreenHeight || x >= kDispScreenWidth) {
        return;
    }
    Lcdif::fillArea(x, y0, x, y1, c);
}

void render_glyph_stack(uint32_t x, uint32_t y, char c, uint8_t fg, uint8_t bg) {
    uint8_t glyph_buf[kDispFontWidth * kDispFontHeight];
    uint32_t n = disp_glyph_index(c);
    const uint8_t *p = &VGA_Ascii_8x16[kDispFontHeight * n];
    for (uint32_t py = 0u; py < kDispFontHeight; py++) {
        uint8_t bits = p[py];
        for (uint32_t px = 0u; px < kDispFontWidth; px++) {
            glyph_buf[kDispFontWidth * py + px] = ((bits >> (7u - px)) & 1u) ? fg : bg;
        }
    }
    Lcdif::flushAreaBuf(x, y, x + (kDispFontWidth - 1u), y + (kDispFontHeight - 1u), glyph_buf);
}
} // namespace

uint32_t g_lcd_contrast = 62;

void Display::clean() {
    if (opaQueue == nullptr) {
        return;
    }
    DisplayOpaQueue_t opa{};
    opa.opa = DISPOPA_CLEAN;
    opa.parNum = 0;
    (void)xQueueSend(opaQueue, &opa, portMAX_DELAY);
}

void Display::readArea(uint32_t x_start, uint32_t y_start, uint32_t x_end, uint32_t y_end, uint8_t *buf, bool *fin) {
    if (fin != nullptr) {
        *static_cast<volatile bool *>(fin) = false;
    }

    if (opaQueue == nullptr || buf == nullptr || x_end < x_start || y_end < y_start) {
        if (fin != nullptr) {
            *static_cast<volatile bool *>(fin) = true;
        }
        return;
    }

    uint32_t w = x_end - x_start + 1u;
    uint32_t h = y_end - y_start + 1u;
    if (w == 0u || h == 0u || w > 4096u || h > 4096u || w > (4096u / h)) {
        if (fin != nullptr) {
            *static_cast<volatile bool *>(fin) = true;
        }
        return;
    }

    DisplayOpaQueue_t opa{};
    opa.opa = DISPOPA_READ_VRAM;
    opa.parNum = 6;
    opa.pars[0] = x_start;
    opa.pars[1] = y_start;
    opa.pars[2] = x_end;
    opa.pars[3] = y_end;
    opa.pars[4] = reinterpret_cast<uint32_t>(buf);
    opa.pars[5] = reinterpret_cast<uint32_t>(fin);
    if (xQueueSend(opaQueue, &opa, portMAX_DELAY) != pdTRUE) {
        if (fin != nullptr) {
            *static_cast<volatile bool *>(fin) = true;
        }
    }
}

void Display::flushArea(uint32_t x_start, uint32_t y_start, uint32_t x_end, uint32_t y_end, uint8_t *buf, bool block) {
    if (opaQueue == nullptr || buf == nullptr || x_end < x_start || y_end < y_start) {
        return;
    }

    DisplayOpaQueue_t opa{};
    opa.opa = DISPOPA_FLUSH_AREA;
    opa.parNum = 6;
    opa.pars[0] = x_start;
    opa.pars[1] = y_start;
    opa.pars[2] = x_end;
    opa.pars[3] = y_end;
    opa.pars[4] = reinterpret_cast<uint32_t>(buf);
    if (block) {
        (void)ulTaskNotifyTakeIndexed(FREERTOS_NOTIFY_IDX_DISPLAY, pdTRUE, 0);
        opa.pars[5] = reinterpret_cast<uint32_t>(xTaskGetCurrentTaskHandle());
    } else {
        opa.pars[5] = 0u;
    }

    if (xQueueSend(opaQueue, &opa, portMAX_DELAY) != pdTRUE) {
        return;
    }

    if (block) {
        (void)ulTaskNotifyTakeIndexed(FREERTOS_NOTIFY_IDX_DISPLAY, pdTRUE, kDispBlockTimeout);
    }
}

void Display::flushArea4bpp(uint32_t x_start, uint32_t y_start, uint32_t x_end, uint32_t y_end, const uint8_t *fb4bpp, bool block) {
    if (opaQueue == nullptr || fb4bpp == nullptr || x_end < x_start || y_end < y_start) {
        return;
    }

    DisplayOpaQueue_t opa{};
    opa.opa = DISPOPA_FLUSH_AREA_4BPP;
    opa.parNum = 6;
    opa.pars[0] = x_start;
    opa.pars[1] = y_start;
    opa.pars[2] = x_end;
    opa.pars[3] = y_end;
    opa.pars[4] = reinterpret_cast<uint32_t>(fb4bpp);
    if (block) {
        (void)ulTaskNotifyTakeIndexed(FREERTOS_NOTIFY_IDX_DISPLAY, pdTRUE, 0);
        opa.pars[5] = reinterpret_cast<uint32_t>(xTaskGetCurrentTaskHandle());
    } else {
        opa.pars[5] = 0u;
    }

    if (xQueueSend(opaQueue, &opa, portMAX_DELAY) != pdTRUE) {
        return;
    }

    if (block) {
        (void)ulTaskNotifyTakeIndexed(FREERTOS_NOTIFY_IDX_DISPLAY, pdTRUE, kDispBlockTimeout);
    }
}

void Display::setContrast(uint8_t contrast) {
    if (opaQueue == nullptr) {
        Lcdif::setContrast(contrast);
        return;
    }
    DisplayOpaQueue_t opa{};
    opa.opa = DISPOPA_SET_CONTRAST;
    opa.parNum = 1;
    opa.pars[0] = contrast;
    (void)xQueueSend(opaQueue, &opa, portMAX_DELAY);
}

bool Display::isSleeping() {
    return panelAsleep || Lcdif::isSleeping();
}

void Display::reconcileSleep() {
    const bool requested = sleepRequested;
    if (requested == panelAsleep) {
        return;
    }
    if (requested) {
        Lcdif::setSleep(true);
        panelAsleep = true;
    } else {
        if (powerOffSleep) {
            Lcdif::wakeFromPowerOff();
            powerOffSleep = false;
        } else {
            Lcdif::setSleep(false);
        }
        panelAsleep = false;
        uint32_t wakeInd = ind.indicator;
        uint32_t wakeBat = ind.battery;
        if ((ind.lastBattery != wakeBat) || (ind.lastIndicator != wakeInd)) {
            Lcdif::setIndicate(static_cast<int>(wakeInd), static_cast<int>(wakeBat));
            ind.lastBattery = wakeBat;
            ind.lastIndicator = wakeInd;
        }
    }
}

void Display::powerOff() {
    if (opaQueue == nullptr || xTaskGetSchedulerState() != taskSCHEDULER_RUNNING) {
        return;
    }
    DisplayOpaQueue_t opa{};
    opa.opa = DISPOPA_POWER_OFF;
    powerOffSleep = true;
    sleepRequested = true;
    if (xQueueSend(opaQueue, &opa, pdMS_TO_TICKS(15)) == pdTRUE) {
        for (unsigned n = 0u; n < 40u && !panelAsleep; ++n) {
            vTaskDelay(1);
        }
    }
}

void Display::cancelPowerOff() {
    if (!sleepRequested) {
        return;
    }
    sleepRequested = false;
    if (opaQueue == nullptr || xTaskGetSchedulerState() != taskSCHEDULER_RUNNING) {
        return;
    }
    DisplayOpaQueue_t opa{};
    opa.opa = DISPOPA_POWER_OFF;
    (void)xQueueSend(opaQueue, &opa, 0);
}

void Display::setSleep(bool sleep, bool block) {
    if (sleep) {
        powerOffSleep = false;
    }
    sleepRequested = sleep;
    if (opaQueue == nullptr || xTaskGetSchedulerState() != taskSCHEDULER_RUNNING) {
        Lcdif::setSleep(sleep);
        panelAsleep = sleep;
        if (!sleep) {
            powerOffSleep = false;
        }
        return;
    }
    DisplayOpaQueue_t opa{};
    opa.opa = DISPOPA_SET_SLEEP;
    opa.parNum = 2;
    opa.pars[0] = sleep ? 1u : 0u;
    if (block) {
        (void)ulTaskNotifyTakeIndexed(FREERTOS_NOTIFY_IDX_DISPLAY, pdTRUE, 0);
        opa.pars[1] = reinterpret_cast<uint32_t>(xTaskGetCurrentTaskHandle());
    } else {
        opa.pars[1] = 0u;
    }
    if (xQueueSend(opaQueue, &opa, portMAX_DELAY) != pdTRUE) {
        return;
    }
    if (block) {
        (void)ulTaskNotifyTakeIndexed(FREERTOS_NOTIFY_IDX_DISPLAY, pdTRUE, kDispBlockTimeout);
    }
}

void Display::putChar(uint32_t x, uint32_t y, char c, uint8_t fg, uint8_t bg, uint8_t fontSize) {
    if (opaQueue == nullptr || fontSize != kDispFontHeight) {
        return;
    }

    DisplayOpaQueue_t opa{};
    opa.opa = DISPOPA_PUT_CHAR;
    opa.parNum = 6;
    opa.pars[0] = x;
    opa.pars[1] = y;
    opa.pars[2] = static_cast<uint32_t>(static_cast<unsigned char>(c));
    opa.pars[3] = fg;
    opa.pars[4] = bg;
    opa.pars[5] = fontSize;
    (void)xQueueSend(opaQueue, &opa, portMAX_DELAY);
}

bool Display::putStr(uint32_t x, uint32_t y, const char *s, uint8_t fg, uint8_t bg, uint8_t fontSize) {
    if (opaQueue == nullptr || s == nullptr || fontSize != kDispFontHeight) {
        return false;
    }

    const size_t str_len = strlen(s);
    if (str_len == 0u) {
        return true;
    }

    char *str = static_cast<char *>(pvPortMalloc(str_len + 1u));
    if (str == nullptr) {
        return false;
    }
    memcpy(str, s, str_len + 1u);

    DisplayOpaQueue_t opa{};
    opa.opa = DISPOPA_PUT_STR;
    opa.parNum = 6;
    opa.pars[0] = x;
    opa.pars[1] = y;
    opa.pars[2] = reinterpret_cast<uint32_t>(str);
    opa.pars[3] = fg;
    opa.pars[4] = bg;
    opa.pars[5] = fontSize;
    if (xQueueSend(opaQueue, &opa, portMAX_DELAY) != pdTRUE) {
        vPortFree(str);
        return false;
    }

    return true;
}

void Display::hLine(uint32_t x0, uint32_t x1, uint32_t y, uint8_t c) {
    if (opaQueue == nullptr || x1 < x0) {
        return;
    }
    DisplayOpaQueue_t opa{};
    opa.opa = DISPOPA_HLINE;
    opa.parNum = 4;
    opa.pars[0] = x0;
    opa.pars[1] = x1;
    opa.pars[2] = y;
    opa.pars[3] = c;
    (void)xQueueSend(opaQueue, &opa, portMAX_DELAY);
}

void Display::vLine(uint32_t y0, uint32_t y1, uint32_t x, uint8_t c) {
    if (opaQueue == nullptr || y1 < y0) {
        return;
    }
    DisplayOpaQueue_t opa{};
    opa.opa = DISPOPA_VLINE;
    opa.parNum = 4;
    opa.pars[0] = y0;
    opa.pars[1] = y1;
    opa.pars[2] = x;
    opa.pars[3] = c;
    (void)xQueueSend(opaQueue, &opa, portMAX_DELAY);
}

void Display::boxBlock(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, uint8_t c) {
    if (opaQueue == nullptr || x1 < x0 || y1 < y0) {
        return;
    }
    DisplayOpaQueue_t opa{};
    (void)ulTaskNotifyTakeIndexed(FREERTOS_NOTIFY_IDX_DISPLAY, pdTRUE, 0);
    opa.opa = DISPOPA_BOX;
    opa.parNum = 6;
    opa.pars[0] = x0;
    opa.pars[1] = y0;
    opa.pars[2] = x1;
    opa.pars[3] = y1;
    opa.pars[4] = c;
    opa.pars[5] = reinterpret_cast<uint32_t>(xTaskGetCurrentTaskHandle());
    if (xQueueSend(opaQueue, &opa, portMAX_DELAY) != pdTRUE) {
        return;
    }
    (void)ulTaskNotifyTakeIndexed(FREERTOS_NOTIFY_IDX_DISPLAY, pdTRUE, kDispBlockTimeout);
}

void Display::box(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, uint8_t c) {
    if (opaQueue == nullptr || x1 < x0 || y1 < y0) {
        return;
    }
    DisplayOpaQueue_t opa{};
    opa.opa = DISPOPA_BOX;
    opa.parNum = 6;
    opa.pars[0] = x0;
    opa.pars[1] = y0;
    opa.pars[2] = x1;
    opa.pars[3] = y1;
    opa.pars[4] = c;
    opa.pars[5] = 0u;
    (void)xQueueSend(opaQueue, &opa, portMAX_DELAY);
}

void Display::fillBoxBlock(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, uint8_t c) {
    if (opaQueue == nullptr || x1 < x0 || y1 < y0) {
        return;
    }
    DisplayOpaQueue_t opa{};
    (void)ulTaskNotifyTakeIndexed(FREERTOS_NOTIFY_IDX_DISPLAY, pdTRUE, 0);
    opa.opa = DISPOPA_FILL_BOX;
    opa.parNum = 6;
    opa.pars[0] = x0;
    opa.pars[1] = y0;
    opa.pars[2] = x1;
    opa.pars[3] = y1;
    opa.pars[4] = c;
    opa.pars[5] = reinterpret_cast<uint32_t>(xTaskGetCurrentTaskHandle());
    if (xQueueSend(opaQueue, &opa, portMAX_DELAY) != pdTRUE) {
        return;
    }
    (void)ulTaskNotifyTakeIndexed(FREERTOS_NOTIFY_IDX_DISPLAY, pdTRUE, kDispBlockTimeout);
}

void Display::fillBox(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, uint8_t c) {
    if (opaQueue == nullptr || x1 < x0 || y1 < y0) {
        return;
    }
    DisplayOpaQueue_t opa{};
    opa.opa = DISPOPA_FILL_BOX;
    opa.parNum = 6;
    opa.pars[0] = x0;
    opa.pars[1] = y0;
    opa.pars[2] = x1;
    opa.pars[3] = y1;
    opa.pars[4] = c;
    opa.pars[5] = 0u;
    (void)xQueueSend(opaQueue, &opa, portMAX_DELAY);
}

void Display::setIndicate(int Indicate, int batInd) {
    bool changed = (static_cast<uint32_t>(Indicate) != ind.indicator) ||
                   (static_cast<uint32_t>(batInd) != ind.battery);
    ind.indicator = static_cast<uint32_t>(Indicate);
    ind.battery = static_cast<uint32_t>(batInd);
    if (changed && opaQueue != nullptr) {
        DisplayOpaQueue_t opa{};
        opa.opa = DISPOPA_SET_INDICATE;
        (void)xQueueSend(opaQueue, &opa, 0);
    }
}

void Display::interfaceInit() {
    Lcdif::interfaceInit();
}

void Display::task() {
    DisplayOpaQueue_t curOpa;

    for (;;) {
        uint32_t curInd = ind.indicator;
        uint32_t curBat = ind.battery;
        if (!panelAsleep && !sleepRequested && !Lcdif::isSleeping() &&
            ((ind.lastBattery != curBat) || (ind.lastIndicator != curInd))) {
            Lcdif::setIndicate(static_cast<int>(curInd), static_cast<int>(curBat));
            ind.lastBattery = curBat;
            ind.lastIndicator = curInd;
        }

        if (xQueueReceive(opaQueue, &curOpa, portMAX_DELAY) == pdTRUE) {
            if (panelAsleep && !sleepRequested) {
                reconcileSleep();
            }
            switch (curOpa.opa) {
            case DISPOPA_CLEAN:
                Lcdif::clean();
                break;

            case DISPOPA_FLUSH_AREA: {
                uint32_t x_start = curOpa.pars[0];
                uint32_t y_start = curOpa.pars[1];
                uint32_t x_end = curOpa.pars[2];
                uint32_t y_end = curOpa.pars[3];
                uint8_t *buf = reinterpret_cast<uint8_t *>(curOpa.pars[4]);
                TaskHandle_t waiter = reinterpret_cast<TaskHandle_t>(curOpa.pars[5]);

                if (buf != nullptr && x_end >= x_start && y_end >= y_start) {
                    const auto errors = Lcdif::errorCount();
                    Lcdif::flushAreaBuf(x_start, y_start, x_end, y_end, buf);
                    // Only a blocking (guest LLAPI) flush that completed with
                    // no new LCD errors counts as the first real system frame.
                    if (waiter != nullptr && errors == Lcdif::errorCount()) {
                        Power::noteFirstSystemFrame();
                    }
                }
                if (waiter != nullptr) {
                    xTaskNotifyGiveIndexed(waiter, FREERTOS_NOTIFY_IDX_DISPLAY);
                }
            } break;

            case DISPOPA_FLUSH_AREA_4BPP: {
                uint32_t x_start = curOpa.pars[0];
                uint32_t y_start = curOpa.pars[1];
                uint32_t x_end = curOpa.pars[2];
                uint32_t y_end = curOpa.pars[3];
                const uint8_t *fb4bpp = reinterpret_cast<const uint8_t *>(curOpa.pars[4]);
                TaskHandle_t waiter = reinterpret_cast<TaskHandle_t>(curOpa.pars[5]);

                if (fb4bpp != nullptr && x_end >= x_start && y_end >= y_start) {
                    const auto errors = Lcdif::errorCount();
                    Lcdif::flushAreaBuf4bpp(x_start, y_start, x_end, y_end, fb4bpp);
                    if (waiter != nullptr && errors == Lcdif::errorCount()) {
                        Power::noteFirstSystemFrame();
                    }
                }
                if (waiter != nullptr) {
                    xTaskNotifyGiveIndexed(waiter, FREERTOS_NOTIFY_IDX_DISPLAY);
                }
            } break;

            case DISPOPA_PUT_CHAR: {
                if (curOpa.parNum == 6u) {
                    uint32_t x = curOpa.pars[0];
                    uint32_t y = curOpa.pars[1];
                    char c = static_cast<char>(curOpa.pars[2]);
                    uint8_t fg = static_cast<uint8_t>(curOpa.pars[3]);
                    uint8_t bg = static_cast<uint8_t>(curOpa.pars[4]);
                    uint8_t fontSize = static_cast<uint8_t>(curOpa.pars[5]);

                    if (fontSize == kDispFontHeight &&
                        x <= (kDispScreenWidth - kDispFontWidth) &&
                        y <= (kDispScreenHeight - kDispFontHeight)) {
                        render_glyph_stack(x, y, c, fg, bg);
                    }
                }
            } break;

            case DISPOPA_PUT_STR: {
                char *s = reinterpret_cast<char *>(curOpa.pars[2]);
                if (curOpa.parNum == 6u && s != nullptr) {
                    uint32_t x = curOpa.pars[0];
                    uint32_t y = curOpa.pars[1];
                    uint8_t fg = static_cast<uint8_t>(curOpa.pars[3]);
                    uint8_t bg = static_cast<uint8_t>(curOpa.pars[4]);
                    uint8_t fontSize = static_cast<uint8_t>(curOpa.pars[5]);
                    uint32_t str_len = static_cast<uint32_t>(strlen(s));

                    if (fontSize == kDispFontHeight && str_len > 0u &&
                        x < kDispScreenWidth &&
                        y <= (kDispScreenHeight - kDispFontHeight)) {
                        uint32_t max_chars = (kDispScreenWidth - x) / kDispFontWidth;
                        if (str_len > max_chars) {
                            str_len = max_chars;
                        }
                        for (uint32_t n = 0u; n < str_len; n++) {
                            render_glyph_stack(x + n * kDispFontWidth, y, s[n], fg, bg);
                        }
                    }
                }
                if (s != nullptr) {
                    vPortFree(s);
                }
            } break;

            case DISPOPA_HLINE:
                innerDispHLine(curOpa.pars[0], curOpa.pars[1], curOpa.pars[2], static_cast<uint8_t>(curOpa.pars[3]));
                break;

            case DISPOPA_VLINE:
                innerDispVLine(curOpa.pars[0], curOpa.pars[1], curOpa.pars[2], static_cast<uint8_t>(curOpa.pars[3]));
                break;

            case DISPOPA_BOX: {
                uint32_t x0 = curOpa.pars[0];
                uint32_t y0 = curOpa.pars[1];
                uint32_t x1 = curOpa.pars[2];
                uint32_t y1 = curOpa.pars[3];
                uint8_t c = static_cast<uint8_t>(curOpa.pars[4]);
                TaskHandle_t waiter = reinterpret_cast<TaskHandle_t>(curOpa.pars[5]);

                if (x1 >= x0 && y1 >= y0) {
                    innerDispHLine(x0, x1, y0, c);
                    innerDispHLine(x0, x1, y1, c);
                    innerDispVLine(y0, y1, x0, c);
                    innerDispVLine(y0, y1, x1, c);
                }
                if (waiter != nullptr) {
                    xTaskNotifyGiveIndexed(waiter, FREERTOS_NOTIFY_IDX_DISPLAY);
                }
            } break;

            case DISPOPA_FILL_BOX: {
                uint32_t x0 = curOpa.pars[0];
                uint32_t y0 = curOpa.pars[1];
                uint32_t x1 = curOpa.pars[2];
                uint32_t y1 = curOpa.pars[3];
                uint8_t c = static_cast<uint8_t>(curOpa.pars[4]);
                TaskHandle_t waiter = reinterpret_cast<TaskHandle_t>(curOpa.pars[5]);

                if (x1 >= x0 && y1 >= y0 && y0 < kDispScreenHeight) {
                    uint32_t y_max = (y1 < kDispScreenHeight) ? y1 : (kDispScreenHeight - 1u);
                    uint32_t x_max = (x1 < kDispScreenWidth) ? x1 : (kDispScreenWidth - 1u);
                    if (x0 <= x_max) {
                        Lcdif::fillArea(x0, y0, x_max, y_max, c);
                    }
                }
                if (waiter != nullptr) {
                    xTaskNotifyGiveIndexed(waiter, FREERTOS_NOTIFY_IDX_DISPLAY);
                }
            } break;

            case DISPOPA_SET_INDICATE:
                break;

            case DISPOPA_SET_CONTRAST:
                Lcdif::setContrast(static_cast<uint8_t>(curOpa.pars[0]));
                break;

            case DISPOPA_SET_SLEEP: {
                TaskHandle_t waiter = reinterpret_cast<TaskHandle_t>(curOpa.pars[1]);
                reconcileSleep();
                if (waiter != nullptr) {
                    xTaskNotifyGiveIndexed(waiter, FREERTOS_NOTIFY_IDX_DISPLAY);
                }
            } break;

            case DISPOPA_POWER_OFF:
                reconcileSleep();
                break;

            case DISPOPA_READ_VRAM: {
                uint32_t x_start = curOpa.pars[0];
                uint32_t y_start = curOpa.pars[1];
                uint32_t x_end = curOpa.pars[2];
                uint32_t y_end = curOpa.pars[3];
                uint8_t *buf = reinterpret_cast<uint8_t *>(curOpa.pars[4]);
                volatile bool *fin = reinterpret_cast<volatile bool *>(curOpa.pars[5]);

                if (buf != nullptr && x_end >= x_start && y_end >= y_start) {
                    Lcdif::readBackVRAM(x_start, y_start, x_end, y_end, buf);
                }
                if (fin != nullptr) {
                    *fin = true;
                }
            } break;

            default:
                break;
            }
        }
    }
}

void Display::init() {
    opaQueue = xQueueCreate(8, sizeof(DisplayOpaQueue_t));
    Lcdif::deviceInit();
}
