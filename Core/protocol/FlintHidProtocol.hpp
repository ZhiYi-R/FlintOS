/**
 * @file Core/protocol/FlintHidProtocol.hpp
 * @brief Unified FlintOS HID wire protocol (FHID v1) — freestanding, header-only.
 *
 * Shared across HP Prime Rev.C Stage-2 Loader, Stage-3 FlintOS, HP 39GII composite
 * HID bridge/OS service, and host tests. Zero RTOS/HAL/heap dependencies.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace flint::protocol {

// ---------------------------------------------------------------------------
// USB Identifiers & HID Report Descriptor
// ---------------------------------------------------------------------------
inline constexpr uint16_t kUsbVid                  = 0xCAFEU;
inline constexpr uint16_t kUsbPidPrimeOsHid        = 0x4004U;  // Pure HID (Stage-3 OS)
inline constexpr uint16_t kUsbPidPrimeBootloaderHid = 0x4005U; // Pure HID (Stage-2 Loader)
inline constexpr uint16_t kUsbPidHp39giiComposite  = 0x4007U;  // CDC + MSC + HID

inline constexpr size_t kFhidReportSize  = 64U;
inline constexpr size_t kFhidHeaderSize  = 8U;
inline constexpr size_t kFhidMaxPayload  = kFhidReportSize - kFhidHeaderSize;  // 56 bytes
inline constexpr size_t kFhidOtaDataMax  = kFhidMaxPayload - 4U;               // 52 bytes
inline constexpr uint32_t kFhidOtaWindowPackets = 64U;                         // 3328 B / ACK

inline constexpr uint8_t kFhidMagic0 = 'F';
inline constexpr uint8_t kFhidMagic1 = 'H';
inline constexpr uint8_t kFhidVersion = 1U;
inline constexpr uint16_t kFhidProtoVer16 = 0x0100U;
inline constexpr uint8_t kFhidRespBit = 0x80U;

inline constexpr uint8_t kFhidFlagFirst = 0x01U;
inline constexpr uint8_t kFhidFlagLast  = 0x02U;
inline constexpr uint8_t kFhidFlagError = 0x04U;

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
// Opcodes, Status Codes, Models, Stages, Capabilities
// ---------------------------------------------------------------------------
enum class FhidCmd : uint8_t {
    Ping             = 0x01U,
    GetInfo          = 0x02U,
    CalcEval         = 0x10U,
    CalcStatus       = 0x11U,
    CalcAbort        = 0x12U,
    OtaBegin         = 0x20U,
    OtaData          = 0x21U,
    OtaCommit        = 0x22U,
    NandRead         = 0x23U,
    FormatFat        = 0x24U,
    NandSelfTest     = 0x25U,
    Reboot           = 0x30U,
    PowerOff         = 0x31U,
    RebootBootloader = 0x32U,
};

enum class FhidStatus : uint8_t {
    Ok          = 0U,
    BadCmd      = 1U,
    BadArg      = 2U,
    Busy        = 3U,
    Timeout     = 4U,
    CrcErr      = 5U,
    IoErr       = 6U,
    Unsupported = 7U,
    PreambleErr = 8U,
};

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

enum FhidOtaTarget : uint8_t {
    kOtaTargetRamBoot = 0U,
    kOtaTargetFlashOs = 1U,
};

enum FhidOtaCommitAction : uint8_t {
    kOtaCommitBootRam      = 0U,
    kOtaCommitFlashStay    = 1U,
    kOtaCommitFlashAndBoot = 2U,
};

enum FhidCalcFlags : uint8_t {
    kCalcFlagApprox         = 1U << 0,
    kCalcFlagHasDegOverride = 1U << 1,
    kCalcFlagDegValue       = 1U << 2,
    kCalcFlagSyncHistory    = 1U << 3,
};

// ---------------------------------------------------------------------------
// Wire Structures (all little-endian)
// ---------------------------------------------------------------------------
struct FhidPacket {
    uint8_t magic[2];
    uint8_t version;
    uint8_t cmd;
    uint8_t seq;
    uint8_t flags;
    uint16_t payload_len;
    uint8_t payload[kFhidMaxPayload];
};
static_assert(sizeof(FhidPacket) == kFhidReportSize, "FhidPacket must be 64 bytes");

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

struct FhidPingResp {
    uint8_t status;
    uint8_t model_id;
    uint8_t stage;
    uint8_t reserved;
    uint16_t proto_ver;
    uint16_t reserved2;
    uint32_t caps;
};
static_assert(sizeof(FhidPingResp) == 12U, "FhidPingResp must be 12 bytes");

struct FhidCalcEvalReqHdr {
    uint8_t flags;
    uint8_t reserved;
    uint16_t expr_len;
};
static_assert(sizeof(FhidCalcEvalReqHdr) == 4U, "FhidCalcEvalReqHdr must be 4 bytes");

struct FhidCalcEvalRespHdr {
    uint8_t calc_status;
    uint8_t is_approx;
    uint16_t out_len;
    uint16_t alt_len;
    uint16_t reserved;
    uint32_t elapsed_ms;
};
static_assert(sizeof(FhidCalcEvalRespHdr) == 12U, "FhidCalcEvalRespHdr must be 12 bytes");

struct FhidCalcStatusResp {
    uint8_t status;
    uint8_t busy;
    uint8_t calc_active;
    uint8_t reserved;
};
static_assert(sizeof(FhidCalcStatusResp) == 4U, "FhidCalcStatusResp must be 4 bytes");

struct FhidOtaBeginReq {
    uint8_t target;
    uint8_t reserved[3];
    uint32_t load_addr;
    uint32_t total_size;
    uint32_t expected_crc32;
};
static_assert(sizeof(FhidOtaBeginReq) == 16U, "FhidOtaBeginReq must be 16 bytes");

struct FhidOtaAckResp {
    uint8_t status;
    uint8_t reserved[3];
    uint32_t next_offset;
    uint32_t running_crc32;
};
static_assert(sizeof(FhidOtaAckResp) == 12U, "FhidOtaAckResp must be 12 bytes");

struct FhidOtaCommitReq {
    uint8_t action;
    uint8_t reserved[3];
    uint32_t entry_override;
    uint32_t expected_crc32;
};
static_assert(sizeof(FhidOtaCommitReq) == 12U, "FhidOtaCommitReq must be 12 bytes");

struct FhidOtaCommitResp {
    uint8_t status;
    uint8_t reserved[3];
    uint32_t value0;
    uint32_t value1;
};
static_assert(sizeof(FhidOtaCommitResp) == 12U, "FhidOtaCommitResp must be 12 bytes");

struct FhidNandReadReq {
    uint32_t vaddr;
    uint32_t len;
};
static_assert(sizeof(FhidNandReadReq) == 8U, "FhidNandReadReq must be 8 bytes");

struct FhidNandReadRespHdr {
    uint32_t crc32;
    uint32_t len;
};
static_assert(sizeof(FhidNandReadRespHdr) == 8U, "FhidNandReadRespHdr must be 8 bytes");

struct FhidFormatFatReq {
    uint32_t magic;
};
static_assert(sizeof(FhidFormatFatReq) == 4U, "FhidFormatFatReq must be 4 bytes");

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

inline bool parse_packet(const uint8_t raw[kFhidReportSize], FhidPacket &out) noexcept {
    if (!raw) return false;
    memcpy(&out, raw, kFhidReportSize);
    if (out.magic[0] != kFhidMagic0 || out.magic[1] != kFhidMagic1) return false;
    if (out.version != kFhidVersion) return false;
    if (out.payload_len > kFhidMaxPayload) return false;
    return true;
}

inline void init_packet(FhidPacket &pkt, uint8_t cmd, uint8_t seq, uint8_t flags,
                        const void *data, uint16_t len) noexcept {
    memset(&pkt, 0, sizeof(pkt));
    pkt.magic[0] = kFhidMagic0;
    pkt.magic[1] = kFhidMagic1;
    pkt.version = kFhidVersion;
    pkt.cmd = cmd;
    pkt.seq = seq;
    pkt.flags = flags;
    if (len > kFhidMaxPayload) len = static_cast<uint16_t>(kFhidMaxPayload);
    pkt.payload_len = len;
    if (data && len > 0U) {
        memcpy(pkt.payload, data, len);
    }
}

using SendReportFn = bool (*)(const uint8_t report[kFhidReportSize], void *ctx);

inline bool send_status_resp(SendReportFn send, void *ctx, uint8_t cmd, uint8_t seq,
                             FhidStatus st, uint32_t v0 = 0U, uint32_t v1 = 0U) noexcept {
    uint8_t buf[9]{};
    buf[0] = static_cast<uint8_t>(st);
    memcpy(buf + 1, &v0, 4);
    memcpy(buf + 5, &v1, 4);
    FhidPacket pkt{};
    const uint8_t flags = static_cast<uint8_t>(
        kFhidFlagFirst | kFhidFlagLast | (st != FhidStatus::Ok ? kFhidFlagError : 0U));
    init_packet(pkt, static_cast<uint8_t>(cmd | kFhidRespBit), seq, flags, buf, sizeof(buf));
    return send(reinterpret_cast<const uint8_t *>(&pkt), ctx);
}

inline bool send_message_resp(SendReportFn send, void *ctx, uint8_t cmd, FhidStatus st,
                              const void *body, size_t body_len) noexcept {
    const size_t total = 1U + body_len;
    const auto *bptr = static_cast<const uint8_t *>(body);
    size_t off = 0U;
    uint8_t seq = 0U;
    bool first = true;

    do {
        uint8_t chunk[kFhidMaxPayload]{};
        size_t pos = 0U;
        if (first) {
            chunk[0] = static_cast<uint8_t>(st);
            pos = 1U;
        }
        const size_t avail = kFhidMaxPayload - pos;
        const size_t rem = (body_len > off) ? (body_len - off) : 0U;
        const size_t take = (rem < avail) ? rem : avail;
        if (bptr && take > 0U) {
            memcpy(chunk + pos, bptr + off, take);
            off += take;
            pos += take;
        }
        const bool last = (off >= body_len);
        uint8_t flags = 0U;
        if (first) flags |= kFhidFlagFirst;
        if (last) flags |= kFhidFlagLast;
        if (st != FhidStatus::Ok) flags |= kFhidFlagError;

        FhidPacket pkt{};
        init_packet(pkt, static_cast<uint8_t>(cmd | kFhidRespBit), seq++, flags,
                    chunk, static_cast<uint16_t>(pos));
        if (!send(reinterpret_cast<const uint8_t *>(&pkt), ctx)) return false;
        first = false;
    } while (off < body_len || (total == 1U && first));
    return true;
}

template <size_t Cap>
class FhidMsgAssembler {
public:
    void reset() noexcept {
        m_active = false;
        m_cmd = 0U;
        m_next_seq = 0U;
        m_len = 0U;
        m_overflow = false;
    }

    // Returns true when a complete message is ready in data()/length()/cmd().
    bool feed(const FhidPacket &pkt) noexcept {
        if ((pkt.flags & kFhidFlagFirst) != 0U) {
            m_active = true;
            m_cmd = pkt.cmd;
            m_next_seq = static_cast<uint8_t>(pkt.seq + 1U);
            m_len = 0U;
            m_overflow = false;
        } else if (!m_active || pkt.cmd != m_cmd || pkt.seq != m_next_seq) {
            reset();
            return false;
        } else {
            m_next_seq = static_cast<uint8_t>(m_next_seq + 1U);
        }

        if (m_len + pkt.payload_len > Cap) {
            m_overflow = true;
        } else if (pkt.payload_len > 0U) {
            memcpy(m_buf + m_len, pkt.payload, pkt.payload_len);
            m_len += pkt.payload_len;
        }

        if ((pkt.flags & kFhidFlagLast) != 0U) {
            m_active = false;
            return true;
        }
        return false;
    }

    uint8_t cmd() const noexcept { return m_cmd; }
    const uint8_t *data() const noexcept { return m_buf; }
    size_t length() const noexcept { return m_len; }
    bool overflow() const noexcept { return m_overflow; }

private:
    bool m_active = false;
    bool m_overflow = false;
    uint8_t m_cmd = 0U;
    uint8_t m_next_seq = 0U;
    size_t m_len = 0U;
    uint8_t m_buf[Cap]{};
};

}  // namespace flint::protocol
