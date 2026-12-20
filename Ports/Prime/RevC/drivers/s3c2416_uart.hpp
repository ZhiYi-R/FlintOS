/**
 * @file Ports/Prime/RevC/drivers/s3c2416_uart.hpp
 * @brief Polled UART0 debug console driver for S3C2416.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace flint::prime_revc::uart {

void init(uint32_t baud = 115200U);
void putc(char c);
void puts(const char *s);
void write(const char *buf, size_t len);

}  // namespace flint::prime_revc::uart
