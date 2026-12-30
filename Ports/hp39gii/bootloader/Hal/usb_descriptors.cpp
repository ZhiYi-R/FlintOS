/**
 * @file Ports/hp39gii/bootloader/Hal/usb_descriptors.cpp
 * @brief TinyUSB HID device and configuration descriptors.
 */

#include "tusb.h"
#include "protocol/FlintHidProtocol.hpp"

namespace {

constexpr uint8_t kEpHidOut = 0x01U;
constexpr uint8_t kEpHidIn = 0x81U;
constexpr uint8_t kItfHid = 0U;
constexpr uint16_t kConfigTotalLen = TUD_CONFIG_DESC_LEN + TUD_HID_INOUT_DESC_LEN;

const tusb_desc_device_t desc_device = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = 0,
    .bDeviceSubClass = 0,
    .bDeviceProtocol = 0,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = flint::protocol::kUsbVid,
    .idProduct = flint::protocol::kUsbPidHp39giiHid,
    .bcdDevice = 0x0100,
    .iManufacturer = 0x01,
    .iProduct = 0x02,
    .iSerialNumber = 0x03,
    .bNumConfigurations = 0x01,
};

const uint8_t desc_fs_configuration[] = {
    TUD_CONFIG_DESCRIPTOR(1, 1, 0, kConfigTotalLen, TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP, 500),
    TUD_HID_INOUT_DESCRIPTOR(kItfHid, 4, HID_PROTOCOL_NONE,
                             sizeof(flint::protocol::kHidReportDescriptor),
                             kEpHidOut, kEpHidIn, 64, 1),
};

#if TUD_OPT_HIGH_SPEED
const uint8_t desc_hs_configuration[] = {
    TUD_CONFIG_DESCRIPTOR(1, 1, 0, kConfigTotalLen, TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP, 500),
    TUD_HID_INOUT_DESCRIPTOR(kItfHid, 4, HID_PROTOCOL_NONE,
                             sizeof(flint::protocol::kHidReportDescriptor),
                             kEpHidOut, kEpHidIn, 64, 1),
};
#endif

const char *const string_desc_arr[] = {
    (const char[]){0x09, 0x04},
    "HP",
    "HP 39GII",
    "CNA00000000",
    "FlintOS HID",
};

CFG_TUSB_MEM_SECTION CFG_TUSB_MEM_ALIGN uint16_t desc_str[32];

}  // namespace

uint8_t const *tud_descriptor_device_cb(void) {
    return reinterpret_cast<uint8_t const *>(&desc_device);
}

uint8_t const *tud_hid_descriptor_report_cb(void) {
    return flint::protocol::kHidReportDescriptor;
}

uint8_t const *tud_descriptor_configuration_cb(uint8_t index) {
    (void)index;
#if TUD_OPT_HIGH_SPEED
    return tud_speed_get() == TUSB_SPEED_HIGH ? desc_hs_configuration : desc_fs_configuration;
#else
    return desc_fs_configuration;
#endif
}

uint16_t const *tud_descriptor_string_cb(uint8_t index, uint16_t langid) {
    (void)langid;
    uint8_t chr_count = 0;
    if (index == 0) {
        memcpy(&desc_str[1], string_desc_arr[0], 2);
        chr_count = 1;
    } else {
        if (!(index < sizeof(string_desc_arr) / sizeof(string_desc_arr[0]))) return nullptr;
        const char *str = string_desc_arr[index];
        chr_count = strlen(str);
        if (chr_count > 31U) chr_count = 31U;
        for (uint8_t i = 0U; i < chr_count; i++) desc_str[1 + i] = static_cast<uint16_t>(str[i]);
    }
    desc_str[0] = static_cast<uint16_t>((TUSB_DESC_STRING << 8) | (2U * chr_count + 2U));
    return desc_str;
}
