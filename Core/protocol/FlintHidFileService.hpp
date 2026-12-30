#pragma once

#include <stddef.h>
#include <stdint.h>

#include "pal/fs.hpp"
#include "protocol/FlintHidRemotePath.hpp"
#include "protocol/FlintHidService.hpp"

namespace flint::protocol::wire {

struct FileServiceOps {
    void *ctx = nullptr;
    bool (*read_enabled)(void *ctx) = nullptr;
    bool (*write_enabled)(void *ctx) = nullptr;
};

class FlintHidFileService {
public:
    explicit FlintHidFileService(FileServiceOps ops = {}) noexcept;

    StreamOps stream_ops() noexcept {
        return StreamOps{
            this,
            &FlintHidFileService::open_thunk,
            &FlintHidFileService::read_thunk,
            &FlintHidFileService::write_thunk,
            &FlintHidFileService::close_thunk,
            nullptr,
        };
    }

    void reset() noexcept;
    bool dispatch(const Request &req, Send send, void *send_ctx, bool stream_active) noexcept;

    Status open(const OpenRequest &req, uint32_t &actual_size) noexcept;
    Status read(uint32_t offset, uint8_t *out, uint16_t count, uint32_t &flags) noexcept;
    Status write(uint32_t offset, const uint8_t *data, uint16_t count) noexcept;
    Status close(Close action) noexcept;

private:
    static Status open_thunk(void *ctx, const OpenRequest &req, uint32_t &actual_size) noexcept {
        return static_cast<FlintHidFileService *>(ctx)->open(req, actual_size);
    }
    static Status read_thunk(void *ctx, uint32_t offset, uint8_t *out, uint16_t count, uint32_t &flags) noexcept {
        return static_cast<FlintHidFileService *>(ctx)->read(offset, out, count, flags);
    }
    static Status write_thunk(void *ctx, uint32_t offset, const uint8_t *data, uint16_t count) noexcept {
        return static_cast<FlintHidFileService *>(ctx)->write(offset, data, count);
    }
    static Status close_thunk(void *ctx, Close action) noexcept {
        return static_cast<FlintHidFileService *>(ctx)->close(action);
    }

    bool reads_enabled() const noexcept;
    bool writes_enabled() const noexcept;
    void close_listing() noexcept;
    void clear_transfer() noexcept;
    void handle_list(const Request &req, Send send, void *send_ctx) noexcept;
    Status handle_mutate_status(const Request &req) noexcept;
    void handle_mutate(const Request &req, Send send, void *send_ctx) noexcept;

    FileServiceOps m_ops;
    pal::fs::File m_file{};
    bool m_transfer_open = false;
    Access m_access = Access::Read;
    char m_target[256]{};

    pal::fs::Dir m_dir{};
    bool m_listing_open = false;
    uint32_t m_listing_cursor = 0U;
    char m_listing_path[256]{};
};

bool protected_remote_path(const char *path) noexcept;
Status map_fs_status(pal::fs::Status status) noexcept;

}  // namespace flint::protocol::wire
