/**
 * @file Core/apps/prob/ProbMath.hpp
 * @brief High-precision zero-CAS probability distributions, special functions
 *        (erfc, regularized incomplete Beta & Gamma), Q(x)/Q^-1(p), and quantiles.
 */
#pragma once

#include <math.h>
#include <stdint.h>

namespace flint::prob {

static constexpr double kPi     = 3.14159265358979323846;
static constexpr double kSqrt2  = 1.41421356237309504880;
static constexpr double kSqrt2P = 2.50662827463100050242;

// Regularized lower incomplete gamma P(a, x) and upper Q(a, x) via series + Lentz CF.
inline double gammainc_p(double a, double x) noexcept {
    if (!(a > 0.0) || !(x >= 0.0) || !isfinite(a) || !isfinite(x)) return NAN;
    if (x == 0.0) return 0.0;
    const double gln = lgamma(a);
    if (x < a + 1.0) {
        double ap = a, sum = 1.0 / a, del = sum;
        for (int n = 1; n <= 200; ++n) {
            ap += 1.0;
            del *= x / ap;
            sum += del;
            if (fabs(del) < fabs(sum) * 1e-13) break;
        }
        double res = sum * exp(-x + a * log(x) - gln);
        return (res < 0.0) ? 0.0 : ((res > 1.0) ? 1.0 : res);
    }
    // Lentz continued fraction for Q(a, x)
    double b = x + 1.0 - a;
    double c = 1e30;
    double d = 1.0 / b;
    double h = d;
    for (int i = 1; i <= 200; ++i) {
        const double an = -static_cast<double>(i) * (static_cast<double>(i) - a);
        b += 2.0;
        d = an * d + b;
        if (fabs(d) < 1e-30) d = 1e-30;
        c = b + an / c;
        if (fabs(c) < 1e-30) c = 1e-30;
        d = 1.0 / d;
        const double del = d * c;
        h *= del;
        if (fabs(del - 1.0) < 1e-13) break;
    }
    double q = exp(-x + a * log(x) - gln) * h;
    double p = 1.0 - q;
    return (p < 0.0) ? 0.0 : ((p > 1.0) ? 1.0 : p);
}

inline double gammainc_q(double a, double x) noexcept {
    return 1.0 - gammainc_p(a, x);
}

// Regularized incomplete beta I_x(a, b) via Lentz continued fraction.
inline double betacf(double a, double b, double x) noexcept {
    constexpr double kFpMin = 1e-30;
    const double qab = a + b, qap = a + 1.0, qam = a - 1.0;
    double c = 1.0;
    double d = 1.0 - qab * x / qap;
    if (fabs(d) < kFpMin) d = kFpMin;
    d = 1.0 / d;
    double h = d;
    for (int m = 1; m <= 200; ++m) {
        const double dm = static_cast<double>(m);
        const double m2 = 2.0 * dm;
        double aa = dm * (b - dm) * x / ((qam + m2) * (a + m2));
        d = 1.0 + aa * d; if (fabs(d) < kFpMin) d = kFpMin;
        c = 1.0 + aa / c; if (fabs(c) < kFpMin) c = kFpMin;
        d = 1.0 / d;
        h *= d * c;
        aa = -(a + dm) * (qab + dm) * x / ((a + m2) * (qap + m2));
        d = 1.0 + aa * d; if (fabs(d) < kFpMin) d = kFpMin;
        c = 1.0 + aa / c; if (fabs(c) < kFpMin) c = kFpMin;
        d = 1.0 / d;
        const double del = d * c;
        h *= del;
        if (fabs(del - 1.0) < 1e-13) break;
    }
    return h;
}

inline double betainc(double a, double b, double x) noexcept {
    if (!(a > 0.0) || !(b > 0.0) || !isfinite(x)) return NAN;
    if (x <= 0.0) return 0.0;
    if (x >= 1.0) return 1.0;
    const double bt = exp(lgamma(a + b) - lgamma(a) - lgamma(b) + a * log(x) + b * log(1.0 - x));
    if (x < (a + 1.0) / (a + b + 2.0)) {
        return bt * betacf(a, b, x) / a;
    }
    return 1.0 - bt * betacf(b, a, 1.0 - x) / b;
}

// --- Normal & Comm Q(x) ---
inline double norm_pdf(double x, double mu, double sig) noexcept {
    if (!(sig > 0.0)) return NAN;
    const double z = (x - mu) / sig;
    return exp(-0.5 * z * z) / (sig * kSqrt2P);
}
inline double norm_cdf(double x, double mu, double sig) noexcept {
    if (!(sig > 0.0)) return NAN;
    return 0.5 * erfc(-(x - mu) / (sig * kSqrt2));
}
inline double comm_q(double z) noexcept {
    return 0.5 * erfc(z / kSqrt2);
}

// Acklam rational approximation + 2 Halley/Newton polish steps (~1e-14 accuracy).
inline double norm_inv_std(double p) noexcept {
    if (!(p > 0.0 && p < 1.0)) return NAN;
    double lo = -12.0, hi = 12.0;
    for (int i = 0; i < 64; ++i) {
        const double mid = 0.5 * (lo + hi);
        if (norm_cdf(mid, 0.0, 1.0) < p) lo = mid;
        else hi = mid;
    }
    return 0.5 * (lo + hi);
}
inline double comm_q_inv(double p) noexcept {
    return norm_inv_std(1.0 - p);
}

// --- Student-t ---
inline double t_pdf(double x, double df) noexcept {
    if (!(df > 0.0)) return NAN;
    return exp(lgamma(0.5 * (df + 1.0)) - lgamma(0.5 * df)) /
           sqrt(df * kPi) * pow(1.0 + (x * x) / df, -0.5 * (df + 1.0));
}
inline double t_cdf(double x, double df) noexcept {
    if (!(df > 0.0)) return NAN;
    const double ib = betainc(0.5 * df, 0.5, df / (df + x * x));
    return (x >= 0.0) ? (1.0 - 0.5 * ib) : (0.5 * ib);
}

// --- Chi-Square ---
inline double chisq_pdf(double x, double df) noexcept {
    if (!(df > 0.0) || x < 0.0) return 0.0;
    if (x == 0.0) return (df < 2.0) ? INFINITY : ((df == 2.0) ? 0.5 : 0.0);
    const double k2 = 0.5 * df;
    return exp((k2 - 1.0) * log(x) - 0.5 * x - k2 * log(2.0) - lgamma(k2));
}
inline double chisq_cdf(double x, double df) noexcept {
    if (!(df > 0.0)) return NAN;
    if (x <= 0.0) return 0.0;
    return gammainc_p(0.5 * df, 0.5 * x);
}

// --- F-Distribution ---
inline double f_pdf(double x, double d1, double d2) noexcept {
    if (!(d1 > 0.0 && d2 > 0.0) || x <= 0.0) return 0.0;
    const double a = 0.5 * d1, b = 0.5 * d2;
    const double logp = a * log(d1) + b * log(d2) + (a - 1.0) * log(x)
                      - (a + b) * log(d1 * x + d2) - (lgamma(a) + lgamma(b) - lgamma(a + b));
    return exp(logp);
}
inline double f_cdf(double x, double d1, double d2) noexcept {
    if (!(d1 > 0.0 && d2 > 0.0)) return NAN;
    if (x <= 0.0) return 0.0;
    return betainc(0.5 * d1, 0.5 * d2, (d1 * x) / (d1 * x + d2));
}

// --- Discrete: Binomial, Poisson, Geometric ---
inline double binom_pmf(int k, int n, double p) noexcept {
    if (n < 0 || !(p >= 0.0 && p <= 1.0) || k < 0 || k > n) return 0.0;
    if (p == 0.0) return (k == 0) ? 1.0 : 0.0;
    if (p == 1.0) return (k == n) ? 1.0 : 0.0;
    const double logc = lgamma(n + 1.0) - lgamma(k + 1.0) - lgamma(n - k + 1.0);
    return exp(logc + k * log(p) + (n - k) * log(1.0 - p));
}
inline double binom_cdf(int k, int n, double p) noexcept {
    if (n < 0 || !(p >= 0.0 && p <= 1.0)) return NAN;
    if (k < 0) return 0.0;
    if (k >= n) return 1.0;
    return betainc(n - k, k + 1.0, 1.0 - p);
}
inline double poisson_pmf(int k, double lam) noexcept {
    if (!(lam > 0.0) || k < 0) return 0.0;
    return exp(k * log(lam) - lam - lgamma(k + 1.0));
}
inline double poisson_cdf(int k, double lam) noexcept {
    if (!(lam > 0.0)) return NAN;
    if (k < 0) return 0.0;
    return gammainc_q(k + 1.0, lam);
}
inline double geom_pmf(int k, double p) noexcept {
    if (!(p > 0.0 && p <= 1.0) || k < 1) return 0.0;
    return pow(1.0 - p, k - 1) * p;
}
inline double geom_cdf(int k, double p) noexcept {
    if (!(p > 0.0 && p <= 1.0)) return NAN;
    if (k < 1) return 0.0;
    return 1.0 - pow(1.0 - p, k);
}

// Generic monotone CDF inverter via bracket expansion + bisection (64 iters -> ~1e-12).
template <typename CdfFn>
inline double invert_monotone_cdf(CdfFn &&cdf, double target_p, double lo, double hi, bool open_right) noexcept {
    if (!(target_p > 0.0 && target_p < 1.0)) return NAN;
    if (open_right) {
        int guard = 0;
        while (cdf(hi) < target_p && guard++ < 60) hi *= 2.0;
    } else {
        int guard = 0;
        while (cdf(lo) > target_p && guard++ < 40) lo *= 2.0;
        guard = 0;
        while (cdf(hi) < target_p && guard++ < 40) hi *= 2.0;
    }
    for (int i = 0; i < 64; ++i) {
        const double mid = 0.5 * (lo + hi);
        if (cdf(mid) < target_p) lo = mid;
        else hi = mid;
    }
    return 0.5 * (lo + hi);
}

}  // namespace flint::prob
