/**
 * @file Ports/Prime/RevC/drivers/s3c2416_regs.hpp
 * @brief Memory-mapped register definitions for Samsung S3C2416XH-40 (HP Prime Rev.C).
 */
#pragma once

#include <stdint.h>

namespace flint::prime_revc::regs {

inline volatile uint32_t &reg32(uintptr_t addr) noexcept {
    return *reinterpret_cast<volatile uint32_t *>(addr);
}

inline volatile uint8_t &reg8(uintptr_t addr) noexcept {
    return *reinterpret_cast<volatile uint8_t *>(addr);
}

// Memory layout constants
inline constexpr uintptr_t kDramBase        = 0x30000000UL;
inline constexpr uintptr_t kDramSize        = 0x02000000UL;  // 32 MiB
inline constexpr uintptr_t kVectorTableBase = 0x31FFFF00UL;  // BXCBOOT0 relocated vectors
inline constexpr uintptr_t kVecSwiPtr       = 0x31FFFF08UL;
inline constexpr uintptr_t kVecIrqPtr       = 0x31FFFF18UL;

// SYSCON (0x4C000000)
inline constexpr uintptr_t kSysconBase = 0x4C000000UL;
inline volatile uint32_t &OSCSET    = reg32(kSysconBase + 0x0008UL);
inline volatile uint32_t &MPLLCON   = reg32(kSysconBase + 0x0010UL);
inline volatile uint32_t &EPLLCON   = reg32(kSysconBase + 0x0018UL);
inline volatile uint32_t &EPLLCON_K = reg32(kSysconBase + 0x001CUL);
inline volatile uint32_t &CLKSRC    = reg32(kSysconBase + 0x0020UL);
inline volatile uint32_t &CLKDIV0   = reg32(kSysconBase + 0x0024UL);
inline volatile uint32_t &CLKDIV1   = reg32(kSysconBase + 0x0028UL);
inline volatile uint32_t &HCLKCON   = reg32(kSysconBase + 0x0030UL);
inline volatile uint32_t &PCLKCON   = reg32(kSysconBase + 0x0034UL);
inline volatile uint32_t &SCLKCON   = reg32(kSysconBase + 0x0038UL);
inline volatile uint32_t &PWRMODE   = reg32(kSysconBase + 0x0040UL);
inline volatile uint32_t &SWRST     = reg32(kSysconBase + 0x0044UL);
inline volatile uint32_t &PWRCFG    = reg32(kSysconBase + 0x0060UL);
inline volatile uint32_t &RSTCON    = reg32(kSysconBase + 0x0064UL);
inline volatile uint32_t &RSTSTAT   = reg32(kSysconBase + 0x0068UL);
inline volatile uint32_t &WKUPSTAT  = reg32(kSysconBase + 0x006CUL);
inline volatile uint32_t &INFORM2   = reg32(kSysconBase + 0x0078UL);
inline volatile uint32_t &INFORM3   = reg32(kSysconBase + 0x007CUL);
inline volatile uint32_t &PHYCTRL   = reg32(kSysconBase + 0x0080UL);
inline volatile uint32_t &PHYPWR    = reg32(kSysconBase + 0x0084UL);
inline volatile uint32_t &URSTCON   = reg32(kSysconBase + 0x0088UL);
inline volatile uint32_t &UCLKCON   = reg32(kSysconBase + 0x008CUL);

inline constexpr uint32_t kSwResetKey = 0x533C2450UL;

// NAND controller (0x4E000000) — hardware lock keeps BXCBOOT0 read-only.
inline constexpr uintptr_t kNandBase = 0x4E000000UL;
inline volatile uint32_t &NFCONF     = reg32(kNandBase + 0x0000UL);
inline volatile uint32_t &NFCONT     = reg32(kNandBase + 0x0004UL);
inline volatile uint32_t &NFCMMD     = reg32(kNandBase + 0x0008UL);
inline volatile uint32_t &NFADDR     = reg32(kNandBase + 0x000CUL);
inline volatile uint32_t &NFDATA     = reg32(kNandBase + 0x0010UL);
inline volatile uint8_t  &NFDATA8    = reg8(kNandBase + 0x0010UL);
inline volatile uint32_t &NFMECCD0   = reg32(kNandBase + 0x0014UL);
inline volatile uint32_t &NFMECCD1   = reg32(kNandBase + 0x0018UL);
inline volatile uint32_t &NFSECCD    = reg32(kNandBase + 0x001CUL);
inline volatile uint32_t &NFSBLK     = reg32(kNandBase + 0x0020UL);
inline volatile uint32_t &NFEBLK     = reg32(kNandBase + 0x0024UL);
inline volatile uint32_t &NFSTAT     = reg32(kNandBase + 0x0028UL);
inline volatile uint32_t &NFECCERR0  = reg32(kNandBase + 0x002CUL);
inline volatile uint32_t &NFECCERR1  = reg32(kNandBase + 0x0030UL);
inline volatile uint32_t &NFMECC0    = reg32(kNandBase + 0x0034UL);
inline volatile uint32_t &NFMECC1    = reg32(kNandBase + 0x0038UL);
inline volatile uint32_t &NFSECC     = reg32(kNandBase + 0x003CUL);
inline volatile uint32_t &NFMLCBITPT = reg32(kNandBase + 0x0040UL);
inline volatile uint16_t *const NFECCERR0_16 = reinterpret_cast<volatile uint16_t *>(kNandBase + 0x002CUL);
inline volatile uint8_t  *const NFMLCBITPT_8 = reinterpret_cast<volatile uint8_t *>(kNandBase + 0x0040UL);

// INTC (0x4A000000)
inline constexpr uintptr_t kIntcBase = 0x4A000000UL;
inline volatile uint32_t &SRCPND1    = reg32(kIntcBase + 0x0000UL);
inline volatile uint32_t &INTMOD1    = reg32(kIntcBase + 0x0004UL);
inline volatile uint32_t &INTMSK1    = reg32(kIntcBase + 0x0008UL);
inline volatile uint32_t &INTPND1    = reg32(kIntcBase + 0x0010UL);
inline volatile uint32_t &INTOFFSET1 = reg32(kIntcBase + 0x0014UL);
inline volatile uint32_t &SUBSRCPND  = reg32(kIntcBase + 0x0018UL);
inline volatile uint32_t &INTSUBMSK  = reg32(kIntcBase + 0x001CUL);
inline volatile uint32_t &SRCPND2    = reg32(kIntcBase + 0x0040UL);
inline volatile uint32_t &INTMOD2    = reg32(kIntcBase + 0x0044UL);
inline volatile uint32_t &INTMSK2    = reg32(kIntcBase + 0x0048UL);
inline volatile uint32_t &INTPND2    = reg32(kIntcBase + 0x0050UL);
inline volatile uint32_t &INTOFFSET2 = reg32(kIntcBase + 0x0054UL);

// LCD controller / FIMD (0x4C800000)
inline constexpr uintptr_t kLcdBase = 0x4C800000UL;
inline volatile uint32_t &VIDCON0     = reg32(kLcdBase + 0x0000UL);
inline volatile uint32_t &VIDCON1     = reg32(kLcdBase + 0x0004UL);
inline volatile uint32_t &VIDTCON0    = reg32(kLcdBase + 0x0008UL);
inline volatile uint32_t &VIDTCON1    = reg32(kLcdBase + 0x000CUL);
inline volatile uint32_t &VIDTCON2    = reg32(kLcdBase + 0x0010UL);
inline volatile uint32_t &WINCON0     = reg32(kLcdBase + 0x0014UL);
inline volatile uint32_t &WINCON1     = reg32(kLcdBase + 0x0018UL);
inline volatile uint32_t &VIDOSD0A    = reg32(kLcdBase + 0x0028UL);
inline volatile uint32_t &VIDOSD0B    = reg32(kLcdBase + 0x002CUL);
inline volatile uint32_t &VIDOSD1A    = reg32(kLcdBase + 0x0034UL);
inline volatile uint32_t &VIDOSD1B    = reg32(kLcdBase + 0x0038UL);
inline volatile uint32_t &VIDOSD1C    = reg32(kLcdBase + 0x003CUL);
inline volatile uint32_t &VIDW00ADD0B0 = reg32(kLcdBase + 0x0064UL);
inline volatile uint32_t &VIDW00ADD0B1 = reg32(kLcdBase + 0x0068UL);
inline volatile uint32_t &VIDW00ADD1B0 = reg32(kLcdBase + 0x007CUL);
inline volatile uint32_t &VIDW00ADD1B1 = reg32(kLcdBase + 0x0080UL);
inline volatile uint32_t &VIDW00ADD2B0 = reg32(kLcdBase + 0x0094UL);
inline volatile uint32_t &VIDW00ADD2B1 = reg32(kLcdBase + 0x0098UL);
inline volatile uint32_t &WIN0MAP     = reg32(kLcdBase + 0x00D0UL);
inline volatile uint32_t &WIN1MAP     = reg32(kLcdBase + 0x00D4UL);
inline volatile uint32_t &WPALCON     = reg32(kLcdBase + 0x00E4UL);

// UART0 (0x50000000)
inline constexpr uintptr_t kUart0Base = 0x50000000UL;
inline volatile uint32_t &ULCON0    = reg32(kUart0Base + 0x0000UL);
inline volatile uint32_t &UCON0     = reg32(kUart0Base + 0x0004UL);
inline volatile uint32_t &UFCON0    = reg32(kUart0Base + 0x0008UL);
inline volatile uint32_t &UMCON0    = reg32(kUart0Base + 0x000CUL);
inline volatile uint32_t &UTRSTAT0  = reg32(kUart0Base + 0x0010UL);
inline volatile uint32_t &UERSTAT0  = reg32(kUart0Base + 0x0014UL);
inline volatile uint32_t &UFSTAT0   = reg32(kUart0Base + 0x0018UL);
inline volatile uint8_t  &UTXH0     = reg8(kUart0Base + 0x0020UL);
inline volatile uint8_t  &URXH0     = reg8(kUart0Base + 0x0024UL);
inline volatile uint32_t &UBRDIV0   = reg32(kUart0Base + 0x0028UL);
inline volatile uint32_t &UDIVSLOT0 = reg32(kUart0Base + 0x002CUL);

// PWM Timers (0x51000000)
inline constexpr uintptr_t kPwmBase = 0x51000000UL;
inline volatile uint32_t &TCFG0  = reg32(kPwmBase + 0x0000UL);
inline volatile uint32_t &TCFG1  = reg32(kPwmBase + 0x0004UL);
inline volatile uint32_t &TCON   = reg32(kPwmBase + 0x0008UL);
inline volatile uint32_t &TCNTB0 = reg32(kPwmBase + 0x000CUL);
inline volatile uint32_t &TCMPB0 = reg32(kPwmBase + 0x0010UL);
inline volatile uint32_t &TCNTO0 = reg32(kPwmBase + 0x0014UL);
inline volatile uint32_t &TCNTB1 = reg32(kPwmBase + 0x0018UL);
inline volatile uint32_t &TCMPB1 = reg32(kPwmBase + 0x001CUL);
inline volatile uint32_t &TCNTO1 = reg32(kPwmBase + 0x0020UL);
inline volatile uint32_t &TCNTB4 = reg32(kPwmBase + 0x003CUL);
inline volatile uint32_t &TCNTO4 = reg32(kPwmBase + 0x0040UL);

// Watchdog (0x53000000)
inline constexpr uintptr_t kWdtBase = 0x53000000UL;
inline volatile uint32_t &WTCON = reg32(kWdtBase + 0x0000UL);

// I2C0 (0x54000000)
inline constexpr uintptr_t kI2c0Base = 0x54000000UL;
inline volatile uint32_t &IICCON0  = reg32(kI2c0Base + 0x0000UL);
inline volatile uint32_t &IICSTAT0 = reg32(kI2c0Base + 0x0004UL);
inline volatile uint32_t &IICADD0  = reg32(kI2c0Base + 0x0008UL);
inline volatile uint32_t &IICDS0   = reg32(kI2c0Base + 0x000CUL);
inline volatile uint32_t &IICLC0   = reg32(kI2c0Base + 0x0010UL);

// GPIO (0x56000000)
inline constexpr uintptr_t kGpioBase = 0x56000000UL;
inline volatile uint32_t &GPBCON   = reg32(kGpioBase + 0x0010UL);
inline volatile uint32_t &GPBDAT   = reg32(kGpioBase + 0x0014UL);
inline volatile uint32_t &GPBUDP   = reg32(kGpioBase + 0x0018UL);
inline volatile uint32_t &GPBSEL   = reg32(kGpioBase + 0x001CUL);
inline volatile uint32_t &GPCCON   = reg32(kGpioBase + 0x0020UL);
inline volatile uint32_t &GPCDAT   = reg32(kGpioBase + 0x0024UL);
inline volatile uint32_t &GPCUDP   = reg32(kGpioBase + 0x0028UL);
inline volatile uint32_t &GPDCON   = reg32(kGpioBase + 0x0030UL);
inline volatile uint32_t &GPDDAT   = reg32(kGpioBase + 0x0034UL);
inline volatile uint32_t &GPDUDP   = reg32(kGpioBase + 0x0038UL);
inline volatile uint32_t &GPECON   = reg32(kGpioBase + 0x0040UL);
inline volatile uint32_t &GPEDAT   = reg32(kGpioBase + 0x0044UL);
inline volatile uint32_t &GPEUDP   = reg32(kGpioBase + 0x0048UL);
inline volatile uint32_t &GPFCON   = reg32(kGpioBase + 0x0050UL);
inline volatile uint32_t &GPFDAT   = reg32(kGpioBase + 0x0054UL);
inline volatile uint32_t &GPFUDP   = reg32(kGpioBase + 0x0058UL);
inline volatile uint32_t &GPGCON   = reg32(kGpioBase + 0x0060UL);
inline volatile uint32_t &GPGDAT   = reg32(kGpioBase + 0x0064UL);
inline volatile uint32_t &GPGUDP   = reg32(kGpioBase + 0x0068UL);
inline volatile uint32_t &GPHCON   = reg32(kGpioBase + 0x0070UL);
inline volatile uint32_t &GPHDAT   = reg32(kGpioBase + 0x0074UL);
inline volatile uint32_t &GPHUDP   = reg32(kGpioBase + 0x0078UL);
inline volatile uint32_t &MISCCR   = reg32(kGpioBase + 0x0080UL);
inline volatile uint32_t &EXTINT0  = reg32(kGpioBase + 0x0088UL);
inline volatile uint32_t &EXTINT1  = reg32(kGpioBase + 0x008CUL);
inline volatile uint32_t &EINTMASK = reg32(kGpioBase + 0x00A4UL);
inline volatile uint32_t &EINTPEND = reg32(kGpioBase + 0x00A8UL);
inline volatile uint32_t &GPLCON   = reg32(kGpioBase + 0x00F0UL);
inline volatile uint32_t &GPLDAT   = reg32(kGpioBase + 0x00F4UL);
inline volatile uint32_t &GPLUDP   = reg32(kGpioBase + 0x00F8UL);
inline volatile uint32_t &GPMCON   = reg32(kGpioBase + 0x0100UL);
inline volatile uint32_t &GPMDAT   = reg32(kGpioBase + 0x0104UL);
inline volatile uint32_t &GPMUDP   = reg32(kGpioBase + 0x0108UL);

// RTC (0x57000000)
inline constexpr uintptr_t kRtcBase = 0x57000000UL;
inline volatile uint32_t &RTCCON  = reg32(kRtcBase + 0x0040UL);
inline volatile uint32_t &BCDSEC  = reg32(kRtcBase + 0x0070UL);
inline volatile uint32_t &BCDMIN  = reg32(kRtcBase + 0x0074UL);
inline volatile uint32_t &BCDHOUR = reg32(kRtcBase + 0x0078UL);
inline volatile uint32_t &BCDDATE = reg32(kRtcBase + 0x007CUL);
inline volatile uint32_t &BCDDAY  = reg32(kRtcBase + 0x0080UL);
inline volatile uint32_t &BCDMON  = reg32(kRtcBase + 0x0084UL);
inline volatile uint32_t &BCDYEAR = reg32(kRtcBase + 0x0088UL);

// ADC / TSC (0x58000000)
inline constexpr uintptr_t kAdcBase = 0x58000000UL;
inline volatile uint32_t &ADCCON  = reg32(kAdcBase + 0x0000UL);
inline volatile uint32_t &ADCTSC  = reg32(kAdcBase + 0x0004UL);
inline volatile uint32_t &ADCDLY  = reg32(kAdcBase + 0x0008UL);
inline volatile uint32_t &ADCDAT0 = reg32(kAdcBase + 0x000CUL);
inline volatile uint32_t &ADCMUX  = reg32(kAdcBase + 0x0018UL);

// USB 2.0 HS Device Controller (0x49800000)
inline constexpr uintptr_t kUsb2Base = 0x49800000UL;
inline volatile uint32_t &USB2_IR    = reg32(kUsb2Base + 0x0000UL);
inline volatile uint32_t &USB2_EIR   = reg32(kUsb2Base + 0x0004UL);
inline volatile uint32_t &USB2_EIER  = reg32(kUsb2Base + 0x0008UL);
inline volatile uint32_t &USB2_FAR   = reg32(kUsb2Base + 0x000CUL);
inline volatile uint32_t &USB2_EDR   = reg32(kUsb2Base + 0x0014UL);
inline volatile uint32_t &USB2_TR    = reg32(kUsb2Base + 0x0018UL);
inline volatile uint32_t &USB2_SSR   = reg32(kUsb2Base + 0x001CUL);
inline volatile uint32_t &USB2_SCR   = reg32(kUsb2Base + 0x0020UL);
inline volatile uint32_t &USB2_EP0SR = reg32(kUsb2Base + 0x0024UL);
inline volatile uint32_t &USB2_EP0CR = reg32(kUsb2Base + 0x0028UL);
inline volatile uint32_t &USB2_ESR   = reg32(kUsb2Base + 0x002CUL);
inline volatile uint32_t &USB2_ECR   = reg32(kUsb2Base + 0x0030UL);
inline volatile uint32_t &USB2_BRCR  = reg32(kUsb2Base + 0x0034UL);
inline volatile uint32_t &USB2_BWCR  = reg32(kUsb2Base + 0x0038UL);
inline volatile uint32_t &USB2_MPR   = reg32(kUsb2Base + 0x003CUL);
inline volatile uint32_t &USB2_DCR   = reg32(kUsb2Base + 0x0040UL);
inline volatile uint32_t &USB2_EP0BR = reg32(kUsb2Base + 0x0060UL);
inline volatile uint32_t &USB2_EP1BR = reg32(kUsb2Base + 0x0064UL);
inline volatile uint32_t &USB2_EP2BR = reg32(kUsb2Base + 0x0068UL);
inline volatile uint32_t &USB2_FCON  = reg32(kUsb2Base + 0x0100UL);
inline volatile uint32_t &USB2_FSTAT = reg32(kUsb2Base + 0x0104UL);

}  // namespace flint::prime_revc::regs
