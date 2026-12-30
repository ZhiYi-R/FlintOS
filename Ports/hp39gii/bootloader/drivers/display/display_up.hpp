/**
 * @file Ports/hp39gii/bootloader/drivers/display/display_up.hpp
 * @brief Display graphics and operation-queue service over Lcdif.
 */
#pragma once

#include "FreeRTOS.h"
#include "queue.h"

#include <stdint.h>

class Display {
public:
    // ---- operation-queue producers (enqueue onto the display task) ----------
    static void clean();
    static void readArea(uint32_t x_start, uint32_t y_start, uint32_t x_end, uint32_t y_end, uint8_t *buf, bool *fin);
    static void flushArea(uint32_t x_start, uint32_t y_start, uint32_t x_end, uint32_t y_end, uint8_t *buf, bool block);
    static void flushArea4bpp(uint32_t x_start, uint32_t y_start, uint32_t x_end, uint32_t y_end, const uint8_t *fb4bpp, bool block);
    static void setContrast(uint8_t contrast);
    static void setSleep(bool sleep, bool block = true);
    static void powerOff();
    static void cancelPowerOff();
    static bool isSleeping();
    static void putChar(uint32_t x, uint32_t y, char c, uint8_t fg, uint8_t bg, uint8_t fontSize);
    static bool putStr(uint32_t x, uint32_t y, const char *s, uint8_t fg, uint8_t bg, uint8_t fontSize);
    static void box(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, uint8_t c);
    static void boxBlock(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, uint8_t c);
    static void hLine(uint32_t x0, uint32_t x1, uint32_t y, uint8_t c);
    static void vLine(uint32_t y0, uint32_t y1, uint32_t x, uint8_t c);
    static void fillBox(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, uint8_t c);
    static void setIndicate(int Indicate, int batInd);

    static void interfaceInit();
    static void init();
    static void task();

private:
    static void fillBoxBlock(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, uint8_t c);
    static void reconcileSleep();

    static inline QueueHandle_t opaQueue = nullptr;
    static inline volatile bool sleepRequested = false;
    static inline volatile bool panelAsleep = false;
    static inline volatile bool powerOffSleep = false;

    struct IndicatorState {
        volatile uint32_t indicator;
        volatile uint32_t battery;
        uint32_t lastIndicator;
        uint32_t lastBattery;
    };
    static inline IndicatorState ind{};
};
