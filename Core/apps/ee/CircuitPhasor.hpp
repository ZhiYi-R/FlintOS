/**
 * @file Core/apps/ee/CircuitPhasor.hpp
 * @brief Zero-CAS rapid EE exam calculators: phasors, complex impedances,
 *        series/parallel RLC resonance, lossless transmission line, and E24 divider.
 */
#pragma once

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "CalcEE.h"

namespace flint::ee {

struct Cplx {
    double re = 0.0;
    double im = 0.0;
};

static constexpr double kPi = 3.14159265358979323846;

inline double cplx_mag(Cplx z) noexcept { return hypot(z.re, z.im); }
inline double cplx_deg(Cplx z) noexcept { return atan2(z.im, z.re) * (180.0 / kPi); }

inline Cplx cplx_from_polar(double mag, double deg) noexcept {
    const double rad = deg * (kPi / 180.0);
    return {mag * cos(rad), mag * sin(rad)};
}

inline Cplx cplx_add(Cplx a, Cplx b) noexcept { return {a.re + b.re, a.im + b.im}; }
inline Cplx cplx_sub(Cplx a, Cplx b) noexcept { return {a.re - b.re, a.im - b.im}; }
inline Cplx cplx_mul(Cplx a, Cplx b) noexcept {
    return {a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re};
}
inline bool cplx_div(Cplx a, Cplx b, Cplx &out) noexcept {
    const double d = b.re * b.re + b.im * b.im;
    if (!isfinite(d) || d < 1e-30) return false;
    out = {(a.re * b.re + a.im * b.im) / d, (a.im * b.re - a.re * b.im) / d};
    return isfinite(out.re) && isfinite(out.im);
}
inline bool cplx_parallel(Cplx a, Cplx b, Cplx &out) noexcept {
    return cplx_div(cplx_mul(a, b), cplx_add(a, b), out);
}

// Parses a real scalar with optional SI suffix (f/p/n/u/m/k/M/G/T).
inline bool parse_eng_double(const char *s, double &out) noexcept {
    if (!s) return false;
    while (*s && isspace(static_cast<unsigned char>(*s))) ++s;
    if (*s == '\0') return false;
    char *end = nullptr;
    double val = strtod(s, &end);
    if (end == s || !isfinite(val)) return false;
    double mult = 1.0;
    if (*end != '\0') {
        switch (*end) {
        case 'f': mult = 1e-15; ++end; break;
        case 'p': mult = 1e-12; ++end; break;
        case 'n': mult = 1e-9;  ++end; break;
        case 'u': mult = 1e-6;  ++end; break;
        case 'm': mult = 1e-3;  ++end; break;
        case 'k': case 'K': mult = 1e3; ++end; break;
        case 'M': mult = 1e6;   ++end; break;
        case 'G': mult = 1e9;   ++end; break;
        case 'T': mult = 1e12;  ++end; break;
        default: break;
        }
        while (*end && isspace(static_cast<unsigned char>(*end))) ++end;
        if (*end != '\0') return false;
    }
    out = val * mult;
    return isfinite(out);
}

// Parses complex / phasor strings:
//   "50+20j", "50-20j", "3+j4", "-j50", "j", "10<30", "10@30", "10k<-45", "100".
inline bool parse_phasor(const char *raw, Cplx &out) noexcept {
    if (!raw) return false;
    char s[64];
    size_t len = 0U;
    for (const char *p = raw; *p && len + 1U < sizeof(s); ++p) {
        if (!isspace(static_cast<unsigned char>(*p))) s[len++] = *p;
    }
    s[len] = '\0';
    if (len == 0U) return false;

    // 1. Polar form: mag<deg or mag@deg
    const char *ang = strchr(s, '<');
    if (!ang) ang = strchr(s, '@');
    if (ang) {
        char mag_s[32];
        const size_t ml = static_cast<size_t>(ang - s);
        if (ml == 0U || ml >= sizeof(mag_s)) return false;
        memcpy(mag_s, s, ml);
        mag_s[ml] = '\0';
        double mag = 0.0, deg = 0.0;
        if (!parse_eng_double(mag_s, mag) || !parse_eng_double(ang + 1, deg)) return false;
        out = cplx_from_polar(mag, deg);
        return true;
    }

    // 2. Pure real fallback
    double real_only = 0.0;
    if (parse_eng_double(s, real_only)) {
        out = {real_only, 0.0};
        return true;
    }

    // 3. Rectangular form: sum of signed real/imag terms with 'j' or 'i'
    Cplx acc{0.0, 0.0};
    const char *p = s;
    bool any = false;
    while (*p) {
        double sgn = 1.0;
        if (*p == '+') { ++p; }
        else if (*p == '-') { sgn = -1.0; ++p; }
        if (*p == '\0') return false;

        // Scan until next top-level '+' or '-' (skipping exponent sign after e/E)
        const char *start = p;
        while (*p) {
            if ((*p == '+' || *p == '-') && p > start &&
                p[-1] != 'e' && p[-1] != 'E') {
                break;
            }
            ++p;
        }
        char tok[40];
        const size_t tl = static_cast<size_t>(p - start);
        if (tl == 0U || tl >= sizeof(tok)) return false;
        memcpy(tok, start, tl);
        tok[tl] = '\0';

        // Check for j/i prefix or suffix
        bool is_imag = false;
        if (tok[0] == 'j' || tok[0] == 'J' || tok[0] == 'i' || tok[0] == 'I') {
            is_imag = true;
            memmove(tok, tok + 1U, tl);
            if (tok[0] == '*') memmove(tok, tok + 1U, strlen(tok));
        } else if (tok[tl - 1U] == 'j' || tok[tl - 1U] == 'J' ||
                   tok[tl - 1U] == 'i' || tok[tl - 1U] == 'I') {
            is_imag = true;
            tok[tl - 1U] = '\0';
            if (tl >= 2U && tok[tl - 2U] == '*') tok[tl - 2U] = '\0';
        }

        double v = 1.0;
        if (tok[0] != '\0') {
            if (!parse_eng_double(tok, v)) return false;
        } else if (!is_imag) {
            return false;
        }
        if (is_imag) acc.im += sgn * v;
        else         acc.re += sgn * v;
        any = true;
    }
    if (!any) return false;
    out = acc;
    return isfinite(out.re) && isfinite(out.im);
}

inline void format_rect(Cplx z, char *out, size_t cap) noexcept {
    if (fabs(z.im) < 1e-12 * fmax(1.0, fabs(z.re))) {
        snprintf(out, cap, "%.5g", z.re);
    } else if (fabs(z.re) < 1e-12 * fmax(1.0, fabs(z.im))) {
        snprintf(out, cap, "%s%.5gj", z.im < 0.0 ? "-" : "", fabs(z.im));
    } else {
        snprintf(out, cap, "%.5g%c%.5gj", z.re, (z.im < 0.0) ? '-' : '+', fabs(z.im));
    }
}

inline void format_polar(Cplx z, char *out, size_t cap) noexcept {
    snprintf(out, cap, "%.5g < %.4g deg", cplx_mag(z), cplx_deg(z));
}

struct RlcResult {
    bool   valid = false;
    double f0 = 0.0;      // Hz
    double w0 = 0.0;      // rad/s
    double x0 = 0.0;      // sqrt(L/C) Ohm
    double q  = 0.0;      // quality factor
    double bw = 0.0;      // 3 dB bandwidth Hz
    double f_lo = 0.0;    // lower -3 dB frequency Hz
    double f_hi = 0.0;    // upper -3 dB frequency Hz
    double zeta = 0.0;    // damping ratio 1/(2Q)
};

inline RlcResult compute_rlc(double R, double L, double C, bool parallel) noexcept {
    RlcResult res{};
    if (!(R > 0.0 && L > 0.0 && C > 0.0) || !isfinite(R) || !isfinite(L) || !isfinite(C)) {
        return res;
    }
    res.w0 = 1.0 / sqrt(L * C);
    res.f0 = res.w0 / (2.0 * kPi);
    res.x0 = sqrt(L / C);
    res.q  = parallel ? (R / res.x0) : (res.x0 / R);
    res.bw = res.f0 / res.q;
    res.zeta = 0.5 / res.q;
    const double half_bw = 0.5 * res.bw;
    const double root = sqrt(half_bw * half_bw + res.f0 * res.f0);
    res.f_lo = root - half_bw;
    res.f_hi = root + half_bw;
    res.valid = isfinite(res.f0) && isfinite(res.q);
    return res;
}

struct TransLineResult {
    bool   valid = false;
    Cplx   gamma{};       // Reflection coefficient at load
    double gamma_mag = 0.0;
    double gamma_deg = 0.0;
    double vswr = 1.0;
    double rl_db = 0.0;   // Return loss in dB
    double ml_db = 0.0;   // Mismatch loss in dB
    Cplx   zin{};         // Input impedance at distance l/lambda
    bool   zin_open = false;
};

// Lossless transmission line: Z0 (real > 0), ZL (complex), len_lambda (l / lambda).
inline TransLineResult compute_trans_line(double z0, Cplx zl, double len_lambda) noexcept {
    TransLineResult res{};
    if (!(z0 > 0.0) || !isfinite(z0) || !isfinite(len_lambda)) return res;
    const Cplx z0c{z0, 0.0};
    if (!cplx_div(cplx_sub(zl, z0c), cplx_add(zl, z0c), res.gamma)) return res;
    res.gamma_mag = cplx_mag(res.gamma);
    res.gamma_deg = cplx_deg(res.gamma);
    if (res.gamma_mag >= 1.0 - 1e-12) {
        res.vswr = INFINITY;
        res.rl_db = 0.0;
        res.ml_db = INFINITY;
    } else {
        res.vswr = (1.0 + res.gamma_mag) / (1.0 - res.gamma_mag);
        res.rl_db = (res.gamma_mag > 1e-15) ? (-20.0 * log10(res.gamma_mag)) : 300.0;
        res.ml_db = -10.0 * log10(1.0 - res.gamma_mag * res.gamma_mag);
    }

    // Zin = Z0 * (ZL*cos(bl) + j*Z0*sin(bl)) / (Z0*cos(bl) + j*ZL*sin(bl))
    const double bl = 2.0 * kPi * len_lambda;
    const double c = cos(bl);
    const double s = sin(bl);
    const Cplx num{zl.re * c, zl.im * c + z0 * s};
    const Cplx den{z0 * c - zl.im * s, zl.re * s};
    Cplx ratio{};
    if (!cplx_div(num, den, ratio)) {
        res.zin_open = true;
    } else {
        res.zin = {z0 * ratio.re, z0 * ratio.im};
    }
    res.valid = true;
    return res;
}

}  // namespace flint::ee
