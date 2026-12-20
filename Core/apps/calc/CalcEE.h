#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Comprehensive Electrical Engineering Formula & Solver Suite for FlintOS Calc.
 * Pure C++ / .rodata-backed (0 B persistent RAM):
 *   - 7 domains: Circuits, Signals & Systems, Analog, RF/Microwave, Control, DSP, Power/Digital/Tools
 *   - Engineering SI suffix & imaginary 'j' input preprocessor (10k, 4.7u, 50+20j)
 *   - Forward evaluation and single-blank reverse symbolic/numeric solver builder
 *   - Engineering SI output formatter with E24 standard component hint
 *   - Direct 2D Plot expression generator (Bode Mag/Phase, step response, resonance, Sa, Butterworth)
 */

enum EeCatId : uint8_t {
    EE_CAT_ALL    = 0,
    EE_CAT_CKT    = 1, /* 电路基础与电磁 */
    EE_CAT_SIG    = 2, /* 信号与系统 */
    EE_CAT_ANALOG = 3, /* 模拟电子技术 */
    EE_CAT_RF     = 4, /* 高频电子线路与微波 */
    EE_CAT_CTRL   = 5, /* 自动控制原理 */
    EE_CAT_DSP    = 6, /* 数字信号处理 */
    EE_CAT_TOOL   = 7, /* 电源、数电与物理常数 */
    EE_CAT_COUNT  = 8
};

enum EeFormulaKind : uint8_t {
    EE_KIND_EQ    = 0, /* Equation lhs = rhs: supports forward eval and reverse solve */
    EE_KIND_TMPL  = 1, /* Giac symbolic/CAS template with $0..$4 parameter slots */
    EE_KIND_CONST = 2  /* Physical constant ready for inspection or direct insertion */
};

enum EeFormulaFlags : uint8_t {
    EE_FLAG_NONE         = 0x00,
    EE_FLAG_POSITIVE_SOL = 0x01, /* Prefer positive real root when solve() returns +/- roots */
    EE_FLAG_E24_HINT     = 0x02, /* Show nearest E24 standard value for Ohm/F/H targets */
    EE_FLAG_PLOT_BODE    = 0x04, /* Plot X axis scales from characteristic frequency (0.05..5*fc) */
    EE_FLAG_PLOT_TIME    = 0x08, /* Plot X axis scales from time constant / natural freq */
    EE_FLAG_PLOT_BAND    = 0x10, /* Plot X axis centers around resonance f0 */
    EE_FLAG_PLOT_SINC    = 0x20, /* Plot X axis spans 0..4/tau for rectangular pulse spectrum */
    EE_FLAG_PLOT_BUTTER  = 0x40  /* Plot X axis spans 0.05..3*fc for Butterworth LPF */
};

static const int EE_MAX_PARAMS = 5;

struct EeParamSpec {
    const char *sym;     /* Exact symbol in equation (e.g. "fc", "R", "C") */
    const char *unit;    /* Short unit label (e.g. "Hz", "Ohm", "F", "dB") */
    const char *def_val; /* Optional default text or "" */
};

struct EeFormulaEntry {
    uint8_t cat;
    uint8_t kind;
    uint8_t param_count;
    uint8_t flags;
    const char *name_en;
    const char *name_zh;
    const char *keywords;
    const char *pretty;   /* Clean 2D math preview string for CalcPretty */
    const char *expr;     /* EQ: RHS using param symbols; TMPL: template with $0..$4; CONST: value */
    const char *plot_f1;  /* Optional Plot f1(x) template using $0..$4 (x = freq or time) */
    const char *plot_f2;  /* Optional Plot f2(x) template (e.g. phase in deg) */
    double plot_xmin;
    double plot_xmax;
    EeParamSpec params[EE_MAX_PARAMS];
};

enum EeUiStrId : uint8_t {
    EE_STR_NO_MATCH  = 0,
    EE_STR_ONE_BLANK = 1,
    EE_STR_SOLVING   = 2
};

const char *calcEeCatName(uint8_t cat, bool chinese);
const char *calcEeUiStr(EeUiStrId id, bool chinese);
int calcEeTotalCount(void);
const EeFormulaEntry *calcEeGet(int index);

/* Filters formulas by category and case-insensitive query over English name, keywords, pretty. */
int calcEeFilter(uint8_t cat, const char *query, uint16_t *out_indices, int max_out);

/* Expands engineering suffixes (f/p/n/u/m/k/M/G/T) attached to numeric literals
 * and normalizes EE imaginary 'j' (e.g. 50+20j -> 50+20*i, j*w -> i*w) into Giac syntax.
 * Returns false if truncated or empty. */
bool calcEePreprocessInput(const char *raw, char *out, size_t cap);

/* Builds a Giac evaluation or solve() expression from parameter strings. */
bool calcEeBuildSolveExpr(const EeFormulaEntry *entry,
                          const char *const *field_vals,
                          int focus_idx,
                          char *expr_out, size_t expr_cap,
                          int *out_target_idx,
                          char *err_out, size_t err_cap,
                          bool chinese = false);

/* Formats a Giac solve/eval output for the EE solver result banner & field refill. */
void calcEeFormatResult(const EeFormulaEntry *entry,
                        int target_idx,
                        const char *raw_giac_output,
                        char *banner_out, size_t banner_cap,
                        char *refill_out, size_t refill_cap,
                        bool chinese = false);

/* Formats a finite scalar with SI prefix (e.g. "1.592 k", "4.700 u"). */
void calcEeFormatEngScalar(double val, char *out, size_t cap);

/* Finds nearest E24 standard value for positive `val`. Returns false if val <= 0 or non-finite. */
bool calcEeNearestE24(double val, double *e24_val_out, double *err_pct_out);

/* Builds Plot f1 (and optional f2) expressions + smart X window for plot-capable EE entries. */
bool calcEeBuildPlotExprs(const EeFormulaEntry *entry,
                          const char *const *field_vals,
                          char *f1_out, size_t f1_cap,
                          char *f2_out, size_t f2_cap,
                          double *xmin_out, double *xmax_out,
                          char *err_out, size_t err_cap,
                          bool chinese = false);
