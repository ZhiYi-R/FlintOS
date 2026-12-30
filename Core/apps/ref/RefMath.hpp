/**
 * @file Core/apps/ref/RefMath.hpp
 * @brief Zero-CAS bit/base arithmetic, IEEE-754 codec, RF/dB/wavelength, and EE constants.
 */
#pragma once

#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace flint::ref {

enum class BitWidth : uint8_t {
    U8 = 0, S8, U16, S16, U32, S32, U64, S64, Count
};

enum class BitOp : uint8_t {
    PassA = 0, And, Or, Xor, NotA, Shl, Shr, Rol, Ror, Add, Sub, Count
};

inline unsigned width_bits(BitWidth w) noexcept {
    switch (w) {
    case BitWidth::U8:  case BitWidth::S8:  return 8U;
    case BitWidth::U16: case BitWidth::S16: return 16U;
    case BitWidth::U32: case BitWidth::S32: return 32U;
    default:                                return 64U;
    }
}

inline bool width_signed(BitWidth w) noexcept {
    return (w == BitWidth::S8 || w == BitWidth::S16 || w == BitWidth::S32 || w == BitWidth::S64);
}

inline uint64_t width_mask(BitWidth w) noexcept {
    const unsigned b = width_bits(w);
    return (b >= 64U) ? ~UINT64_C(0) : ((UINT64_C(1) << b) - UINT64_C(1));
}

inline int64_t sign_extend(uint64_t v, BitWidth w) noexcept {
    const unsigned b = width_bits(w);
    v &= width_mask(w);
    if (b >= 64U) return static_cast<int64_t>(v);
    const uint64_t sign_bit = UINT64_C(1) << (b - 1U);
    if ((v & sign_bit) != 0U) {
        return static_cast<int64_t>(v | ~width_mask(w));
    }
    return static_cast<int64_t>(v);
}

// Parses decimal, 0xHEX, 0bBIN, 0oOCT, or bare hex when hex_default is true.
inline bool parse_int64(const char *s, uint64_t &out, bool hex_default = false) noexcept {
    if (!s) return false;
    while (*s && isspace(static_cast<unsigned char>(*s))) ++s;
    if (*s == '\0') return false;
    bool neg = false;
    if (*s == '-') { neg = true; ++s; }
    else if (*s == '+') { ++s; }
    int base = hex_default ? 16 : 10;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) { base = 16; s += 2; }
    else if (s[0] == '0' && (s[1] == 'b' || s[1] == 'B')) { base = 2; s += 2; }
    else if (s[0] == '0' && (s[1] == 'o' || s[1] == 'O')) { base = 8; s += 2; }
    if (*s == '\0') return false;
    uint64_t acc = 0U;
    bool any = false;
    for (; *s; ++s) {
        if (*s == '_' || *s == ' ') continue;
        int d = -1;
        if (*s >= '0' && *s <= '9') d = *s - '0';
        else if (*s >= 'a' && *s <= 'f') d = 10 + (*s - 'a');
        else if (*s >= 'A' && *s <= 'F') d = 10 + (*s - 'A');
        if (d < 0 || d >= base) return false;
        acc = acc * static_cast<uint64_t>(base) + static_cast<uint64_t>(d);
        any = true;
    }
    if (!any) return false;
    out = neg ? static_cast<uint64_t>(-static_cast<int64_t>(acc)) : acc;
    return true;
}

inline uint64_t eval_bit_op(uint64_t a, uint64_t b, BitOp op, BitWidth w) noexcept {
    const uint64_t m = width_mask(w);
    const unsigned bits = width_bits(w);
    a &= m;
    b &= m;
    const unsigned sh = static_cast<unsigned>(b % bits);
    switch (op) {
    case BitOp::PassA: return a;
    case BitOp::And:   return (a & b) & m;
    case BitOp::Or:    return (a | b) & m;
    case BitOp::Xor:   return (a ^ b) & m;
    case BitOp::NotA:  return (~a) & m;
    case BitOp::Shl:   return (b >= bits) ? 0U : ((a << b) & m);
    case BitOp::Shr:
        if (width_signed(w)) {
            const int64_t sa = sign_extend(a, w);
            return (b >= bits) ? (sa < 0 ? m : 0U) : (static_cast<uint64_t>(sa >> b) & m);
        }
        return (b >= bits) ? 0U : ((a >> b) & m);
    case BitOp::Rol:   return (sh == 0U) ? a : (((a << sh) | (a >> (bits - sh))) & m);
    case BitOp::Ror:   return (sh == 0U) ? a : (((a >> sh) | (a << (bits - sh))) & m);
    case BitOp::Add:   return (a + b) & m;
    case BitOp::Sub:   return (a - b) & m;
    default:           return a;
    }
}

