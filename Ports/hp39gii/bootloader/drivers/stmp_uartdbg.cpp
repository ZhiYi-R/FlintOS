/**
 * @file Ports/hp39gii/bootloader/drivers/stmp_uartdbg.cpp
 * @brief Debug UART driver implementation.
 */

#include "stmp_uartdbg.hpp"

#include "reg_model.hpp"


inline bool Uart::busy()
{
    return reg::UARTDBGFR::B().BUSY;
}

inline void Uart::putc(unsigned char c)
{
    while (busy());
    reg::UARTDBGDR::B().DATA = c;
}

void Uart::init()
{
}

// C entry point referenced from stub.cpp.
extern "C" void uart_putc(unsigned char c)
{
    Uart::putc(c);
}
