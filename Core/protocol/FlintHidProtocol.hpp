/**
 * @file Core/protocol/FlintHidProtocol.hpp
 * @brief Shared FHID device identity, capability flags, calc response header, CRC32, and HID report descriptor.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace flint::protocol {

// ---------------------------------------------------------------------------
// USB Identifiers & HID Report Descriptor
// ---------------------------------------------------------------------------
inline constexpr uint16_t kUsbVid                   = 0xCAFEU;
inline constexpr uint16_t kUsbPidPrimeOsHid         = 0x4009U;  // Pure HID (Stage-3 OS, FHID v2)
inline constexpr uint16_t kUsbPidPrimeBootloaderHid = 0x400AU;  // Pure HID (Stage-2 Loader, FHID v2)
inline constexpr uint16_t kUsbPidHp39giiHid         = 0x4008U;  // Pure HID (HP 39GII loader+OS bridge, FHID v2)

inline constexpr size_t kFhidReportSize = 64U;

inline constexpr uint32_t kStayInBlMagic  = 0x464C424CUL;  // "FLBL"
inline constexpr uint32_t kFormatFatMagic = 0x464D5431UL;  // "FMT1"

// Vendor-defined Usage Page 0xFF00, 64-byte Input + 64-byte Output, no Report ID.
inline constexpr uint8_t kHidReportDescriptor[25] = {
    0x06, 0x00, 0xFF,  // Usage Page (Vendor Defined 0xFF00)
    0x09, 0x01,        // Usage (0x01)
    0xA1, 0x01,        // Collection (Application)
    0x15, 0x00,        //   Logical Minimum (0)
    0x26, 0xFF, 0x00,  //   Logical Maximum (255)
    0x75, 0x08,        //   Report Size (8)
    0x95, 0x40,        //   Report Count (64)
    0x09, 0x01,        //   Usage (0x01)
    0x81, 0x02,        //   Input (Data, Var, Abs)
    0x09, 0x02,        //   Usage (0x02)
    0x91, 0x02,        //   Output (Data, Var, Abs)
    0xC0,              // End Collection
};

// ---------------------------------------------------------------------------
// Models, Stages, Capabilities, Calculation Flags
// ---------------------------------------------------------------------------
enum class FhidModel : uint8_t {
    Unknown     = 0U,
    Hp39gii     = 1U,
    HpPrimeRevC = 2U,
};

enum class FhidStage : uint8_t {
    Bootloader = 1U,
    Os         = 2U,
};

enum FhidCaps : uint32_t {
    kCapInfo             = 1UL << 0,
    kCapRemoteCalc       = 1UL << 1,
    kCapOtaFlash         = 1UL << 2,
    kCapRamBoot          = 1UL << 3,
    kCapNandRead         = 1UL << 4,
    kCapFormatFat        = 1UL << 5,
    kCapNandSelfTest     = 1UL << 6,
    kCapReboot           = 1UL << 7,
    kCapPowerOff         = 1UL << 8,
    kCapRebootBootloader = 1UL << 9,
    kCapNandWritable     = 1UL << 10,
    kCapFatMounted       = 1UL << 11,
    kCapHasFlintOsRom    = 1UL << 12,
    kCapHasStockRom      = 1UL << 13,
    kCapUsbHighSpeed     = 1UL << 14,
};

enum FhidCalcFlags : uint8_t {
    kCalcFlagApprox         = 1U << 0,
    kCalcFlagHasDegOverride = 1U << 1,
    kCalcFlagDegValue       = 1U << 2,
    kCalcFlagSyncHistory    = 1U << 3,
};

// ---------------------------------------------------------------------------
// Shared Data Structures (all little-endian on the supported targets)
// ---------------------------------------------------------------------------
struct FhidDeviceInfo {
    uint16_t proto_ver;
    uint8_t model_id;
    uint8_t stage;
    uint32_t caps;
    uint32_t cpu_hz;
    uint32_t hclk_hz;
    uint32_t pclk_hz;
    uint32_t batt_mv;
    uint32_t heap_free_bytes;
    uint32_t heap_total_bytes;
    uint32_t storage_free_kb;
    uint32_t storage_total_kb;
    uint32_t nand_virt_bytes;
    uint32_t flintos_rom_size;
    uint32_t stock_rom_size;
    uint32_t uptime_ms;
    uint32_t dram_base;
    uint32_t dram_limit;
    uint32_t loader_base;
    uint32_t reserved0;
    char fw_version[32];
    char platform_name[24];
};
static_assert(sizeof(FhidDeviceInfo) == 128U, "FhidDeviceInfo must be 128 bytes");

struct FhidCalcEvalRespHdr {
    uint8_t calc_status;
    uint8_t is_approx;
    uint16_t out_len;
    uint16_t alt_len;
    uint16_t reserved;
    uint32_t elapsed_ms;
};
static_assert(sizeof(FhidCalcEvalRespHdr) == 12U, "FhidCalcEvalRespHdr must be 12 bytes");

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------
inline uint32_t crc32_ieee(uint32_t crc, const uint8_t *data, size_t len) noexcept {
    crc ^= 0xFFFFFFFFUL;
    for (size_t i = 0U; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            const uint32_t mask = -(crc & 1UL);
            crc = (crc >> 1) ^ (0xEDB88320UL & mask);
        }
    }
    return crc ^ 0xFFFFFFFFUL;
}

inline void copy_cstr(char *dst, size_t cap, const char *src) noexcept {
    if (!dst || cap == 0U) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t i = 0U;
    while (i + 1U < cap && src[i] != '\0') {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = '\0';
}

}  // namespace flint::protocol
