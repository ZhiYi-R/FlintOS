/**
 * @file Core/protocol/FlintHidOsService.hpp
 * @brief Shared Stage-3 OS FHID v1 command dispatcher for Prime Rev.C and HP 39GII.
 */
#pragma once

#include <stdint.h>

#include "protocol/FlintHidProtocol.hpp"

namespace flint::protocol {

struct FhidOsPlatformOps {
    void *ctx = nullptr;
    FhidModel model = FhidModel::Unknown;
    bool (*send_report)(const uint8_t report[kFhidReportSize], void *ctx) = nullptr;
    bool (*is_connected)(void *ctx) = nullptr;
    void (*poll_and_sleep)(uint32_t ms, void *ctx) = nullptr;
    void (*fill_info)(FhidDeviceInfo &info, void *ctx) = nullptr;
    void (*reboot)(void *ctx) = nullptr;
    void (*reboot_bootloader)(void *ctx) = nullptr;
    void (*power_off)(void *ctx) = nullptr;
    uint32_t (*calc_timeout_ms)(void *ctx) = nullptr;  // default 60000 ms if null
};

class FlintHidOsService {
public:
    explicit FlintHidOsService(const FhidOsPlatformOps &ops) noexcept : m_ops(ops) {}

    void reset() noexcept;
    void handle_report(const uint8_t raw[kFhidReportSize]) noexcept;

private:
    void dispatch_message(uint8_t cmd, const uint8_t *data, size_t len) noexcept;
    void handle_ping() noexcept;
    void handle_get_info() noexcept;
    void handle_calc_eval(const uint8_t *data, size_t len) noexcept;
    void handle_calc_status() noexcept;
    void handle_calc_abort() noexcept;

    FhidOsPlatformOps m_ops;
    FhidMsgAssembler<256U> m_asm;
};

}  // namespace flint::protocol
