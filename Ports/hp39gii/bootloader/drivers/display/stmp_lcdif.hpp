/**
 * @file Ports/hp39gii/bootloader/drivers/display/stmp_lcdif.hpp
 * @brief STMP3770 LCDIF display controller driver.
 */
#pragma once

#include <stdint.h>

extern "C" void portDISP_ISR();

class Lcdif {
public:
    static void interfaceInit();
    static void setIndicate(int indicateBit, int batteryBit);
    static void readBackVRAM(uint32_t x_start, uint32_t y_start, uint32_t x_end, uint32_t y_end, uint8_t *buf);
    static void flushAreaBuf(uint32_t x_start, uint32_t y_start, uint32_t x_end, uint32_t y_end, uint8_t *buf);
    static void flushAreaBuf4bpp(uint32_t x_start, uint32_t y_start, uint32_t x_end, uint32_t y_end, const uint8_t *fb4bpp);
    static void fillArea(uint32_t x_start, uint32_t y_start, uint32_t x_end, uint32_t y_end, uint8_t color);
    static void deviceInit();
    static void clean();
    static void setContrast(uint8_t contrast);
    static void setSleep(bool sleep);
    static bool isSleeping();
    // LCD error accounting: bumped by the ISR, stall recovery, and frame
    // validation so callers can tell a clean flush from a recovered hang.
    static uint32_t errorCount() { return errCnt; }
    static void noteError() { errCnt = errCnt + 1u; }

private:
    static inline uint64_t LCDIFFreq = 0;
    static inline volatile bool opaFinish = false;
    static inline volatile uint32_t errCnt = 0;
    static inline volatile bool sleeping = false;
    static inline int save_bat = 0;
    static inline int save_ind_bit = 0;

    [[gnu::always_inline]] static void DMAChainsInit();
    [[gnu::always_inline]] static void SetTiming();

    friend void ::portDISP_ISR();
};
