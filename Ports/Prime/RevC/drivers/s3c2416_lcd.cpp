/**
 * @file Ports/Prime/RevC/drivers/s3c2416_lcd.cpp
 * @brief S3C2416 FIMD + ILI9322 3-wire SPI 320x240 RGB565 LCD driver.
 */
#include "s3c2416_lcd.hpp"
#include "s3c2416_board.hpp"
#include "s3c2416_regs.hpp"

namespace flint::prime_revc::lcd {

namespace {

alignas(16) uint16_t s_fb[kWidth * kHeight];
alignas(16) uint32_t s_hw_fb[kWidth * kHeight];
bool s_grayscale = false;

inline uint32_t rgb565_to_xrgb8888(uint16_t p, bool grayscale) noexcept {
    const uint32_t r5 = (p >> 11) & 0x1FU;
    const uint32_t g6 = (p >> 5) & 0x3FU;
    const uint32_t b5 = p & 0x1FU;
    const uint32_t r = (r5 << 3) | (r5 >> 2);
    const uint32_t g = (g6 << 2) | (g6 >> 4);
    const uint32_t b = (b5 << 3) | (b5 >> 2);
    if (grayscale) {
        const uint32_t y = (r * 77U + g * 150U + b * 29U) >> 8;
        return (y << 16) | (y << 8) | y;
    }
    return (r << 16) | (g << 8) | b;
}

inline void spi_clk(bool hi) {
    if (hi) regs::GPHDAT |= (1UL << 6);
    else    regs::GPHDAT &= ~(1UL << 6);
}
inline void spi_cs(bool hi) {
    if (hi) regs::GPHDAT |= (1UL << 5);
    else    regs::GPHDAT &= ~(1UL << 5);
}
inline void spi_data(bool hi) {
    if (hi) regs::GPHDAT |= (1UL << 4);
    else    regs::GPHDAT &= ~(1UL << 4);
}

void spi_write(uint8_t cmd, uint8_t data) {
    spi_clk(true);
    board::delay_us(20);
    spi_cs(false);
    spi_clk(false);
    board::delay_us(20);

    spi_data(false);  // start bit
    board::delay_us(20);
    spi_clk(true);
    board::delay_us(20);

    for (int i = 6; i >= 0; --i) {
        spi_clk(false);
        spi_data((cmd & (1U << i)) != 0U);
        board::delay_us(20);
        spi_clk(true);
        board::delay_us(20);
    }
    for (int i = 7; i >= 0; --i) {
        spi_clk(false);
        spi_data((data & (1U << i)) != 0U);
        board::delay_us(20);
        spi_clk(true);
        board::delay_us(20);
    }
    spi_cs(true);
    board::delay_us(20);
}

void ili9322_init() {
    // Configure LCD RGB pins on GPC and GPD8..15, SPI on GPH4..6.
    regs::GPCCON = (regs::GPCCON & 0xFC00UL) | 0xAAAA02AAUL;
    regs::GPCUDP &= 0xFC00UL;
    regs::GPDCON = (regs::GPDCON & 0x0000FFFFUL) | 0xAAAA0000UL;
    regs::GPDUDP &= 0x0000FFFFUL;
    regs::GPHCON = (regs::GPHCON & ~0x3F00UL) | 0x1500UL;
    regs::GPHUDP &= ~0x3F00UL;

    // GPB1 = backlight, GPB9 = LCD VCC, GPF4 = LCD nRESET.
    regs::GPBCON = (regs::GPBCON & ~0x000C030CUL) | 0x00040004UL;
    regs::GPBUDP = (regs::GPBUDP & ~0x000C030CUL) | 0x00000400UL;
    regs::GPFCON = (regs::GPFCON & ~0x00000300UL) | 0x00000100UL;
    regs::GPFUDP &= ~0x00000300UL;

    regs::GPBDAT &= ~(1UL << 9);
    regs::GPFDAT &= ~(1UL << 4);
    spi_data(true);
    spi_clk(true);
    spi_cs(true);

    regs::GPBDAT |= (1UL << 9);  // power on panel
    board::delay_us(200);
    regs::GPFDAT |= (1UL << 4);  // release reset
    board::delay_us(20000);

    spi_write(0x04, 0x00);  // global reset
    board::delay_us(10000);
    spi_write(0x30, 0x04);  // power on control
    spi_write(0x07, 0xEF);  // exit standby
    spi_write(0x09, 0x7F);  // back porch alignment correction

    // VCOM & gamma tuning
    spi_write(0x01, 0x14);
    spi_write(0x02, 0x34);
    spi_write(0x10, 0xA7);
    spi_write(0x11, 0x55);
    spi_write(0x12, 0x71);
    spi_write(0x13, 0x71);
    spi_write(0x14, 0x73);
    spi_write(0x15, 0x55);
    spi_write(0x16, 0x18);
    spi_write(0x17, 0x62);
}

uint32_t compute_clkval() {
    const uint32_t hclk = board::hclk_hz();
    // S3C2416 FIMD: VCLK = HCLK / (CLKVAL_F + 1).
    // ILI9322 8-bit Serial RGB max DCLK is 24.54 MHz; ceiling-divide against
    // 24.0 MHz so VCLK never exceeds the panel limit (at HCLK=100 MHz: div=5,
    // CLKVAL_F=4 -> VCLK=20.0 MHz, ~48.9 Hz).
    constexpr uint32_t kMaxSafeVclkHz = 24000000U;
    uint32_t div = (hclk + kMaxSafeVclkHz - 1U) / kMaxSafeVclkHz;
    if (div < 2U) div = 2U;
    uint32_t clkval = div - 1U;
    if (clkval > 0x3FU) clkval = 0x3FU;
    return clkval;
}

}  // namespace

void init() {
    for (uint32_t i = 0; i < kWidth * kHeight; ++i) {
        s_fb[i] = 0xF7BDU;
        s_hw_fb[i] = 0x00F7F7EFUL;
    }
    board::dcache_clean_invalidate_all();

    ili9322_init();

    // Disable output while reconfiguring timing.
    regs::VIDCON0 &= ~0x03UL;

    const uint32_t clkdiv = compute_clkval();

    regs::VIDCON0  = 0x5030UL | (clkdiv << 6);
    regs::VIDCON1  = 0x80UL;
    regs::VIDTCON0 = 0x110300UL;
    regs::VIDTCON1 = 0x4F7700UL;
    regs::VIDTCON2 = 0x07793FUL;  // 320x240

    regs::VIDOSD0A = 0x00000000UL;
    regs::VIDOSD0B = (kWidth << 11) | kHeight;
    regs::VIDOSD1A = 0x00000000UL;
    regs::VIDOSD1B = regs::VIDOSD0B;
    regs::VIDOSD1C = 0x00000000UL;
    regs::WIN0MAP  = 0x00000000UL;
    regs::WIN1MAP  = 0x00000000UL;
    regs::WINCON1  = 0x00000000UL;

    const uintptr_t fb_addr = reinterpret_cast<uintptr_t>(s_hw_fb);
    const uint32_t fb_bytes = kWidth * kHeight * 4U;
    regs::VIDW00ADD0B0 = fb_addr;
    regs::VIDW00ADD1B0 = (fb_addr & 0x00FFFFFFUL) + fb_bytes;
    regs::VIDW00ADD2B0 = kWidth * 4U;
    regs::VIDW00ADD0B1 = fb_addr;
    regs::VIDW00ADD1B1 = (fb_addr & 0x00FFFFFFUL) + fb_bytes;
    regs::VIDW00ADD2B1 = regs::VIDW00ADD2B0;

    // 24bpp unpacked 0x00RRGGBB (BPPMODE=0x0B), 4-word burst, HAWSWP=0, WSWP=0, window 0 enabled.
    // Matches stock HP Prime OS, hpprimev2_linux_loader, and Emu_G1_Linux.
    regs::WINCON0 = 0x00000401UL | (0x0BUL << 2);
    regs::VIDCON0 |= 0x03UL;

    set_backlight(true);
}

void set_backlight(bool on) {
    set_brightness(on ? 100U : 0U);
}

void set_brightness(uint8_t pct) {
    if (pct > 100U) pct = 100U;
#ifdef FLINT_PRIME_BL_GPIO_ONLY
    regs::TCON &= ~(0x0FUL << 8);
    regs::GPBCON = (regs::GPBCON & ~0x0CUL) | 0x04UL;
    if (pct == 0U) regs::GPBDAT &= ~(1UL << 1);
    else           regs::GPBDAT |= (1UL << 1);
#else
    if (pct == 0U || pct == 100U) {
        // Stop Timer 1 PWM and drive GPB1 directly as GPIO output.
        regs::TCON &= ~(0x0FUL << 8);
        regs::GPBCON = (regs::GPBCON & ~0x0CUL) | 0x04UL;
        if (pct == 0U) regs::GPBDAT &= ~(1UL << 1);
        else           regs::GPBDAT |= (1UL << 1);
        return;
    }
    // Timer 1 PWM on GPB1 (TOUT1): base clock is 100 kHz -> 1 kHz PWM with TCNTB1=100.
    // Non-inverted output keeps TOUT1 HIGH duty = TCMPB1 / TCNTB1 = pct%.
    regs::TCON &= ~(0x0FUL << 8);
    regs::TCNTB1 = 100UL;
    regs::TCMPB1 = pct;
    regs::TCON |= (1UL << 9);                     // manual update
    regs::TCON = (regs::TCON & ~(0x0FUL << 8)) | (1UL << 8) | (1UL << 11);  // start, auto-reload
    regs::GPBCON = (regs::GPBCON & ~0x0CUL) | 0x08UL;  // GPB1 -> TOUT1
#endif
}

void recompute_clock() {
    const uint32_t clkdiv = compute_clkval();
    regs::VIDCON0 = 0x5030UL | (clkdiv << 6);
}

void set_grayscale(bool enabled) {
    if (enabled == s_grayscale) return;
    s_grayscale = enabled;
    flush_rect(0U, 0U, kWidth - 1U, kHeight - 1U);
}

uint16_t *framebuffer() {
    return s_fb;
}

void flush_rect(uint32_t, uint32_t y0, uint32_t, uint32_t y1) {
    if (y0 >= kHeight) return;
    if (y1 >= kHeight) y1 = kHeight - 1U;
    if (y0 > y1) return;
    const uint32_t start_px = y0 * kWidth;
    const uint32_t end_px = (y1 + 1U) * kWidth;
    const bool gray = s_grayscale;
    for (uint32_t i = start_px; i < end_px; ++i) {
        s_hw_fb[i] = rgb565_to_xrgb8888(s_fb[i], gray);
    }
    // Clean only the dirty horizontal rows so FIMD sees fresh 0x00RRGGBB pixels without stalling D-cache.
    const size_t bytes = static_cast<size_t>(y1 - y0 + 1U) * kWidth * sizeof(uint32_t);
    board::dcache_clean_range(&s_hw_fb[start_px], bytes);
}

}  // namespace flint::prime_revc::lcd
