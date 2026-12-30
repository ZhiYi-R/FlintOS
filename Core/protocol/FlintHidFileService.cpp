#include "protocol/FlintHidFileService.hpp"

#include <string.h>

namespace flint::protocol::wire {

namespace {

constexpr char kUploadTempPath[] = "/FHID.TMP";

bool copy_canonical(const char *path, char out[256]) noexcept {
    const size_t n = strlen(path);
    if (n == 0U || n >= 256U) return false;
    memcpy(out, path, n + 1U);
    return true;
}

}  // namespace

bool protected_remote_path(const char *path) noexcept {
    return reserved_remote_path(path) ||
           detail::path_ieq(path, "/FLINTOS.ROM") ||
           detail::path_ieq(path, "/STOCK_OS.ROM") ||
           detail::path_ieq(path, "/flintos_config.json") ||
           detail::path_ieq(path, "/flintos_config.tmp") ||
           detail::path_ieq(path, "/flintos_config.bak") ||
           detail::path_ieq(path, "/existos_config.json") ||
           detail::path_ieq(path, "/existos_config.bak");
}

Status map_fs_status(pal::fs::Status status) noexcept {
    switch (status) {
    case pal::fs::Status::Ok: return Status::Ok;
    case pal::fs::Status::NoFile: return Status::NotFound;
    case pal::fs::Status::Denied: return Status::Denied;
    case pal::fs::Status::Invalid: return Status::BadArg;
    case pal::fs::Status::NoFilesystem:
    case pal::fs::Status::IoError:
    default: return Status::IoErr;
    }
}

FlintHidFileService::FlintHidFileService(FileServiceOps ops) noexcept : m_ops(ops) {}

bool FlintHidFileService::reads_enabled() const noexcept {
    return pal::fs::is_mounted() && (m_ops.read_enabled == nullptr || m_ops.read_enabled(m_ops.ctx));
}

bool FlintHidFileService::writes_enabled() const noexcept {
    return reads_enabled() && m_ops.write_enabled != nullptr && m_ops.write_enabled(m_ops.ctx);
}

void FlintHidFileService::clear_transfer() noexcept {
    if (m_file) (void)pal::fs::close(m_file);
    m_transfer_open = false;
    m_access = Access::Read;
    m_target[0] = '\0';
}

void FlintHidFileService::reset() noexcept {
    if (m_transfer_open && m_access == Access::Write) {
        clear_transfer();
        (void)pal::fs::remove(kUploadTempPath);
    } else {
        clear_transfer();
    }
    close_listing();
}

void FlintHidFileService::close_listing() noexcept {
    if (m_listing_open) {
        (void)pal::fs::closedir(m_dir);
        m_listing_open = false;
    }
    m_listing_cursor = 0U;
    m_listing_path[0] = '\0';
}

Status FlintHidFileService::open(const OpenRequest &req, uint32_t &actual_size) noexcept {
    if (req.resource != Resource::File) return Status::Unsupported;
    if (m_transfer_open) return Status::Busy;
    char path[256]{};
    if (!canonical_remote_path(req.key, req.key_size, path, false) || reserved_remote_path(path)) {
        return Status::BadArg;
    }
    if (!reads_enabled()) return Status::IoErr;

    if (req.access == Access::Read) {
        if (req.flags != 0U || req.base != 0U || req.size != 0U || req.crc != 0U) return Status::BadArg;
        pal::fs::File file{};
        Status st = map_fs_status(pal::fs::open(file, path, pal::fs::OpenMode::Read));
        if (st != Status::Ok) return st;
        m_file = file;
        m_transfer_open = true;
        m_access = Access::Read;
        m_target[0] = '\0';
        actual_size = pal::fs::size(file);
        return Status::Ok;
    }

    if (!writes_enabled()) return Status::Denied;
    if (protected_remote_path(path)) return Status::Denied;
    if (req.flags != 0U || req.base != 0U) return Status::BadArg;
    if (pal::fs::exists(path)) return Status::Denied;
    const char *slash = strrchr(path, '/');
    if (slash != nullptr && slash != path) {
        char parent[256]{};
        const size_t parent_len = static_cast<size_t>(slash - path);
        memcpy(parent, path, parent_len);
        parent[parent_len] = '\0';
        pal::fs::Dir parent_dir{};
        const Status dir_st = map_fs_status(pal::fs::opendir(parent_dir, parent));
        if (dir_st != Status::Ok) return dir_st;
        (void)pal::fs::closedir(parent_dir);
    }
    close_listing();
    (void)pal::fs::remove(kUploadTempPath);
    pal::fs::File file{};
    Status st = map_fs_status(pal::fs::open(file, kUploadTempPath, pal::fs::OpenMode::WriteCreate));
    if (st != Status::Ok) return st;
    m_file = file;
    m_transfer_open = true;
    m_access = Access::Write;
    (void)copy_canonical(path, m_target);
    actual_size = req.size;
    return Status::Ok;
}

Status FlintHidFileService::read(uint32_t offset, uint8_t *out, uint16_t count, uint32_t &flags) noexcept {
    flags = 0U;
    if (!m_transfer_open || m_access != Access::Read || out == nullptr) return Status::BadArg;
    Status st = map_fs_status(pal::fs::seek(m_file, offset));
    if (st != Status::Ok) return st;
    uint32_t got = 0U;
    st = map_fs_status(pal::fs::read(m_file, out, count, &got));
    return st == Status::Ok && got == count ? Status::Ok : Status::IoErr;
}

Status FlintHidFileService::write(uint32_t offset, const uint8_t *data, uint16_t count) noexcept {
    if (!m_transfer_open || m_access != Access::Write || data == nullptr) return Status::BadArg;
    Status st = map_fs_status(pal::fs::seek(m_file, offset));
    if (st != Status::Ok) return st;
    uint32_t put = 0U;
    st = map_fs_status(pal::fs::write(m_file, data, count, &put));
    return st == Status::Ok && put == count ? Status::Ok : Status::IoErr;
}

Status FlintHidFileService::close(Close action) noexcept {
    if (!m_transfer_open) return Status::NotFound;
    if (action == Close::FinishAndBoot) return Status::Unsupported;
    if (action == Close::Abort || m_access == Access::Read) {
        const bool cleanup = m_access == Access::Write;
        clear_transfer();
        if (cleanup) (void)pal::fs::remove(kUploadTempPath);
        return Status::Ok;
    }

    if (pal::fs::exists(m_target)) return Status::Denied;
    Status st = map_fs_status(pal::fs::sync(m_file));
    const Status close_st = map_fs_status(pal::fs::close(m_file));
    if (st == Status::Ok) st = close_st;
    m_file = {};
    if (st != Status::Ok) {
        m_transfer_open = false;
        (void)pal::fs::remove(kUploadTempPath);
        return st;
    }
    st = map_fs_status(pal::fs::rename(kUploadTempPath, m_target));
    if (st == Status::Ok) st = map_fs_status(pal::fs::sync_storage());
    if (st != Status::Ok) {
        m_transfer_open = false;
        (void)pal::fs::remove(kUploadTempPath);
        return st;
    }
    m_transfer_open = false;
    m_target[0] = '\0';
    return Status::Ok;
}

bool FlintHidFileService::dispatch(const Request &req, Send send, void *send_ctx, bool stream_active) noexcept {
    if (req.command == Command::FileList) {
        if (stream_active) {
            (void)respond(send, send_ctx, req, Status::Busy);
        } else {
            handle_list(req, send, send_ctx);
        }
        return true;
    }
    if (req.command == Command::FileMutate) {
        if (stream_active) {
            (void)respond(send, send_ctx, req, Status::Busy);
        } else {
            handle_mutate(req, send, send_ctx);
        }
        return true;
    }
    return false;
}

void FlintHidFileService::handle_list(const Request &req, Send send, void *send_ctx) noexcept {
    if (req.size < 5U) {
        (void)respond(send, send_ctx, req, Status::BadArg);
        return;
    }
    if (!reads_enabled()) {
        (void)respond(send, send_ctx, req, Status::IoErr);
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
        pal::fs::Dir dir{};
        Status st = map_fs_status(pal::fs::opendir(dir, path));
        if (st != Status::Ok) {
            (void)respond(send, send_ctx, req, st);
            return;
        }
        m_dir = dir;
        m_listing_open = true;
        m_listing_cursor = 0U;
        (void)copy_canonical(path, m_listing_path);
    } else if (!m_listing_open || cursor != m_listing_cursor || strcmp(path, m_listing_path) != 0) {
        (void)respond(send, send_ctx, req, Status::BadArg);
        return;
    }

    const bool is_root = strcmp(m_listing_path, "/") == 0;
    for (;;) {
        pal::fs::Entry entry{};
        bool has_entry = false;
        Status st = map_fs_status(pal::fs::readdir(m_dir, entry, &has_entry));
        if (st != Status::Ok) {
            close_listing();
            (void)respond(send, send_ctx, req, st);
            return;
        }
        if (!has_entry) {
            close_listing();
            uint8_t body[4]{};
            store32(body, 0xFFFFFFFFUL);
            (void)respond(send, send_ctx, req, Status::Ok, body, sizeof(body));
            return;
        }

        ++m_listing_cursor;
        if (strcmp(entry.name, ".") == 0 || strcmp(entry.name, "..") == 0 ||
            (is_root && (detail::path_ieq(entry.name, "FHID.TMP") ||
                         detail::path_ieq(entry.name, ".fhid-upload.tmp")))) {
            continue;
        }

        const size_t name_len = strlen(entry.name);
        if (name_len == 0U || name_len > 255U || 9U + name_len > kMessageMax) {
            close_listing();
            (void)respond(send, send_ctx, req, Status::IoErr);
            return;
        }
        uint8_t body[9U + 255U]{};
        store32(body, m_listing_cursor);
        body[4] = entry.is_dir ? 1U : 0U;
        store32(body + 5, entry.size);
        memcpy(body + 9, entry.name, name_len);
        if (!respond(send, send_ctx, req, Status::Ok, body, 9U + name_len)) {
            close_listing();
        }
        return;
    }
}

Status FlintHidFileService::handle_mutate_status(const Request &req) noexcept {
    if (req.size < 3U) return Status::BadArg;
    const uint8_t op = req.data[0];
    const uint16_t len = load16(req.data + 1);
    if (op < 1U || op > 4U || len == 0U || req.size < 3U + len) return Status::BadArg;
    const size_t tail_size = req.size - 3U - len;
    if (op != 4U && tail_size != 0U) return Status::BadArg;
    if (op == 4U && tail_size == 0U) return Status::BadArg;
    if (!writes_enabled()) return Status::Denied;

    char path[256]{};
    if (!canonical_remote_path(req.data + 3U, len, path, false)) {
        return Status::BadArg;
    }
    if (protected_remote_path(path)) {
        return Status::Denied;
    }

    char target[256]{};
    if (op == 4U) {
        if (!canonical_remote_path(req.data + 3U + len, tail_size, target, false)) {
            return Status::BadArg;
        }
        if (protected_remote_path(target)) {
            return Status::Denied;
        }
        if (pal::fs::exists(target)) {
            return Status::Denied;
        }
    }

    close_listing();
    pal::fs::Status fs_st = pal::fs::Status::Invalid;
    switch (op) {
    case 1U:
        fs_st = pal::fs::mkdir(path);
        break;
    case 2U:
        fs_st = pal::fs::remove(path);
        break;
    case 3U:
        fs_st = pal::fs::remove_recursive(path);
        break;
    case 4U:
        fs_st = pal::fs::rename(path, target);
        break;
    default:
        return Status::BadArg;
    }
    Status st = map_fs_status(fs_st);
    if (st == Status::Ok) st = map_fs_status(pal::fs::sync_storage());
    return st;
}

void FlintHidFileService::handle_mutate(const Request &req, Send send, void *send_ctx) noexcept {
    (void)respond(send, send_ctx, req, handle_mutate_status(req));
}

}  // namespace flint::protocol::wire
