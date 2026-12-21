/**
 * @file Ports/Prime/RevC/bootloader/loader_preamble.cpp
 * @brief 32-byte HP Prime boot preamble for the HP Prime Rev.C Bootloader (1 MiB BXCBOOT0 boot slot).
 */
#include <stdint.h>

extern "C" void _start(void);

struct PrimeRomPreamble {
    uint32_t entrypoint;
    uint32_t reserved0;
    uint32_t copy_size;
    uint32_t load_addr;
    uint32_t load_size;
    uint32_t cpu_arch;   // "V5J\0" = 0x004A3556
    uint32_t cpuid;      // "2416"  = 0x36313432
    uint32_t reserved1;
};

static_assert(sizeof(PrimeRomPreamble) == 32U, "HP Prime boot preamble must be 32 bytes");

__attribute__((section(".preamble"), used))
extern const PrimeRomPreamble g_loader_preamble = {
    .entrypoint = reinterpret_cast<uint32_t>(&_start),
    .reserved0  = 0U,
    .copy_size  = 0x00100000UL,
    .load_addr  = 0x31C00000UL,
    .load_size  = 0x00100000UL,
    .cpu_arch   = 0x004A3556UL,
    .cpuid      = 0x36313432UL,
    .reserved1  = 0U,
};
