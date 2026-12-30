#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace flint::protocol::wire {

namespace detail {

inline bool ascii_ieq(char a, char b) noexcept {
    if (a >= 'a' && a <= 'z') a = static_cast<char>(a - 'a' + 'A');
    if (b >= 'a' && b <= 'z') b = static_cast<char>(b - 'a' + 'A');
    return a == b;
}

inline bool path_ieq(const char *a, const char *b) noexcept {
    if (a == nullptr || b == nullptr) return false;
    while (*a != '\0' && *b != '\0') {
        if (!ascii_ieq(*a, *b)) return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

inline bool valid_utf8(const uint8_t *s, size_t n) noexcept {
    size_t i = 0U;
    while (i < n) {
        const uint8_t c = s[i];
        if (c < 0x80U) {
            ++i;
            continue;
        }
        size_t need = 0U;
        uint32_t value = 0U;
        uint32_t minimum = 0U;
        if ((c & 0xE0U) == 0xC0U) {
            need = 1U;
            value = c & 0x1FU;
            minimum = 0x80U;
        } else if ((c & 0xF0U) == 0xE0U) {
            need = 2U;
            value = c & 0x0FU;
            minimum = 0x800U;
        } else if ((c & 0xF8U) == 0xF0U) {
            need = 3U;
            value = c & 0x07U;
            minimum = 0x10000U;
        } else {
            return false;
        }
        if (i + need >= n) return false;
        for (size_t j = 1U; j <= need; ++j) {
            const uint8_t cc = s[i + j];
            if ((cc & 0xC0U) != 0x80U) return false;
            value = (value << 6U) | (cc & 0x3FU);
        }
        if (value < minimum || value > 0x10FFFFU || (value >= 0xD800U && value <= 0xDFFFU)) return false;
        i += need + 1U;
    }
    return true;
}

}  // namespace detail

inline bool canonical_remote_path(const uint8_t *bytes, size_t size, char out[256], bool allow_root) noexcept {
    if (bytes == nullptr || out == nullptr || size == 0U || size >= 256U || !detail::valid_utf8(bytes, size)) return false;
    if (bytes[0] != '/') return false;
    if (size == 1U) {
        if (!allow_root) return false;
        out[0] = '/';
        out[1] = '\0';
        return true;
    }
    if (bytes[size - 1U] == '/') return false;

    size_t segment_start = 1U;
    for (size_t i = 1U; i <= size; ++i) {
        if (i != size && bytes[i] != '/') continue;
        const size_t len = i - segment_start;
        if (len == 0U) return false;
        if ((len == 1U && bytes[segment_start] == '.') ||
            (len == 2U && bytes[segment_start] == '.' && bytes[segment_start + 1U] == '.')) {
            return false;
        }
        const uint8_t last = bytes[i - 1U];
        if (last == '.' || last == ' ') return false;
        for (size_t j = segment_start; j < i; ++j) {
            const uint8_t c = bytes[j];
            if (c == 0U || c < 0x20U || c == 0x7FU || c == '\\' || c == ':') return false;
        }
        segment_start = i + 1U;
    }

    memcpy(out, bytes, size);
    out[size] = '\0';
    return true;
}

inline bool reserved_remote_path(const char *path) noexcept {
    return detail::path_ieq(path, "/FHID.TMP") || detail::path_ieq(path, "/.fhid-upload.tmp");
}

}  // namespace flint::protocol::wire
