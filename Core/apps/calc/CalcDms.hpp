#pragma once

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <string>

namespace flint::calc::dms {

enum class Mark : uint16_t { None, Degree = 0xB0, Minute = 0x2032, Second = 0x2033 };
constexpr Mark kMarks[] = {Mark::Degree, Mark::Minute, Mark::Second};

inline constexpr const char *text(Mark mark) {
    return mark == Mark::Degree ? "\xC2\xB0" :
           mark == Mark::Minute ? "\xE2\x80\xB2" :
           mark == Mark::Second ? "\xE2\x80\xB3" : "";
}

inline constexpr size_t bytes(Mark mark) {
    return mark == Mark::None ? 0 : mark == Mark::Degree ? 2 : 3;
}

inline Mark read(const char *p) {
    for (Mark mark : kMarks)
        if (strncmp(p, text(mark), bytes(mark)) == 0) return mark;
    return Mark::None;
}

inline constexpr bool digit(int c) { return c >= '0' && c <= '9'; }
inline constexpr bool continuation(char c) {
    return (static_cast<unsigned char>(c) & 0xC0U) == 0x80U;
}

template <typename Previous>
Mark next_mark(Previous previous) {
    int c = previous();
    bool has_digits = false;
    while (digit(c) || c == '.') {
        has_digits |= digit(c);
        c = previous();
    }
    if (c == static_cast<int>(Mark::Degree)) return has_digits ? Mark::Minute : Mark::None;
    if (c == static_cast<int>(Mark::Minute)) return has_digits ? Mark::Second : Mark::None;
    if (c == static_cast<int>(Mark::Second)) return Mark::None;
    return Mark::Degree;
}

enum class Literal { NoMatch, Invalid, Converted };

inline const char *decimal_end(const char *p) {
    const char *start = p;
    bool has_digits = false;
    while (digit(*p)) { ++p; has_digits = true; }
    if (*p == '.') {
        ++p;
        while (digit(*p)) { ++p; has_digits = true; }
    }
    return has_digits ? p : start;
}

inline Literal append_literal(const char *&p, std::string &out) {
    const char *begin[3] = {p}, *end[3] = {decimal_end(p)};
    if (begin[0] == end[0] || read(end[0]) != Mark::Degree) return Literal::NoMatch;
    const char *q = end[0] + bytes(Mark::Degree);
    size_t count = 1;
    for (; count < 3; ++count) {
        begin[count] = q;
        end[count] = decimal_end(q);
        if (end[count] == q) break;
        if (read(end[count]) != kMarks[count]) return Literal::Invalid;
        q = end[count] + bytes(kMarks[count]);
    }
    if (decimal_end(q) != q || read(q) != Mark::None) return Literal::Invalid;
    out += '(';
    for (size_t i = 0; i < count; ++i) {
        if (i != 0) out += '+';
        while (begin[i] + 1 < end[i] && *begin[i] == '0' && digit(begin[i][1])) ++begin[i];
        out.append(begin[i], end[i] - begin[i]);
        if (i != 0) out += i == 1 ? "/60" : "/3600";
    }
    out += ')';
    p = q;
    return Literal::Converted;
}

}  // namespace flint::calc::dms
