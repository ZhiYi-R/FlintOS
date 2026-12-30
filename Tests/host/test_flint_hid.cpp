#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "pal/fs.hpp"
#include "pal/os.hpp"
#include "protocol/FlintHidFileService.hpp"
#include "protocol/FlintHidOsService.hpp"
#include "protocol/FlintHidProtocol.hpp"
#include "protocol/FlintHidRemotePath.hpp"
#include "protocol/FlintHidService.hpp"
#include "protocol/FlintHidWire.hpp"
#include "services/RemoteCalc.hpp"

namespace fake_fs {

struct Node {
    bool is_dir = false;
    std::string data;
};

struct OpenFile {
    std::string path;
    bool writable = false;
    uint32_t pos = 0U;
};

struct OpenDir {
    std::vector<flint::pal::fs::Entry> entries;
    size_t idx = 0U;
};

bool g_mounted = false;
int g_open_dirs = 0;
int g_open_files = 0;
std::map<std::string, Node> g_nodes;

std::string parent_of(const std::string &p) {
    if (p == "/") return "/";
    const size_t pos = p.rfind('/');
    if (pos == std::string::npos || pos == 0U) return "/";
    return p.substr(0U, pos);
}

void reset(bool mounted = true) {
    g_mounted = mounted;
    g_open_dirs = 0;
    g_open_files = 0;
    g_nodes.clear();
    g_nodes["/"] = Node{true, {}};
}

}  // namespace fake_fs

