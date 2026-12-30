/**
 * @file Core/apps/prob/ProbState.cpp
 * @brief Zero-CAS Probability & Statistics App state machine implementation.
 */

#include "ProbState.hpp"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "CircuitPhasor.hpp"
#include "services/AppHandoff.hpp"

namespace flint::prob {

namespace {

using flint::ee::parse_eng_double;

void copy_str(char *dst, size_t cap, const char *src) noexcept {
    if (!dst || cap == 0U) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t n = 0U;
    while (n + 1U < cap && src[n] != '\0') { dst[n] = src[n]; ++n; }
    dst[n] = '\0';
}

int parse_csv_doubles(const char *s, double *out, int max_n) noexcept {
    if (!s || !out || max_n <= 0) return 0;
    int count = 0;
    const char *p = s;
    while (*p && count < max_n) {
        while (*p && (*p == ' ' || *p == ',' || *p == ';')) ++p;
        if (*p == '\0') break;
        const char *start = p;
        while (*p && *p != ',' && *p != ';' && *p != ' ') ++p;
        char tok[24];
        size_t len = static_cast<size_t>(p - start);
        if (len >= sizeof(tok)) len = sizeof(tok) - 1U;
        memcpy(tok, start, len);
        tok[len] = '\0';
        double v = 0.0;
        if (parse_eng_double(tok, v)) out[count++] = v;
    }
    return count;
}

void sort_doubles(double *a, int n) noexcept {
    for (int i = 1; i < n; ++i) {
        const double key = a[i];
        int j = i - 1;
        while (j >= 0 && a[j] > key) {
            a[j + 1] = a[j];
            --j;
        }
        a[j + 1] = key;
    }
}

double percentile_sorted(const double *a, int n, double q) noexcept {
    if (n <= 0) return 0.0;
    if (n == 1) return a[0];
    const double idx = q * static_cast<double>(n - 1);
    const int i0 = static_cast<int>(floor(idx));
    const int i1 = (i0 + 1 < n) ? (i0 + 1) : i0;
    const double frac = idx - static_cast<double>(i0);
    return a[i0] * (1.0 - frac) + a[i1] * frac;
}

}  // namespace

void ProbState::init(bool zh) noexcept {
    chinese = zh;
    tab = ProbTab::Dist;
    exit_state = ProbExit::Running;
    tab_picker_open = false;
    tab_picker_sel = 0U;
    toast[0] = '\0';
    toast_until_ms = 0U;
    dirty = true;

    d_picking = true;
    d_grid.configure(3U, 3U, static_cast<uint8_t>(DistKind::Count));
    d_grid.reset();
    dist_open(DistKind::Normal);
    d_picking = true;

    test_select(HypTestKind::TTest1);

    s_form.reset(2U);
    s_form.set_field(0U, "10.1,10.3,9.9,10.2,10.0");
    s_form.set_field(1U, "");
    stats_recompute();
}

void ProbState::set_toast(const char *msg, uint32_t now_ms) noexcept {
    copy_str(toast, sizeof(toast), msg);
    toast_until_ms = (msg && msg[0]) ? (now_ms + 1400U) : 0U;
    dirty = true;
}

bool ProbState::tick(uint32_t now_ms) noexcept {
    if (toast_until_ms != 0U && static_cast<int32_t>(now_ms - toast_until_ms) >= 0) {
        toast[0] = '\0';
        toast_until_ms = 0U;
        dirty = true;
        return true;
    }
    return false;
}

void ProbState::open_tab(ProbTab next_tab) noexcept {
    tab_picker_open = false;
    tab = next_tab;
    tab_picker_sel = static_cast<uint8_t>(next_tab);
    dirty = true;
}

// --- Tab 0: Distributions ---

void ProbState::dist_open(DistKind k) noexcept {
    d_kind = k;
    d_picking = false;
    d_inverse = false;
    switch (k) {
    case DistKind::Normal:
        d_form.reset(3U);
        d_form.set_field(0U, "0");   // mu
        d_form.set_field(1U, "1");   // sigma
        d_form.set_field(2U, "1.96"); // x or p
        break;
    case DistKind::StudentT:
        d_form.reset(2U);
        d_form.set_field(0U, "10");  // df
        d_form.set_field(1U, "2.228");
        break;
    case DistKind::ChiSq:
        d_form.reset(2U);
        d_form.set_field(0U, "5");   // df
        d_form.set_field(1U, "11.07");
        break;
    case DistKind::FDist:
        d_form.reset(3U);
        d_form.set_field(0U, "5");   // d1
        d_form.set_field(1U, "10");  // d2
        d_form.set_field(2U, "3.33");
        break;
    case DistKind::Binomial:
        d_form.reset(3U);
        d_form.set_field(0U, "10");  // n
        d_form.set_field(1U, "0.5"); // p
        d_form.set_field(2U, "5");   // k
        break;
    case DistKind::Poisson:
        d_form.reset(2U);
        d_form.set_field(0U, "4");   // lambda
        d_form.set_field(1U, "3");   // k
        break;
    case DistKind::Expon:
        d_form.reset(2U);
        d_form.set_field(0U, "1");   // lambda
        d_form.set_field(1U, "1");   // x
        break;
    case DistKind::Uniform:
        d_form.reset(3U);
        d_form.set_field(0U, "0");   // a
        d_form.set_field(1U, "10");  // b
        d_form.set_field(2U, "3");   // x
        break;
    case DistKind::Geom:
        d_form.reset(2U);
        d_form.set_field(0U, "0.25"); // p
        d_form.set_field(1U, "3");    // k
        break;
    default: break;
    }
    d_form.set_focus(static_cast<uint8_t>(d_form.count - 1U));
    dist_recompute();
    dirty = true;
}

void ProbState::dist_recompute() noexcept {
    d_res = {};
    double p0 = 0.0, p1 = 0.0, p2 = 0.0;
    if (!parse_eng_double(d_form.field(0U), p0)) return;
    if (d_form.count >= 2U && !parse_eng_double(d_form.field(1U), p1)) return;
    if (d_form.count >= 3U && !parse_eng_double(d_form.field(2U), p2)) return;

    const double val = (d_form.count == 3U) ? p2 : p1;

    switch (d_kind) {
    case DistKind::Normal: {
        if (!(p1 > 0.0)) return;
        d_res.mean = p0;
        d_res.stddev = p1;
        if (!d_inverse) {
            d_res.pdf = norm_pdf(val, p0, p1);
            d_res.cdf = norm_cdf(val, p0, p1);
            d_res.upper = comm_q((val - p0) / p1);
            d_res.valid = isfinite(d_res.cdf);
        } else if (val > 0.0 && val < 1.0) {
            const double z = norm_inv_std(val);
            d_res.inv_x = p0 + p1 * z;
            d_res.q_inv = comm_q_inv(val);
            d_res.valid = isfinite(d_res.inv_x);
        }
        break;
    }
    case DistKind::StudentT: {
        if (!(p0 > 0.0)) return;
        d_res.mean = 0.0;
        d_res.stddev = (p0 > 2.0) ? sqrt(p0 / (p0 - 2.0)) : NAN;
        if (!d_inverse) {
            d_res.pdf = t_pdf(val, p0);
            d_res.cdf = t_cdf(val, p0);
            d_res.upper = 1.0 - d_res.cdf;
            d_res.valid = isfinite(d_res.cdf);
        } else if (val > 0.0 && val < 1.0) {
            d_res.inv_x = invert_monotone_cdf([&](double x) { return t_cdf(x, p0); }, val, -4.0, 4.0, false);
            d_res.valid = isfinite(d_res.inv_x);
        }
        break;
    }
    case DistKind::ChiSq: {
        if (!(p0 > 0.0)) return;
        d_res.mean = p0;
        d_res.stddev = sqrt(2.0 * p0);
        if (!d_inverse) {
            d_res.pdf = chisq_pdf(val, p0);
            d_res.cdf = chisq_cdf(val, p0);
            d_res.upper = 1.0 - d_res.cdf;
            d_res.valid = isfinite(d_res.cdf);
        } else if (val > 0.0 && val < 1.0) {
            d_res.inv_x = invert_monotone_cdf([&](double x) { return chisq_cdf(x, p0); }, val, 0.0, p0 + 10.0, true);
            d_res.valid = isfinite(d_res.inv_x);
        }
        break;
    }
    case DistKind::FDist: {
        if (!(p0 > 0.0 && p1 > 0.0)) return;
        d_res.mean = (p1 > 2.0) ? (p1 / (p1 - 2.0)) : NAN;
        d_res.stddev = NAN;
        if (!d_inverse) {
            d_res.pdf = f_pdf(val, p0, p1);
            d_res.cdf = f_cdf(val, p0, p1);
            d_res.upper = 1.0 - d_res.cdf;
            d_res.valid = isfinite(d_res.cdf);
        } else if (val > 0.0 && val < 1.0) {
            d_res.inv_x = invert_monotone_cdf([&](double x) { return f_cdf(x, p0, p1); }, val, 0.0, 10.0, true);
            d_res.valid = isfinite(d_res.inv_x);
        }
        break;
    }
    case DistKind::Binomial: {
        const int n = static_cast<int>(lround(p0));
        if (n < 1 || n > 100000 || !(p1 >= 0.0 && p1 <= 1.0)) return;
        d_res.mean = n * p1;
        d_res.stddev = sqrt(n * p1 * (1.0 - p1));
        if (!d_inverse) {
            const int k = static_cast<int>(lround(val));
            d_res.pdf = binom_pmf(k, n, p1);
            d_res.cdf = binom_cdf(k, n, p1);
            d_res.upper = 1.0 - binom_cdf(k - 1, n, p1);  // P(X >= k)
            d_res.valid = isfinite(d_res.cdf);
        } else if (val > 0.0 && val < 1.0) {
            int lo = 0, hi = n;
            while (lo < hi) {
                const int mid = (lo + hi) / 2;
                if (binom_cdf(mid, n, p1) < val) lo = mid + 1;
                else hi = mid;
            }
            d_res.inv_x = static_cast<double>(lo);
            d_res.valid = true;
        }
        break;
    }
    case DistKind::Poisson: {
        if (!(p0 > 0.0)) return;
        d_res.mean = p0;
        d_res.stddev = sqrt(p0);
        if (!d_inverse) {
            const int k = static_cast<int>(lround(val));
            d_res.pdf = poisson_pmf(k, p0);
            d_res.cdf = poisson_cdf(k, p0);
            d_res.upper = 1.0 - poisson_cdf(k - 1, p0);
            d_res.valid = isfinite(d_res.cdf);
        } else if (val > 0.0 && val < 1.0) {
            int lo = 0, hi = static_cast<int>(p0 + 10.0 * sqrt(p0) + 20.0);
            while (poisson_cdf(hi, p0) < val && hi < 100000) hi *= 2;
            while (lo < hi) {
                const int mid = (lo + hi) / 2;
                if (poisson_cdf(mid, p0) < val) lo = mid + 1;
                else hi = mid;
            }
            d_res.inv_x = static_cast<double>(lo);
            d_res.valid = true;
        }
        break;
    }
    case DistKind::Expon: {
        if (!(p0 > 0.0)) return;
        d_res.mean = 1.0 / p0;
        d_res.stddev = 1.0 / p0;
        if (!d_inverse) {
            d_res.pdf = (val >= 0.0) ? (p0 * exp(-p0 * val)) : 0.0;
            d_res.cdf = (val >= 0.0) ? (1.0 - exp(-p0 * val)) : 0.0;
            d_res.upper = 1.0 - d_res.cdf;
            d_res.valid = true;
        } else if (val > 0.0 && val < 1.0) {
            d_res.inv_x = -log(1.0 - val) / p0;
            d_res.valid = isfinite(d_res.inv_x);
        }
        break;
    }
    case DistKind::Uniform: {
        if (!(p1 > p0)) return;
        d_res.mean = 0.5 * (p0 + p1);
        d_res.stddev = (p1 - p0) / sqrt(12.0);
        if (!d_inverse) {
            d_res.pdf = (val >= p0 && val <= p1) ? (1.0 / (p1 - p0)) : 0.0;
            d_res.cdf = (val <= p0) ? 0.0 : ((val >= p1) ? 1.0 : ((val - p0) / (p1 - p0)));
            d_res.upper = 1.0 - d_res.cdf;
            d_res.valid = true;
        } else if (val >= 0.0 && val <= 1.0) {
            d_res.inv_x = p0 + val * (p1 - p0);
            d_res.valid = true;
        }
        break;
    }
    case DistKind::Geom: {
        if (!(p0 > 0.0 && p0 <= 1.0)) return;
        d_res.mean = 1.0 / p0;
        d_res.stddev = sqrt(1.0 - p0) / p0;
        if (!d_inverse) {
            const int k = static_cast<int>(lround(val));
            d_res.pdf = geom_pmf(k, p0);
            d_res.cdf = geom_cdf(k, p0);
            d_res.upper = (k <= 1) ? 1.0 : pow(1.0 - p0, k - 1);
            d_res.valid = true;
        } else if (val > 0.0 && val < 1.0) {
            d_res.inv_x = ceil(log(1.0 - val) / log(1.0 - p0));
            if (d_res.inv_x < 1.0) d_res.inv_x = 1.0;
            d_res.valid = isfinite(d_res.inv_x);
        }
        break;
    }
    default: break;
    }
}

bool ProbState::dist_send_to_calc() noexcept {
    if (!d_res.valid) return false;
    char buf[48];
    snprintf(buf, sizeof(buf), "%.10g", d_inverse ? d_res.inv_x : d_res.cdf);
    flint::services::handoff::send_calc_expr(buf);
    exit_state = ProbExit::Handoff;
    return true;
}

// --- Tab 1: Hypothesis Tests ---

void ProbState::test_select(HypTestKind k) noexcept {
    t_kind = k;
    switch (k) {
    case HypTestKind::ZTest1:
        t_form.reset(5U);
        t_form.set_field(0U, "10.5");  // xbar
        t_form.set_field(1U, "10.0");  // mu0
        t_form.set_field(2U, "1.2");   // sigma
        t_form.set_field(3U, "36");    // n
        t_form.set_field(4U, "0.05");  // alpha
        break;
    case HypTestKind::TTest1:
        t_form.reset(5U);
        t_form.set_field(0U, "10.5");  // xbar
        t_form.set_field(1U, "10.0");  // mu0
        t_form.set_field(2U, "1.2");   // s
        t_form.set_field(3U, "16");    // n
        t_form.set_field(4U, "0.05");  // alpha
        break;
    case HypTestKind::WelchT2:
        t_form.reset(6U);
        t_form.set_field(0U, "10.5");  // x1
        t_form.set_field(1U, "1.1");   // s1
        t_form.set_field(2U, "15");    // n1
        t_form.set_field(3U, "9.8");   // x2
        t_form.set_field(4U, "1.3");   // s2
        t_form.set_field(5U, "18");    // n2
        break;
    case HypTestKind::PropZ1:
        t_form.reset(4U);
        t_form.set_field(0U, "58");    // k
        t_form.set_field(1U, "100");   // n
        t_form.set_field(2U, "0.5");   // p0
        t_form.set_field(3U, "0.05");  // alpha
        break;
    case HypTestKind::ChiSqVar:
        t_form.reset(4U);
        t_form.set_field(0U, "1.4");   // s
        t_form.set_field(1U, "1.0");   // sig0
        t_form.set_field(2U, "16");    // n
        t_form.set_field(3U, "0.05");  // alpha
        break;
    default: break;
    }
    t_form.set_focus(0U);
    test_recompute();
    dirty = true;
}

void ProbState::test_recompute() noexcept {
    t_res = {};
    double v[6]{};
    for (uint8_t i = 0U; i < t_form.count; ++i) {
        if (!parse_eng_double(t_form.field(i), v[i])) return;
    }

    switch (t_kind) {
    case HypTestKind::ZTest1: {
        const double xbar = v[0], mu0 = v[1], sig = v[2], n = v[3], alpha = v[4];
        if (!(sig > 0.0 && n >= 1.0 && alpha > 0.0 && alpha < 1.0)) return;
        const double se = sig / sqrt(n);
        t_res.stat = (xbar - mu0) / se;
        t_res.p_one = comm_q(fabs(t_res.stat));
        t_res.p_two = 2.0 * t_res.p_one;
        const double zc = norm_inv_std(1.0 - 0.5 * alpha);
        t_res.ci_lo = xbar - zc * se;
        t_res.ci_hi = xbar + zc * se;
        t_res.has_ci = true;
        t_res.reject = (t_res.p_two < alpha);
        copy_str(t_res.stat_name, sizeof(t_res.stat_name), "z");
        t_res.valid = true;
        break;
    }
    case HypTestKind::TTest1: {
        const double xbar = v[0], mu0 = v[1], s = v[2], n = v[3], alpha = v[4];
        if (!(s > 0.0 && n >= 2.0 && alpha > 0.0 && alpha < 1.0)) return;
        const double df = n - 1.0;
        const double se = s / sqrt(n);
        t_res.stat = (xbar - mu0) / se;
        t_res.df = df;
        t_res.p_one = 1.0 - t_cdf(fabs(t_res.stat), df);
        t_res.p_two = 2.0 * t_res.p_one;
        const double tc = invert_monotone_cdf([&](double x) { return t_cdf(x, df); },
                                              1.0 - 0.5 * alpha, -4.0, 4.0, false);
        t_res.ci_lo = xbar - tc * se;
        t_res.ci_hi = xbar + tc * se;
        t_res.has_ci = true;
        t_res.reject = (t_res.p_two < alpha);
        copy_str(t_res.stat_name, sizeof(t_res.stat_name), "t");
        t_res.valid = true;
        break;
    }
    case HypTestKind::WelchT2: {
        const double x1 = v[0], s1 = v[1], n1 = v[2], x2 = v[3], s2 = v[4], n2 = v[5];
        if (!(s1 > 0.0 && s2 > 0.0 && n1 >= 2.0 && n2 >= 2.0)) return;
        const double v1 = (s1 * s1) / n1, v2 = (s2 * s2) / n2;
        const double se = sqrt(v1 + v2);
        const double df = ((v1 + v2) * (v1 + v2)) / ((v1 * v1) / (n1 - 1.0) + (v2 * v2) / (n2 - 1.0));
        t_res.stat = (x1 - x2) / se;
        t_res.df = df;
        t_res.p_one = 1.0 - t_cdf(fabs(t_res.stat), df);
        t_res.p_two = 2.0 * t_res.p_one;
        t_res.reject = (t_res.p_two < 0.05);
        copy_str(t_res.stat_name, sizeof(t_res.stat_name), "t");
        t_res.valid = true;
        break;
    }
    case HypTestKind::PropZ1: {
        const double k = v[0], n = v[1], p0 = v[2], alpha = v[3];
        if (!(n >= 1.0 && k >= 0.0 && k <= n && p0 > 0.0 && p0 < 1.0 && alpha > 0.0 && alpha < 1.0)) return;
        const double ph = k / n;
        const double se0 = sqrt(p0 * (1.0 - p0) / n);
        t_res.stat = (ph - p0) / se0;
        t_res.p_one = comm_q(fabs(t_res.stat));
        t_res.p_two = 2.0 * t_res.p_one;
        const double zc = norm_inv_std(1.0 - 0.5 * alpha);
        const double seh = sqrt(ph * (1.0 - ph) / n);
        t_res.ci_lo = ph - zc * seh;
        t_res.ci_hi = ph + zc * seh;
        t_res.has_ci = true;
        t_res.reject = (t_res.p_two < alpha);
        copy_str(t_res.stat_name, sizeof(t_res.stat_name), "z");
        t_res.valid = true;
        break;
    }
    case HypTestKind::ChiSqVar: {
        const double s = v[0], sig0 = v[1], n = v[2], alpha = v[3];
        if (!(s > 0.0 && sig0 > 0.0 && n >= 2.0 && alpha > 0.0 && alpha < 1.0)) return;
        const double df = n - 1.0;
        const double chi2 = df * (s * s) / (sig0 * sig0);
        const double cdf = chisq_cdf(chi2, df);
        t_res.stat = chi2;
        t_res.df = df;
        t_res.p_one = 1.0 - cdf;
        t_res.p_two = 2.0 * fmin(cdf, 1.0 - cdf);
        const double c_hi = invert_monotone_cdf([&](double x) { return chisq_cdf(x, df); }, 1.0 - 0.5 * alpha, 0.0, df + 10.0, true);
        const double c_lo = invert_monotone_cdf([&](double x) { return chisq_cdf(x, df); }, 0.5 * alpha, 0.0, df + 10.0, true);
        t_res.ci_lo = (c_hi > 0.0) ? (df * s * s / c_hi) : 0.0;
        t_res.ci_hi = (c_lo > 0.0) ? (df * s * s / c_lo) : INFINITY;
        t_res.has_ci = true;
        t_res.reject = (t_res.p_two < alpha);
        copy_str(t_res.stat_name, sizeof(t_res.stat_name), "chi2");
        t_res.valid = true;
        break;
    }
    default: break;
    }
}

bool ProbState::test_send_to_calc() noexcept {
    if (!t_res.valid) return false;
    char buf[48];
    snprintf(buf, sizeof(buf), "%.10g", t_res.p_two);
    flint::services::handoff::send_calc_expr(buf);
    exit_state = ProbExit::Handoff;
    return true;
}

// --- Tab 2: 1-Var / 2-Var Stats ---

void ProbState::stats_recompute() noexcept {
    s_res = {};
    constexpr int kMax = 32;
    double *xs = s_xs;
    double *ys = s_ys;
    const int nx = parse_csv_doubles(s_form.field(0U), xs, kMax);
    if (nx < 1) return;

    double sum_x = 0.0;
    for (int i = 0; i < nx; ++i) sum_x += xs[i];
    const double mx = sum_x / nx;
    double ssx = 0.0;
    for (int i = 0; i < nx; ++i) ssx += (xs[i] - mx) * (xs[i] - mx);

    s_res.valid = true;
    s_res.n = nx;
    s_res.mean_x = mx;
    s_res.pop_x = sqrt(ssx / nx);
    s_res.s_x = (nx > 1) ? sqrt(ssx / (nx - 1)) : 0.0;

    // Optional paired Y for linear regression BEFORE sorting xs
    const int ny = parse_csv_doubles(s_form.field(1U), ys, kMax);
    if (ny == nx && nx >= 2 && ssx > 1e-18) {
        double sum_y = 0.0;
        for (int i = 0; i < ny; ++i) sum_y += ys[i];
        const double my = sum_y / ny;
        double sxy = 0.0, ssy = 0.0;
        for (int i = 0; i < nx; ++i) {
            sxy += (xs[i] - mx) * (ys[i] - my);
            ssy += (ys[i] - my) * (ys[i] - my);
        }
        s_res.has_xy = true;
        s_res.reg_a = sxy / ssx;
        s_res.reg_b = my - s_res.reg_a * mx;
        s_res.corr_r = (ssy > 1e-18) ? (sxy / sqrt(ssx * ssy)) : 0.0;
        s_res.r2 = s_res.corr_r * s_res.corr_r;
    }

    sort_doubles(xs, nx);
    s_res.min_x = xs[0];
    s_res.q1_x  = percentile_sorted(xs, nx, 0.25);
    s_res.med_x = percentile_sorted(xs, nx, 0.50);
    s_res.q3_x  = percentile_sorted(xs, nx, 0.75);
    s_res.max_x = xs[nx - 1];
}

bool ProbState::stats_send_to_calc() noexcept {
    if (!s_res.valid) return false;
    char buf[72];
    if (s_res.has_xy) {
        snprintf(buf, sizeof(buf), "%.6g*x%c%.6g",
                 s_res.reg_a, (s_res.reg_b < 0.0) ? '-' : '+', fabs(s_res.reg_b));
    } else {
        snprintf(buf, sizeof(buf), "%.10g", s_res.mean_x);
    }
    flint::services::handoff::send_calc_expr(buf);
    exit_state = ProbExit::Handoff;
    return true;
}

const char *ProbState::tab_label(ProbTab t, bool zh) noexcept {
    switch (t) {
    case ProbTab::Dist:  return zh ? "分布" : "Dist";
    case ProbTab::Test:  return zh ? "检验" : "Test";
    case ProbTab::Stats: return zh ? "统计" : "Stat";
    default:             return "";
    }
}

const char *ProbState::dist_label(int idx, bool zh) noexcept {
    switch (static_cast<DistKind>(idx)) {
    case DistKind::Normal:   return zh ? "正态/Q(x)" : "Normal/Q";
    case DistKind::StudentT: return zh ? "t 分布" : "Student-t";
    case DistKind::ChiSq:    return zh ? "卡方分布" : "Chi-Sq";
    case DistKind::FDist:    return zh ? "F 分布" : "F-Dist";
    case DistKind::Binomial: return zh ? "二项分布" : "Binomial";
    case DistKind::Poisson:  return zh ? "泊松分布" : "Poisson";
    case DistKind::Expon:    return zh ? "指数分布" : "Expon";
    case DistKind::Uniform:  return zh ? "均匀分布" : "Uniform";
    case DistKind::Geom:     return zh ? "几何分布" : "Geom";
    default:                 return "";
    }
}

const char *ProbState::test_label(HypTestKind k, bool zh) noexcept {
    switch (k) {
    case HypTestKind::ZTest1:   return zh ? "单样本 Z 检验" : "1-Sample Z-Test";
    case HypTestKind::TTest1:   return zh ? "单样本 t 检验" : "1-Sample t-Test";
    case HypTestKind::WelchT2:  return zh ? "双样本 Welch t" : "2-Sample Welch t";
    case HypTestKind::PropZ1:   return zh ? "比例 Z 检验" : "1-Prop Z-Test";
    case HypTestKind::ChiSqVar: return zh ? "方差卡方检验" : "Chi-Sq Variance";
    default:                    return "";
    }
}

}  // namespace flint::prob
