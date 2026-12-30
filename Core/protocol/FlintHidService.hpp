#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "protocol/FlintHidProtocol.hpp"
#include "protocol/FlintHidWire.hpp"

namespace flint::protocol::wire {

inline constexpr uint16_t kProtocolVersion = 0x0200U;
inline constexpr uint16_t kChunkMax = 2048U;
inline constexpr uint32_t kCapFileRead = 1UL << 15;
inline constexpr uint32_t kCapFileWrite = 1UL << 16;
inline constexpr uint32_t kCapNandRestore = 1UL << 17;
inline constexpr uint32_t kCapLoaderImage = 1UL << 18;
inline constexpr uint32_t kCapLog = 1UL << 19;
inline constexpr uint32_t kCapScreenshot = 1UL << 20;

enum class PowerAction : uint8_t { Reboot = 1, Bootloader = 2, Off = 3 };
enum class Resource : uint8_t { File = 1, Nand = 2, SystemImage = 3, LoaderImage = 4, RamImage = 5, Log = 6, Screenshot = 7 };
enum class Access : uint8_t { Read = 0, Write = 1 };
enum class Close : uint8_t { Abort = 0, Finish = 1, FinishAndBoot = 2 };

struct OpenRequest {
    Resource resource;
    Access access;
    uint16_t flags;
    uint32_t base;
    uint32_t size;
    uint32_t crc;
    const uint8_t *key;
    size_t key_size;
};

struct StreamOps {
    void *ctx;
    Status (*open)(void *, const OpenRequest &, uint32_t &actual_size);
    Status (*read)(void *, uint32_t offset, uint8_t *out, uint16_t count, uint32_t &flags);
    Status (*write)(void *, uint32_t offset, const uint8_t *data, uint16_t count);
    Status (*close)(void *, Close action);
    void (*boot)(void *);
};

inline bool send_hello(Send send, void *ctx, const Request &req, const FhidDeviceInfo &info) noexcept {
    uint8_t body[8]{};
    body[0] = info.model_id;
    body[1] = info.stage;
    store16(body + 2, kProtocolVersion);
    store32(body + 4, info.caps);
    return respond(send, ctx, req, Status::Ok, body, sizeof(body));
}

class StreamService {
public:
    explicit StreamService(StreamOps ops) noexcept : m_ops(ops) {}

    void reset() noexcept {
        if (m_active && m_ops.close != nullptr) {
            (void)m_ops.close(m_ops.ctx, Close::Abort);
        }
        clear_active();
    }

    bool active() const noexcept { return m_active; }

    bool dispatch(const Request &req, Send send, void *send_ctx) noexcept {
        switch (req.command) {
        case Command::StreamOpen: handle_open(req, send, send_ctx); return true;
        case Command::StreamRead: handle_read(req, send, send_ctx); return true;
        case Command::StreamWrite: handle_write(req, send, send_ctx); return true;
        case Command::StreamClose: handle_close(req, send, send_ctx); return true;
        default: return false;
        }
    }

private:
    void clear_active() noexcept {
        m_active = false;
        m_id = 0U;
        m_resource = Resource::File;
        m_access = Access::Read;
        m_size = 0U;
        m_offset = 0U;
        m_open_crc = 0U;
        m_crc = 0U;
    }

    uint32_t allocate_id() noexcept {
        uint32_t id = m_next_id;
        ++m_next_id;
        if (m_next_id == 0U) m_next_id = 1U;
        return id;
    }

    static bool valid_resource(uint8_t value) noexcept {
        return value >= static_cast<uint8_t>(Resource::File) && value <= static_cast<uint8_t>(Resource::Screenshot);
    }

    void abort_active() noexcept {
        if (m_active && m_ops.close != nullptr) {
            (void)m_ops.close(m_ops.ctx, Close::Abort);
        }
        clear_active();
    }

