/**
 * @file Ports/hp39gii/bootloader/drivers/stmp_lradc.hpp
 * @brief STMP3770 LRADC driver.
 */
#pragma once

#include <cstdint>

class Lradc {
public:
    static void init();
    static void enable(bool enable, uint32_t ch);
    static uint32_t convCh(uint32_t ch, uint32_t samples);
    static bool isVbusLow();
};
