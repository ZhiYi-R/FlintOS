/**
 * @file Ports/hp39gii/bootloader/Vm/ZramCodec.hpp
 * @brief Sparse-span and MiniLZO 1 KiB page codec for ZRAM backing.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "minilzo.h"

namespace flint::vm {

constexpr uint32_t kZramPageSize = 1024u;
constexpr uint32_t kZramPageWords = kZramPageSize / sizeof(uint32_t);
constexpr uint16_t kZramFlagRaw = 0x8000u;
constexpr uint16_t kZramLenMask = 0x7FFFu;
constexpr uint16_t kZramShortRaw = 0x8000u;
constexpr uint16_t kZramPackError = 0xFFFFu;

// Pack a 1 KiB word-aligned page into encoded[0..encoded_cap).
// Return tag encoding:
//   0                        -> all-zero page (0 bytes stored)
//   kZramPackError           -> compression error
//   kZramFlagRaw | 1024      -> incompressible full page (store `page` directly)
//   kZramFlagRaw | len (<1K) -> sparse span in `encoded` (4-byte header + payload)
//   len (<1K, flag clear)    -> full-page MiniLZO stream in `encoded`
inline uint16_t zram_pack(const uint32_t *page,
                          uint8_t *encoded,
                          size_t encoded_cap,
                          void *wrkmem) {
    unsigned first = 0u;
    unsigned last = kZramPageWords;

    while (first < kZramPageWords &&
           (page[first] | page[first + 1u] | page[first + 2u] | page[first + 3u]) == 0u) {
        first += 4u;
    }
    if (first == kZramPageWords) {
        return 0u;
    }
    while (page[first] == 0u) {
        ++first;
    }
    while (last >= first + 4u &&
           (page[last - 1u] | page[last - 2u] | page[last - 3u] | page[last - 4u]) == 0u) {
        last -= 4u;
    }
    while (page[last - 1u] == 0u) {
        --last;
    }

    const unsigned words = last - first;
    const unsigned bytes = words * 4u;

    if (bytes <= 32u) {
        if (encoded_cap < bytes + 4u) {
            return kZramPackError;
        }
        const uint16_t hdr[2] = {
            static_cast<uint16_t>(first),
            static_cast<uint16_t>(words | kZramShortRaw),
        };
        memcpy(encoded, hdr, sizeof(hdr));
        memcpy(encoded + 4u, page + first, bytes);
        return static_cast<uint16_t>(kZramFlagRaw | (bytes + 4u));
    }

    if (bytes <= 896u) {
        const size_t worst_case = bytes + (bytes / 16u) + 64u + 3u;
        if (encoded_cap < 4u + worst_case) {
            return kZramPackError;
        }
        lzo_uint n = encoded_cap - 4u;
        const int rc = lzo1x_1_compress(
            reinterpret_cast<const lzo_bytep>(page + first),
            bytes,
            reinterpret_cast<lzo_bytep>(encoded + 4u),
            &n,
            wrkmem);
        if (rc != LZO_E_OK || n == 0u || n > encoded_cap - 4u) {
            return kZramPackError;
        }
        uint16_t hdr[2] = {static_cast<uint16_t>(first), static_cast<uint16_t>(words)};
        if (n >= bytes) {
            if (encoded_cap < bytes + 4u) {
                return kZramPackError;
            }
            memcpy(encoded + 4u, page + first, bytes);
            n = bytes;
            hdr[1] = static_cast<uint16_t>(words | kZramShortRaw);
        }
        memcpy(encoded, hdr, sizeof(hdr));
        return static_cast<uint16_t>(kZramFlagRaw | (static_cast<unsigned>(n) + 4u));
    }

    constexpr size_t kFullWorstCase = kZramPageSize + (kZramPageSize / 16u) + 64u + 3u;
    if (encoded_cap < kFullWorstCase) {
        return kZramPackError;
    }
    lzo_uint n = encoded_cap;
    const int rc = lzo1x_1_compress(
        reinterpret_cast<const lzo_bytep>(page),
        kZramPageSize,
        reinterpret_cast<lzo_bytep>(encoded),
        &n,
        wrkmem);
    if (rc != LZO_E_OK || n == 0u || n > encoded_cap) {
        return kZramPackError;
    }
    if (n >= kZramPageSize) {
        return static_cast<uint16_t>(kZramFlagRaw | kZramPageSize);
    }
    return static_cast<uint16_t>(n);
}

// Unpack a ZRAM slot described by `tag` into 1 KiB `dst`.
// Returns false if `tag` or payload framing is corrupt.
inline bool zram_unpack(uint8_t *dst, const uint8_t *slot, uint16_t tag) {
    if (tag == 0u) {
        memset(dst, 0, kZramPageSize);
        return true;
    }
    const uint16_t len = static_cast<uint16_t>(tag & kZramLenMask);
    if ((tag & kZramFlagRaw) != 0u) {
        if (len == kZramPageSize) {
            memcpy(dst, slot, kZramPageSize);
            return true;
        }
        if (len <= 4u || len > kZramPageSize) {
            return false;
        }
        uint16_t hdr[2];
        memcpy(hdr, slot, sizeof(hdr));
        const unsigned first = hdr[0];
        const unsigned htag = hdr[1];
        const unsigned words = htag & ~static_cast<unsigned>(kZramShortRaw);
        if (first >= kZramPageWords || words == 0u || words > (kZramPageWords - first)) {
            return false;
        }
        memset(dst, 0, kZramPageSize);
        uint8_t *out = dst + (first * 4u);
        if ((htag & kZramShortRaw) != 0u) {
            if (len != static_cast<uint16_t>(4u + words * 4u)) {
                return false;
            }
            memcpy(out, slot + 4u, words * 4u);
            return true;
        }
        lzo_uint out_len = words * 4u;
        const int rc = lzo1x_decompress_safe(
            reinterpret_cast<const lzo_bytep>(slot + 4u),
            static_cast<lzo_uint>(len - 4u),
            reinterpret_cast<lzo_bytep>(out),
            &out_len,
            nullptr);
        return (rc == LZO_E_OK) && (out_len == words * 4u);
    }

    if (len == 0u || len >= kZramPageSize) {
        return false;
    }
    lzo_uint out_len = kZramPageSize;
    const int rc = lzo1x_decompress_safe(
        reinterpret_cast<const lzo_bytep>(slot),
        static_cast<lzo_uint>(len),
        reinterpret_cast<lzo_bytep>(dst),
        &out_len,
        nullptr);
    return (rc == LZO_E_OK) && (out_len == kZramPageSize);
}

} // namespace flint::vm
