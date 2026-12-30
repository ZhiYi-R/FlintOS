/**
 * @file Ports/hp39gii/bootloader/drivers/input/stmp_gpio.hpp
 * @brief GPIO keyboard-matrix driver.
 */
#pragma once

#include "keyboard_up.h"   // Keys_t

class Keyboard {
public:
    static void gpioInit();
    static void scan();
    static bool isKeyDown(Keys_t key);
    static bool isOnKeyPressed();
    static bool isAnyKeyDown();
    static Keys_t getChangedKey();

private:
    static constexpr uint32_t kCols = 5u;
    static constexpr uint32_t kRows = 11u;

    static inline volatile uint8_t key_matrix[kCols][kRows] = {};
    static inline uint8_t key_matrix_last[kCols][kRows] = {};

    static void releaseAllRowLines();
    static void prechargeColLines();
    static void setRowLine(int row_line);
    static unsigned int readColFromDin1(uint32_t din1, int col_line);
};
