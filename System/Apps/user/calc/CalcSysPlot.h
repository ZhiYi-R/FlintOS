#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Control & RF System Plotter Engine for FlintOS Calc (integrated into Plot).
 * Pure C++, zero Giac latency, zero persistent SRAM (session allocated on demand):
 *   - Rational s-domain transfer function parser (supports SI suffixes 10k/10n, pi, powers)
 *   - Aberth-Ehrlich simultaneous polynomial root finder (up to 8th order)
 *   - True log-frequency Bode plot (Magnitude dB + unwrapped Phase deg + exact PM/GM)
 *   - Root Locus plot (open-loop poles/zeros, continuous branch tracking, K sweep, K_crit)
 *   - Nyquist plot (w>0 and conjugate mirror, (-1, 0) critical point, unit circle framing)
 */

static const int SYS_MAX_DEG  = 8;
static const int SYS_BODE_N   = 128;
static const int SYS_RL_STEPS = 96;
static const int SYS_NYQ_N    = 160;

struct SysCplx {
    double re;
    double im;
};

struct SysPoly {
    int deg;                   /* -1 = identically zero, 0..SYS_MAX_DEG */
    double c[SYS_MAX_DEG + 1]; /* c[k] is coefficient of s^k */
};

struct SysTf {
    SysPoly num;
    SysPoly den;
    bool valid;
};

enum SysPlotKind : uint8_t {
    SYSPLOT_BODE    = 0,
    SYSPLOT_RLOCUS  = 1,
    SYSPLOT_NYQUIST = 2
};

struct SysBodeData {
    double log_w_min;
    double log_w_max;
    float mag_db[SYS_BODE_N];
    float phase_deg[SYS_BODE_N];
    float mag_min_db;
    float mag_max_db;
    float ph_min_deg;
    float ph_max_deg;
    bool has_pm;
    double w_gc;   /* rad/s where |G(j*w)| = 0 dB */
    double pm_deg; /* Phase margin in degrees */
    bool has_gm;
    double w_pc;   /* rad/s where phase = -180 deg */
    double gm_db;  /* Gain margin in dB */
};

struct SysRlocusData {
    int n_poles;
    int n_zeros;
    int n_branches;
    SysCplx poles[SYS_MAX_DEG];
    SysCplx zeros[SYS_MAX_DEG];
    double k_vals[SYS_RL_STEPS];
    float re[SYS_RL_STEPS][SYS_MAX_DEG];
    float im[SYS_RL_STEPS][SYS_MAX_DEG];
    double x_min;
    double x_max;
    double y_min;
    double y_max;
    bool has_kcrit;
    double k_crit;
    double w_crit;
};

struct SysNyquistData {
    double w_vals[SYS_NYQ_N];
    float re[SYS_NYQ_N];
    float im[SYS_NYQ_N];
    bool finite[SYS_NYQ_N];
    double x_min;
    double x_max;
    double y_min;
    double y_max;
};

struct SysTfPreset {
    const char *label_en;
    const char *label_zh;
    const char *expr;
};

int calcSysPresetCount(void);
const SysTfPreset *calcSysPresetGet(int idx);

/* Returns true if `expr` looks like an s-domain transfer function (uses identifier 's' and not 'x'). */
bool calcSysExprUsesS(const char *expr);

/* Parses a rational expression in `s` (or `x` if no `s`) into normalized SysTf (monic den). */
bool calcSysParseTf(const char *expr, SysTf *out, char *err_out, size_t err_cap, bool chinese = false);

/* Evaluates G(s) at complex point s. Returns false if denominator is near zero. */
bool calcSysEvalTf(const SysTf &tf, SysCplx s, SysCplx *out);

/* Finds all complex roots of polynomial p using Aberth-Ehrlich (optional warm_start). Returns root count. */
int calcSysPolyRoots(const SysPoly &p, SysCplx *roots, const SysCplx *warm_start = NULL);

/* Computes auto-ranged log-frequency Bode plot and exact PM/GM stability margins.
 * If log_w_min >= log_w_max, automatically selects frequency decades from poles/zeros. */
void calcSysComputeBode(const SysTf &tf, double log_w_min, double log_w_max, SysBodeData *out);

/* Computes open-loop poles/zeros, gain-swept closed-loop root locus branches, and K_crit.
 * `pixel_aspect` is (plot_h / plot_w) for 1:1 complex plane framing. */
void calcSysComputeRlocus(const SysTf &tf, double pixel_aspect, SysRlocusData *out);

/* Computes Nyquist contour G(j*w) with 1:1 viewport framing including (-1, 0). */
void calcSysComputeNyquist(const SysTf &tf, double pixel_aspect, SysNyquistData *out);
