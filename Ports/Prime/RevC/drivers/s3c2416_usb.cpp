/**
 * @file Ports/Prime/RevC/drivers/s3c2416_usb.cpp
 * @brief Polling S3C2416 HS-UDC (0x49800000) Bulk-only driver (VID 0xCAFE / PID 0x4003).
 *
 * Register sequence matches the hardware-verified HP Prime G1 init in newRPL
 * (target_prime1/usbdriver.c). Uses vendor-specific interface 0xFF/0xF1/0x01
 * for Stage-2 Loader and 0xFF/0xF1/0x02 for Stage-3 FlintOS, with EP1 IN (0x81)
 * and EP2 OUT (0x02).
 */
#include "s3c2416_usb.hpp"

#include "s3c2416_board.hpp"
#include "s3c2416_regs.hpp"

#include <string.h>

namespace flint::prime_revc::usb {

namespace {

// Register bit masks (Samsung S3C2416 HS-UDC)
constexpr uint32_t kUrstFuncReset = 1UL << 2;
constexpr uint32_t kUrstPhyReset  = 1UL << 0;

constexpr uint32_t kSsrHfRes  = 1UL << 0;
constexpr uint32_t kSsrHfSusp = 1UL << 1;
constexpr uint32_t kSsrHfRm   = 1UL << 2;
constexpr uint32_t kSsrSde    = 1UL << 3;
constexpr uint32_t kSsrHsp    = 1UL << 4;

constexpr uint32_t kEp0SrRsr = 1UL << 0;
constexpr uint32_t kEp0SrTst = 1UL << 1;
constexpr uint32_t kEp0SrSht = 1UL << 4;

constexpr uint32_t kEp0CrEss = 1UL << 1;

constexpr uint32_t kEsrRps = 1UL << 0;
constexpr uint32_t kEsrTps = 1UL << 1;
constexpr uint32_t kEsrLwo = 1UL << 4;
constexpr uint32_t kEsrFsc = 1UL << 5;
constexpr uint32_t kEsrFfs = 1UL << 6;

constexpr uint32_t kEcrEss   = 1UL << 1;
constexpr uint32_t kEcrFlush = 1UL << 6;

constexpr uint32_t kEp0Mps = 64U;

// USB standard descriptors (VID 0xCAFE, PID 0x4003)
const uint8_t kDeviceDescStage2[18] = {
    18, 0x01,                   // bLength, DEVICE
    0x00, 0x02,                 // bcdUSB 2.00
    0x00, 0x00, 0x00,           // Class/SubClass/Protocol (defined at interface)
    kEp0Mps,                    // bMaxPacketSize0
    0xFE, 0xCA,                 // idVendor  = 0xCAFE
    0x03, 0x40,                 // idProduct = 0x4003
    0x04, 0x01,                 // bcdDevice = 1.04 (bumped for MS OS 1.0 WCID)
    1, 2, 3,                    // iManufacturer, iProduct, iSerialNumber
    1,                          // bNumConfigurations
};

const uint8_t kDeviceDescOs[18] = {
    18, 0x01,                   // bLength, DEVICE
    0x00, 0x02,                 // bcdUSB 2.00
    0x00, 0x00, 0x00,           // Class/SubClass/Protocol (defined at interface)
    kEp0Mps,                    // bMaxPacketSize0
    0xFE, 0xCA,                 // idVendor  = 0xCAFE
    0x03, 0x40,                 // idProduct = 0x4003
    0x05, 0x01,                 // bcdDevice = 1.05 (bumped for MS OS 1.0 WCID)
    1, 2, 3,                    // iManufacturer, iProduct, iSerialNumber
    1,                          // bNumConfigurations
};

const uint8_t kDeviceQualifier[10] = {
    10, 0x06,                   // bLength, DEVICE_QUALIFIER
    0x00, 0x02,                 // bcdUSB 2.00
    0x00, 0x00, 0x00,
    kEp0Mps,
    1,
    0,
};

const uint8_t kConfigDescHsStage2[32] = {
    9, 0x02, 32, 0, 1, 1, 0, 0xC0, 50,
    9, 0x04, 0, 0, 2, 0xFF, 0xF1, 0x01, 0,
    7, 0x05, 0x81, 0x02, 0x00, 0x02, 0,   // EP1 IN Bulk 512B
    7, 0x05, 0x02, 0x02, 0x00, 0x02, 0,   // EP2 OUT Bulk 512B
};

const uint8_t kConfigDescFsStage2[32] = {
    9, 0x02, 32, 0, 1, 1, 0, 0xC0, 50,
    9, 0x04, 0, 0, 2, 0xFF, 0xF1, 0x01, 0,
    7, 0x05, 0x81, 0x02, 0x40, 0x00, 0,   // EP1 IN Bulk 64B
    7, 0x05, 0x02, 0x02, 0x40, 0x00, 0,   // EP2 OUT Bulk 64B
};

const uint8_t kOtherSpeedHsStage2[32] = {
    9, 0x07, 32, 0, 1, 1, 0, 0xC0, 50,
    9, 0x04, 0, 0, 2, 0xFF, 0xF1, 0x01, 0,
    7, 0x05, 0x81, 0x02, 0x00, 0x02, 0,
    7, 0x05, 0x02, 0x02, 0x00, 0x02, 0,
};

const uint8_t kOtherSpeedFsStage2[32] = {
    9, 0x07, 32, 0, 1, 1, 0, 0xC0, 50,
    9, 0x04, 0, 0, 2, 0xFF, 0xF1, 0x01, 0,
    7, 0x05, 0x81, 0x02, 0x40, 0x00, 0,
    7, 0x05, 0x02, 0x02, 0x40, 0x00, 0,
};

const uint8_t kConfigDescHsOs[32] = {
    9, 0x02, 32, 0, 1, 1, 0, 0xC0, 50,
    9, 0x04, 0, 0, 2, 0xFF, 0xF1, 0x02, 0,
    7, 0x05, 0x81, 0x02, 0x00, 0x02, 0,   // EP1 IN Bulk 512B
    7, 0x05, 0x02, 0x02, 0x00, 0x02, 0,   // EP2 OUT Bulk 512B
};

const uint8_t kConfigDescFsOs[32] = {
    9, 0x02, 32, 0, 1, 1, 0, 0xC0, 50,
    9, 0x04, 0, 0, 2, 0xFF, 0xF1, 0x02, 0,
    7, 0x05, 0x81, 0x02, 0x40, 0x00, 0,   // EP1 IN Bulk 64B
    7, 0x05, 0x02, 0x02, 0x40, 0x00, 0,   // EP2 OUT Bulk 64B
};

const uint8_t kOtherSpeedHsOs[32] = {
    9, 0x07, 32, 0, 1, 1, 0, 0xC0, 50,
    9, 0x04, 0, 0, 2, 0xFF, 0xF1, 0x02, 0,
    7, 0x05, 0x81, 0x02, 0x00, 0x02, 0,
    7, 0x05, 0x02, 0x02, 0x00, 0x02, 0,
};

const uint8_t kOtherSpeedFsOs[32] = {
    9, 0x07, 32, 0, 1, 1, 0, 0xC0, 50,
    9, 0x04, 0, 0, 2, 0xFF, 0xF1, 0x02, 0,
    7, 0x05, 0x81, 0x02, 0x40, 0x00, 0,
    7, 0x05, 0x02, 0x02, 0x40, 0x00, 0,
};

const uint8_t kLangIdDesc[4] = { 4, 0x03, 0x09, 0x04 };

// UTF-16LE string descriptors
const uint8_t kStrManuf[16] = {
    16, 0x03,
    'F', 0, 'l', 0, 'i', 0, 'n', 0, 't', 0, 'O', 0, 'S', 0,
};

const uint8_t kStrProductStage2[42] = {
    42, 0x03,
    'H', 0, 'P', 0, ' ', 0, 'P', 0, 'r', 0, 'i', 0, 'm', 0, 'e', 0,
    ' ', 0, 'R', 0, 'e', 0, 'v', 0, '.', 0, 'C', 0, ' ', 0, 'S', 0,
    't', 0, 'a', 0, 'g', 0, 'e', 0,
};

const uint8_t kStrProductOs[36] = {
    36, 0x03,
    'H', 0, 'P', 0, ' ', 0, 'P', 0, 'r', 0, 'i', 0, 'm', 0, 'e', 0,
    ' ', 0, 'R', 0, 'e', 0, 'v', 0, '.', 0, 'C', 0, ' ', 0, 'O', 0,
    'S', 0,
};

const uint8_t kStrSerialStage2[30] = {
    30, 0x03,
    'F', 0, 'L', 0, 'I', 0, 'N', 0, 'T', 0, '-', 0, 'P', 0, 'R', 0,
    'I', 0, 'M', 0, 'E', 0, '-', 0, 'S', 0, '2', 0,
};

const uint8_t kStrSerialOs[30] = {
    30, 0x03,
    'F', 0, 'L', 0, 'I', 0, 'N', 0, 'T', 0, '-', 0, 'P', 0, 'R', 0,
    'I', 0, 'M', 0, 'E', 0, '-', 0, 'O', 0, 'S', 0,
};

// Microsoft OS 1.0 (WCID) descriptors for driverless Windows WinUSB binding.
constexpr uint8_t kMsOsVendorCode = 0x20U;

const uint8_t kMsOsStringDesc[18] = {
    18, 0x03,
    'M', 0, 'S', 0, 'F', 0, 'T', 0, '1', 0, '0', 0, '0', 0,
    kMsOsVendorCode, 0x00,
};
static_assert(sizeof(kMsOsStringDesc) == 18U, "MS OS string descriptor must be 18 bytes");

const uint8_t kMsOsCompatIdDesc[40] = {
    0x28, 0x00, 0x00, 0x00,     // dwLength = 40
    0x00, 0x01,                 // bcdVersion = 1.00
    0x04, 0x00,                 // wIndex = 0x0004 (Extended Compat ID)
    0x01,                       // bCount = 1 function section
    0, 0, 0, 0, 0, 0, 0,        // reserved
    0x00,                       // bFirstInterfaceNumber = 0
    0x01,                       // reserved (must be 1)
    'W', 'I', 'N', 'U', 'S', 'B', 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0,     // subCompatibleID
    0, 0, 0, 0, 0, 0,           // reserved
};
static_assert(sizeof(kMsOsCompatIdDesc) == 40U, "MS OS Compat ID descriptor must be 40 bytes");

const uint8_t kMsOsExtPropsDesc[146] = {
    0x92, 0x00, 0x00, 0x00,     // dwLength = 146
    0x00, 0x01,                 // bcdVersion = 1.00
    0x05, 0x00,                 // wIndex = 0x0005 (Extended Properties)
    0x01, 0x00,                 // wCount = 1 property
    0x88, 0x00, 0x00, 0x00,     // dwSize = 136
    0x07, 0x00, 0x00, 0x00,     // dwPropertyDataType = REG_MULTI_SZ (7)
    0x2A, 0x00,                 // wPropertyNameLength = 42
    // "DeviceInterfaceGUIDs\0" (UTF-16LE, 42 bytes)
    'D', 0, 'e', 0, 'v', 0, 'i', 0, 'c', 0, 'e', 0,
    'I', 0, 'n', 0, 't', 0, 'e', 0, 'r', 0, 'f', 0, 'a', 0, 'c', 0, 'e', 0,
    'G', 0, 'U', 0, 'I', 0, 'D', 0, 's', 0, 0, 0,
    0x50, 0x00, 0x00, 0x00,     // dwPropertyDataLength = 80
    // "{8E4C7A31-9B2D-4F6E-A152-3C7D5E8F9012}\0\0" (UTF-16LE, 80 bytes)
    '{', 0, '8', 0, 'E', 0, '4', 0, 'C', 0, '7', 0, 'A', 0, '3', 0, '1', 0, '-', 0,
    '9', 0, 'B', 0, '2', 0, 'D', 0, '-', 0,
    '4', 0, 'F', 0, '6', 0, 'E', 0, '-', 0,
    'A', 0, '1', 0, '5', 0, '2', 0, '-', 0,
    '3', 0, 'C', 0, '7', 0, 'D', 0, '5', 0, 'E', 0, '8', 0, 'F', 0, '9', 0, '0', 0, '1', 0, '2', 0,
    '}', 0, 0, 0, 0, 0,
};
static_assert(sizeof(kMsOsExtPropsDesc) == 146U, "MS OS Ext Props descriptor must be 146 bytes");

// State
Mode s_mode = Mode::Stage2Loader;
bool s_initialized = false;
bool s_configured = false;
bool s_high_speed = false;
bool s_ep1_busy = false;
uint16_t s_ep_mps = 64U;
uint32_t s_reset_gen = 0U;

const uint8_t *s_ep0_tx_ptr = nullptr;
uint32_t s_ep0_tx_rem = 0U;
bool s_ep0_tx_active = false;
bool s_ep0_tx_need_zlp = false;
uint8_t s_ep0_buf[4];

// EP2 leftover buffer for callers requesting fewer bytes than one USB packet.
uint8_t s_ep2_stash[512];
uint32_t s_ep2_stash_off = 0U;
uint32_t s_ep2_stash_len = 0U;

void flush_ep0_fifo(uint32_t halfwords) {
    while (halfwords-- > 0U) {
        volatile uint32_t sink = regs::USB2_EP0BR;
        (void)sink;
    }
    regs::USB2_EP0SR = kEp0SrRsr;
}

void update_ep_mps() {
    const uint32_t saved_ir = regs::USB2_IR;
    regs::USB2_IR = 1U;
    regs::USB2_MPR = s_ep_mps;
    regs::USB2_IR = 2U;
    regs::USB2_MPR = s_ep_mps;
    regs::USB2_IR = saved_ir;
}

void update_speed() {
    const bool hs = (regs::USB2_SSR & kSsrHsp) != 0U;
    if (hs != s_high_speed || s_ep_mps != (hs ? 512U : 64U)) {
        s_high_speed = hs;
        s_ep_mps = hs ? 512U : 64U;
        update_ep_mps();
    }
}

void configure_endpoints() {
    regs::USB2_SCR = 3U;          // Enable reset and suspend detection
    regs::USB2_FCON = 0U;         // No DMA
    regs::USB2_SSR = regs::USB2_SSR;
    regs::USB2_EDR = 2U;          // EP1 IN, all others OUT

    regs::USB2_IR = 0U;
    regs::USB2_MPR = kEp0Mps;
    regs::USB2_EP0CR = 0U;
    regs::USB2_EP0SR = 0x13U;

    regs::USB2_IR = 1U;
    regs::USB2_MPR = s_ep_mps;
    regs::USB2_ECR = kEcrFlush;
    regs::USB2_ESR = 0x762U;
    regs::USB2_DCR = 0U;

    regs::USB2_IR = 2U;
    regs::USB2_MPR = s_ep_mps;
    regs::USB2_ECR = kEcrFlush;
    regs::USB2_ESR = 0x762U;
    regs::USB2_DCR = 0U;

    regs::USB2_EIER = 0x07U;      // EP0, EP1, EP2 event bits (polled in EIR)
    regs::USB2_EIR = 0x1FFU;

    s_ep0_tx_active = false;
    s_ep0_tx_rem = 0U;
    s_ep0_tx_need_zlp = false;
    s_ep1_busy = false;
    s_ep2_stash_off = 0U;
    s_ep2_stash_len = 0U;
}

void ep0_write_chunk() {
    regs::USB2_IR = 0U;
    if (s_ep0_tx_rem == 0U) {
        if (s_ep0_tx_need_zlp) {
            regs::USB2_BWCR = 0U;
            s_ep0_tx_need_zlp = false;
        }
        s_ep0_tx_active = false;
        return;
    }

    uint32_t chunk = (s_ep0_tx_rem > kEp0Mps) ? kEp0Mps : s_ep0_tx_rem;
    regs::USB2_BWCR = chunk;
    for (uint32_t i = 0U; i < chunk; i += 2U) {
        uint16_t hw = s_ep0_tx_ptr[i];
        if (i + 1U < chunk) {
            hw |= static_cast<uint16_t>(s_ep0_tx_ptr[i + 1U]) << 8;
        }
        regs::USB2_EP0BR = hw;
    }
    s_ep0_tx_ptr += chunk;
    s_ep0_tx_rem -= chunk;
    if (s_ep0_tx_rem == 0U && !s_ep0_tx_need_zlp) {
        s_ep0_tx_active = false;
    }
}

void ep0_start_tx(const uint8_t *data, uint32_t data_len, uint32_t req_len) {
    const uint32_t send_len = (req_len < data_len) ? req_len : data_len;
    s_ep0_tx_ptr = data;
    s_ep0_tx_rem = send_len;
    s_ep0_tx_need_zlp = (send_len < req_len) && (send_len > 0U) && ((send_len % kEp0Mps) == 0U);
    s_ep0_tx_active = true;
    ep0_write_chunk();
}

void ep0_stall() {
    regs::USB2_IR = 0U;
    s_ep0_tx_active = false;
    s_ep0_tx_rem = 0U;
    s_ep0_tx_need_zlp = false;
    regs::USB2_EP0CR |= kEp0CrEss;
}

void handle_ep0() {
    regs::USB2_IR = 0U;
    uint32_t sr = regs::USB2_EP0SR;

    if ((sr & kEp0SrSht) != 0U) {
        s_ep0_tx_active = false;
        s_ep0_tx_rem = 0U;
        s_ep0_tx_need_zlp = false;
        regs::USB2_EP0SR = kEp0SrSht;
    }

    if ((sr & kEp0SrTst) != 0U) {
        regs::USB2_EP0SR = kEp0SrTst;
        if (s_ep0_tx_active) {
            ep0_write_chunk();
        }
    }

    sr = regs::USB2_EP0SR;
    if ((sr & kEp0SrRsr) == 0U) return;

    uint32_t fifocnt = regs::USB2_BRCR & 0x3FFU;
    if (fifocnt < 4U) {
        flush_ep0_fifo(fifocnt);
        return;
    }

    // S3C2416 SCR=3 RX byte order: first wire byte in MSB, second in LSB.
    const uint32_t hw0 = regs::USB2_EP0BR;
    const uint32_t hw1 = regs::USB2_EP0BR;
    const uint32_t hw2 = regs::USB2_EP0BR;
    const uint32_t hw3 = regs::USB2_EP0BR;
    fifocnt -= 4U;
    regs::USB2_EP0SR = kEp0SrRsr;
    if (fifocnt > 0U) flush_ep0_fifo(fifocnt);

    const uint8_t req_type = static_cast<uint8_t>((hw0 >> 8) & 0xFFU);
    const uint8_t request  = static_cast<uint8_t>(hw0 & 0xFFU);
    const uint16_t value   = static_cast<uint16_t>(((hw1 >> 8) & 0xFFU) | ((hw1 & 0xFFU) << 8));
    const uint16_t index   = static_cast<uint16_t>(((hw2 >> 8) & 0xFFU) | ((hw2 & 0xFFU) << 8));
    const uint16_t length  = static_cast<uint16_t>(((hw3 >> 8) & 0xFFU) | ((hw3 & 0xFFU) << 8));

    // Handle Microsoft OS 1.0 (WCID) vendor requests for driverless WinUSB binding.
    if ((req_type == 0xC0U || req_type == 0xC1U) && request == kMsOsVendorCode) {
        if (index == 0x0004U) {
            ep0_start_tx(kMsOsCompatIdDesc, sizeof(kMsOsCompatIdDesc), length);
            return;
        }
        if (index == 0x0005U) {
            ep0_start_tx(kMsOsExtPropsDesc, sizeof(kMsOsExtPropsDesc), length);
            return;
        }
        ep0_stall();
        return;
    }

    // Only standard requests are needed beyond WCID.
    if ((req_type & 0x60U) != 0U) {
        ep0_stall();
        return;
    }

    const bool os_mode = (s_mode == Mode::Stage3Os);

    switch (request) {
    case 0x06: {  // GET_DESCRIPTOR
        update_speed();
        const uint8_t desc_type = static_cast<uint8_t>(value >> 8);
        const uint8_t desc_idx  = static_cast<uint8_t>(value & 0xFFU);
        if (desc_type == 0x01) {
            if (os_mode) ep0_start_tx(kDeviceDescOs, sizeof(kDeviceDescOs), length);
            else         ep0_start_tx(kDeviceDescStage2, sizeof(kDeviceDescStage2), length);
        } else if (desc_type == 0x02) {
            if (s_high_speed) {
                if (os_mode) ep0_start_tx(kConfigDescHsOs, sizeof(kConfigDescHsOs), length);
                else         ep0_start_tx(kConfigDescHsStage2, sizeof(kConfigDescHsStage2), length);
            } else {
                if (os_mode) ep0_start_tx(kConfigDescFsOs, sizeof(kConfigDescFsOs), length);
                else         ep0_start_tx(kConfigDescFsStage2, sizeof(kConfigDescFsStage2), length);
            }
        } else if (desc_type == 0x06) {
            ep0_start_tx(kDeviceQualifier, sizeof(kDeviceQualifier), length);
        } else if (desc_type == 0x07) {
            if (s_high_speed) {
                if (os_mode) ep0_start_tx(kOtherSpeedFsOs, sizeof(kOtherSpeedFsOs), length);
                else         ep0_start_tx(kOtherSpeedFsStage2, sizeof(kOtherSpeedFsStage2), length);
            } else {
                if (os_mode) ep0_start_tx(kOtherSpeedHsOs, sizeof(kOtherSpeedHsOs), length);
                else         ep0_start_tx(kOtherSpeedHsStage2, sizeof(kOtherSpeedHsStage2), length);
            }
        } else if (desc_type == 0x03) {
            if (desc_idx == 0)      ep0_start_tx(kLangIdDesc, sizeof(kLangIdDesc), length);
            else if (desc_idx == 1) ep0_start_tx(kStrManuf, sizeof(kStrManuf), length);
            else if (desc_idx == 2) {
                if (os_mode) ep0_start_tx(kStrProductOs, sizeof(kStrProductOs), length);
                else         ep0_start_tx(kStrProductStage2, sizeof(kStrProductStage2), length);
            } else if (desc_idx == 3) {
                if (os_mode) ep0_start_tx(kStrSerialOs, sizeof(kStrSerialOs), length);
                else         ep0_start_tx(kStrSerialStage2, sizeof(kStrSerialStage2), length);
            } else if (desc_idx == 0xEEU) {
                ep0_start_tx(kMsOsStringDesc, sizeof(kMsOsStringDesc), length);
            } else {
                ep0_stall();
            }
        } else {
            ep0_stall();
        }
        return;
    }
    case 0x05:  // SET_ADDRESS: S3C2416 latches FAR automatically; do not write it manually.
        s_ep0_tx_active = false;
        s_ep0_tx_rem = 0U;
        return;

    case 0x09:  // SET_CONFIGURATION
        update_speed();
        s_configured = (value != 0U);
        if (s_configured) {
            regs::USB2_IR = 1U;
            regs::USB2_MPR = s_ep_mps;
            regs::USB2_ECR = kEcrFlush;
            regs::USB2_ESR = 0x762U;
            regs::USB2_IR = 2U;
            regs::USB2_MPR = s_ep_mps;
            regs::USB2_ECR = kEcrFlush;
            regs::USB2_ESR = 0x762U;
            regs::USB2_IR = 0U;
            s_ep1_busy = false;
            s_ep2_stash_off = 0U;
            s_ep2_stash_len = 0U;
        }
        return;

    case 0x08:  // GET_CONFIGURATION
        s_ep0_buf[0] = s_configured ? 1U : 0U;
        ep0_start_tx(s_ep0_buf, 1U, length);
        return;

    case 0x00:  // GET_STATUS
        s_ep0_buf[0] = 0U;
        s_ep0_buf[1] = 0U;
        if (req_type == 0x82U) {
            const uint32_t ep = index & 0x07U;
            regs::USB2_IR = ep;
            if (ep == 0U) {
                s_ep0_buf[0] = (regs::USB2_EP0SR & kEp0SrSht) ? 1U : 0U;
            } else {
                s_ep0_buf[0] = (regs::USB2_ECR & kEcrEss) ? 1U : 0U;
            }
            regs::USB2_IR = 0U;
        }
        ep0_start_tx(s_ep0_buf, 2U, length);
        return;

    case 0x01:  // CLEAR_FEATURE
        if (req_type == 0x02U && value == 0U) {
            const uint32_t ep = index & 0x03U;
            if (ep == 1U || ep == 2U) {
                regs::USB2_IR = ep;
                regs::USB2_ECR = (regs::USB2_ECR | kEcrFlush) & ~kEcrEss;
                regs::USB2_IR = 0U;
                if (ep == 1U) s_ep1_busy = false;
                if (ep == 2U) {
                    s_ep2_stash_off = 0U;
                    s_ep2_stash_len = 0U;
                }
            }
        }
        return;

    case 0x03:  // SET_FEATURE
        if (req_type == 0x02U && value == 0U) {
            const uint32_t ep = index & 0x03U;
            if (ep == 1U || ep == 2U) {
                regs::USB2_IR = ep;
                regs::USB2_ECR |= kEcrEss;
                regs::USB2_IR = 0U;
            }
        }
        return;

    case 0x0A:  // GET_INTERFACE
        s_ep0_buf[0] = 0U;
        ep0_start_tx(s_ep0_buf, 1U, length);
        return;

    case 0x0B:  // SET_INTERFACE
        return;

    default:
        ep0_stall();
        return;
    }
}

void handle_ep1() {
    regs::USB2_IR = 1U;
    const uint32_t esr = regs::USB2_ESR;
    if ((esr & kEsrFsc) != 0U) regs::USB2_ESR = kEsrFsc;
    if ((esr & kEsrTps) != 0U) {
        regs::USB2_ESR = kEsrTps;
        s_ep1_busy = false;
    }
}

uint32_t ep2_read_packet_into(uint8_t *dst, uint32_t max_len) {
    regs::USB2_IR = 2U;
    const uint32_t esr = regs::USB2_ESR;
    if ((esr & kEsrFsc) != 0U) regs::USB2_ESR = kEsrFsc;
    if ((esr & kEsrFfs) != 0U) regs::USB2_ESR = kEsrFfs;
    if ((esr & kEsrRps) == 0U) return 0U;

    const bool lwo = (esr & kEsrLwo) != 0U;
    uint32_t fifocnt = regs::USB2_BRCR & 0x3FFU;
    uint32_t got = 0U;

    while (fifocnt > 0U) {
        const uint32_t hw = regs::USB2_EP2BR;
        --fifocnt;
        if (fifocnt == 0U && lwo) {
            if (got < max_len) dst[got] = static_cast<uint8_t>(hw & 0xFFU);
            ++got;
        } else {
            if (got < max_len) dst[got] = static_cast<uint8_t>((hw >> 8) & 0xFFU);
            ++got;
            if (got < max_len) dst[got] = static_cast<uint8_t>(hw & 0xFFU);
            ++got;
        }
    }
    return got;
}

bool wait_ep1_ready() {
    const uint32_t start_gen = s_reset_gen;
    uint32_t guard = 2000000U;
    while (s_ep1_busy && --guard > 0U) {
        poll_events();
        if (!s_configured || s_reset_gen != start_gen || !board::usb_vbus_present()) {
            return false;
        }
    }
    return !s_ep1_busy;
}

}  // namespace

void init(Mode mode) {
    s_mode = mode;
    s_configured = false;
    s_high_speed = false;
    s_ep_mps = 64U;
    s_ep1_busy = false;
    s_ep0_tx_active = false;
    s_ep0_tx_rem = 0U;
    s_ep0_tx_need_zlp = false;
    s_ep2_stash_off = 0U;
    s_ep2_stash_len = 0U;

    // Power-cycle USB PHY and pull D+ low (newRPL verified sequence).
    regs::UCLKCON &= ~0x80000000UL;
    regs::GPHCON = (regs::GPHCON & ~0x30000000UL) | 0x10000000UL;
    regs::GPHDAT &= ~(1UL << 14);
    regs::PWRCFG &= ~0x10UL;
    regs::HCLKCON &= ~0x1800UL;
    board::delay_us(150);

    regs::GPHUDP = (regs::GPHUDP & ~0x30000000UL) | 0x20000000UL;
    regs::GPHDAT |= (1UL << 14);
    regs::HCLKCON |= (1UL << 12);
    regs::PHYCTRL = 0x12UL;
    regs::UCLKCON = 0x04UL;
    regs::PHYPWR = 0x30UL;
    regs::MISCCR &= ~0x1000UL;
    regs::PWRCFG |= 0x10UL;

    regs::URSTCON |= (kUrstFuncReset | kUrstPhyReset);
    board::delay_us(150);
    regs::URSTCON &= ~(kUrstFuncReset | kUrstPhyReset);
    board::delay_us(150);

    configure_endpoints();

    // Connect D+ pull-up to begin host enumeration.
    regs::UCLKCON |= 0x80000000UL;
    s_initialized = true;
}

void shutdown() {
    if (!s_initialized) return;
    regs::USB2_EIER = 0U;
    regs::USB2_EIR = 0x1FFU;

    regs::PHYPWR |= 0x01UL;
    regs::UCLKCON &= ~0x80000000UL;
    regs::MISCCR |= 0x1000UL;
    regs::PWRCFG &= ~0x10UL;
    regs::HCLKCON &= ~0x1800UL;
    regs::GPHDAT &= ~(1UL << 14);

    s_initialized = false;
    s_configured = false;
    s_ep1_busy = false;
    board::delay_us(15000);
}

bool is_initialized() { return s_initialized; }

void poll_events() {
    if (!s_initialized) return;

    const uint32_t ssr = regs::USB2_SSR;
    if (ssr == 0xFFFFFFFFUL) return;

    if ((ssr & kSsrHfRes) != 0U) {
        regs::USB2_SSR = kSsrHfRes;
        s_configured = false;
        s_high_speed = false;
        s_ep_mps = 64U;
        ++s_reset_gen;
        configure_endpoints();
        return;
    }
    if ((ssr & kSsrSde) != 0U) {
        regs::USB2_SSR = kSsrSde;
        update_speed();
    }
    if ((ssr & kSsrHfSusp) != 0U) {
        regs::USB2_SSR = kSsrHfSusp;
    }
    if ((ssr & kSsrHfRm) != 0U) {
        regs::USB2_SSR = kSsrHfRm;
    }
    if ((ssr & 0xFC80U) != 0U) {
        regs::USB2_SSR = (ssr & 0xFC80U);
    }

    for (int iter = 0; iter < 8; ++iter) {
        const uint32_t eir = regs::USB2_EIR & 0x1FFU;
        if ((eir & 0x03U) == 0U) break;
        if ((eir & 0x01U) != 0U) {
            handle_ep0();
            regs::USB2_EIR = 0x01U;
        }
        if ((eir & 0x02U) != 0U) {
            handle_ep1();
            regs::USB2_EIR = 0x02U;
        }
    }
}

bool is_configured() { return s_configured; }
bool is_high_speed() { return s_high_speed; }
uint16_t max_packet_size() { return s_ep_mps; }

uint32_t try_read_bulk(uint8_t *dst, uint32_t max_len) {
    if (!s_initialized || !s_configured || !dst || max_len == 0U) return 0U;

    if (s_ep2_stash_off < s_ep2_stash_len) {
        uint32_t avail = s_ep2_stash_len - s_ep2_stash_off;
        uint32_t take = (avail < max_len) ? avail : max_len;
        memcpy(dst, s_ep2_stash + s_ep2_stash_off, take);
        s_ep2_stash_off += take;
        if (s_ep2_stash_off >= s_ep2_stash_len) {
            s_ep2_stash_off = 0U;
            s_ep2_stash_len = 0U;
        }
        return take;
    }

    regs::USB2_IR = 2U;
    if ((regs::USB2_ESR & kEsrRps) == 0U) return 0U;

    if (max_len >= s_ep_mps) {
        uint32_t got = ep2_read_packet_into(dst, max_len);
        regs::USB2_EIR = 0x04U;
        return (got < max_len) ? got : max_len;
    }

    const uint32_t got = ep2_read_packet_into(s_ep2_stash, sizeof(s_ep2_stash));
    regs::USB2_EIR = 0x04U;
    if (got == 0U) return 0U;
    const uint32_t take = (got < max_len) ? got : max_len;
    memcpy(dst, s_ep2_stash, take);
    if (got > take) {
        s_ep2_stash_off = take;
        s_ep2_stash_len = (got <= sizeof(s_ep2_stash)) ? got : sizeof(s_ep2_stash);
    }
    return take;
}

bool read_bulk_exact(uint8_t *dst, uint32_t total_len, ProgressCb cb, void *ctx) {
    const uint32_t start_gen = s_reset_gen;
    uint32_t done = 0U;
    uint32_t next_cb = 65536U;
    while (done < total_len) {
        poll_events();
        if (!s_configured || s_reset_gen != start_gen || !board::usb_vbus_present()) {
            return false;
        }
        const uint32_t n = try_read_bulk(dst + done, total_len - done);
        if (n > 0U) {
            done += n;
            if (cb && (done >= next_cb || done == total_len)) {
                cb(done, total_len, ctx);
                next_cb = done + 65536U;
            }
        }
    }
    return true;
}

bool write_bulk_exact(const uint8_t *src, uint32_t total_len) {
    if (!s_initialized || !s_configured) return false;
    uint32_t sent = 0U;
    while (sent < total_len) {
        if (!wait_ep1_ready()) return false;
        uint32_t chunk = total_len - sent;
        if (chunk > s_ep_mps) chunk = s_ep_mps;

        regs::USB2_IR = 1U;
        regs::USB2_BWCR = chunk;
        for (uint32_t i = 0U; i < chunk; i += 2U) {
            uint16_t hw = src[sent + i];
            if (i + 1U < chunk) {
                hw |= static_cast<uint16_t>(src[sent + i + 1U]) << 8;
            }
            regs::USB2_EP1BR = hw;
        }
        s_ep1_busy = true;
        sent += chunk;
    }
    return wait_ep1_ready();
}

void flush_tx(uint32_t timeout_ms) {
    if (!s_initialized) return;
    for (uint32_t i = 0U; i < timeout_ms; ++i) {
        poll_events();
        if (!s_ep1_busy) break;
        board::delay_us(1000);
    }
    board::delay_us(20000);
}

}  // namespace flint::prime_revc::usb
