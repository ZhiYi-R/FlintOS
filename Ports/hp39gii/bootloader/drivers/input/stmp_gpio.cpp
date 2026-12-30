/**
 * @file Ports/hp39gii/bootloader/drivers/input/stmp_gpio.cpp
 * @brief GPIO keyboard-matrix driver implementation.
 */

#include "stmp_gpio.hpp"
#include "stmp_board.hpp"

#include "reg_model.hpp"

#include "debug.h"

namespace {
constexpr uint32_t kColBank1Mask =
    (1u << 22) | (1u << 23) | (1u << 25) | (1u << 26) | (1u << 27);
// STMP3770 PINCTRL_PULL1 supports pull-ups on BANK1 pins 22, 25, 26, 27 (pin 23 has no bit).
constexpr uint32_t kColPull1Mask =
    reg::PINCTRL_PULL1_::BANK1_PIN22::mask |
    reg::PINCTRL_PULL1_::BANK1_PIN25::mask |
    reg::PINCTRL_PULL1_::BANK1_PIN26::mask |
    reg::PINCTRL_PULL1_::BANK1_PIN27::mask;
constexpr uint32_t kRowBank0Mask = (1u << 20);
constexpr uint32_t kRowBank1Mask = (1u << 24);
constexpr uint32_t kRowBank2Mask =
    (1u << 14) | (1u << 8) | (1u << 7) | (1u << 6) |
    (1u << 5) | (1u << 4) | (1u << 3) | (1u << 2);
constexpr uint32_t kKeyOnBank0Mask = (1u << 14);
} // namespace

void Keyboard::releaseAllRowLines() {
    // Keep all unselected keypad row lines Hi-Z (input) to prevent push-pull shorts.
    reg::PINCTRL_DOE0::clr(kRowBank0Mask);
    reg::PINCTRL_DOE1::clr(kRowBank1Mask);
    reg::PINCTRL_DOE2::clr(kRowBank2Mask);
}

void Keyboard::prechargeColLines() {
    // All row lines MUST be Hi-Z before pulsing columns HIGH.
    // Actively pre-charging columns eliminates slow RC recovery and same-column ghosting
    // (including BANK1_PIN23 which lacks an internal STMP3770 pull-up).
    reg::PINCTRL_DOUT1::set(kColBank1Mask);
    reg::PINCTRL_DOE1::set(kColBank1Mask);
    portDelayus(2);
    reg::PINCTRL_DOE1::clr(kColBank1Mask);
}

