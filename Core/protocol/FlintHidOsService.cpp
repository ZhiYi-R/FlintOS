/**
 * @file Core/protocol/FlintHidOsService.cpp
 * @brief Shared Stage-3 OS FHID v1 command dispatcher implementation.
 */
#include "protocol/FlintHidOsService.hpp"

#include <string.h>

#include "services/RemoteCalc.hpp"

namespace flint::protocol {

void FlintHidOsService::reset() noexcept {
    m_asm.reset();
}

void FlintHidOsService::handle_report(const uint8_t raw[kFhidReportSize]) noexcept {
    if (!m_ops.send_report) return;
    FhidPacket pkt{};
    if (!parse_packet(raw, pkt)) return;

    // Allow control/abort commands immediately without clobbering multi-packet reassembly?
    // Since requests are serialized per host session, check single-packet CalcAbort directly.
    if (pkt.cmd == static_cast<uint8_t>(FhidCmd::CalcAbort) &&
        (pkt.flags & (kFhidFlagFirst | kFhidFlagLast)) == (kFhidFlagFirst | kFhidFlagLast)) {
        handle_calc_abort();
        return;
    }

    if (!m_asm.feed(pkt)) return;
    if (m_asm.overflow()) {
        (void)send_status_resp(m_ops.send_report, m_ops.ctx, m_asm.cmd(), 0U, FhidStatus::BadArg);
        m_asm.reset();
        return;
    }
    dispatch_message(m_asm.cmd(), m_asm.data(), m_asm.length());
    m_asm.reset();
}

void FlintHidOsService::dispatch_message(uint8_t cmd, const uint8_t *data, size_t len) noexcept {
    switch (static_cast<FhidCmd>(cmd)) {
    case FhidCmd::Ping:
        handle_ping();
        return;
    case FhidCmd::GetInfo:
        handle_get_info();
        return;
    case FhidCmd::CalcEval:
        handle_calc_eval(data, len);
        return;
    case FhidCmd::CalcStatus:
        handle_calc_status();
        return;
    case FhidCmd::CalcAbort:
        handle_calc_abort();
        return;
    case FhidCmd::Reboot:
        (void)send_status_resp(m_ops.send_report, m_ops.ctx, cmd, 0U, FhidStatus::Ok);
        if (m_ops.reboot) m_ops.reboot(m_ops.ctx);
        return;
    case FhidCmd::RebootBootloader:
        (void)send_status_resp(m_ops.send_report, m_ops.ctx, cmd, 0U, FhidStatus::Ok);
        if (m_ops.reboot_bootloader) m_ops.reboot_bootloader(m_ops.ctx);
        return;
    case FhidCmd::PowerOff:
        (void)send_status_resp(m_ops.send_report, m_ops.ctx, cmd, 0U, FhidStatus::Ok);
        if (m_ops.power_off) m_ops.power_off(m_ops.ctx);
        return;
    default:
        (void)send_status_resp(m_ops.send_report, m_ops.ctx, cmd, 0U, FhidStatus::Unsupported);
        return;
    }
}

void FlintHidOsService::handle_ping() noexcept {
    FhidDeviceInfo info{};
    if (m_ops.fill_info) m_ops.fill_info(info, m_ops.ctx);

    FhidPingResp resp{};
    resp.status = static_cast<uint8_t>(FhidStatus::Ok);
    resp.model_id = static_cast<uint8_t>(m_ops.model);
    resp.stage = static_cast<uint8_t>(FhidStage::Os);
    resp.proto_ver = kFhidProtoVer16;
    resp.caps = info.caps;

    FhidPacket pkt{};
    init_packet(pkt, static_cast<uint8_t>(static_cast<uint8_t>(FhidCmd::Ping) | kFhidRespBit),
                0U, kFhidFlagFirst | kFhidFlagLast, &resp, sizeof(resp));
    (void)m_ops.send_report(reinterpret_cast<const uint8_t *>(&pkt), m_ops.ctx);
}

void FlintHidOsService::handle_get_info() noexcept {
    FhidDeviceInfo info{};
    info.proto_ver = kFhidProtoVer16;
    info.model_id = static_cast<uint8_t>(m_ops.model);
    info.stage = static_cast<uint8_t>(FhidStage::Os);
    if (m_ops.fill_info) m_ops.fill_info(info, m_ops.ctx);
    (void)send_message_resp(m_ops.send_report, m_ops.ctx,
                            static_cast<uint8_t>(FhidCmd::GetInfo),
                            FhidStatus::Ok, &info, sizeof(info));
}

void FlintHidOsService::handle_calc_status() noexcept {
    FhidCalcStatusResp resp{};
    resp.status = static_cast<uint8_t>(FhidStatus::Ok);
    resp.busy = flint::services::remote_calc::is_busy() ? 1U : 0U;
    resp.calc_active = flint::services::remote_calc::is_calc_active() ? 1U : 0U;
    FhidPacket pkt{};
    init_packet(pkt, static_cast<uint8_t>(static_cast<uint8_t>(FhidCmd::CalcStatus) | kFhidRespBit),
                0U, kFhidFlagFirst | kFhidFlagLast, &resp, sizeof(resp));
    (void)m_ops.send_report(reinterpret_cast<const uint8_t *>(&pkt), m_ops.ctx);
}

void FlintHidOsService::handle_calc_abort() noexcept {
    flint::services::remote_calc::request_abort();
    (void)send_status_resp(m_ops.send_report, m_ops.ctx,
                           static_cast<uint8_t>(FhidCmd::CalcAbort), 0U, FhidStatus::Ok);
}

void FlintHidOsService::handle_calc_eval(const uint8_t *data, size_t len) noexcept {
    const uint8_t cmd = static_cast<uint8_t>(FhidCmd::CalcEval);
    if (!data || len < sizeof(FhidCalcEvalReqHdr)) {
        (void)send_status_resp(m_ops.send_report, m_ops.ctx, cmd, 0U, FhidStatus::BadArg);
        return;
    }

    FhidCalcEvalReqHdr hdr{};
    memcpy(&hdr, data, sizeof(hdr));
    if (hdr.expr_len == 0U || hdr.expr_len >= CALC_EXPR_MAX ||
        sizeof(hdr) + hdr.expr_len > len) {
        (void)send_status_resp(m_ops.send_report, m_ops.ctx, cmd, 0U, FhidStatus::BadArg);
        return;
    }

    flint::services::remote_calc::Request req{};
    req.approx = (hdr.flags & kCalcFlagApprox) != 0U;
    req.has_deg_override = (hdr.flags & kCalcFlagHasDegOverride) != 0U;
    req.deg_override = (hdr.flags & kCalcFlagDegValue) != 0U;
    memcpy(req.expr, data + sizeof(hdr), hdr.expr_len);
    req.expr[hdr.expr_len] = '\0';

    if (!flint::services::remote_calc::submit(req)) {
        (void)send_status_resp(m_ops.send_report, m_ops.ctx, cmd, 0U, FhidStatus::Busy);
        return;
    }

    const uint32_t timeout_ms = m_ops.calc_timeout_ms ? m_ops.calc_timeout_ms(m_ops.ctx) : 60000U;
    uint32_t waited_ms = 0U;
    flint::services::remote_calc::Response r{};
    while (!flint::services::remote_calc::take_done(r)) {
        if (m_ops.is_connected && !m_ops.is_connected(m_ops.ctx)) {
            flint::services::remote_calc::request_abort();
            return;
        }
        if (waited_ms >= timeout_ms) {
            flint::services::remote_calc::request_abort();
            (void)send_status_resp(m_ops.send_report, m_ops.ctx, cmd, 0U, FhidStatus::Timeout);
            return;
        }
        if (m_ops.poll_and_sleep) m_ops.poll_and_sleep(10U, m_ops.ctx);
        waited_ms += 10U;
    }

    const size_t out_len = strnlen(r.output, CALC_OUT_MAX - 1U);
    const size_t alt_len = strnlen(r.alternate, CALC_OUT_MAX - 1U);

    FhidCalcEvalRespHdr rhdr{};
    rhdr.calc_status = static_cast<uint8_t>(r.calc_status);
    rhdr.is_approx = r.is_approx ? 1U : 0U;
    rhdr.out_len = static_cast<uint16_t>(out_len);
    rhdr.alt_len = static_cast<uint16_t>(alt_len);
    rhdr.elapsed_ms = r.elapsed_ms;

    uint8_t body[sizeof(FhidCalcEvalRespHdr) + (CALC_OUT_MAX - 1U) * 2U]{};
    memcpy(body, &rhdr, sizeof(rhdr));
    if (out_len > 0U) memcpy(body + sizeof(rhdr), r.output, out_len);
    if (alt_len > 0U) memcpy(body + sizeof(rhdr) + out_len, r.alternate, alt_len);

    (void)send_message_resp(m_ops.send_report, m_ops.ctx, cmd, FhidStatus::Ok,
                            body, sizeof(rhdr) + out_len + alt_len);
}

}  // namespace flint::protocol
