/**
 * @file Ports/Prime/RevC/drivers/s3c2416_uart.cpp
 * @brief Polled UART0 debug console driver for S3C2416 (GPH0 TXD0, GPH1 RXD0).
 */
#include "s3c2416_uart.hpp"
#include "s3c2416_board.hpp"
#include "s3c2416_regs.hpp"

namespace flint::prime_revc::uart {

namespace {
constexpr uint16_t kDivSlotLut[16] = {
    0x0000, 0x0080, 0x0808, 0x0888,
    0x2222, 0x4924, 0x4A52, 0x54AA,
    0x5555, 0xD555, 0xD5D5, 0xDDD5,
    0xDDDD, 0xDFDD, 0xDFDF, 0xFFDF,
};
}  // namespace

void init(uint32_t baud) {
    if (baud == 0U) baud = 115200U;
    regs::GPHCON = (regs::GPHCON & ~0x0FU) | 0x0AU;  // GPH0/1 -> TXD0/RXD0
    regs::UFCON0 = 0x07U;  // enable & reset FIFOs
    regs::UMCON0 = 0x00U;  // no flow control
    regs::ULCON0 = 0x03U;  // 8N1
    regs::UCON0  = 0x05U;  // polling RX/TX

    const uint32_t pclk = board::pclk_hz();
    const uint32_t scaled = (pclk >= baud * 16U) ? (pclk / baud - 16U) : 0U;
    regs::UBRDIV0   = scaled / 16U;
    regs::UDIVSLOT0 = kDivSlotLut[scaled & 0x0FU];
}

void putc(char c) {
    if (c == '\n') {
        while ((regs::UTRSTAT0 & 0x02U) == 0U) {}
        regs::UTXH0 = '\r';
    }
    while ((regs::UTRSTAT0 & 0x02U) == 0U) {}
    regs::UTXH0 = static_cast<uint8_t>(c);
}

void puts(const char *s) {
    if (!s) return;
    while (*s) putc(*s++);
}

void write(const char *buf, size_t len) {
    if (!buf) return;
    for (size_t i = 0; i < len; ++i) putc(buf[i]);
}

}  // namespace flint::prime_revc::uart