void Keyboard::gpioInit() {
    reg::PINCTRL_CTRL::clr(reg::PINCTRL_CTRL_::CLKGATE::mask);

    reg::PINCTRL_MUXSEL3::clr(reg::PINCTRL_MUXSEL3_::BANK1_PIN22::mask |
                              reg::PINCTRL_MUXSEL3_::BANK1_PIN23::mask |
                              reg::PINCTRL_MUXSEL3_::BANK1_PIN24::mask |
                              reg::PINCTRL_MUXSEL3_::BANK1_PIN25::mask |
                              reg::PINCTRL_MUXSEL3_::BANK1_PIN26::mask |
                              reg::PINCTRL_MUXSEL3_::BANK1_PIN27::mask);
    reg::PINCTRL_MUXSEL3::set(reg::PINCTRL_MUXSEL3_::BANK1_PIN22::val(3) |
                              reg::PINCTRL_MUXSEL3_::BANK1_PIN23::val(3) |
                              reg::PINCTRL_MUXSEL3_::BANK1_PIN24::val(3) |
                              reg::PINCTRL_MUXSEL3_::BANK1_PIN25::val(3) |
                              reg::PINCTRL_MUXSEL3_::BANK1_PIN26::val(3) |
                              reg::PINCTRL_MUXSEL3_::BANK1_PIN27::val(3));

    reg::PINCTRL_MUXSEL4::clr(reg::PINCTRL_MUXSEL4_::BANK2_PIN02::mask |
                              reg::PINCTRL_MUXSEL4_::BANK2_PIN03::mask |
                              reg::PINCTRL_MUXSEL4_::BANK2_PIN04::mask |
                              reg::PINCTRL_MUXSEL4_::BANK2_PIN05::mask |
                              reg::PINCTRL_MUXSEL4_::BANK2_PIN06::mask |
                              reg::PINCTRL_MUXSEL4_::BANK2_PIN07::mask |
                              reg::PINCTRL_MUXSEL4_::BANK2_PIN08::mask |
                              reg::PINCTRL_MUXSEL4_::BANK2_PIN14::mask);
    reg::PINCTRL_MUXSEL4::set(reg::PINCTRL_MUXSEL4_::BANK2_PIN02::val(3) |
                              reg::PINCTRL_MUXSEL4_::BANK2_PIN03::val(3) |
                              reg::PINCTRL_MUXSEL4_::BANK2_PIN04::val(3) |
                              reg::PINCTRL_MUXSEL4_::BANK2_PIN05::val(3) |
                              reg::PINCTRL_MUXSEL4_::BANK2_PIN06::val(3) |
                              reg::PINCTRL_MUXSEL4_::BANK2_PIN07::val(3) |
                              reg::PINCTRL_MUXSEL4_::BANK2_PIN08::val(3) |
                              reg::PINCTRL_MUXSEL4_::BANK2_PIN14::val(3));

    reg::PINCTRL_MUXSEL0::clr(reg::PINCTRL_MUXSEL0_::BANK0_PIN14::mask);
    reg::PINCTRL_MUXSEL0::set(reg::PINCTRL_MUXSEL0_::BANK0_PIN14::val(3));

    reg::PINCTRL_MUXSEL1::clr(reg::PINCTRL_MUXSEL1_::BANK0_PIN20::mask);
    reg::PINCTRL_MUXSEL1::set(reg::PINCTRL_MUXSEL1_::BANK0_PIN20::val(3));

    // Column pins: inputs with internal pull-ups enabled where supported.
    reg::PINCTRL_DOE1::clr(kColBank1Mask);
    reg::PINCTRL_DOUT1::set(kColBank1Mask);
    reg::PINCTRL_PULL1::set(kColPull1Mask);

    // Row pins: idle Hi-Z inputs with DOUT pre-cleared to 0 (open-drain active-low scan).
    releaseAllRowLines();
    reg::PINCTRL_DOUT0::clr(kRowBank0Mask);
    reg::PINCTRL_DOUT1::clr(kRowBank1Mask);
    reg::PINCTRL_DOUT2::clr(kRowBank2Mask);

    // Key ON: Bank 0 Pin 14 input.
    reg::PINCTRL_DOE0::clr(kKeyOnBank0Mask);
    reg::PINCTRL_DOUT0::set(kKeyOnBank0Mask);

    prechargeColLines();
}

void Keyboard::setRowLine(int row_line) {
    releaseAllRowLines();
    prechargeColLines();

    // Drive ONLY the selected row LOW (DOUT=0, DOE=1).
    switch (row_line) {
    case 0:
        reg::PINCTRL_DOUT2::clr(1u << 6);
        reg::PINCTRL_DOE2::set(1u << 6);
        break;
    case 1:
        reg::PINCTRL_DOUT2::clr(1u << 5);
        reg::PINCTRL_DOE2::set(1u << 5);
        break;
    case 2:
        reg::PINCTRL_DOUT2::clr(1u << 4);
        reg::PINCTRL_DOE2::set(1u << 4);
        break;
    case 3:
        reg::PINCTRL_DOUT2::clr(1u << 2);
        reg::PINCTRL_DOE2::set(1u << 2);
        break;
    case 4:
        reg::PINCTRL_DOUT2::clr(1u << 3);
        reg::PINCTRL_DOE2::set(1u << 3);
        break;
    case 5:
        reg::PINCTRL_DOUT1::clr(1u << 24);
        reg::PINCTRL_DOE1::set(1u << 24);
        break;
    case 6:
        reg::PINCTRL_DOUT2::clr(1u << 8);
        reg::PINCTRL_DOE2::set(1u << 8);
        break;
    case 7:
        reg::PINCTRL_DOUT2::clr(1u << 7);
        reg::PINCTRL_DOE2::set(1u << 7);
        break;
    case 8:
        reg::PINCTRL_DOUT0::clr(1u << 20);
        reg::PINCTRL_DOE0::set(1u << 20);
        break;
    case 9:
        reg::PINCTRL_DOUT2::clr(1u << 14);
        reg::PINCTRL_DOE2::set(1u << 14);
        break;
    default:
        break;
    }
}

