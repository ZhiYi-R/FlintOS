/**
 * @file Ports/Prime/RevC/runtime/preamble.cpp
 * @brief 32-byte PRIME_OS.ROM boot header expected by stock BXCBOOT0 at 0x30000000.
 */
#include <stdint.h>

extern "C" void _start(void);
extern "C" char __prime_rom_size[];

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

static_assert(sizeof(PrimeRomPreamble) == 32U, "PRIME_OS.ROM preamble must be 32 bytes");

__attribute__((section(".preamble"), used))
extern const PrimeRomPreamble g_prime_preamble = {
    .entrypoint = reinterpret_cast<uint32_t>(&_start),
    .reserved0  = 0U,
    .copy_size  = reinterpret_cast<uint32_t>(__prime_rom_size),
    .load_addr  = 0x30000000UL,
    .load_size  = reinterpret_cast<uint32_t>(__prime_rom_size),
    .cpu_arch   = 0x004A3556UL,
    .cpuid      = 0x36313432UL,
    .reserved1  = 0U,
};
