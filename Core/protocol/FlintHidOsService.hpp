#pragma once

#include <stddef.h>
#include <stdint.h>

#include "CalcEngine.h"
#include "protocol/FlintHidFileService.hpp"
#include "protocol/FlintHidProtocol.hpp"
#include "protocol/FlintHidService.hpp"
#include "protocol/FlintHidWire.hpp"

namespace flint::protocol {

struct FhidOsPlatformOps {
    void *ctx = nullptr;
    FhidModel model = FhidModel::Unknown;
    bool (*send_report)(const uint8_t report[kFhidReportSize], void *ctx) = nullptr;
    void (*fill_info)(FhidDeviceInfo &info, void *ctx) = nullptr;
    void (*reboot)(void *ctx) = nullptr;
    void (*reboot_bootloader)(void *ctx) = nullptr;
    void (*power_off)(void *ctx) = nullptr;
    bool (*file_read_enabled)(void *ctx) = nullptr;
    bool (*file_write_enabled)(void *ctx) = nullptr;
};

class FlintHidOsService {
public:
    explicit FlintHidOsService(const FhidOsPlatformOps &ops) noexcept;

    void reset() noexcept;
    void handle_report(const uint8_t *raw, size_t size = wire::kReportSize) noexcept;

private:
    static bool send_thunk(const uint8_t report[kFhidReportSize], void *ctx) noexcept;
    static void dispatch_thunk(const wire::Request &req, void *ctx) noexcept;
    void dispatch_message(const wire::Request &req, wire::Send send, void *send_ctx) noexcept;
    void fill_info(FhidDeviceInfo &info) noexcept;
    void handle_power(const wire::Request &req, wire::Send send, void *send_ctx) noexcept;
    void handle_calc_start(const wire::Request &req, wire::Send send, void *send_ctx) noexcept;
    void handle_calc_poll(const wire::Request &req, wire::Send send, void *send_ctx) noexcept;
    void handle_calc_cancel(const wire::Request &req, wire::Send send, void *send_ctx) noexcept;
    void drain_reset_calc() noexcept;

    FhidOsPlatformOps m_ops;
    wire::Server m_server;
    wire::FlintHidFileService m_files;
    wire::StreamService m_streams;
    bool m_calc_owned = false;
    bool m_calc_draining = false;
    bool m_calc_canceled = false;
    uint8_t m_calc_body[sizeof(FhidCalcEvalRespHdr) + (CALC_OUT_MAX - 1U) * 2U]{};
};

}  // namespace flint::protocol
