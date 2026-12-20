/**
 * @file Ports/Prime/RevC/drivers/s3c2416_rtc.cpp
 * @brief S3C2416 BCD RTC read/write driver.
 */
#include "s3c2416_rtc.hpp"
#include "s3c2416_regs.hpp"

namespace flint::prime_revc::rtc {

namespace {
inline uint32_t bcd_to_bin(uint32_t b) noexcept {
    return ((b >> 4) & 0x0FU) * 10U + (b & 0x0FU);
}
inline uint32_t bin_to_bcd(uint32_t v) noexcept {
    return ((v / 10U) << 4) | (v % 10U);
}
}  // namespace

void init() {
    regs::RTCCON = 0x10UL;  // enable CLKSEL while keeping RTCEN (write enable) cleared
}

uint32_t get_sec() {
    uint32_t s1 = 0, s2 = 0, m = 0, h = 0;
    do {
        s1 = bcd_to_bin(regs::BCDSEC & 0x7FU);
        m  = bcd_to_bin(regs::BCDMIN & 0x7FU);
        h  = bcd_to_bin(regs::BCDHOUR & 0x3FU);
        s2 = bcd_to_bin(regs::BCDSEC & 0x7FU);
    } while (s1 == 59U && s2 == 0U);
    return h * 3600U + m * 60U + s2;
}

void set_sec(uint32_t sec) {
    const uint32_t day_sec = sec % 86400U;
    regs::RTCCON |= 0x01UL;
    regs::BCDHOUR = bin_to_bcd(day_sec / 3600U);
    regs::BCDMIN  = bin_to_bcd((day_sec / 60U) % 60U);
    regs::BCDSEC  = bin_to_bcd(day_sec % 60U);
    regs::RTCCON &= ~0x01UL;
}

uint32_t get_fattime() {
    uint32_t yr = 2000U + bcd_to_bin(regs::BCDYEAR & 0xFFU);
    uint32_t mo = bcd_to_bin(regs::BCDMON & 0x1FU);
    uint32_t da = bcd_to_bin(regs::BCDDATE & 0x3FU);
    uint32_t hr = bcd_to_bin(regs::BCDHOUR & 0x3FU);
    uint32_t mi = bcd_to_bin(regs::BCDMIN & 0x7FU);
    uint32_t se = bcd_to_bin(regs::BCDSEC & 0x7FU);
    if (yr < 1980U) yr = 2026U;
    if (mo < 1U || mo > 12U) mo = 1U;
    if (da < 1U || da > 31U) da = 1U;
    return ((yr - 1980U) << 25) | (mo << 21) | (da << 16) |
           (hr << 11) | (mi << 5) | (se >> 1);
}

}  // namespace flint::prime_revc::rtc
