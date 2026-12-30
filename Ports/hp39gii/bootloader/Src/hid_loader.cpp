/**
 * @file Ports/hp39gii/bootloader/Src/hid_loader.cpp
 * @brief Static FHID v2 loader worker for HP 39GII maintenance mode.
 */

#include <new>
#include <stdint.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"
#include "tusb.h"

#include "ff.h"
#include "FTL_up.hpp"
#include "hid_bridge.hpp"
#include "hid_storage.hpp"
#include "protocol/FlintHidFatReader.hpp"
#include "protocol/FlintHidProtocol.hpp"
#include "protocol/FlintHidService.hpp"
#include "protocol/FlintHidWire.hpp"
#include "stmp_board.hpp"
#include "stmp_power.hpp"

namespace {

using namespace flint::protocol;
namespace wire = flint::protocol::wire;

constexpr UBaseType_t kLoaderPriority = 5U;
constexpr uint32_t kLoaderStackWords = 1024U;

alignas(wire::Server) uint8_t s_server_storage[sizeof(wire::Server)];
alignas(wire::StreamService) uint8_t s_stream_storage[sizeof(wire::StreamService)];
alignas(wire::FlintHidFatReader) uint8_t s_file_reader_storage[sizeof(wire::FlintHidFatReader)];
wire::Server *s_server;
wire::StreamService *s_streams;
wire::FlintHidFatReader *s_file_reader;
FATFS s_fatfs;
bool s_fat_mounted = false;
bool s_fat_mount_tried = false;
bool s_objects_ready = false;
bool s_guest_reset_done = false;

StaticTask_t s_loader_tcb;
StackType_t s_loader_stack[kLoaderStackWords];

enum class ActiveBackend : uint8_t { None = 0, Storage, File };
ActiveBackend s_backend = ActiveBackend::None;

void flush_tx_bounded();
bool ensure_fat_mounted();
void reset_file_state();
uint32_t collect_loader_caps();

wire::Status open_thunk(void *, const wire::OpenRequest &req, uint32_t &actual_size) {
    if (s_backend != ActiveBackend::None) return wire::Status::Busy;
    if (req.resource == wire::Resource::File && req.access == wire::Access::Read) {
        if (!ensure_fat_mounted()) return wire::Status::Unsupported;
        const wire::Status st = s_file_reader->open(req, actual_size);
        if (st == wire::Status::Ok) s_backend = ActiveBackend::File;
        return st;
    }
    const wire::Status st = hid_storage_open(req, actual_size);
    if (st == wire::Status::Ok) s_backend = ActiveBackend::Storage;
    return st;
}

wire::Status read_thunk(void *, uint32_t offset, uint8_t *out, uint16_t count, uint32_t &flags) {
    if (s_backend == ActiveBackend::File) return s_file_reader->read(offset, out, count, flags);
    if (s_backend == ActiveBackend::Storage) return hid_storage_read(offset, out, count, flags);
    return wire::Status::BadArg;
}

wire::Status write_thunk(void *, uint32_t offset, const uint8_t *data, uint16_t count) {
    if (s_backend == ActiveBackend::Storage) return hid_storage_write(offset, data, count);
    return wire::Status::BadArg;
}

wire::Status close_thunk(void *, wire::Close action) {
    const ActiveBackend backend = s_backend;
    s_backend = ActiveBackend::None;
    if (backend == ActiveBackend::File) return s_file_reader->close();
    if (backend == ActiveBackend::Storage) return hid_storage_close(action);
    return wire::Status::NotFound;
}

void boot_thunk(void *) {
    flush_tx_bounded();
    hid_storage_boot();
}

void ensure_objects() {
    if (s_objects_ready) return;
    s_server = new (s_server_storage) wire::Server();
    s_streams = new (s_stream_storage) wire::StreamService(wire::StreamOps{
        nullptr,
        open_thunk,
        read_thunk,
        write_thunk,
        close_thunk,
        boot_thunk,
    });
    s_file_reader = new (s_file_reader_storage) wire::FlintHidFatReader();
    s_objects_ready = true;
}

bool send_report(const uint8_t report[kFhidReportSize], void *) {
    for (uint32_t retry = 0U; retry < 100U; ++retry) {
        if ((hid_bridge_status() & kHidBridgeMounted) == 0U) return false;
        if (hid_bridge_tx_send(report)) return true;
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    return false;
}

void flush_tx_bounded() {
    for (uint32_t retry = 0U; retry < 100U; ++retry) {
        const uint32_t st = hid_bridge_status();
        if ((st & kHidBridgeMounted) == 0U || (st & kHidBridgeTxReady) != 0U) return;
        vTaskDelay(pdMS_TO_TICKS(1));
    }
}

bool ensure_fat_mounted() {
    if (s_fat_mounted) return true;
    if (s_fat_mount_tried || !hid_bridge_maintenance() || !Ftl::isInited()) return false;
    s_fat_mount_tried = true;
    if (Ftl::sync() != 0) return false;
    s_fat_mounted = f_mount(&s_fatfs, "0:", 1U) == FR_OK;
    return s_fat_mounted;
}

void reset_file_state() {
    if (s_file_reader != nullptr) s_file_reader->reset();
    if (s_fat_mounted) {
        (void)f_mount(nullptr, "0:", 0U);
        s_fat_mounted = false;
    }
    s_fat_mount_tried = false;
    memset(&s_fatfs, 0, sizeof(s_fatfs));
}

uint32_t collect_loader_caps() {
    uint32_t caps = hid_storage_caps();
    if (ensure_fat_mounted()) caps |= kCapFatMounted | wire::kCapFileRead;
    return caps;
}

void fill_loader_info(FhidDeviceInfo &info) {
    memset(&info, 0, sizeof(info));
    info.proto_ver = wire::kProtocolVersion;
    info.model_id = static_cast<uint8_t>(FhidModel::Hp39gii);
    info.stage = static_cast<uint8_t>(FhidStage::Bootloader);
    info.caps = collect_loader_caps();
    info.batt_mv = Board::getBatteryVoltage_mv();
    info.uptime_ms = xTaskGetTickCount() * portTICK_PERIOD_MS;
    copy_cstr(info.fw_version, sizeof(info.fw_version), "hp39gii-loader-v2");
    copy_cstr(info.platform_name, sizeof(info.platform_name), "HP 39GII BL");
}

void handle_power(const wire::Request &req) {
    if (s_streams->active()) {
        (void)wire::respond(send_report, nullptr, req, wire::Status::Busy);
        return;
    }
    if (req.size != 1U || req.data[0] < static_cast<uint8_t>(wire::PowerAction::Reboot) ||
        req.data[0] > static_cast<uint8_t>(wire::PowerAction::Off)) {
        (void)wire::respond(send_report, nullptr, req, wire::Status::BadArg);
        return;
    }
    const auto action = static_cast<wire::PowerAction>(req.data[0]);
    if (!wire::respond(send_report, nullptr, req, wire::Status::Ok)) return;
    if (action == wire::PowerAction::Bootloader) return;
    flush_tx_bounded();
    if (action == wire::PowerAction::Reboot) {
        Board::reset();
    } else if (action == wire::PowerAction::Off) {
        (void)Power::powerOff();
    }
}

void handle_disk_info(const wire::Request &req) {
    if (req.size != 0U) {
        (void)wire::respond(send_report, nullptr, req, wire::Status::BadArg);
        return;
    }
    uint8_t body[13]{};
    if (!hid_storage_disk_info(body)) {
        (void)wire::respond(send_report, nullptr, req, wire::Status::Unsupported);
        return;
    }
    (void)wire::respond(send_report, nullptr, req, wire::Status::Ok, body, sizeof(body));
}

void dispatch_request(const wire::Request &req) {
    if (s_streams->dispatch(req, send_report, nullptr)) return;

    switch (req.command) {
    case wire::Command::Hello: {
        if (req.size != 0U) {
            (void)wire::respond(send_report, nullptr, req, wire::Status::BadArg);
            return;
        }
        FhidDeviceInfo info{};
        fill_loader_info(info);
        (void)wire::send_hello(send_report, nullptr, req, info);
        return;
    }
    case wire::Command::Info: {
        if (req.size != 0U) {
            (void)wire::respond(send_report, nullptr, req, wire::Status::BadArg);
            return;
        }
        FhidDeviceInfo info{};
        fill_loader_info(info);
        (void)wire::respond(send_report, nullptr, req, wire::Status::Ok, &info, sizeof(info));
        return;
    }
    case wire::Command::FileList:
        if (s_streams->active()) {
            (void)wire::respond(send_report, nullptr, req, wire::Status::Busy);
        } else if (!ensure_fat_mounted()) {
            (void)wire::respond(send_report, nullptr, req, wire::Status::Unsupported);
        } else {
            (void)s_file_reader->list(req, send_report, nullptr);
        }
        return;
    case wire::Command::Power:
        handle_power(req);
        return;
    case wire::Command::DiskInfo:
        handle_disk_info(req);
        return;
    default:
        (void)wire::respond(send_report, nullptr, req, wire::Status::Unsupported);
        return;
    }
}

void dispatch_thunk(const wire::Request &req, void *) {
    dispatch_request(req);
}

void reset_protocol_state() {
    s_server->reset();
    s_streams->reset();
    hid_storage_reset();
    reset_file_state();
    s_backend = ActiveBackend::None;
}

void loader_task(void *) {
    ensure_objects();
    reset_protocol_state();

    for (;;) {
        hid_bridge_note_vbus(Power::hasExternal5V());
        if (hid_bridge_take_reset_event()) reset_protocol_state();

        if ((hid_bridge_status() & kHidBridgeMounted) == 0U) {
            vTaskDelay(pdMS_TO_TICKS(2));
            continue;
        }

        if (hid_bridge_sys_active()) {
            if (!s_guest_reset_done) {
                reset_protocol_state();
                s_guest_reset_done = true;
            }
            vTaskDelay(pdMS_TO_TICKS(5));
            continue;
        }
        s_guest_reset_done = false;

        uint8_t report[kFhidReportSize]{};
        bool did_work = false;
        while (hid_bridge_rx_pop(report)) {
            did_work = true;
            s_server->receive(report, kFhidReportSize, send_report, dispatch_thunk, nullptr);
        }
        if (!did_work) vTaskDelay(pdMS_TO_TICKS(1));
    }
}

}  // namespace

void hid_loader_start() {
    (void)xTaskCreateStatic(loader_task, "FHID Load", kLoaderStackWords, nullptr,
                            kLoaderPriority, s_loader_stack, &s_loader_tcb);
}