    void handle_open(const Request &req, Send send, void *send_ctx) noexcept {
        if (req.size < 16U) {
            (void)respond(send, send_ctx, req, Status::BadArg);
            return;
        }
        if (m_active) {
            (void)respond(send, send_ctx, req, Status::Busy);
            return;
        }
        const uint8_t resource_value = req.data[0];
        const uint8_t access_value = req.data[1];
        if (!valid_resource(resource_value) || access_value > static_cast<uint8_t>(Access::Write)) {
            (void)respond(send, send_ctx, req, Status::BadArg);
            return;
        }

        OpenRequest open{
            static_cast<Resource>(resource_value),
            static_cast<Access>(access_value),
            load16(req.data + 2),
            load32(req.data + 4),
            load32(req.data + 8),
            load32(req.data + 12),
            req.data + 16U,
            req.size - 16U,
        };
        if (open.access == Access::Read && open.crc != 0U) {
            (void)respond(send, send_ctx, req, Status::BadArg);
            return;
        }
        if (m_ops.open == nullptr || m_ops.close == nullptr) {
            (void)respond(send, send_ctx, req, Status::Unsupported);
            return;
        }

        uint32_t actual_size = open.size;
        const Status st = m_ops.open(m_ops.ctx, open, actual_size);
        if (st != Status::Ok) {
            (void)respond(send, send_ctx, req, st);
            return;
        }
        if (open.access == Access::Write && actual_size != open.size) {
            (void)m_ops.close(m_ops.ctx, Close::Abort);
            (void)respond(send, send_ctx, req, Status::IoErr);
            return;
        }

        m_active = true;
        m_id = allocate_id();
        m_resource = open.resource;
        m_access = open.access;
        m_size = actual_size;
        m_offset = 0U;
        m_open_crc = open.crc;
        m_crc = 0U;

        uint8_t body[10]{};
        store32(body, m_id);
        store32(body + 4, m_size);
        store16(body + 8, kChunkMax);
        if (!respond(send, send_ctx, req, Status::Ok, body, sizeof(body))) {
            abort_active();
        }
    }

    void handle_read(const Request &req, Send send, void *send_ctx) noexcept {
        if (req.size != 10U) {
            (void)respond(send, send_ctx, req, Status::BadArg);
            return;
        }
        const uint32_t id = load32(req.data);
        const uint32_t offset = load32(req.data + 4);
        const uint16_t count = load16(req.data + 8);
        if (!m_active || id != m_id || m_access != Access::Read || count == 0U || count > kChunkMax ||
            offset != m_offset || offset > m_size || count > (m_size - offset)) {
            (void)respond(send, send_ctx, req, Status::BadArg);
            return;
        }
        if (m_ops.read == nullptr) {
            (void)respond(send, send_ctx, req, Status::Unsupported);
            return;
        }

        uint32_t flags = 0U;
        uint8_t *data = m_scratch + 8U;
        const Status st = m_ops.read(m_ops.ctx, offset, data, count, flags);
        if (st != Status::Ok) {
            abort_active();
            (void)respond(send, send_ctx, req, st);
            return;
        }

        const uint32_t next_crc = crc32_ieee(m_crc, data, count);
        store32(m_scratch, next_crc);
        store32(m_scratch + 4, flags);
        if (respond(send, send_ctx, req, Status::Ok, m_scratch, 8U + count)) {
            m_crc = next_crc;
            m_offset += count;
        } else {
            abort_active();
        }
    }

