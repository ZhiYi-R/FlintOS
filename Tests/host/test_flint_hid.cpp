#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "pal/os.hpp"
#include "protocol/FlintHidOsService.hpp"
#include "protocol/FlintHidProtocol.hpp"
#include "services/RemoteCalc.hpp"

// Stub critical sections for host unit tests
namespace flint::pal::os {
void enter_critical() {}
void exit_critical() {}
}  // namespace flint::pal::os

namespace {

using namespace flint::protocol;
namespace rc = flint::services::remote_calc;

struct SpyTransport {
    std::vector<std::vector<uint8_t>> tx;
    int reboots = 0;
    int reboot_bls = 0;
    int poweroffs = 0;
    bool complete_on_poll = false;
    bool abort_on_poll = false;
    uint32_t polls = 0;
    bool connected = true;

    static bool send_cb(const uint8_t report[kFhidReportSize], void *ctx) {
        auto *self = static_cast<SpyTransport *>(ctx);
        self->tx.emplace_back(report, report + kFhidReportSize);
        return true;
    }

    static bool connected_cb(void *ctx) {
        return static_cast<SpyTransport *>(ctx)->connected;
    }

    static void poll_cb(uint32_t, void *ctx) {
        auto *self = static_cast<SpyTransport *>(ctx);
        self->polls++;
        if (self->complete_on_poll) {
            rc::Request req{};
            if (rc::take_pending(req)) {
                CalcEvalResult r{};
                r.status = CALC_OK;
                r.is_approx = req.approx;
                r.elapsed_ms = 42U;
                std::snprintf(r.output, sizeof(r.output), "ans(%s)", req.expr);
                std::snprintf(r.alternate, sizeof(r.alternate), "1.5");
                rc::complete(r);
            }
        }
        if (self->abort_on_poll && self->polls == 2U) {
            rc::request_abort();
            CalcEvalResult r{};
            r.status = CALC_ERR_ABORTED;
            std::strncpy(r.output, "Cancelled", sizeof(r.output) - 1U);
            rc::complete(r);
        }
    }

    static void fill_info_cb(FhidDeviceInfo &info, void *) {
        info.caps = kCapInfo | kCapRemoteCalc | kCapReboot | kCapPowerOff | kCapRebootBootloader;
        info.cpu_hz = 400000000U;
        info.hclk_hz = 133000000U;
        info.pclk_hz = 66000000U;
        info.batt_mv = 4050U;
        info.heap_free_bytes = 24U * 1024U * 1024U;
        info.heap_total_bytes = 26U * 1024U * 1024U;
        info.storage_free_kb = 20000U;
        info.storage_total_kb = 32000U;
        copy_cstr(info.fw_version, sizeof(info.fw_version), "test-fw");
        copy_cstr(info.platform_name, sizeof(info.platform_name), "HP Prime Rev.C");
    }