namespace flint::pal {

namespace os {
uint32_t ticks_ms() { return 0U; }
void sleep_ms(uint32_t) {}
void yield_tick() {}
void enter_critical() {}
void exit_critical() {}
bool sem_init(BinarySem &sem, SemSlot) { sem.handle = nullptr; return true; }
void sem_destroy(BinarySem &sem) { sem.handle = nullptr; }
void sem_give(BinarySem &) {}
bool sem_take(BinarySem &) { return false; }
bool start_cas_worker(void (*)(void *), void *) { return false; }
void join_cas_worker() {}
void cas_worker_finish() {}
void *try_borrow_cas_scratch(size_t) { return nullptr; }
void release_cas_scratch() {}
uint32_t task_count() { return 1U; }
void print_task_stats() {}
void check_ui_suspend_point() {}
}  // namespace os

namespace fs {

bool is_mounted() { return fake_fs::g_mounted; }
Status mount() { return fake_fs::g_mounted ? Status::Ok : Status::NoFilesystem; }
Status format() { return Status::Denied; }
Status sync_storage() { return fake_fs::g_mounted ? Status::Ok : Status::NoFilesystem; }

Status open(File &f, const char *path, OpenMode mode) {
    f.handle = nullptr;
    if (!fake_fs::g_mounted) return Status::NoFilesystem;
    if (!path || !*path) return Status::Invalid;
    std::string key(path);
    if (mode == OpenMode::Read) {
        auto it = fake_fs::g_nodes.find(key);
        if (it == fake_fs::g_nodes.end() || it->second.is_dir) return Status::NoFile;
        f.handle = new fake_fs::OpenFile{key, false, 0U};
        ++fake_fs::g_open_files;
        return Status::Ok;
    }
    const std::string parent = fake_fs::parent_of(key);
    auto pit = fake_fs::g_nodes.find(parent);
    if (pit == fake_fs::g_nodes.end() || !pit->second.is_dir) return Status::NoFile;
    auto it = fake_fs::g_nodes.find(key);
    if (it != fake_fs::g_nodes.end() && it->second.is_dir) return Status::Denied;
    fake_fs::g_nodes[key] = fake_fs::Node{false, {}};
    f.handle = new fake_fs::OpenFile{key, true, 0U};
    ++fake_fs::g_open_files;
    return Status::Ok;
}

Status read(File &f, void *buf, uint32_t len, uint32_t *out_read) {
    if (out_read) *out_read = 0U;
    if (!f.handle || !buf) return Status::Invalid;
    auto *h = static_cast<fake_fs::OpenFile *>(f.handle);
    auto it = fake_fs::g_nodes.find(h->path);
    if (it == fake_fs::g_nodes.end()) return Status::NoFile;
    const std::string &data = it->second.data;
    if (h->pos >= data.size()) return Status::Ok;
    const uint32_t avail = static_cast<uint32_t>(data.size() - h->pos);
    const uint32_t n = std::min(len, avail);
    memcpy(buf, data.data() + h->pos, n);
    h->pos += n;
    if (out_read) *out_read = n;
    return Status::Ok;
}

Status write(File &f, const void *buf, uint32_t len, uint32_t *out_written) {
    if (out_written) *out_written = 0U;
    if (!f.handle || !buf) return Status::Invalid;
    auto *h = static_cast<fake_fs::OpenFile *>(f.handle);
    if (!h->writable) return Status::Denied;
    auto it = fake_fs::g_nodes.find(h->path);
    if (it == fake_fs::g_nodes.end()) return Status::NoFile;
    std::string &data = it->second.data;
    if (h->pos + len > data.size()) data.resize(h->pos + len, '\0');
    memcpy(data.data() + h->pos, buf, len);
    h->pos += len;
    if (out_written) *out_written = len;
    return Status::Ok;
}

Status seek(File &f, uint32_t offset) {
    if (!f.handle) return Status::Invalid;
    static_cast<fake_fs::OpenFile *>(f.handle)->pos = offset;
    return Status::Ok;
}

uint32_t size(const File &f) {
    if (!f.handle) return 0U;
    auto *h = static_cast<fake_fs::OpenFile *>(f.handle);
    auto it = fake_fs::g_nodes.find(h->path);
    return it == fake_fs::g_nodes.end() ? 0U : static_cast<uint32_t>(it->second.data.size());
}

Status sync(File &f) { return f.handle ? Status::Ok : Status::Invalid; }

Status close(File &f) {
    if (!f.handle) return Status::Ok;
    delete static_cast<fake_fs::OpenFile *>(f.handle);
    f.handle = nullptr;
    --fake_fs::g_open_files;
    return Status::Ok;
}

bool exists(const char *path) {
    if (!fake_fs::g_mounted || !path || !*path) return false;
    return fake_fs::g_nodes.find(path) != fake_fs::g_nodes.end();
}

Status remove(const char *path) {
    if (!fake_fs::g_mounted) return Status::NoFilesystem;
    if (!path || !*path || strcmp(path, "/") == 0) return Status::Invalid;
    auto it = fake_fs::g_nodes.find(path);
    if (it == fake_fs::g_nodes.end()) return Status::NoFile;
    if (it->second.is_dir) {
        const std::string prefix = std::string(path) + "/";
        for (const auto &kv : fake_fs::g_nodes) {
            if (kv.first.rfind(prefix, 0) == 0) return Status::Denied;
        }
    }
    fake_fs::g_nodes.erase(it);
    return Status::Ok;
}

Status remove_recursive(const char *path) {
    if (!fake_fs::g_mounted) return Status::NoFilesystem;
    if (!path || !*path || strcmp(path, "/") == 0) return Status::Invalid;
    const std::string key(path);
    if (fake_fs::g_nodes.find(key) == fake_fs::g_nodes.end()) return Status::NoFile;
    const std::string prefix = key + "/";
    for (auto it = fake_fs::g_nodes.begin(); it != fake_fs::g_nodes.end();) {
        if (it->first == key || it->first.rfind(prefix, 0) == 0) it = fake_fs::g_nodes.erase(it);
        else ++it;
    }
    return Status::Ok;
}

Status mkdir(const char *path) {
    if (!fake_fs::g_mounted) return Status::NoFilesystem;
    if (!path || !*path || strcmp(path, "/") == 0) return Status::Invalid;
    const std::string key(path);
    if (fake_fs::g_nodes.find(key) != fake_fs::g_nodes.end()) return Status::Denied;
    const std::string parent = fake_fs::parent_of(key);
    auto pit = fake_fs::g_nodes.find(parent);
    if (pit == fake_fs::g_nodes.end() || !pit->second.is_dir) return Status::NoFile;
    fake_fs::g_nodes[key] = fake_fs::Node{true, {}};
    return Status::Ok;
}

Status rename(const char *from, const char *to) {
    if (!fake_fs::g_mounted) return Status::NoFilesystem;
    if (!from || !to || !*from || !*to) return Status::Invalid;
    const std::string src(from);
    const std::string dst(to);
    auto sit = fake_fs::g_nodes.find(src);
    if (sit == fake_fs::g_nodes.end()) return Status::NoFile;
    if (fake_fs::g_nodes.find(dst) != fake_fs::g_nodes.end()) return Status::Denied;
    const std::string parent = fake_fs::parent_of(dst);
    auto pit = fake_fs::g_nodes.find(parent);
    if (pit == fake_fs::g_nodes.end() || !pit->second.is_dir) return Status::NoFile;
    fake_fs::g_nodes[dst] = sit->second;
    fake_fs::g_nodes.erase(sit);
    return Status::Ok;
}

Status opendir(Dir &d, const char *path) {
    d.handle = nullptr;
    if (!fake_fs::g_mounted) return Status::NoFilesystem;
    if (!path || !*path) return Status::Invalid;
    const std::string dir(path);
    auto it = fake_fs::g_nodes.find(dir);
    if (it == fake_fs::g_nodes.end() || !it->second.is_dir) return Status::NoFile;
    auto *od = new fake_fs::OpenDir{};
    for (const auto &kv : fake_fs::g_nodes) {
        if (kv.first == "/") continue;
        if (fake_fs::parent_of(kv.first) != dir) continue;
        const size_t slash = kv.first.rfind('/');
        const std::string name = kv.first.substr(slash + 1U);
        Entry e{};
        strncpy(e.name, name.c_str(), sizeof(e.name) - 1U);
        e.size = kv.second.is_dir ? 0U : static_cast<uint32_t>(kv.second.data.size());
        e.is_dir = kv.second.is_dir;
        od->entries.push_back(e);
    }
    d.handle = od;
    ++fake_fs::g_open_dirs;
    return Status::Ok;
}

Status readdir(Dir &d, Entry &out, bool *has_entry) {
    if (has_entry) *has_entry = false;
    if (!d.handle) return Status::Invalid;
    auto *od = static_cast<fake_fs::OpenDir *>(d.handle);
    if (od->idx >= od->entries.size()) return Status::Ok;
    out = od->entries[od->idx++];
    if (has_entry) *has_entry = true;
    return Status::Ok;
}

Status closedir(Dir &d) {
    if (!d.handle) return Status::Ok;
    delete static_cast<fake_fs::OpenDir *>(d.handle);
    d.handle = nullptr;
    --fake_fs::g_open_dirs;
    return Status::Ok;
}

Status get_space(SpaceInfo &out) {
    out = {1024U, 2048U};
    return fake_fs::g_mounted ? Status::Ok : Status::NoFilesystem;
}

}  // namespace fs

}  // namespace flint::pal

namespace {

using namespace flint::protocol;
namespace rc = flint::services::remote_calc;
namespace wire = flint::protocol::wire;

struct SpyTransport {
    std::vector<std::vector<uint8_t>> tx;
    int reboots = 0;
    int reboot_bls = 0;
    int poweroffs = 0;
    int fail_send_after = -1;
    int send_calls = 0;
    bool read_enabled = false;
    bool write_enabled = false;