unsigned int Keyboard::readColFromDin1(uint32_t din1, int col_line) {
    switch (col_line) {
    case 0: return (din1 >> 23) & 1u;
    case 1: return (din1 >> 25) & 1u;
    case 2: return (din1 >> 27) & 1u;
    case 3: return (din1 >> 26) & 1u;
    case 4: return (din1 >> 22) & 1u;
    default: return 1u;
    }
}

Keys_t Keyboard::getChangedKey() {
    for (uint32_t y = 0u; y < 10u; y++) {
        for (uint32_t x = 0u; x < kCols; x++) {
            uint8_t cur = key_matrix[x][y];
            if (cur != key_matrix_last[x][y]) {
                key_matrix_last[x][y] = cur;
                return static_cast<Keys_t>((y << 3) + x);
            }
        }
    }

    uint8_t on_cur = key_matrix[0][10];
    if (on_cur != key_matrix_last[0][10]) {
        key_matrix_last[0][10] = on_cur;
        return static_cast<Keys_t>((10u << 3) + 0u);
    }

    return static_cast<Keys_t>(255);
}

bool Keyboard::isKeyDown(Keys_t key) {
    uint32_t k = static_cast<uint32_t>(key);
    uint32_t col = k % 8u;
    uint32_t row = k >> 3;
    if (col >= kCols || row >= kRows) {
        return false;
    }
    return key_matrix[col][row] != 0u;
}

bool Keyboard::isOnKeyPressed() {
    return ((reg::PINCTRL_DIN0::rd() >> 14u) & 1u) != 0u;
}

bool Keyboard::isAnyKeyDown() {
    for (uint32_t y = 0u; y < 10u; y++) {
        for (uint32_t x = 0u; x < kCols; x++) {
            if (key_matrix[x][y] != 0u) {
                return true;
            }
        }
    }
    return key_matrix[0][10] != 0u;
}

void Keyboard::scan() {
    // Fast-idle check: drive all 10 row lines LOW simultaneously and test if any column
    // pulls LOW. Skips 9/10 row scans when idle (~27 us vs ~270 us).
    releaseAllRowLines();
    prechargeColLines();
    reg::PINCTRL_DOE0::set(kRowBank0Mask);
    reg::PINCTRL_DOE1::set(kRowBank1Mask);
    reg::PINCTRL_DOE2::set(kRowBank2Mask);
    portDelayus(25);
    uint32_t idle_din1 = reg::PINCTRL_DIN1::rd();

    if ((idle_din1 & kColBank1Mask) == kColBank1Mask) {
        for (int x = 0; x < 5; x++) {
            for (int y = 0; y < 10; y++) {
                key_matrix[x][y] = 0u;
            }
        }
    } else {
        for (int y = 0; y < 10; y++) {
            setRowLine(y);
            portDelayus(25);
            uint32_t din1 = reg::PINCTRL_DIN1::rd();
            for (int x = 0; x < 5; x++) {
                uint8_t pressed = static_cast<uint8_t>(!readColFromDin1(din1, x));
                key_matrix[x][y] = pressed;
            }
        }
    }

    releaseAllRowLines();
    prechargeColLines();

    uint8_t on_pressed = static_cast<uint8_t>((reg::PINCTRL_DIN0::B().DIN >> 14) & 1u);
    key_matrix[0][10] = on_pressed;
}
