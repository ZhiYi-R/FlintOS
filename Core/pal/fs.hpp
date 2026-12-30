/**
 * @file Core/pal/fs.hpp
 * @brief Platform virtual filesystem interface using opaque file handles.
 */
#pragma once

#include <stdint.h>

namespace flint {
namespace pal {
namespace fs {

enum class Status : int {
    Ok = 0,
    NoFile,
    NoFilesystem,
    IoError,
    Denied,
    Invalid,
};

enum class OpenMode : uint8_t {
    Read = 1,
    WriteCreate = 2,
};

constexpr bool ok(Status s) noexcept {
    return s == Status::Ok;
}

struct File {
    void *handle;
    constexpr File(void *h = nullptr) noexcept : handle(h) {}
    constexpr explicit operator bool() const noexcept { return handle != nullptr; }
};

struct Dir {
    void *handle;
    constexpr Dir(void *h = nullptr) noexcept : handle(h) {}
    constexpr explicit operator bool() const noexcept { return handle != nullptr; }
};

struct Entry {
    char name[256];
    uint32_t size;
    bool is_dir;
};

struct SpaceInfo {
    uint32_t total_kb;
    uint32_t free_kb;
};

bool is_mounted();
Status mount();
Status format();
Status sync_storage();

Status open(File &f, const char *path, OpenMode mode);
Status read(File &f, void *buf, uint32_t len, uint32_t *out_read);
Status write(File &f, const void *buf, uint32_t len, uint32_t *out_written);
Status seek(File &f, uint32_t offset);
uint32_t size(const File &f);
Status sync(File &f);
Status close(File &f);

bool exists(const char *path);
Status remove(const char *path);
Status remove_recursive(const char *path);
Status mkdir(const char *path);
Status rename(const char *from, const char *to);

Status opendir(Dir &d, const char *path);
Status readdir(Dir &d, Entry &out, bool *has_entry);
Status closedir(Dir &d);

Status get_space(SpaceInfo &out);

}  // namespace fs
}  // namespace pal
}  // namespace flint
