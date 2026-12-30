#pragma once

#include <stdint.h>
#include <string.h>

#include "ff.h"
#include "protocol/FlintHidRemotePath.hpp"
#include "protocol/FlintHidService.hpp"

namespace flint::protocol::wire {

// Single-threaded read-only FatFs file provider for bootloaders.
class FlintHidFatReader {
public:
    void reset() noexcept {
        close_file();
        close_listing();
    }

    Status open(const OpenRequest &req, uint32_t &actual_size) noexcept {
        if (req.resource != Resource::File || req.access != Access::Read) return Status::Unsupported;
        if (m_file_open) return Status::Busy;
        if (req.flags != 0U || req.base != 0U || req.size != 0U || req.crc != 0U) return Status::BadArg;
        char path[256]{};
        if (!canonical_remote_path(req.key, req.key_size, path, false) || reserved_remote_path(path)) {
            return Status::BadArg;
        }
        close_file();
        const FRESULT fr = f_open(&m_file, fat_path(path), FA_READ);
        if (fr != FR_OK) return map_fresult(fr);
        m_file_open = true;
        actual_size = static_cast<uint32_t>(f_size(&m_file));
        return Status::Ok;
    }

    Status read(uint32_t offset, uint8_t *out, uint16_t count, uint32_t &flags) noexcept {
        flags = 0U;
        if (!m_file_open || out == nullptr) return Status::BadArg;
        FRESULT fr = f_lseek(&m_file, offset);
        if (fr != FR_OK) return map_fresult(fr);
        UINT got = 0U;
        fr = f_read(&m_file, out, count, &got);
        return fr == FR_OK && got == count ? Status::Ok : Status::IoErr;
    }

    Status close() noexcept {
        if (!m_file_open) return Status::NotFound;
        close_file();
        return Status::Ok;
    }

    bool list(const Request &req, Send send, void *send_ctx) noexcept {
        handle_list(req, send, send_ctx);
        return true;
    }

private:
    static Status map_fresult(FRESULT fr) noexcept {
        switch (fr) {
        case FR_OK: return Status::Ok;
        case FR_NO_FILE:
        case FR_NO_PATH: return Status::NotFound;
        case FR_DENIED:
        case FR_LOCKED: return Status::Denied;
        case FR_INVALID_NAME:
        case FR_INVALID_PARAMETER:
        case FR_INVALID_DRIVE: return Status::BadArg;
        default: return Status::IoErr;
        }
    }

    const char *fat_path(const char *canonical) noexcept {
        m_fat_path[0] = '0';
        m_fat_path[1] = ':';
        const size_t n = strlen(canonical);
        memcpy(m_fat_path + 2, canonical, n + 1U);
        return m_fat_path;
    }

    void close_file() noexcept {
        if (m_file_open) (void)f_close(&m_file);
        m_file_open = false;
    }

    void close_listing() noexcept {
        if (m_listing_open) (void)f_closedir(&m_dir);
        m_listing_open = false;
        m_listing_cursor = 0U;
        m_listing_path[0] = '\0';
    }

    void handle_list(const Request &req, Send send, void *send_ctx) noexcept {
        if (req.size < 5U) {
            (void)respond(send, send_ctx, req, Status::BadArg);
            return;
        }
        const uint32_t cursor = load32(req.data);
        char path[256]{};
        if (!canonical_remote_path(req.data + 4U, req.size - 4U, path, true)) {
            (void)respond(send, send_ctx, req, Status::BadArg);
            return;
        }

        if (cursor == 0U) {
            close_listing();
            const FRESULT fr = f_opendir(&m_dir, fat_path(path));
            if (fr != FR_OK) {
                (void)respond(send, send_ctx, req, map_fresult(fr));
                return;
            }
            m_listing_open = true;
            m_listing_cursor = 0U;
            const size_t n = strlen(path);
            memcpy(m_listing_path, path, n + 1U);
        } else if (!m_listing_open || cursor != m_listing_cursor || strcmp(path, m_listing_path) != 0) {
            (void)respond(send, send_ctx, req, Status::BadArg);
            return;
        }

        const bool is_root = strcmp(m_listing_path, "/") == 0;
        for (;;) {
            FILINFO info{};
            const FRESULT fr = f_readdir(&m_dir, &info);
            if (fr != FR_OK) {
                close_listing();
                (void)respond(send, send_ctx, req, map_fresult(fr));
                return;
            }
            if (info.fname[0] == '\0') {
                close_listing();
                memset(m_list_body, 0, 4);
                store32(m_list_body, 0xFFFFFFFFUL);
                (void)respond(send, send_ctx, req, Status::Ok, m_list_body, 4U);
                return;
            }

            ++m_listing_cursor;
            if (strcmp(info.fname, ".") == 0 || strcmp(info.fname, "..") == 0 ||
                (is_root && (detail::path_ieq(info.fname, "FHID.TMP") ||
                             detail::path_ieq(info.fname, ".fhid-upload.tmp")))) {
                continue;
            }

            const size_t name_len = strlen(info.fname);
            if (name_len == 0U || name_len > 255U || 9U + name_len > kMessageMax) {
                close_listing();
                (void)respond(send, send_ctx, req, Status::IoErr);
                return;
            }
            memset(m_list_body, 0, sizeof(m_list_body));
            store32(m_list_body, m_listing_cursor);
            m_list_body[4] = (info.fattrib & AM_DIR) != 0U ? 1U : 0U;
            store32(m_list_body + 5, static_cast<uint32_t>(info.fsize));
            memcpy(m_list_body + 9, info.fname, name_len);
            if (!respond(send, send_ctx, req, Status::Ok, m_list_body, 9U + name_len)) {
                close_listing();
            }
            return;
        }
    }

    FIL m_file{};
    bool m_file_open = false;
    DIR m_dir{};
    bool m_listing_open = false;
    uint32_t m_listing_cursor = 0U;
    char m_listing_path[256]{};
    char m_fat_path[260]{};
    uint8_t m_list_body[9U + 255U]{};
};

}  // namespace flint::protocol::wire
