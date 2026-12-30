/**
 * @file Ports/hp39gii/bootloader/drivers/display/LcdExpand.hpp
 * @brief Register-only 4bpp-to-8bpp grayscale row expanders for ST7586S LCDIF.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#if defined(__BYTE_ORDER__) && (__BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__)
#error "Little-endian target required for 4bpp LCD row expansion"
#endif

namespace flint::display {

// Expand pixels [x, end) of a packed 4bpp row (high nibble = even x, low nibble = odd x)
// into 8bpp grayscale bytes (nibble * 0x11) at d. Reads only bytes covering [x, end).
#if defined(__arm__)
__attribute__((target("arm"), noinline))
#endif
inline void lcd_expand(const uint8_t *row, unsigned x, unsigned end, uint8_t *d) {
    while (x < end && ((reinterpret_cast<uintptr_t>(d) & 3u) != 0u)) {
        const unsigned p = row[x >> 1];
        *d++ = static_cast<uint8_t>(((x & 1u) ? (p & 15u) : (p >> 4)) * 17u);
        ++x;
    }

    const uint8_t *r = row + (x >> 1);
    const uint8_t *stop = r + (((end - x) & ~3u) >> 1);
    uint32_t mask = 0x0F0F0F0Fu;
#if defined(__arm__)
    // Keep one register mask instead of emitting per-word BIC immediates under -Os.
    __asm__("" : "+r"(mask));
#endif

    if ((x & 1u) == 0u) {
        while ((stop - r) >= 8) {
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC unroll 4
#endif
            for (unsigned i = 0u; i < 8u; i += 2u) {
                const uint32_t w = static_cast<uint32_t>(r[i]) |
                                   (static_cast<uint32_t>(r[i + 1u]) << 16);
                const uint32_t lanes = ((w >> 4) | (w << 8)) & mask;
                const uint32_t word = lanes | (lanes << 4);
                memcpy(__builtin_assume_aligned(d + (2u * i), 4), &word, 4);
            }
            d += 16;
            r += 8;
        }
        while (r != stop) {
            const uint32_t w = static_cast<uint32_t>(r[0]) |
                               (static_cast<uint32_t>(r[1]) << 16);
            const uint32_t lanes = ((w >> 4) | (w << 8)) & mask;
            const uint32_t word = lanes | (lanes << 4);
            memcpy(__builtin_assume_aligned(d, 4), &word, 4);
            d += 4;
            r += 2;
        }
    } else if (r != stop) {
        unsigned lead = r[0];
        do {
            const unsigned middle = r[1];
            const unsigned next = r[2];
            const uint32_t w = lead | (middle << 4) | (middle << 16) | (next << 20);
            const uint32_t lanes = w & mask;
            const uint32_t word = lanes | (lanes << 4);
            memcpy(__builtin_assume_aligned(d, 4), &word, 4);
            lead = next;
            d += 4;
            r += 2;
        } while (r != stop);
    }

    x = end - ((end - x) & 3u);
    while (x < end) {
        const unsigned p = row[x >> 1];
        *d++ = static_cast<uint8_t>(((x & 1u) ? (p & 15u) : (p >> 4)) * 17u);
        ++x;
    }
}

using spanword_t = uint32_t __attribute__((may_alias));

// Always inlined into ARM-mode lcd_expand_wide so Thumb TUs never emit a
// standalone Thumb copy containing ARM-only ldmia/ldmdb/cmpeq inline asm.
namespace detail {
__attribute__((always_inline)) inline const spanword_t *lcd_flat_edge(
    const spanword_t *p,
    const spanword_t *end,
    uint32_t tone,
    bool reverse) {
#if defined(__arm__)
    unsigned n = static_cast<unsigned>(reverse ? (p - end) : (end - p)) >> 2;
    if (n != 0u) {
#define FLINT_LCD_FLAT(load, rewind) \
        __asm__ volatile( \
            "1: " load " %[p]!, {r4-r7}\n\t" \
            "cmp r4, %[tone]\n\t" \
            "cmpeq r5, %[tone]\n\t" \
            "cmpeq r6, %[tone]\n\t" \
            "cmpeq r7, %[tone]\n\t" \
            rewind "ne %[p], %[p], #16\n\t" \
            "bne 2f\n\t" \
            "subs %[n], %[n], #1\n\t" \
            "bne 1b\n2:" \
            : [p] "+&r"(p), [n] "+&r"(n) \
            : [tone] "r"(tone) \
            : "memory", "cc", "r4", "r5", "r6", "r7")
        if (reverse) {
            FLINT_LCD_FLAT("ldmdb", "add");
        } else {
            FLINT_LCD_FLAT("ldmia", "sub");
        }
#undef FLINT_LCD_FLAT
    }
#endif
    if (reverse) {
        while (p != end && p[-1] == tone) {
            --p;
        }
    } else {
        while (p != end && *p == tone) {
            ++p;
        }
    }
    return p;
}
} // namespace detail

// Fast-skip uniform left/right spans with memset before expanding the remaining middle.
// Precondition: (end - x) >= 64 and ((x | end | (uintptr_t)row) & 7u) == 0u.
#if defined(__arm__)
__attribute__((target("arm"), noinline))
#endif
inline void lcd_expand_wide(const uint8_t *row, unsigned x, unsigned end, uint8_t *d) {
    const spanword_t *first = reinterpret_cast<const spanword_t *>(row + (x >> 1));
    const spanword_t *last = reinterpret_cast<const spanword_t *>(row + (end >> 1));

    uint32_t w = *first;
    if (w == ((w >> 4) | (w << 28)) && first[1] == w && first[2] == w && first[3] == w) {
        const spanword_t *p = detail::lcd_flat_edge(first + 4, last, w, false);
        const unsigned pixels = 8u * static_cast<unsigned>(p - first);
        memset(d, static_cast<uint8_t>(w), pixels);
        d += pixels;
        x += pixels;
        first = p;
        if (first == last) {
            return;
        }
    }
    if ((last - first) >= 4) {
        w = last[-1];
        if (w == ((w >> 4) | (w << 28)) && last[-2] == w && last[-3] == w && last[-4] == w) {
            const spanword_t *p = detail::lcd_flat_edge(last - 4, first, w, true);
            const unsigned pixels = 8u * static_cast<unsigned>(last - p);
            end -= pixels;
            memset(d + (end - x), static_cast<uint8_t>(w), pixels);
            if (x == end) {
                return;
            }
        }
    }
    lcd_expand(row, x, end, d);
}

} // namespace flint::display