inline void format_grouped_bin(uint64_t v, unsigned bits, char *out, size_t cap) noexcept {
    if (!out || cap == 0U) return;
    unsigned show = (bits > 32U) ? 32U : bits;
    size_t pos = 0U;
    for (int i = static_cast<int>(show) - 1; i >= 0 && pos + 2U < cap; --i) {
        if (i != static_cast<int>(show) - 1 && ((i + 1) & 3) == 0 && pos + 2U < cap) {
            out[pos++] = ' ';
        }
        out[pos++] = ((v >> i) & 1U) ? '1' : '0';
    }
    out[pos] = '\0';
}

struct Ieee32Info {
    uint32_t bits = 0U;
    float    val = 0.0f;
    uint8_t  sign = 0U;
    uint8_t  exp_raw = 0U;
    int      exp_unbiased = 0;
    uint32_t mant = 0U;
    const char *cls = "Normal";
};

inline Ieee32Info decode_ieee32_bits(uint32_t b) noexcept {
    Ieee32Info info{};
    info.bits = b;
    memcpy(&info.val, &b, sizeof(float));
    info.sign = static_cast<uint8_t>((b >> 31) & 1U);
    info.exp_raw = static_cast<uint8_t>((b >> 23) & 0xFFU);
    info.mant = b & 0x7FFFFFU;
    if (info.exp_raw == 0xFFU) {
        info.cls = (info.mant == 0U) ? "Inf" : "NaN";
        info.exp_unbiased = 128;
    } else if (info.exp_raw == 0U) {
        info.cls = (info.mant == 0U) ? "Zero" : "Subnorm";
        info.exp_unbiased = -126;
    } else {
        info.cls = "Normal";
        info.exp_unbiased = static_cast<int>(info.exp_raw) - 127;
    }
    return info;
}

inline Ieee32Info encode_ieee32_val(float f) noexcept {
    uint32_t b = 0U;
    memcpy(&b, &f, sizeof(uint32_t));
    return decode_ieee32_bits(b);
}

struct EeConstEntry {
    const char *sym;
    const char *name_en;
    const char *name_zh;
    const char *val_str;
    const char *unit;
};

static constexpr EeConstEntry kEeConsts[] = {
    {"c",      "Speed of light",       "真空光速",       "2.99792458e8",   "m/s"},
    {"q_e",    "Elementary charge",    "元电荷",         "1.602176634e-19","C"},
    {"k_B",    "Boltzmann constant",   "玻尔兹曼常数",   "1.380649e-23",   "J/K"},
    {"V_T",    "Thermal volt (300K)",  "热电压 (300K)",  "0.02585199",     "V"},
    {"h",      "Planck constant",      "普朗克常数",     "6.62607015e-34", "J*s"},
    {"hbar",   "Reduced Planck",       "约化普朗克常数", "1.054571817e-34","J*s"},
    {"eps0",   "Vacuum permittivity",  "真空介电常数",   "8.8541878128e-12","F/m"},
    {"mu0",    "Vacuum permeability",  "真空磁导率",     "1.2566370621e-6","H/m"},
    {"eta0",   "Free-space impedance", "自由空间波阻抗", "376.730313668",  "Ohm"},
    {"m_e",    "Electron mass",        "电子静质量",     "9.1093837015e-31","kg"},
    {"m_p",    "Proton mass",          "质子静质量",     "1.6726219236e-27","kg"},
    {"N_A",    "Avogadro constant",    "阿伏伽德罗常数", "6.02214076e23",  "1/mol"},
    {"R_g",    "Gas constant",         "理想气体常数",   "8.314462618",    "J/(mol*K)"},
    {"g_0",    "Standard gravity",     "标准重力加速度", "9.80665",        "m/s^2"},
    {"Np_dB",  "Neper to dB",          "奈培转分贝",     "8.685889638",    "dB/Np"},
    {"kT0",    "Noise floor (290K)",   "热噪声基底",     "-173.977",       "dBm/Hz"},
};

inline int ee_const_count() noexcept {
    return static_cast<int>(sizeof(kEeConsts) / sizeof(kEeConsts[0]));
}

}  // namespace flint::ref