    static void reboot_cb(void *ctx) { static_cast<SpyTransport *>(ctx)->reboots++; }
    static void reboot_bl_cb(void *ctx) { static_cast<SpyTransport *>(ctx)->reboot_bls++; }
    static void poweroff_cb(void *ctx) { static_cast<SpyTransport *>(ctx)->poweroffs++; }
};

std::vector<uint8_t> assemble_resp(const std::vector<std::vector<uint8_t>> &tx, uint8_t want_cmd,
                                   uint8_t &out_status) {
    FhidMsgAssembler<1024U> asm_;
    for (const auto &raw : tx) {
        FhidPacket pkt{};
        assert(parse_packet(raw.data(), pkt));
        if (pkt.cmd != static_cast<uint8_t>(want_cmd | kFhidRespBit)) continue;
        if (asm_.feed(pkt)) {
            assert(!asm_.overflow());
            assert(asm_.length() >= 1U);
            out_status = asm_.data()[0];
            return std::vector<uint8_t>(asm_.data() + 1, asm_.data() + asm_.length());
        }
    }
    assert(false && "response not assembled");
    return {};
}

void send_msg(FlintHidOsService &svc, FhidCmd cmd, const uint8_t *data, size_t len) {
    if (len == 0U) {
        FhidPacket pkt{};
        init_packet(pkt, static_cast<uint8_t>(cmd), 0U, kFhidFlagFirst | kFhidFlagLast, nullptr, 0U);
        svc.handle_report(reinterpret_cast<const uint8_t *>(&pkt));
        return;
    }
    size_t off = 0U;
    uint8_t seq = 0U;
    while (off < len) {
        const size_t take = (len - off < kFhidMaxPayload) ? (len - off) : kFhidMaxPayload;
        uint8_t flags = 0U;
        if (off == 0U) flags |= kFhidFlagFirst;
        if (off + take >= len) flags |= kFhidFlagLast;
        FhidPacket pkt{};
        init_packet(pkt, static_cast<uint8_t>(cmd), seq++, flags, data + off, static_cast<uint16_t>(take));
        svc.handle_report(reinterpret_cast<const uint8_t *>(&pkt));
        off += take;
    }
}

void test_crc32_and_framing() {
    const uint8_t sample[] = "123456789";
    assert(crc32_ieee(0U, sample, 9U) == 0xCBF43926UL);

    // Split crc32 across two chunks
    uint32_t c = crc32_ieee(0U, sample, 4U);
    c = crc32_ieee(c, sample + 4U, 5U);
    assert(c == 0xCBF43926UL);

    FhidPacket pkt{};
    init_packet(pkt, 0x02U, 3U, kFhidFlagFirst | kFhidFlagLast, sample, 9U);
    FhidPacket parsed{};
    assert(parse_packet(reinterpret_cast<const uint8_t *>(&pkt), parsed));
    assert(parsed.cmd == 0x02U && parsed.seq == 3U && parsed.payload_len == 9U);
    assert(std::memcmp(parsed.payload, sample, 9U) == 0);
}

void test_os_service() {
    rc::reset();
    rc::set_calc_active(true);

    SpyTransport spy{};
    FhidOsPlatformOps ops{
        .ctx = &spy,
        .model = FhidModel::HpPrimeRevC,
        .send_report = SpyTransport::send_cb,
        .is_connected = SpyTransport::connected_cb,
        .poll_and_sleep = SpyTransport::poll_cb,
        .fill_info = SpyTransport::fill_info_cb,
        .reboot = SpyTransport::reboot_cb,
        .reboot_bootloader = SpyTransport::reboot_bl_cb,
        .power_off = SpyTransport::poweroff_cb,
        .calc_timeout_ms = nullptr,
    };
    FlintHidOsService svc(ops);

    // Ping
    send_msg(svc, FhidCmd::Ping, nullptr, 0U);
    uint8_t st = 0xFFU;
    auto body = assemble_resp(spy.tx, static_cast<uint8_t>(FhidCmd::Ping), st);
    assert(st == static_cast<uint8_t>(FhidStatus::Ok));
    assert(body[0] == static_cast<uint8_t>(FhidModel::HpPrimeRevC));
    assert(body[1] == static_cast<uint8_t>(FhidStage::Os));

    // GetInfo (multi-packet 128B)
    spy.tx.clear();
    send_msg(svc, FhidCmd::GetInfo, nullptr, 0U);
    assert(spy.tx.size() == 3U);
    body = assemble_resp(spy.tx, static_cast<uint8_t>(FhidCmd::GetInfo), st);
    assert(st == static_cast<uint8_t>(FhidStatus::Ok));
    assert(body.size() == sizeof(FhidDeviceInfo));
    FhidDeviceInfo info{};
    std::memcpy(&info, body.data(), sizeof(info));
    assert(info.cpu_hz == 400000000U);
    assert(info.batt_mv == 4050U);
    assert(std::string(info.fw_version) == "test-fw");
    assert(std::string(info.platform_name) == "HP Prime Rev.C");

    // CalcStatus idle
    spy.tx.clear();
    send_msg(svc, FhidCmd::CalcStatus, nullptr, 0U);
    body = assemble_resp(spy.tx, static_cast<uint8_t>(FhidCmd::CalcStatus), st);
    assert(st == static_cast<uint8_t>(FhidStatus::Ok));
    assert(body[0] == 0U && body[1] == 1U);

    // CalcEval multi-packet expression
    spy.tx.clear();
    spy.complete_on_poll = true;
    const std::string expr = "integrate(x^2+sin(x)+cos(x)+tan(x)+exp(x)+ln(x+1)+1,x,0,10)";
    assert(expr.size() > kFhidMaxPayload - sizeof(FhidCalcEvalReqHdr));
    std::vector<uint8_t> req(sizeof(FhidCalcEvalReqHdr) + expr.size());
    FhidCalcEvalReqHdr rhdr{kCalcFlagApprox, 0U, static_cast<uint16_t>(expr.size())};
    std::memcpy(req.data(), &rhdr, sizeof(rhdr));
    std::memcpy(req.data() + sizeof(rhdr), expr.data(), expr.size());
    send_msg(svc, FhidCmd::CalcEval, req.data(), req.size());
    body = assemble_resp(spy.tx, static_cast<uint8_t>(FhidCmd::CalcEval), st);
    assert(st == static_cast<uint8_t>(FhidStatus::Ok));
    FhidCalcEvalRespHdr ehdr{};
    std::memcpy(&ehdr, body.data(), sizeof(ehdr));
    assert(ehdr.calc_status == CALC_OK && ehdr.is_approx == 1U && ehdr.elapsed_ms == 42U);
    const std::string out_str(reinterpret_cast<const char *>(body.data() + sizeof(ehdr)), ehdr.out_len);
    const std::string alt_str(reinterpret_cast<const char *>(body.data() + sizeof(ehdr) + ehdr.out_len), ehdr.alt_len);
    assert(out_str == "ans(" + expr + ")");
    assert(alt_str == "1.5");

    // Unsupported Stage-2 command
    spy.tx.clear();
    send_msg(svc, FhidCmd::OtaBegin, nullptr, 0U);
    (void)assemble_resp(spy.tx, static_cast<uint8_t>(FhidCmd::OtaBegin), st);
    assert(st == static_cast<uint8_t>(FhidStatus::Unsupported));

    // Power commands
    spy.tx.clear();
    send_msg(svc, FhidCmd::Reboot, nullptr, 0U);
    send_msg(svc, FhidCmd::RebootBootloader, nullptr, 0U);
    send_msg(svc, FhidCmd::PowerOff, nullptr, 0U);
    assert(spy.reboots == 1 && spy.reboot_bls == 1 && spy.poweroffs == 1);
}

}  // namespace

int main() {
    test_crc32_and_framing();
    test_os_service();
    std::printf("test_flint_hid: all assertions passed\n");
    return 0;
}
