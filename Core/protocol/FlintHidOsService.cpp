#include "protocol/FlintHidOsService.hpp"

#include <string.h>

#include "services/RemoteCalc.hpp"

namespace flint::protocol {

namespace {

using wire::Command;
using wire::Status;

}  // namespace

FlintHidOsService::FlintHidOsService(const FhidOsPlatformOps &ops) noexcept
    : m_ops(ops),
      m_files(wire::FileServiceOps{ops.ctx, ops.file_read_enabled, ops.file_write_enabled}),
      m_streams(m_files.stream_ops()) {}

void FlintHidOsService::reset() noexcept {
    m_server.reset();
    m_streams.reset();
    m_files.reset();
    if (m_calc_owned) {
        flint::services::remote_calc::Response done{};
        if (flint::services::remote_calc::take_done(done)) {
            m_calc_draining = false;
        } else {
            flint::services::remote_calc::request_abort();
            m_calc_draining = true;
        }
        m_calc_owned = false;
    }
    m_calc_canceled = false;
}

void FlintHidOsService::drain_reset_calc() noexcept {
    if (!m_calc_draining) return;
    flint::services::remote_calc::Response done{};
    if (flint::services::remote_calc::take_done(done)) {
        m_calc_draining = false;
    }
}

void FlintHidOsService::handle_report(const uint8_t *raw, size_t size) noexcept {
    drain_reset_calc();
    if (m_ops.send_report == nullptr) return;
    m_server.receive(raw, size, send_thunk, dispatch_thunk, this);
}

bool FlintHidOsService::send_thunk(const uint8_t report[kFhidReportSize], void *ctx) noexcept {
    auto *self = static_cast<FlintHidOsService *>(ctx);
    return self->m_ops.send_report != nullptr && self->m_ops.send_report(report, self->m_ops.ctx);
}

void FlintHidOsService::dispatch_thunk(const wire::Request &req, void *ctx) noexcept {
    auto *self = static_cast<FlintHidOsService *>(ctx);
    self->dispatch_message(req, send_thunk, self);
}

void FlintHidOsService::fill_info(FhidDeviceInfo &info) noexcept {
    memset(&info, 0, sizeof(info));
    info.proto_ver = wire::kProtocolVersion;
    info.model_id = static_cast<uint8_t>(m_ops.model);
    info.stage = static_cast<uint8_t>(FhidStage::Os);
    if (m_ops.fill_info != nullptr) m_ops.fill_info(info, m_ops.ctx);
    info.proto_ver = wire::kProtocolVersion;
    info.model_id = static_cast<uint8_t>(m_ops.model);
    info.stage = static_cast<uint8_t>(FhidStage::Os);
}

void FlintHidOsService::dispatch_message(const wire::Request &req, wire::Send send, void *send_ctx) noexcept {
    drain_reset_calc();
    if (m_streams.dispatch(req, send, send_ctx)) return;
    if (m_files.dispatch(req, send, send_ctx, m_streams.active())) return;

    switch (req.command) {
    case Command::Hello: {
        if (req.size != 0U) {
            (void)wire::respond(send, send_ctx, req, Status::BadArg);
            return;
        }
        FhidDeviceInfo info{};
        fill_info(info);
        (void)wire::send_hello(send, send_ctx, req, info);
        return;
    }
    case Command::Info: {
        if (req.size != 0U) {
            (void)wire::respond(send, send_ctx, req, Status::BadArg);
            return;
        }
        FhidDeviceInfo info{};
        fill_info(info);
        (void)wire::respond(send, send_ctx, req, Status::Ok, &info, sizeof(info));
        return;
    }
    case Command::Power:
        handle_power(req, send, send_ctx);
        return;
    case Command::CalcStart:
        handle_calc_start(req, send, send_ctx);
        return;
    case Command::CalcPoll:
        handle_calc_poll(req, send, send_ctx);
        return;
    case Command::CalcCancel:
        handle_calc_cancel(req, send, send_ctx);
        return;
    default:
        (void)wire::respond(send, send_ctx, req, Status::Unsupported);
        return;
    }
}

void FlintHidOsService::handle_power(const wire::Request &req, wire::Send send, void *send_ctx) noexcept {
    if (m_streams.active()) {
        (void)wire::respond(send, send_ctx, req, Status::Busy);
        return;
    }
    if (req.size != 1U) {
        (void)wire::respond(send, send_ctx, req, Status::BadArg);
        return;
    }
    const auto action = static_cast<wire::PowerAction>(req.data[0]);
    void (*callback)(void *) = nullptr;
    switch (action) {
    case wire::PowerAction::Reboot: callback = m_ops.reboot; break;
    case wire::PowerAction::Bootloader: callback = m_ops.reboot_bootloader; break;
    case wire::PowerAction::Off: callback = m_ops.power_off; break;
    default: break;
    }
    if (req.data[0] < static_cast<uint8_t>(wire::PowerAction::Reboot) ||
        req.data[0] > static_cast<uint8_t>(wire::PowerAction::Off)) {
        (void)wire::respond(send, send_ctx, req, Status::BadArg);
        return;
    }
    if (callback == nullptr) {
        (void)wire::respond(send, send_ctx, req, Status::Unsupported);
        return;
    }
    if (wire::respond(send, send_ctx, req, Status::Ok)) {
        callback(m_ops.ctx);
    }
}

void FlintHidOsService::handle_calc_start(const wire::Request &req, wire::Send send, void *send_ctx) noexcept {
    namespace rc = flint::services::remote_calc;
    if (req.size < 4U) {
        (void)wire::respond(send, send_ctx, req, Status::BadArg);
        return;
    }
    const uint8_t flags = req.data[0];
    const uint16_t len = wire::load16(req.data + 2);
    if (req.data[1] != 0U || len == 0U || len >= CALC_EXPR_MAX || req.size != 4U + len ||
        (flags & ~(kCalcFlagApprox | kCalcFlagHasDegOverride | kCalcFlagDegValue | kCalcFlagSyncHistory)) != 0U ||
        memchr(req.data + 4U, 0, len) != nullptr) {
        (void)wire::respond(send, send_ctx, req, Status::BadArg);
        return;
    }

    rc::Request calc{};
    calc.approx = (flags & kCalcFlagApprox) != 0U;
    calc.has_deg_override = (flags & kCalcFlagHasDegOverride) != 0U;
    calc.deg_override = (flags & kCalcFlagDegValue) != 0U;
    memcpy(calc.expr, req.data + 4U, len);
    calc.expr[len] = '\0';

    if (m_calc_owned && m_calc_canceled) {
        rc::Response stale{};
        if (rc::take_done(stale)) {
            m_calc_owned = false;
            m_calc_canceled = false;
        }
    }

    if (!rc::submit(calc)) {
        (void)wire::respond(send, send_ctx, req, Status::Busy);
        return;
    }
    m_calc_owned = true;
    m_calc_canceled = false;
    (void)wire::respond(send, send_ctx, req, Status::Ok);
}

void FlintHidOsService::handle_calc_poll(const wire::Request &req, wire::Send send, void *send_ctx) noexcept {
    namespace rc = flint::services::remote_calc;
    if (req.size != 0U) {
        (void)wire::respond(send, send_ctx, req, Status::BadArg);
        return;
    }
    if (!m_calc_owned) {
        (void)wire::respond(send, send_ctx, req, Status::NotFound);
        return;
    }

    rc::Response result{};
    if (!rc::take_done(result)) {
        (void)wire::respond(send, send_ctx, req, Status::Busy);
        return;
    }
    m_calc_owned = false;
    m_calc_canceled = false;

    const size_t out_len = strnlen(result.output, CALC_OUT_MAX - 1U);
    const size_t alt_len = strnlen(result.alternate, CALC_OUT_MAX - 1U);
    FhidCalcEvalRespHdr hdr{};
    hdr.calc_status = static_cast<uint8_t>(result.calc_status);
    hdr.is_approx = result.is_approx ? 1U : 0U;
    hdr.out_len = static_cast<uint16_t>(out_len);
    hdr.alt_len = static_cast<uint16_t>(alt_len);
    hdr.elapsed_ms = result.elapsed_ms;

    memcpy(m_calc_body, &hdr, sizeof(hdr));
    if (out_len > 0U) memcpy(m_calc_body + sizeof(hdr), result.output, out_len);
    if (alt_len > 0U) memcpy(m_calc_body + sizeof(hdr) + out_len, result.alternate, alt_len);
    (void)wire::respond(send, send_ctx, req, Status::Ok,
                        m_calc_body, sizeof(hdr) + out_len + alt_len);
}

void FlintHidOsService::handle_calc_cancel(const wire::Request &req, wire::Send send, void *send_ctx) noexcept {
    if (req.size != 0U) {
        (void)wire::respond(send, send_ctx, req, Status::BadArg);
        return;
    }
    if (m_calc_owned) {
        m_calc_canceled = true;
        flint::services::remote_calc::request_abort();
    }
    (void)wire::respond(send, send_ctx, req, Status::Ok);
}

}  // namespace flint::protocol
