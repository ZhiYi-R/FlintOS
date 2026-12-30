#include <cassert>
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "LcdExpand.hpp"
#include "ZramCodec.hpp"

namespace {

uint32_t g_rng = 0x12345678u;

uint32_t next_u32() {
    uint32_t x = g_rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g_rng = x;
    return x;
}

void ref_expand(const uint8_t *row, unsigned x, unsigned end, uint8_t *out) {
    for (unsigned i = x; i < end; ++i) {
        const uint8_t packed = row[i >> 1];
        const uint8_t nib = (i & 1u) ? (packed & 0x0Fu) : (packed >> 4);
        *out++ = static_cast<uint8_t>(nib * 17u);
    }
}

void test_lcd_div3_exact() {
    for (uint32_t x = 0u; x < 256u; ++x) {
        assert(((171u * x) >> 9) == (x / 3u));
    }
}

void test_lcd_expand_exhaustive() {
    alignas(8) uint8_t row[128];
    for (unsigned i = 0u; i < sizeof(row); ++i) {
        row[i] = static_cast<uint8_t>(next_u32() & 0xFFu);
    }

    constexpr uint8_t kGuard = 0xA5u;
    alignas(8) uint8_t actual[288];
    uint8_t expected[256];

    // Check empty spans do not touch destination bytes.
    for (unsigned align = 0u; align < 4u; ++align) {
        for (unsigned x : {0u, 1u, 7u, 255u, 256u}) {
            memset(actual, kGuard, sizeof(actual));
            flint::display::lcd_expand(row, x, x, actual + 8u + align);
            for (unsigned g = 0u; g < sizeof(actual); ++g) {
                assert(actual[g] == kGuard);
            }
        }
    }

    // Check every destination alignment (0..3), start parity, and boundary width.
    const unsigned starts[] = {0u, 1u, 2u, 3u, 6u, 7u, 15u, 16u, 249u, 250u, 251u, 252u, 253u, 254u, 255u};
    for (unsigned align = 0u; align < 4u; ++align) {
        for (unsigned x : starts) {
            for (unsigned end = x + 1u; end <= 256u; ++end) {
                if (end - x > 40u && end != 255u && end != 256u) {
                    continue;
                }
                const unsigned len = end - x;
                memset(actual, kGuard, sizeof(actual));
                ref_expand(row, x, end, expected);
                flint::display::lcd_expand(row, x, end, actual + 8u + align);

                for (unsigned g = 0u; g < 8u + align; ++g) {
                    assert(actual[g] == kGuard);
                }
                assert(memcmp(actual + 8u + align, expected, len) == 0);
                for (unsigned g = 8u + align + len; g < sizeof(actual); ++g) {
                    assert(actual[g] == kGuard);
                }
            }
        }
    }
}

void test_lcd_expand_wide_patterns() {
    constexpr uint8_t kGuard = 0x5Au;
    alignas(8) uint8_t row[128];
    alignas(8) uint8_t actual[288];
    uint8_t expected[256];

    auto check_window = [&](unsigned begin, unsigned end, unsigned align = 0u) {
        assert(end - begin >= 64u);
        assert(((begin | end | reinterpret_cast<uintptr_t>(row)) & 7u) == 0u);
        memset(actual, kGuard, sizeof(actual));
        ref_expand(row, begin, end, expected);
        flint::display::lcd_expand_wide(row, begin, end, actual + 8u + align);
        for (unsigned g = 0u; g < 8u + align; ++g) {
            assert(actual[g] == kGuard);
        }
        assert(memcmp(actual + 8u + align, expected, end - begin) == 0);
        for (unsigned g = 8u + align + (end - begin); g < sizeof(actual); ++g) {
            assert(actual[g] == kGuard);
        }
    };

    // 1. All-flat rows for every 4-bit gray level 0..15 across all alignments.
    for (unsigned tone = 0u; tone < 16u; ++tone) {
        memset(row, static_cast<uint8_t>(tone * 17u), sizeof(row));
        for (unsigned align = 0u; align < 4u; ++align) {
            check_window(0u, 256u, align);
            check_window(8u, 248u, align);
            check_window(64u, 128u, align);
        }
    }

    // 1b. Two adjacent flat halves meeting in the middle (exercises x == end after right peel).
    memset(row, 0x00u, 64u);
    memset(row + 64u, 0xFFu, 64u);
    for (unsigned align = 0u; align < 4u; ++align) {
        check_window(0u, 256u, align);
    }

    // 2. Left flat margin + noisy right, noisy left + right flat margin, and both margins.
    const unsigned left_margins[] = {0u, 8u, 32u, 40u, 64u, 120u};
    const unsigned right_margins[] = {0u, 8u, 32u, 40u, 64u, 120u};
    for (unsigned lm : left_margins) {
        for (unsigned rm : right_margins) {
            if (lm + rm >= 256u) {
                continue;
            }
            for (unsigned i = 0u; i < sizeof(row); ++i) {
                row[i] = static_cast<uint8_t>(next_u32() & 0xFFu);
            }
            memset(row, 0xFFu, lm >> 1);
            memset(row + 128u - (rm >> 1), 0x00u, rm >> 1);
            check_window(0u, 256u, (lm + rm) & 3u);
        }
    }
}

void test_zram_codec() {
    assert(lzo_init() == LZO_E_OK);

    alignas(4) uint32_t page[flint::vm::kZramPageWords];
    alignas(4) uint8_t encoded[2048];
    alignas(4) uint32_t wrk[2048 / sizeof(uint32_t)];
    alignas(4) uint8_t decoded[flint::vm::kZramPageSize];

    auto roundtrip = [&](const uint32_t *src) -> uint16_t {
        const uint16_t tag = flint::vm::zram_pack(src, encoded, sizeof(encoded), wrk);
        assert(tag != flint::vm::kZramPackError);
        const uint8_t *slot = (tag == (flint::vm::kZramFlagRaw | flint::vm::kZramPageSize))
                                  ? reinterpret_cast<const uint8_t *>(src)
                                  : encoded;
        memset(decoded, 0xCC, sizeof(decoded));
        assert(flint::vm::zram_unpack(decoded, slot, tag));
        assert(memcmp(decoded, src, flint::vm::kZramPageSize) == 0);
        return tag;
    };

    // 1. All-zero page -> 0 bytes stored.
    memset(page, 0, sizeof(page));
    assert(roundtrip(page) == 0u);

    // 2. Single nonzero word at start, middle, and end -> 8-byte raw sparse span.
    for (unsigned idx : {0u, 1u, 3u, 4u, 127u, 252u, 255u}) {
        memset(page, 0, sizeof(page));
        page[idx] = 0xDEADBEEFu ^ idx;
        const uint16_t tag = roundtrip(page);
        assert(tag == (flint::vm::kZramFlagRaw | 8u));
    }

    // 3. Exact 32-byte raw sparse span boundary.
    memset(page, 0, sizeof(page));
    for (unsigned i = 0u; i < 8u; ++i) {
        page[40u + i] = next_u32() | 1u;
    }
    assert(roundtrip(page) == (flint::vm::kZramFlagRaw | 36u));

    // 4. Medium sparse compressible span (36..896 bytes) -> compressed sparse span.
    for (unsigned words : {9u, 32u, 128u, 224u}) {
        memset(page, 0, sizeof(page));
        for (unsigned i = 0u; i < words; ++i) {
            page[10u + i] = 0x11223344u;
        }
        const uint16_t tag = roundtrip(page);
        assert((tag & flint::vm::kZramFlagRaw) != 0u);
        assert((tag & flint::vm::kZramLenMask) < 4u + words * 4u);
    }

    // 5. Medium sparse incompressible span -> raw sparse fallback, never exceeds bytes + 4.
    for (unsigned words : {9u, 64u, 224u}) {
        memset(page, 0, sizeof(page));
        for (unsigned i = 0u; i < words; ++i) {
            page[16u + i] = next_u32() | 1u;
        }
        const uint16_t tag = roundtrip(page);
        assert((tag & flint::vm::kZramFlagRaw) != 0u);
        assert((tag & flint::vm::kZramLenMask) <= 4u + words * 4u);
    }

    // 5b. Sparse spans touching first == 0 and last == 256.
    memset(page, 0, sizeof(page));
    for (unsigned i = 0u; i < 10u; ++i) {
        page[i] = 0x22446688u;
    }
    assert((roundtrip(page) & flint::vm::kZramFlagRaw) != 0u);
    memset(page, 0, sizeof(page));
    for (unsigned i = 246u; i < 256u; ++i) {
        page[i] = 0x33557799u;
    }
    assert((roundtrip(page) & flint::vm::kZramFlagRaw) != 0u);

    // 6. Exact 900-byte cutoff (>896 B nonzero) -> full-page LZO path, not sparse.
    memset(page, 0, sizeof(page));
    for (unsigned i = 0u; i < 225u; ++i) {
        page[i] = (i % 4u == 0u) ? 0xAAAAAAAAu : 0x55555555u;
    }
    {
        const uint16_t tag = roundtrip(page);
        assert((tag & flint::vm::kZramFlagRaw) == 0u);
        assert(tag > 0u && tag < flint::vm::kZramPageSize);
    }

    // 6b. Full compressible page -> standard LZO stream (<1024 B).
    for (unsigned i = 0u; i < flint::vm::kZramPageWords; ++i) {
        page[i] = (i % 4u == 0u) ? 0xAAAAAAAAu : 0x55555555u;
    }
    {
        const uint16_t tag = roundtrip(page);
        assert((tag & flint::vm::kZramFlagRaw) == 0u);
        assert(tag > 0u && tag < flint::vm::kZramPageSize);
    }

    // 7. Full incompressible PRNG page -> raw 1024-byte tag (never >1024 B).
    for (unsigned i = 0u; i < flint::vm::kZramPageWords; ++i) {
        page[i] = next_u32() | 1u;
    }
    assert(roundtrip(page) == (flint::vm::kZramFlagRaw | flint::vm::kZramPageSize));

    // 7b. Undersized output capacity must fail before touching trailing guard bytes.
    {
        constexpr uint8_t kGuard = 0xE7u;
        // Short raw (<=32 B)
        memset(page, 0, sizeof(page));
        page[0] = 0x12345678u;
        memset(encoded, kGuard, sizeof(encoded));
        assert(flint::vm::zram_pack(page, encoded, 7u, wrk) == flint::vm::kZramPackError);
        assert(encoded[7] == kGuard);

        // Medium sparse (64 B): worst_case = 64 + 4 + 64 + 3 = 135; cap = 4 + 134 is too small.
        memset(page, 0, sizeof(page));
        for (unsigned i = 0u; i < 16u; ++i) page[i] = next_u32() | 1u;
        memset(encoded, kGuard, sizeof(encoded));
        assert(flint::vm::zram_pack(page, encoded, 4u + 134u, wrk) == flint::vm::kZramPackError);
        assert(encoded[4u + 134u] == kGuard);

        // Full page (>896 B): worst_case = 1024 + 64 + 64 + 3 = 1155; cap = 1154 is too small.
        for (unsigned i = 0u; i < flint::vm::kZramPageWords; ++i) page[i] = next_u32() | 1u;
        memset(encoded, kGuard, sizeof(encoded));
        assert(flint::vm::zram_pack(page, encoded, 1154u, wrk) == flint::vm::kZramPackError);
        assert(encoded[1154u] == kGuard);
    }

    // 8. Zero tag with null slot succeeds without dereferencing slot.
    memset(decoded, 0xCC, sizeof(decoded));
    assert(flint::vm::zram_unpack(decoded, nullptr, 0u));
    for (unsigned i = 0u; i < flint::vm::kZramPageSize; ++i) {
        assert(decoded[i] == 0u);
    }

    // 9. Corrupt framing & malformed LZO stream rejection.
    uint8_t bad[32]{};
    assert(!flint::vm::zram_unpack(decoded, bad, flint::vm::kZramPackError));           // 0xFFFF error tag
    assert(!flint::vm::zram_unpack(decoded, bad, flint::vm::kZramPageSize));            // full len without RAW
    assert(!flint::vm::zram_unpack(decoded, bad, flint::vm::kZramFlagRaw | 0u));        // RAW len == 0
    assert(!flint::vm::zram_unpack(decoded, bad, flint::vm::kZramFlagRaw | 4u));        // RAW len == 4
    assert(!flint::vm::zram_unpack(decoded, bad, flint::vm::kZramFlagRaw | 1025u));     // RAW len > 1024
    {
        const uint16_t hdr[2] = {0u, 0u};
        memcpy(bad, hdr, sizeof(hdr));
        assert(!flint::vm::zram_unpack(decoded, bad, flint::vm::kZramFlagRaw | 8u));    // compressed words == 0
    }
    {
        const uint16_t hdr[2] = {0u, flint::vm::kZramShortRaw};
        memcpy(bad, hdr, sizeof(hdr));
        assert(!flint::vm::zram_unpack(decoded, bad, flint::vm::kZramFlagRaw | 8u));    // raw words == 0
    }
    {
        const uint16_t hdr[2] = {256u, static_cast<uint16_t>(1u | flint::vm::kZramShortRaw)};
        memcpy(bad, hdr, sizeof(hdr));
        assert(!flint::vm::zram_unpack(decoded, bad, flint::vm::kZramFlagRaw | 8u));    // first out of range
    }
    {
        const uint16_t hdr[2] = {250u, static_cast<uint16_t>(10u | flint::vm::kZramShortRaw)};
        memcpy(bad, hdr, sizeof(hdr));
        assert(!flint::vm::zram_unpack(decoded, bad, flint::vm::kZramFlagRaw | 44u));   // first + words > 256
    }
    {
        const uint16_t hdr[2] = {0u, static_cast<uint16_t>(2u | flint::vm::kZramShortRaw)};
        memcpy(bad, hdr, sizeof(hdr));
        assert(!flint::vm::zram_unpack(decoded, bad, flint::vm::kZramFlagRaw | 8u));    // raw length mismatch
    }
    {
        // Truncated/corrupt sparse LZO payload.
        const uint16_t hdr[2] = {4u, 32u};
        memcpy(bad, hdr, sizeof(hdr));
        memset(bad + 4u, 0xFFu, 12u);
        assert(!flint::vm::zram_unpack(decoded, bad, flint::vm::kZramFlagRaw | 16u));
    }
    {
        // Corrupt full-page LZO stream.
        memset(bad, 0xFFu, sizeof(bad));
        assert(!flint::vm::zram_unpack(decoded, bad, 16u));
    }
}

}  // namespace

int main() {
    test_lcd_div3_exact();
    test_lcd_expand_exhaustive();
    test_lcd_expand_wide_patterns();
    test_zram_codec();
    return 0;
}
