#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace flint::protocol::wire {

inline constexpr size_t kReportSize = 64;
inline constexpr size_t kHeaderSize = 10;
inline constexpr size_t kPayloadSize = 54;
inline constexpr size_t kMessageMax = 2060;
inline constexpr uint8_t kVersion = 2;
inline constexpr uint8_t kRequestWindow = 2;

enum class Kind : uint8_t { Request = 0, Response = 1, Ack = 2 };

enum class Command : uint8_t {
    Hello = 0x01,
    Info = 0x02,
    Power = 0x03,
    CalcStart = 0x10,
    CalcPoll = 0x11,
    CalcCancel = 0x12,
    DiskInfo = 0x20,
    DiskFormat = 0x21,
    DiskSelfTest = 0x22,
    FileList = 0x30,
    FileMutate = 0x31,
    StreamOpen = 0x40,
    StreamRead = 0x41,
    StreamWrite = 0x42,
    StreamClose = 0x43,
};

enum class Status : uint8_t {
    Ok = 0,
    BadCmd = 1,
    BadArg = 2,
    Busy = 3,
    Timeout = 4,
    CrcErr = 5,
    IoErr = 6,
    Unsupported = 7,
    InvalidImage = 8,
    NotFound = 9,
    Denied = 10,
};

struct Frame {
    Kind kind;
    bool last;
    Command command;
    uint16_t transaction;
    uint16_t fragment;
    uint8_t length;
    const uint8_t *payload;
};

struct Request {
    Command command;
    uint16_t transaction;
    const uint8_t *data;
    size_t size;
};

using Send = bool (*)(const uint8_t report[kReportSize], void *ctx);
using Dispatch = void (*)(const Request &, void *ctx);

inline uint16_t load16(const uint8_t *p) noexcept {
    return static_cast<uint16_t>(static_cast<uint16_t>(p[0]) |
                                 (static_cast<uint16_t>(p[1]) << 8U));
}

inline uint32_t load32(const uint8_t *p) noexcept {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8U) |
           (static_cast<uint32_t>(p[2]) << 16U) |
           (static_cast<uint32_t>(p[3]) << 24U);
}

inline void store16(uint8_t *p, uint16_t v) noexcept {
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8U);
}

inline void store32(uint8_t *p, uint32_t v) noexcept {
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8U);
    p[2] = static_cast<uint8_t>(v >> 16U);
    p[3] = static_cast<uint8_t>(v >> 24U);
}

inline bool valid_frame(const Frame &frame) noexcept {
    if (static_cast<uint8_t>(frame.kind) > static_cast<uint8_t>(Kind::Ack)) return false;
    if (static_cast<uint8_t>(frame.command) == 0U || frame.transaction == 0U) return false;
    if (frame.length > kPayloadSize) return false;
    if (frame.length != 0U && frame.payload == nullptr) return false;

    if (frame.kind == Kind::Ack) {
        return frame.last && frame.length == 0U;
    }
    if (!frame.last && frame.length != kPayloadSize) return false;
    if (frame.length == 0U) {
        return frame.kind == Kind::Request && frame.last && frame.fragment == 0U;
    }
    return true;
}

inline bool decode(const uint8_t *raw, size_t size, Frame &frame) noexcept {
    if (raw == nullptr || size != kReportSize) return false;
    if (raw[0] != 'F' || raw[1] != 'H' || raw[2] != kVersion) return false;

    const uint8_t kind_bits = static_cast<uint8_t>(raw[3] & 0x7fU);
    if (kind_bits > static_cast<uint8_t>(Kind::Ack)) return false;

    Frame parsed{
        static_cast<Kind>(kind_bits),
        (raw[3] & 0x80U) != 0U,
        static_cast<Command>(raw[4]),
        load16(raw + 6),
        load16(raw + 8),
        raw[5],
        raw + kHeaderSize,
    };
    if (!valid_frame(parsed)) return false;
    frame = parsed;
    return true;
}

