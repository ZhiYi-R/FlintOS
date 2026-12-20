/**
 * @file Ports/hp39gii/bootloader/drivers/stmp_uartdbg.hpp
 * @brief Debug UART driver.
 */
#pragma once

#ifdef __cplusplus

class Uart {
public:
    static void init();
    static void putc(unsigned char c);

private:
    static bool busy();
};

extern "C" {
#endif

void uart_putc(unsigned char c);

#ifdef __cplusplus
}
#endif