    static bool send_cb(const uint8_t report[kFhidReportSize], void *ctx) {
        auto *self = static_cast<SpyTransport *>(ctx);
        const int idx = self->send_calls++;
        if (self->fail_send_after >= 0 && idx >= self->fail_send_after) return false;
        self->tx.emplace_back(report, report + kFhidReportSize);
        return true;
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
    static bool file_read_cb(void *ctx) { return static_cast<SpyTransport *>(ctx)->read_enabled; }
    static bool file_write_cb(void *ctx) { return static_cast<SpyTransport *>(ctx)->write_enabled; }
};

struct WireResponse {
    wire::Status status = wire::Status::IoErr;
    std::vector<uint8_t> body;
};

void send_os_request(FlintHidOsService &svc, wire::Command cmd, uint16_t xid,
                     const uint8_t *data, size_t size) {
    if (size == 0U) {
        uint8_t raw[wire::kReportSize]{};
        const wire::Frame frame{wire::Kind::Request, true, cmd, xid, 0U, 0U, nullptr};
        assert(wire::encode(raw, frame));
        svc.handle_report(raw);
        return;
    }
    size_t off = 0U;
    uint16_t fragment = 0U;
    while (off < size) {
        const size_t take = (size - off < wire::kPayloadSize) ? (size - off) : wire::kPayloadSize;
        const bool last = off + take == size;
        uint8_t raw[wire::kReportSize]{};
        const wire::Frame frame{wire::Kind::Request, last, cmd, xid, fragment++,
                                static_cast<uint8_t>(take), data + off};
        assert(wire::encode(raw, frame));
        svc.handle_report(raw);
        off += take;
    }
}

WireResponse read_wire_response(const std::vector<std::vector<uint8_t>> &tx,
                                wire::Command cmd, uint16_t xid) {
    std::vector<uint8_t> logical;
    uint16_t expected_fragment = 0U;
    bool complete = false;
    for (const auto &raw : tx) {
        wire::Frame frame{};
        if (!wire::decode(raw.data(), raw.size(), frame) || frame.kind != wire::Kind::Response ||
            frame.command != cmd || frame.transaction != xid) {
            continue;
        }
        assert(frame.fragment == expected_fragment++);
        logical.insert(logical.end(), frame.payload, frame.payload + frame.length);
        if (frame.last) {
            complete = true;
            break;
        }
    }
    assert(complete);
    assert(!logical.empty());
    WireResponse out{};
    out.status = static_cast<wire::Status>(logical[0]);
    out.body.assign(logical.begin() + 1, logical.end());
    return out;
}

void test_crc32() {
    const uint8_t sample[] = "123456789";
    assert(crc32_ieee(0U, sample, 9U) == 0xCBF43926UL);
    uint32_t c = crc32_ieee(0U, sample, 4U);
    c = crc32_ieee(c, sample + 4U, 5U);
    assert(c == 0xCBF43926UL);
}

FlintHidOsService make_test_service(SpyTransport &spy) {
    const FhidOsPlatformOps ops{
        .ctx = &spy,
        .model = FhidModel::HpPrimeRevC,
        .send_report = SpyTransport::send_cb,
        .fill_info = SpyTransport::fill_info_cb,
        .reboot = SpyTransport::reboot_cb,
        .reboot_bootloader = SpyTransport::reboot_bl_cb,
        .power_off = SpyTransport::poweroff_cb,
        .file_read_enabled = SpyTransport::file_read_cb,
        .file_write_enabled = SpyTransport::file_write_cb,
    };
    return FlintHidOsService(ops);
}

void complete_pending_calc(const char *output = "2", const char *alt = "two") {
    rc::Request pending{};
    assert(rc::take_pending(pending));
    CalcEvalResult result{};
    result.status = CALC_OK;
    result.is_approx = pending.approx;
    result.elapsed_ms = 42U;
    std::snprintf(result.output, sizeof(result.output), "%s", output);
    std::snprintf(result.alternate, sizeof(result.alternate), "%s", alt);
    rc::complete(result);
}

void test_os_service_v2() {
    rc::reset();
    rc::set_calc_active(true);
    SpyTransport spy{};
    auto svc = make_test_service(spy);

    send_os_request(svc, wire::Command::Hello, 1U, nullptr, 0U);
    auto resp = read_wire_response(spy.tx, wire::Command::Hello, 1U);
    assert(resp.status == wire::Status::Ok);
    assert(resp.body.size() == 8U);
    assert(resp.body[0] == static_cast<uint8_t>(FhidModel::HpPrimeRevC));
    assert(resp.body[1] == static_cast<uint8_t>(FhidStage::Os));
    assert(wire::load16(resp.body.data() + 2) == wire::kProtocolVersion);

    spy.tx.clear();
    send_os_request(svc, wire::Command::Info, 2U, nullptr, 0U);
    resp = read_wire_response(spy.tx, wire::Command::Info, 2U);
    assert(resp.status == wire::Status::Ok);
    assert(resp.body.size() == sizeof(FhidDeviceInfo));
    FhidDeviceInfo info{};
    memcpy(&info, resp.body.data(), sizeof(info));
    assert(info.proto_ver == wire::kProtocolVersion);
    assert(info.cpu_hz == 400000000U);
    assert(std::string(info.platform_name) == "HP Prime Rev.C");

    const char expr[] = "1+1";
    uint8_t calc_req[4 + 3]{};
    calc_req[0] = kCalcFlagApprox;
    wire::store16(calc_req + 2, 3U);
    memcpy(calc_req + 4, expr, 3U);
    spy.tx.clear();
    send_os_request(svc, wire::Command::CalcStart, 3U, calc_req, sizeof(calc_req));
    resp = read_wire_response(spy.tx, wire::Command::CalcStart, 3U);
    assert(resp.status == wire::Status::Ok && resp.body.empty());

    spy.tx.clear();
    send_os_request(svc, wire::Command::CalcPoll, 4U, nullptr, 0U);
    resp = read_wire_response(spy.tx, wire::Command::CalcPoll, 4U);
    assert(resp.status == wire::Status::Busy);

    complete_pending_calc();
    spy.tx.clear();
    send_os_request(svc, wire::Command::CalcPoll, 5U, nullptr, 0U);
    resp = read_wire_response(spy.tx, wire::Command::CalcPoll, 5U);
    assert(resp.status == wire::Status::Ok);
    FhidCalcEvalRespHdr hdr{};
    assert(resp.body.size() >= sizeof(hdr));
    memcpy(&hdr, resp.body.data(), sizeof(hdr));
    assert(hdr.calc_status == CALC_OK && hdr.is_approx == 1U && hdr.elapsed_ms == 42U);
    assert(std::string(reinterpret_cast<const char *>(resp.body.data() + sizeof(hdr)), hdr.out_len) == "2");

    spy.tx.clear();
    send_os_request(svc, wire::Command::CalcPoll, 6U, nullptr, 0U);
    resp = read_wire_response(spy.tx, wire::Command::CalcPoll, 6U);
    assert(resp.status == wire::Status::NotFound);

    send_os_request(svc, wire::Command::CalcStart, 7U, calc_req, sizeof(calc_req));
    spy.tx.clear();
    send_os_request(svc, wire::Command::CalcCancel, 8U, nullptr, 0U);
    resp = read_wire_response(spy.tx, wire::Command::CalcCancel, 8U);
    assert(resp.status == wire::Status::Ok);
    spy.tx.clear();
    send_os_request(svc, wire::Command::CalcPoll, 9U, nullptr, 0U);
    resp = read_wire_response(spy.tx, wire::Command::CalcPoll, 9U);
    assert(resp.status == wire::Status::Ok);
    memcpy(&hdr, resp.body.data(), sizeof(hdr));
    assert(hdr.calc_status == CALC_ERR_ABORTED);

    const uint8_t reboot_action = static_cast<uint8_t>(wire::PowerAction::Reboot);
    spy.tx.clear();
    send_os_request(svc, wire::Command::Power, 10U, &reboot_action, 1U);
    resp = read_wire_response(spy.tx, wire::Command::Power, 10U);
    assert(resp.status == wire::Status::Ok);
    assert(spy.reboots == 1 && spy.reboot_bls == 0 && spy.poweroffs == 0);

    spy.tx.clear();
    send_os_request(svc, wire::Command::DiskInfo, 11U, nullptr, 0U);
    resp = read_wire_response(spy.tx, wire::Command::DiskInfo, 11U);
    assert(resp.status == wire::Status::Unsupported);

    std::vector<uint8_t> long_calc(4U + 105U, '1');
    long_calc[0] = 0U;
    long_calc[1] = 0U;
    wire::store16(long_calc.data() + 2, 105U);
    spy.tx.clear();
    send_os_request(svc, wire::Command::CalcStart, 12U, long_calc.data(), long_calc.size());
    assert(spy.tx.size() >= 2U);
    wire::Frame ack{};
    assert(wire::decode(spy.tx[0].data(), spy.tx[0].size(), ack));
    assert(ack.kind == wire::Kind::Ack && ack.last && ack.command == wire::Command::CalcStart);
    assert(ack.transaction == 12U && ack.fragment == 1U && ack.length == 0U);
    resp = read_wire_response(spy.tx, wire::Command::CalcStart, 12U);
    assert(resp.status == wire::Status::Ok && resp.body.empty());

    // Simulate a running job canceled by host where worker finishes late without a follow-up CalcPoll.
    rc::Request running{};
    assert(rc::take_pending(running));
    spy.tx.clear();
    send_os_request(svc, wire::Command::CalcCancel, 13U, nullptr, 0U);
    resp = read_wire_response(spy.tx, wire::Command::CalcCancel, 13U);
    assert(resp.status == wire::Status::Ok);
    assert(rc::consume_abort());
    CalcEvalResult aborted{};
    aborted.status = CALC_ERR_ABORTED;
    rc::complete(aborted);

    // Next CalcStart must drain the abandoned aborted result instead of returning Busy forever.
    spy.tx.clear();
    send_os_request(svc, wire::Command::CalcStart, 14U, calc_req, sizeof(calc_req));
    resp = read_wire_response(spy.tx, wire::Command::CalcStart, 14U);
    assert(resp.status == wire::Status::Ok && resp.body.empty());
    rc::reset();
}

struct FakeBackend {
    bool open_active = false;
    wire::Resource resource = wire::Resource::SystemImage;
    wire::Access access = wire::Access::Write;
    uint8_t memory[16]{};
    uint32_t backing_size = 4U;
    unsigned writes = 0;
    unsigned aborts = 0;
    unsigned finishes = 0;
    unsigned boot_count = 0;
    wire::Close last_close = wire::Close::Abort;
    bool fail_write = false;