    void handle_write(const Request &req, Send send, void *send_ctx) noexcept {
        if (req.size < 13U) {
            (void)respond(send, send_ctx, req, Status::BadArg);
            return;
        }
        const uint32_t id = load32(req.data);
        const uint32_t offset = load32(req.data + 4);
        const uint32_t wire_crc = load32(req.data + 8);
        const uint8_t *data = req.data + 12U;
        const size_t count_size = req.size - 12U;
        if (count_size > kChunkMax) {
            (void)respond(send, send_ctx, req, Status::BadArg);
            return;
        }
        const uint16_t count = static_cast<uint16_t>(count_size);
        if (!m_active || id != m_id || m_access != Access::Write || count == 0U ||
            offset != m_offset || offset > m_size || count > (m_size - offset)) {
            (void)respond(send, send_ctx, req, Status::BadArg);
            return;
        }
        const uint32_t next_crc = crc32_ieee(m_crc, data, count);
        if (wire_crc != next_crc) {
            (void)respond(send, send_ctx, req, Status::CrcErr);
            return;
        }
        if (m_ops.write == nullptr) {
            (void)respond(send, send_ctx, req, Status::Unsupported);
            return;
        }

        const Status st = m_ops.write(m_ops.ctx, offset, data, count);
        if (st != Status::Ok) {
            abort_active();
            (void)respond(send, send_ctx, req, st);
            return;
        }
        m_crc = next_crc;
        m_offset += count;
        uint8_t body[4]{};
        store32(body, m_offset);
        if (!respond(send, send_ctx, req, Status::Ok, body, sizeof(body))) {
            abort_active();
        }
    }

    void handle_close(const Request &req, Send send, void *send_ctx) noexcept {
        if (req.size != 5U) {
            (void)respond(send, send_ctx, req, Status::BadArg);
            return;
        }
        const uint32_t id = load32(req.data);
        const uint8_t action_value = req.data[4];
        if (action_value > static_cast<uint8_t>(Close::FinishAndBoot)) {
            (void)respond(send, send_ctx, req, Status::BadArg);
            return;
        }
        const Close action = static_cast<Close>(action_value);
        const bool recovery_abort = id == 0U && action == Close::Abort;
        if (!m_active) {
            (void)respond(send, send_ctx, req, recovery_abort ? Status::Ok : Status::BadArg);
            return;
        }
        if (!recovery_abort && id != m_id) {
            (void)respond(send, send_ctx, req, Status::BadArg);
            return;
        }
        if (m_ops.close == nullptr) {
            (void)respond(send, send_ctx, req, Status::Unsupported);
            return;
        }

        if (action == Close::Abort) {
            const Status st = m_ops.close(m_ops.ctx, Close::Abort);
            clear_active();
            (void)respond(send, send_ctx, req, st);
            return;
        }

        if (m_access == Access::Write && m_offset == m_size && m_crc != m_open_crc) {
            abort_active();
            (void)respond(send, send_ctx, req, Status::CrcErr);
            return;
        }
        if (m_offset != m_size ||
            (m_resource == Resource::RamImage && m_access == Access::Write && action == Close::Finish)) {
            (void)respond(send, send_ctx, req, Status::BadArg);
            return;
        }
        if (action == Close::FinishAndBoot &&
            (m_ops.boot == nullptr || m_access != Access::Write ||
             (m_resource != Resource::SystemImage && m_resource != Resource::RamImage))) {
            (void)respond(send, send_ctx, req, Status::Unsupported);
            return;
        }

        const Status st = m_ops.close(m_ops.ctx, action);
        if (st != Status::Ok) {
            abort_active();
            (void)respond(send, send_ctx, req, st);
            return;
        }

        const uint32_t final_crc = m_crc;
        const bool boot = action == Close::FinishAndBoot;
        clear_active();
        uint8_t body[4]{};
        store32(body, final_crc);
        if (respond(send, send_ctx, req, Status::Ok, body, sizeof(body)) && boot) {
            m_ops.boot(m_ops.ctx);
        }
    }

    StreamOps m_ops;
    bool m_active = false;
    uint32_t m_next_id = 1U;
    uint32_t m_id = 0U;
    Resource m_resource = Resource::File;
    Access m_access = Access::Read;
    uint32_t m_size = 0U;
    uint32_t m_offset = 0U;
    uint32_t m_open_crc = 0U;
    uint32_t m_crc = 0U;
    uint8_t m_scratch[8U + kChunkMax]{};
};

}  // namespace flint::protocol::wire