inline bool encode(uint8_t *raw, const Frame &frame) noexcept {
    if (raw == nullptr || !valid_frame(frame)) return false;
    memset(raw, 0, kReportSize);
    raw[0] = 'F';
    raw[1] = 'H';
    raw[2] = kVersion;
    raw[3] = static_cast<uint8_t>(static_cast<uint8_t>(frame.kind) | (frame.last ? 0x80U : 0U));
    raw[4] = static_cast<uint8_t>(frame.command);
    raw[5] = frame.length;
    store16(raw + 6, frame.transaction);
    store16(raw + 8, frame.fragment);
    if (frame.length != 0U) memcpy(raw + kHeaderSize, frame.payload, frame.length);
    return true;
}

inline bool respond(Send send, void *ctx, const Request &req, Status status,
                    const void *data = nullptr, size_t size = 0) noexcept {
    if (send == nullptr || static_cast<uint8_t>(status) > static_cast<uint8_t>(Status::Denied) ||
        size >= kMessageMax || (size != 0U && data == nullptr)) {
        return false;
    }

    const auto *bytes = static_cast<const uint8_t *>(data);
    const size_t total = size + 1U;
    size_t off = 0U;
    uint16_t fragment = 0U;
    while (off < total) {
        uint8_t chunk[kPayloadSize]{};
        const size_t take = (total - off < kPayloadSize) ? (total - off) : kPayloadSize;
        for (size_t i = 0U; i < take; ++i) {
            const size_t logical = off + i;
            chunk[i] = logical == 0U ? static_cast<uint8_t>(status) : bytes[logical - 1U];
        }

        const Frame frame{
            Kind::Response,
            off + take == total,
            req.command,
            req.transaction,
            fragment++,
            static_cast<uint8_t>(take),
            chunk,
        };
        uint8_t report[kReportSize]{};
        if (!encode(report, frame) || !send(report, ctx)) return false;
        off += take;
    }
    return true;
}

class Server {
public:
    void reset() noexcept {
        m_active = false;
        m_command = Command::Hello;
        m_transaction = 0U;
        m_next_fragment = 0U;
        m_size = 0U;
    }

    void receive(const uint8_t *raw, size_t size, Send send, Dispatch dispatch, void *ctx) noexcept {
        Frame frame{};
        if (!decode(raw, size, frame)) {
            reset();
            return;
        }
        if (frame.kind != Kind::Request) {
            reset();
            return;
        }

        if (frame.fragment == 0U) {
            m_active = true;
            m_command = frame.command;
            m_transaction = frame.transaction;
            m_next_fragment = 1U;
            m_size = 0U;
        } else {
            if (!m_active || frame.command != m_command || frame.transaction != m_transaction ||
                frame.fragment != m_next_fragment) {
                reset();
                return;
            }
            ++m_next_fragment;
        }

        if (m_size + frame.length > kMessageMax) {
            reset();
            return;
        }
        if (frame.length != 0U) memcpy(m_buffer + m_size, frame.payload, frame.length);
        m_size += frame.length;

        if (!frame.last && (frame.fragment % kRequestWindow) == (kRequestWindow - 1U)) {
            const Frame ack{Kind::Ack, true, frame.command, frame.transaction, frame.fragment, 0U, nullptr};
            uint8_t report[kReportSize]{};
            if (!encode(report, ack) || send == nullptr || !send(report, ctx)) {
                reset();
                return;
            }
        }

        if (frame.last) {
            const Command command = m_command;
            const uint16_t transaction = m_transaction;
            const size_t message_size = m_size;
            reset();
            if (dispatch != nullptr) {
                const Request request{command, transaction, m_buffer, message_size};
                dispatch(request, ctx);
            }
        }
    }

private:
    bool m_active = false;
    Command m_command = Command::Hello;
    uint16_t m_transaction = 0U;
    uint16_t m_next_fragment = 0U;
    size_t m_size = 0U;
    uint8_t m_buffer[kMessageMax]{};
};

}  // namespace flint::protocol::wire