    static wire::Status open_cb(void *ctx, const wire::OpenRequest &req, uint32_t &actual_size) {
        auto *self = static_cast<FakeBackend *>(ctx);
        self->open_active = true;
        self->resource = req.resource;
        self->access = req.access;
        actual_size = req.access == wire::Access::Read ? self->backing_size : req.size;
        return wire::Status::Ok;
    }
    static wire::Status read_cb(void *ctx, uint32_t offset, uint8_t *out, uint16_t count, uint32_t &flags) {
        auto *self = static_cast<FakeBackend *>(ctx);
        flags = 0U;
        memcpy(out, self->memory + offset, count);
        return wire::Status::Ok;
    }
    static wire::Status write_cb(void *ctx, uint32_t offset, const uint8_t *data, uint16_t count) {
        auto *self = static_cast<FakeBackend *>(ctx);
        if (self->fail_write) return wire::Status::IoErr;
        ++self->writes;
        memcpy(self->memory + offset, data, count);
        return wire::Status::Ok;
    }
    static wire::Status close_cb(void *ctx, wire::Close action) {
        auto *self = static_cast<FakeBackend *>(ctx);
        self->last_close = action;
        if (action == wire::Close::Abort) ++self->aborts;
        else ++self->finishes;
        self->open_active = false;
        return wire::Status::Ok;
    }
    static void boot_cb(void *ctx) { ++static_cast<FakeBackend *>(ctx)->boot_count; }
};

wire::StreamService make_stream_service(FakeBackend &backend) {
    return wire::StreamService(wire::StreamOps{
        &backend,
        FakeBackend::open_cb,
        FakeBackend::read_cb,
        FakeBackend::write_cb,
        FakeBackend::close_cb,
        FakeBackend::boot_cb,
    });
}

wire::Request direct_request(wire::Command cmd, const std::vector<uint8_t> &body) {
    return wire::Request{cmd, 0x77U, body.empty() ? nullptr : body.data(), body.size()};
}

WireResponse direct_response(const std::vector<std::vector<uint8_t>> &tx, wire::Command cmd) {
    return read_wire_response(tx, cmd, 0x77U);
}

std::vector<uint8_t> open_body(wire::Resource resource, wire::Access access, uint32_t size, uint32_t crc) {
    std::vector<uint8_t> body(16U);
    body[0] = static_cast<uint8_t>(resource);
    body[1] = static_cast<uint8_t>(access);
    wire::store32(body.data() + 8, size);
    wire::store32(body.data() + 12, crc);
    return body;
}

std::vector<uint8_t> write_body(uint32_t id, uint32_t offset, uint32_t crc,
                                const uint8_t *data, size_t size) {
    std::vector<uint8_t> body(12U + size);
    wire::store32(body.data(), id);
    wire::store32(body.data() + 4, offset);
    wire::store32(body.data() + 8, crc);
    memcpy(body.data() + 12, data, size);
    return body;
}

std::vector<uint8_t> close_body(uint32_t id, wire::Close action) {
    std::vector<uint8_t> body(5U);
    wire::store32(body.data(), id);
    body[4] = static_cast<uint8_t>(action);
    return body;
}

void test_stream_service() {
    const uint8_t part0[] = {1U, 2U};
    const uint8_t part1[] = {3U, 4U};
    const uint8_t all[] = {1U, 2U, 3U, 4U};
    uint32_t crc0 = crc32_ieee(0U, part0, sizeof(part0));
    uint32_t crc1 = crc32_ieee(crc0, part1, sizeof(part1));
    assert(crc1 == crc32_ieee(0U, all, sizeof(all)));

    {
        FakeBackend backend{};
        SpyTransport spy{};
        auto svc = make_stream_service(backend);
        auto open = open_body(wire::Resource::SystemImage, wire::Access::Write, 4U, crc1);
        auto req = direct_request(wire::Command::StreamOpen, open);
        assert(svc.dispatch(req, SpyTransport::send_cb, &spy));
        auto resp = direct_response(spy.tx, wire::Command::StreamOpen);
        assert(resp.status == wire::Status::Ok && resp.body.size() == 10U);
        const uint32_t id = wire::load32(resp.body.data());
        assert(id != 0U && wire::load16(resp.body.data() + 8) == wire::kChunkMax);

        spy.tx.clear();
        auto bad_off = write_body(id, 1U, crc0, part0, sizeof(part0));
        req = direct_request(wire::Command::StreamWrite, bad_off);
        svc.dispatch(req, SpyTransport::send_cb, &spy);
        resp = direct_response(spy.tx, wire::Command::StreamWrite);
        assert(resp.status == wire::Status::BadArg && backend.writes == 0U);

        spy.tx.clear();
        auto bad_crc = write_body(id, 0U, crc0 ^ 1U, part0, sizeof(part0));
        req = direct_request(wire::Command::StreamWrite, bad_crc);
        svc.dispatch(req, SpyTransport::send_cb, &spy);
        resp = direct_response(spy.tx, wire::Command::StreamWrite);
        assert(resp.status == wire::Status::CrcErr && backend.writes == 0U);

        spy.tx.clear();
        auto good0 = write_body(id, 0U, crc0, part0, sizeof(part0));
        req = direct_request(wire::Command::StreamWrite, good0);
        svc.dispatch(req, SpyTransport::send_cb, &spy);
        resp = direct_response(spy.tx, wire::Command::StreamWrite);
        assert(resp.status == wire::Status::Ok && backend.writes == 1U);

        spy.tx.clear();
        auto good1 = write_body(id, 2U, crc1, part1, sizeof(part1));
        req = direct_request(wire::Command::StreamWrite, good1);
        svc.dispatch(req, SpyTransport::send_cb, &spy);
        assert(direct_response(spy.tx, wire::Command::StreamWrite).status == wire::Status::Ok);

        spy.tx.clear();
        auto close = close_body(id, wire::Close::FinishAndBoot);
        req = direct_request(wire::Command::StreamClose, close);
        svc.dispatch(req, SpyTransport::send_cb, &spy);
        resp = direct_response(spy.tx, wire::Command::StreamClose);
        assert(resp.status == wire::Status::Ok);
        assert(wire::load32(resp.body.data()) == crc1);
        assert(backend.finishes == 1U && backend.last_close == wire::Close::FinishAndBoot);
        assert(backend.boot_count == 1U);
        assert(memcmp(backend.memory, all, sizeof(all)) == 0);
    }

    {
        FakeBackend backend{};
        SpyTransport spy{};
        auto svc = make_stream_service(backend);
        auto open = open_body(wire::Resource::SystemImage, wire::Access::Write, 4U, crc1 ^ 1U);
        auto req = direct_request(wire::Command::StreamOpen, open);
        svc.dispatch(req, SpyTransport::send_cb, &spy);
        const uint32_t id = wire::load32(direct_response(spy.tx, wire::Command::StreamOpen).body.data());
        spy.tx.clear();
        auto good = write_body(id, 0U, crc1, all, sizeof(all));
        req = direct_request(wire::Command::StreamWrite, good);
        svc.dispatch(req, SpyTransport::send_cb, &spy);
        auto close = close_body(id, wire::Close::Finish);
        req = direct_request(wire::Command::StreamClose, close);
        svc.dispatch(req, SpyTransport::send_cb, &spy);
        const auto resp = direct_response(spy.tx, wire::Command::StreamClose);
        assert(resp.status == wire::Status::CrcErr);
        assert(backend.aborts == 1U && backend.finishes == 0U && backend.boot_count == 0U);
    }

    {
        FakeBackend backend{};
        SpyTransport spy{};
        auto svc = make_stream_service(backend);
        auto open = open_body(wire::Resource::SystemImage, wire::Access::Write, 4U, crc1);
        auto req = direct_request(wire::Command::StreamOpen, open);
        svc.dispatch(req, SpyTransport::send_cb, &spy);
        svc.reset();
        assert(backend.aborts == 1U && !svc.active());
    }

    {
        FakeBackend backend{};
        backend.memory[0] = 9U;
        backend.memory[1] = 8U;
        backend.memory[2] = 7U;
        backend.memory[3] = 6U;
        SpyTransport spy{};
        auto svc = make_stream_service(backend);
        auto open = open_body(wire::Resource::Nand, wire::Access::Read, 0U, 0U);
        auto req = direct_request(wire::Command::StreamOpen, open);
        svc.dispatch(req, SpyTransport::send_cb, &spy);
        auto open_resp = direct_response(spy.tx, wire::Command::StreamOpen);
        const uint32_t id = wire::load32(open_resp.body.data());
        assert(wire::load32(open_resp.body.data() + 4) == backend.backing_size);

        std::vector<uint8_t> read_req(10U);
        wire::store32(read_req.data(), id);
        wire::store32(read_req.data() + 4, 0U);
        wire::store16(read_req.data() + 8, 4U);
        spy.tx.clear();
        req = direct_request(wire::Command::StreamRead, read_req);
        svc.dispatch(req, SpyTransport::send_cb, &spy);
        auto resp = direct_response(spy.tx, wire::Command::StreamRead);
        assert(resp.status == wire::Status::Ok);
        assert(resp.body.size() == 12U);
        assert(wire::load32(resp.body.data()) == crc32_ieee(0U, backend.memory, 4U));
        assert(wire::load32(resp.body.data() + 4) == 0U);
        assert(memcmp(resp.body.data() + 8, backend.memory, 4U) == 0);
        assert(backend.writes == 0U);

        auto close = close_body(id, wire::Close::Finish);
        spy.tx.clear();
        req = direct_request(wire::Command::StreamClose, close);
        svc.dispatch(req, SpyTransport::send_cb, &spy);
        assert(direct_response(spy.tx, wire::Command::StreamClose).status == wire::Status::Ok);
        assert(backend.finishes == 1U && backend.boot_count == 0U);

        // Recovery abort (id=0, Abort) is idempotent when no stream is active.
        spy.tx.clear();
        auto idle_abort = close_body(0U, wire::Close::Abort);
        req = direct_request(wire::Command::StreamClose, idle_abort);
        svc.dispatch(req, SpyTransport::send_cb, &spy);
        assert(direct_response(spy.tx, wire::Command::StreamClose).status == wire::Status::Ok);
        assert(backend.aborts == 0U);
    }
}

void test_file_service() {
    fake_fs::reset(true);
    fake_fs::g_nodes["/FHID.TMP"] = fake_fs::Node{false, "temp"};
    fake_fs::g_nodes["/FLINTOS.ROM"] = fake_fs::Node{false, "rom"};
    fake_fs::g_nodes["/hello.txt"] = fake_fs::Node{false, "abc"};
    fake_fs::g_nodes["/sub"] = fake_fs::Node{true, {}};
    fake_fs::g_nodes["/sub/FHID.TMP"] = fake_fs::Node{false, "nested"};

    // Remote path validation.
    char canonical[256]{};
    assert(wire::canonical_remote_path(reinterpret_cast<const uint8_t *>("/"), 1U, canonical, true));
    assert(!wire::canonical_remote_path(reinterpret_cast<const uint8_t *>("/"), 1U, canonical, false));
    assert(!wire::canonical_remote_path(reinterpret_cast<const uint8_t *>("/a/../b"), 7U, canonical, false));
    assert(wire::reserved_remote_path("/fhid.tmp"));
    assert(!wire::reserved_remote_path("/sub/FHID.TMP"));

    auto make_list_req = [](uint32_t cursor, const char *path) {
        const size_t n = strlen(path);
        std::vector<uint8_t> body(4U + n);
        wire::store32(body.data(), cursor);
        memcpy(body.data() + 4U, path, n);
        return body;
    };

    auto make_mutate_req = [](uint8_t op, const char *path, const char *tail = nullptr) {
        const size_t n = strlen(path);
        const size_t tn = tail ? strlen(tail) : 0U;
        std::vector<uint8_t> body(3U + n + tn);
        body[0] = op;
        wire::store16(body.data() + 1U, static_cast<uint16_t>(n));
        memcpy(body.data() + 3U, path, n);
        if (tn > 0U) memcpy(body.data() + 3U + n, tail, tn);
        return body;
    };

    // read_enabled=false must block list and read even when pal::fs::is_mounted() is true.
    {
        SpyTransport spy{};
        spy.read_enabled = false;
        spy.write_enabled = false;
        auto svc = make_test_service(spy);
        auto list_root = make_list_req(0U, "/");
        send_os_request(svc, wire::Command::FileList, 1U, list_root.data(), list_root.size());
        assert(read_wire_response(spy.tx, wire::Command::FileList, 1U).status == wire::Status::IoErr);
    }

    // Root hides /FHID.TMP, while /sub shows /sub/FHID.TMP.
    {
        SpyTransport spy{};
        spy.read_enabled = true;
        spy.write_enabled = true;
        auto svc = make_test_service(spy);

        std::vector<std::string> root_names;
        uint32_t cursor = 0U;
        uint16_t xid = 10U;
        for (;;) {
            spy.tx.clear();
            auto req = make_list_req(cursor, "/");
            send_os_request(svc, wire::Command::FileList, xid, req.data(), req.size());
            auto resp = read_wire_response(spy.tx, wire::Command::FileList, xid++);
            assert(resp.status == wire::Status::Ok);
            const uint32_t next = wire::load32(resp.body.data());
            if (next == 0xFFFFFFFFUL) break;
            assert(next > cursor);
            root_names.emplace_back(reinterpret_cast<const char *>(resp.body.data() + 9U), resp.body.size() - 9U);
            cursor = next;
        }
        assert(std::find(root_names.begin(), root_names.end(), "FHID.TMP") == root_names.end());
        assert(std::find(root_names.begin(), root_names.end(), "hello.txt") != root_names.end());
        assert(fake_fs::g_open_dirs == 0);

        std::vector<std::string> sub_names;
        cursor = 0U;
        for (;;) {
            spy.tx.clear();
            auto req = make_list_req(cursor, "/sub");
            send_os_request(svc, wire::Command::FileList, xid, req.data(), req.size());
            auto resp = read_wire_response(spy.tx, wire::Command::FileList, xid++);
            assert(resp.status == wire::Status::Ok);
            const uint32_t next = wire::load32(resp.body.data());
            if (next == 0xFFFFFFFFUL) break;
            sub_names.emplace_back(reinterpret_cast<const char *>(resp.body.data() + 9U), resp.body.size() - 9U);
            cursor = next;
        }
        assert(sub_names.size() == 1U && sub_names[0] == "FHID.TMP");
        assert(fake_fs::g_open_dirs == 0);

        // Start a listing (leaves dir open), then FileMutate must close it and deny protected paths.
        spy.tx.clear();
        auto list0 = make_list_req(0U, "/");
        send_os_request(svc, wire::Command::FileList, xid, list0.data(), list0.size());
        auto first = read_wire_response(spy.tx, wire::Command::FileList, xid++);
        assert(first.status == wire::Status::Ok && fake_fs::g_open_dirs == 1);

        spy.tx.clear();
        auto del_rom = make_mutate_req(2U, "/FLINTOS.ROM");
        send_os_request(svc, wire::Command::FileMutate, xid, del_rom.data(), del_rom.size());
        assert(read_wire_response(spy.tx, wire::Command::FileMutate, xid++).status == wire::Status::Denied);

        spy.tx.clear();
        auto rename_exists = make_mutate_req(4U, "/hello.txt", "/sub");
        send_os_request(svc, wire::Command::FileMutate, xid, rename_exists.data(), rename_exists.size());
        assert(read_wire_response(spy.tx, wire::Command::FileMutate, xid++).status == wire::Status::Denied);

        spy.tx.clear();
        auto mkdir_req = make_mutate_req(1U, "/newdir");
        send_os_request(svc, wire::Command::FileMutate, xid, mkdir_req.data(), mkdir_req.size());
        assert(read_wire_response(spy.tx, wire::Command::FileMutate, xid++).status == wire::Status::Ok);
        assert(fake_fs::g_open_dirs == 0);

        // Upload into missing parent directory fails fast on StreamOpen.
        const char bad_path[] = "/missing/file.txt";
        auto open_missing = open_body(wire::Resource::File, wire::Access::Write, 3U, crc32_ieee(0U, reinterpret_cast<const uint8_t *>("xyz"), 3U));
        open_missing.insert(open_missing.end(), bad_path, bad_path + strlen(bad_path));
        spy.tx.clear();
        send_os_request(svc, wire::Command::StreamOpen, xid, open_missing.data(), open_missing.size());
        assert(read_wire_response(spy.tx, wire::Command::StreamOpen, xid++).status == wire::Status::NotFound);

        // TX failure during FileList must not emit a second error response and must close the dir.
        spy.tx.clear();
        spy.send_calls = 0;
        spy.fail_send_after = 0;
        send_os_request(svc, wire::Command::FileList, xid++, list0.data(), list0.size());
        assert(spy.send_calls == 1);
        assert(fake_fs::g_open_dirs == 0);
    }
    assert(fake_fs::g_open_files == 0 && fake_fs::g_open_dirs == 0);
}

namespace wiretest {

using namespace flint::protocol::wire;

struct WireSpy {
    std::vector<std::vector<uint8_t>> tx;
    std::vector<uint8_t> dispatched;
    Command command = Command::Hello;
    uint16_t transaction = 0U;
    unsigned dispatches = 0U;
    bool echo_response = true;

