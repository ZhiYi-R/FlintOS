/**
 * @file Ports/Prime/RevC/drivers/s3c2416_touch.cpp
 * @brief S3C2416 I2C0 touch driver auto-probing NT11002 (0x01) and Goodix GT9137 (0x5D).
 */
#include "s3c2416_touch.hpp"
#include "s3c2416_board.hpp"
#include "s3c2416_irq.hpp"
#include "s3c2416_regs.hpp"

namespace flint::prime_revc::touch {

namespace {

enum class Chip : uint8_t { None = 0, Nt11002, Gt9137 };

Chip s_chip = Chip::None;
uint8_t s_addr = 0U;
uint32_t s_scale_x = 1024U;
uint32_t s_scale_y = 1024U;
bool s_prev_down = false;
volatile bool s_irq_pending = false;
int16_t s_last_x = 0;
int16_t s_last_y = 0;

void eint2_isr() {
    s_irq_pending = true;
}

constexpr uint32_t kFifoSize = 32U;
flint::pal::TouchEvent s_fifo[kFifoSize]{};
uint32_t s_head = 0U;
uint32_t s_tail = 0U;

void push(flint::pal::TouchKind kind, int x, int y, uint8_t id = 0U) {
    if (x < 0) x = 0;
    if (x > 319) x = 319;
    if (y < 0) y = 0;
    if (y > 239) y = 239;
    const uint32_t next = (s_head + 1U) % kFifoSize;
    if (next == s_tail) return;
    s_fifo[s_head] = {kind, static_cast<int16_t>(x), static_cast<int16_t>(y), id};
    s_head = next;
}

bool i2c_wait_int() {
    uint32_t guard = 20000U;
    while ((regs::IICCON0 & 0x10U) == 0U && --guard > 0U) {}
    if (guard == 0U) {
        // Recover stuck I2C0 bus by forcing STOP and resetting controller status.
        regs::IICSTAT0 = 0x10UL;
        regs::IICCON0 = 0xA7UL;
        return false;
    }
    return true;
}

bool i2c_write_read(uint8_t addr, uint8_t *buf, int wlen, int rlen) {
    if (wlen > 0) {
        regs::IICSTAT0 = 0xD0U;
        regs::IICCON0 |= 0x80U;
        regs::IICDS0 = static_cast<uint32_t>(addr) << 1;
        regs::IICCON0 &= ~0x10U;
        regs::IICSTAT0 = 0xF0U;
        if (!i2c_wait_int()) return false;
        for (int i = 0; i < wlen; ++i) {
            regs::IICDS0 = buf[i];
            regs::IICCON0 &= ~0x10U;
            if (!i2c_wait_int()) return false;
        }
        regs::IICSTAT0 = 0xD0U;
        regs::IICCON0 &= ~0x10U;
        for (uint32_t g = 0; (regs::IICSTAT0 & 0x20U) && g < 10000U; ++g) {}
    }
    if (rlen > 0) {
        regs::IICCON0 |= 0x80U;
        regs::IICSTAT0 = 0x90U;
        regs::IICDS0 = static_cast<uint32_t>(addr) << 1;
        regs::IICCON0 &= ~0x10U;
        regs::IICSTAT0 = 0xB0U;
        if (!i2c_wait_int()) return false;
        regs::IICCON0 &= ~0x10U;
        if (!i2c_wait_int()) return false;
        for (int i = 0; i < rlen; ++i) {
            buf[i] = static_cast<uint8_t>(regs::IICDS0);
            if (i + 1 == rlen) regs::IICCON0 &= ~0x80U;
            regs::IICCON0 &= ~0x10U;
            if (!i2c_wait_int()) return false;
        }
        regs::IICSTAT0 &= ~0x20U;
        regs::IICCON0 &= ~0x10U;
        for (uint32_t g = 0; (regs::IICSTAT0 & 0x20U) && g < 10000U; ++g) {}
    }
    return true;
}

bool probe_nt11002() {
    // Power cycle via GPF0.
    regs::GPFDAT |= 0x01UL;
    board::delay_us(5000);
    regs::GPFDAT &= ~0x01UL;
    board::delay_us(2500);
    regs::GPFDAT |= 0x01UL;
    board::delay_us(24000);

    uint8_t buf[15]{};
    buf[0] = 0x78U;
    if (!i2c_write_read(0x01U, buf, 1, 15)) return false;
    uint32_t w = (static_cast<uint32_t>(buf[4]) << 8) | buf[5];
    uint32_t h = (static_cast<uint32_t>(buf[6]) << 8) | buf[7];
    if (w == 0U || h == 0U || w == h) {
        // Stock HP Prime G1 / Emu_G1_Linux replies [version, ~version] with 448x320 report range.
        if (buf[0] != 0U && buf[0] != 0xFFU &&
            static_cast<uint8_t>(buf[0] + buf[1]) == 0xFFU) {
            w = 448U;
            h = 320U;
        } else {
            return false;
        }
    }
    s_chip = Chip::Nt11002;
    s_addr = 0x01U;
    s_scale_x = (320U * 1024U) / w;
    s_scale_y = (240U * 1024U) / h;
    return true;
}

bool probe_gt9137() {
    // Hold INT (GPF2) low across power-on to latch address 0x5D.
    regs::GPFDAT &= ~0x01UL;
    regs::GPFCON = (regs::GPFCON & ~0x30UL) | 0x10UL;
    regs::GPFDAT &= ~0x04UL;
    regs::GPFDAT |= 0x01UL;
    board::delay_us(11000);
    board::delay_us(55000);
    regs::GPFCON = (regs::GPFCON & ~0x30UL) | 0x20UL;

    uint8_t buf[11]{};
    buf[0] = 0x81U;
    buf[1] = 0x40U;
    if (!i2c_write_read(0x5DU, buf, 2, 11)) return false;
    const uint32_t w = (static_cast<uint32_t>(buf[7]) << 8) | buf[6];
    const uint32_t h = (static_cast<uint32_t>(buf[9]) << 8) | buf[8];
    if (w == 0U || h == 0U || w == h) return false;
    s_chip = Chip::Gt9137;
    s_addr = 0x5DU;
    s_scale_x = (320U * 1024U) / w;
    s_scale_y = (240U * 1024U) / h;
    return true;
}

}  // namespace

bool init() {
    irq::disable(irq::kIrqEint2);

    // Configure GPE14/15 as I2C0 SCL/SDA, GPF0 as output, GPF2 as EINT2 (falling edge).
    regs::GPECON = (regs::GPECON & ~0xF0000000UL) | 0xA0000000UL;
    regs::GPEUDP &= ~0xF0000000UL;
    regs::GPFCON = (regs::GPFCON & ~0x33UL) | 0x21UL;
    regs::GPFUDP &= ~0x33UL;
    regs::EXTINT0 = (regs::EXTINT0 & ~0x0700UL) | 0x0200UL;

    // PCLK=50 MHz -> IICCLK=PCLK/16=3.125 MHz, Tx=IICCLK/8 ~ 390 kHz.
    regs::IICCON0  = 0xA7UL;
    regs::IICADD0  = 0x10UL;
    regs::IICSTAT0 = 0x10UL;
    regs::IICLC0   = 0x00UL;

    s_chip = Chip::None;
    s_prev_down = false;
    s_irq_pending = false;
    drain();

    if (probe_nt11002() || probe_gt9137()) {
        irq::register_handler(irq::kIrqEint2, eint2_isr);
        irq::clear_pending(irq::kIrqEint2);
        irq::enable(irq::kIrqEint2);
        return true;
    }
    return false;
}

void poll() {
    if (s_chip == Chip::None) return;
    // Latch falling-edge EINT2 pulses so brief taps between 16 ms polls are never missed.
    if (!s_irq_pending && !s_prev_down) return;
    s_irq_pending = false;
    if (s_chip == Chip::Nt11002) {
        uint8_t buf[8]{};
        buf[0] = 0x00U;
        if (!i2c_write_read(s_addr, buf, 1, 7)) return;
        const uint8_t ev = buf[0] & 0x07U;
        const uint8_t tid = (buf[0] >> 3) & 0x1FU;
        if (tid == 0U) return;
        const int x = static_cast<int>((((buf[1] << 4) | (buf[3] >> 4)) * s_scale_x) >> 10);
        const int y = static_cast<int>((((buf[2] << 4) | (buf[3] & 0x0F)) * s_scale_y) >> 10);
        if (ev == 1U) {
            s_prev_down = true;
            push(flint::pal::TouchKind::Down, x, y, 0U);
        } else if (ev == 2U) {
            s_prev_down = true;
            push(flint::pal::TouchKind::Move, x, y, 0U);
        } else if (ev == 3U) {
            s_prev_down = false;
            push(flint::pal::TouchKind::Up, x, y, 0U);
        }
    } else if (s_chip == Chip::Gt9137) {
        uint8_t st[2] = {0x81U, 0x4EU};
        if (!i2c_write_read(s_addr, st, 2, 1)) return;
        if ((st[0] & 0x80U) == 0U) return;
        const uint8_t nf = st[0] & 0x0FU;
        if (nf > 0U) {
            uint8_t pt[8] = {0x81U, 0x4FU};
            if (i2c_write_read(s_addr, pt, 2, 8)) {
                const int raw_x = pt[1] | (static_cast<int>(pt[2]) << 8);
                const int raw_y = pt[3] | (static_cast<int>(pt[4]) << 8);
                const int x = static_cast<int>((static_cast<uint32_t>(raw_x) * s_scale_x) >> 10);
                const int y = static_cast<int>((static_cast<uint32_t>(raw_y) * s_scale_y) >> 10);
                s_last_x = static_cast<int16_t>(x);
                s_last_y = static_cast<int16_t>(y);
                push(s_prev_down ? flint::pal::TouchKind::Move : flint::pal::TouchKind::Down, x, y, 0U);
                s_prev_down = true;
            }
        } else if (s_prev_down) {
            push(flint::pal::TouchKind::Up, s_last_x, s_last_y, 0U);
            s_prev_down = false;
        }
        uint8_t clr[3] = {0x81U, 0x4EU, 0x00U};
        (void)i2c_write_read(s_addr, clr, 3, 0);
    }
}

bool pop_event(flint::pal::TouchEvent &out) {
    if (s_tail == s_head) return false;
    out = s_fifo[s_tail];
    s_tail = (s_tail + 1U) % kFifoSize;
    return true;
}

void drain() {
    s_tail = s_head;
}

}  // namespace flint::prime_revc::touch