    static bool send_cb(const uint8_t report[kReportSize], void *ctx) {
        auto *self = static_cast<WireSpy *>(ctx);
        self->tx.emplace_back(report, report + kReportSize);
        return true;
    }

    static void dispatch_cb(const Request &req, void *ctx) {
        auto *self = static_cast<WireSpy *>(ctx);
        self->dispatches++;
        self->command = req.command;
        self->transaction = req.transaction;
        self->dispatched.assign(req.data, req.data + req.size);
        if (self->echo_response) {
            assert(respond(send_cb, ctx, req, Status::Ok, req.data, req.size));
        }
    }
};

std::vector<uint8_t> make_frame(Command cmd, uint16_t xid, uint16_t fragment, bool last,
                                const uint8_t *data, uint8_t len) {
    const Frame frame{Kind::Request, last, cmd, xid, fragment, len, data};
    std::vector<uint8_t> out(kReportSize);
    assert(encode(out.data(), frame));
    return out;
}

void feed_frame(Server &server, WireSpy &spy, Command cmd, uint16_t xid, uint16_t fragment,
                bool last, const uint8_t *data, uint8_t len) {
    auto raw = make_frame(cmd, xid, fragment, last, data, len);
    server.receive(raw.data(), raw.size(), WireSpy::send_cb, WireSpy::dispatch_cb, &spy);
}

void test_wire_golden() {
    const uint8_t payload[] = {0x00U, 0x7fU, 0xa5U};
    const Frame frame{Kind::Request, true, Command::Info, 0x1234U, 0U, 3U, payload};
    uint8_t encoded[kReportSize]{};
    assert(encode(encoded, frame));

    static const uint8_t golden_prefix[] = {
        0x46, 0x48, 0x02, 0x80, 0x02, 0x03, 0x34, 0x12, 0x00, 0x00, 0x00, 0x7f, 0xa5,
    };
    assert(std::memcmp(encoded, golden_prefix, sizeof(golden_prefix)) == 0);
    for (size_t i = sizeof(golden_prefix); i < kReportSize; ++i) assert(encoded[i] == 0U);

    Frame decoded{};
    assert(decode(encoded, sizeof(encoded), decoded));
    assert(decoded.kind == Kind::Request && decoded.last);
    assert(decoded.command == Command::Info);
    assert(decoded.transaction == 0x1234U && decoded.fragment == 0U && decoded.length == 3U);
    assert(std::memcmp(decoded.payload, payload, sizeof(payload)) == 0);

    assert(!decode(encoded, kReportSize - 1U, decoded));
    Frame bad{frame};
    bad.transaction = 0U;
    assert(!encode(encoded, bad));
    bad = frame;
    bad.last = false;
    assert(!encode(encoded, bad));
}

void test_wire_request_window_and_dispatch() {
    static Server server;
    WireSpy spy{};
    std::vector<uint8_t> request(109U);
    for (size_t i = 0U; i < request.size(); ++i) request[i] = static_cast<uint8_t>((i * 17U + 3U) & 0xffU);

    feed_frame(server, spy, Command::StreamWrite, 0x1234U, 0U, false, request.data(), 54U);
    assert(spy.tx.empty());
    assert(spy.dispatches == 0U);

    feed_frame(server, spy, Command::StreamWrite, 0x1234U, 1U, false, request.data() + 54U, 54U);
    assert(spy.tx.size() == 1U);
    const auto &ack = spy.tx[0];
    static const uint8_t ack_prefix[] = {
        0x46, 0x48, 0x02, 0x82, 0x42, 0x00, 0x34, 0x12, 0x01, 0x00,
    };
    assert(std::memcmp(ack.data(), ack_prefix, sizeof(ack_prefix)) == 0);
    for (size_t i = sizeof(ack_prefix); i < kReportSize; ++i) assert(ack[i] == 0U);
    assert(spy.dispatches == 0U);

    feed_frame(server, spy, Command::StreamWrite, 0x1234U, 2U, true, request.data() + 108U, 1U);
    assert(spy.dispatches == 1U);
    assert(spy.command == Command::StreamWrite);
    assert(spy.transaction == 0x1234U);
    assert(spy.dispatched == request);

    Frame first_response{};
    assert(spy.tx.size() == 4U);
    assert(decode(spy.tx[1].data(), spy.tx[1].size(), first_response));
    assert(first_response.kind == Kind::Response && !first_response.last);
    assert(first_response.command == Command::StreamWrite);
    assert(first_response.transaction == 0x1234U && first_response.fragment == 0U);
    assert(first_response.length == 54U && first_response.payload[0] == static_cast<uint8_t>(Status::Ok));

    std::vector<uint8_t> response;
    for (size_t i = 1U; i < spy.tx.size(); ++i) {
        Frame part{};
        assert(decode(spy.tx[i].data(), spy.tx[i].size(), part));
        assert(part.kind == Kind::Response && part.command == Command::StreamWrite);
        assert(part.transaction == 0x1234U && part.fragment == i - 1U);
        response.insert(response.end(), part.payload, part.payload + part.length);
        if (i + 1U < spy.tx.size()) assert(!part.last && part.length == kPayloadSize);
    }
    assert(response.size() == 110U);
    assert(response[0] == static_cast<uint8_t>(Status::Ok));
    assert(std::equal(response.begin() + 1, response.end(), request.begin()));
}

void test_wire_receiver_rejects_bad_sequences() {
    static Server server;
    WireSpy spy{};
    spy.echo_response = false;
    std::vector<uint8_t> body(54U, 0x5aU);

    feed_frame(server, spy, Command::Info, 7U, 0U, false, body.data(), 54U);
    feed_frame(server, spy, Command::Info, 8U, 1U, false, body.data(), 54U);
    feed_frame(server, spy, Command::Info, 7U, 2U, true, body.data(), 1U);
    assert(spy.dispatches == 0U);
    assert(spy.tx.empty());

    feed_frame(server, spy, Command::Info, 9U, 0U, false, body.data(), 54U);
    auto short_report = make_frame(Command::Info, 9U, 1U, true, body.data(), 1U);
    server.receive(short_report.data(), kReportSize - 1U, WireSpy::send_cb, WireSpy::dispatch_cb, &spy);
    assert(spy.dispatches == 0U);
    feed_frame(server, spy, Command::Info, 9U, 1U, true, body.data(), 1U);
    assert(spy.dispatches == 0U);

    static Server oversized_server;
    WireSpy oversized_spy{};
    oversized_spy.echo_response = false;
    for (uint16_t fragment = 0U; fragment < 38U; ++fragment) {
        feed_frame(oversized_server, oversized_spy, Command::StreamWrite, 0x2222U, fragment,
                   false, body.data(), 54U);
    }
    assert(oversized_spy.dispatches == 0U);
    feed_frame(oversized_server, oversized_spy, Command::StreamWrite, 0x2222U, 38U,
               false, body.data(), 54U);
    assert(oversized_spy.dispatches == 0U);
}

void run() {
    test_wire_golden();
    test_wire_request_window_and_dispatch();
    test_wire_receiver_rejects_bad_sequences();
}

}  // namespace wiretest


}  // namespace

int main() {
    test_crc32();
    test_os_service_v2();
    test_stream_service();
    test_file_service();
    wiretest::run();
    std::printf("test_flint_hid: all assertions passed\n");
    return 0;
}
