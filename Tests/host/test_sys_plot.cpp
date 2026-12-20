#include "CalcSysPlot.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static constexpr double kPi = 3.14159265358979323846;

static void testParserAndDetection() {
    assert(calcSysExprUsesS("10/(s*(s+1)*(s+5))"));
    assert(calcSysExprUsesS("1/(1+10k*10n*s)"));
    assert(!calcSysExprUsesS("sin(x)"));
    assert(!calcSysExprUsesS("sin(x)+cos(x)")); /* 's' inside sin/cos is not standalone */

    SysTf tf;
    char err[48];

    /* Sum of fractions: 1/(s+1) + 1/(s+3) = (2s+4)/(s^2+4s+3) */
    assert(calcSysParseTf("1/(s+1)+1/(s+3)", &tf, err, sizeof(err)));
    assert(tf.num.deg == 1 && tf.den.deg == 2);
    assert(fabs(tf.num.c[1] - 2.0) < 1e-9 && fabs(tf.num.c[0] - 4.0) < 1e-9);
    assert(fabs(tf.den.c[2] - 1.0) < 1e-9 && fabs(tf.den.c[1] - 4.0) < 1e-9 &&
           fabs(tf.den.c[0] - 3.0) < 1e-9);

    /* SI suffixes + pi + implicit mult: 1/(1+10k*10n*s) */
    assert(calcSysParseTf("1/(1+10k*10n*s)", &tf, err, sizeof(err)));
    SysCplx g;
    double wc = 1.0 / (10e3 * 10e-9);
    assert(calcSysEvalTf(tf, { 0.0, wc }, &g));
    double mag_db = 20.0 * log10(hypot(g.re, g.im));
    double ph_deg = atan2(g.im, g.re) * 180.0 / kPi;
    assert(fabs(mag_db - (-3.0103)) < 1e-3);
    assert(fabs(ph_deg - (-45.0)) < 1e-3);

    /* Non-minimum phase with power: (1-s)/(s+1)^2 */
    assert(calcSysParseTf("(1-s)/(s+1)^2", &tf, err, sizeof(err)));
    SysCplx z[SYS_MAX_DEG], p[SYS_MAX_DEG];
    assert(calcSysPolyRoots(tf.num, z) == 1 && fabs(z[0].re - 1.0) < 1e-7);
    assert(calcSysPolyRoots(tf.den, p) == 2 && fabs(p[0].re + 1.0) < 1e-7 && fabs(p[1].re + 1.0) < 1e-7);

    /* Order > 8 rejected (EN + ZH) */
    assert(!calcSysParseTf("1/(s+1)^9", &tf, err, sizeof(err)));
    assert(err[0] != '\0');
    char err_zh[64];
    assert(!calcSysParseTf("1/(s+1)^9", &tf, err_zh, sizeof(err_zh), true));
    assert(static_cast<unsigned char>(err_zh[0]) >= 0x80U);
}

static void testBodeMarginsAnalytical() {
    /* G(s) = 10 / (s*(s+1)*(s+5)):
     *   w_pc = sqrt(5) = 2.236068 rad/s
     *   |G(j*sqrt(5))| = 10 / (6 * 5) = 1/3 -> GM = 20*log10(3) = +9.542425 dB
     *   w_gc ~= 1.4844 rad/s -> PM ~= +17.43 deg */
    SysTf tf;
    char err[48];
    assert(calcSysParseTf("10/(s*(s+1)*(s+5))", &tf, err, sizeof(err)));

    SysBodeData bode;
    calcSysComputeBode(tf, 0.0, 0.0, &bode);

    assert(bode.has_gm);
    assert(fabs(bode.w_pc - sqrt(5.0)) < 1e-3);
    assert(fabs(bode.gm_db - 20.0 * log10(3.0)) < 0.02);

    assert(bode.has_pm);
    assert(fabs(bode.w_gc - 1.227064) < 0.002);
    assert(fabs(bode.pm_deg - 25.3898) < 0.05);

    /* Phase should unwrap smoothly from ~-90 deg down towards ~-270 deg */
    assert(bode.phase_deg[0] < -85.0f && bode.phase_deg[0] > -105.0f);
    assert(bode.phase_deg[SYS_BODE_N - 1] < -250.0f && bode.phase_deg[SYS_BODE_N - 1] > -275.0f);
}

static void testRlocusAnalytical() {
    /* G(s) = 10 / (s*(s+1)*(s+5)):
     *   Open-loop poles: 0, -1, -5
     *   Char eq: s^3 + 6s^2 + 5s + 10K = 0 -> Routh K_crit = 30/10 = 3.000, w_crit = sqrt(5) */
    SysTf tf;
    char err[48];
    assert(calcSysParseTf("10/(s*(s+1)*(s+5))", &tf, err, sizeof(err)));

    SysRlocusData rl;
    calcSysComputeRlocus(tf, 98.0 / 256.0, &rl);

    assert(rl.n_poles == 3);
    assert(rl.n_zeros == 0);
    assert(rl.n_branches == 3);
    assert(rl.has_kcrit);
    assert(fabs(rl.k_crit - 3.0) < 0.02);
    assert(fabs(rl.w_crit - sqrt(5.0)) < 0.02);

    /* Verify exact 1:1 viewport aspect */
    double asp = (rl.y_max - rl.y_min) / (rl.x_max - rl.x_min);
    assert(fabs(asp - (98.0 / 256.0)) < 1e-6);
}

static void testNyquistAndPresets() {
    for (int i = 0; i < calcSysPresetCount(); i++) {
        const SysTfPreset *pr = calcSysPresetGet(i);
        assert(pr != NULL && pr->expr != NULL);
        SysTf tf;
        char err[48];
        assert(calcSysParseTf(pr->expr, &tf, err, sizeof(err)));

        SysBodeData bode;
        calcSysComputeBode(tf, 0.0, 0.0, &bode);
        assert(bode.log_w_max > bode.log_w_min);

        SysRlocusData rl;
        calcSysComputeRlocus(tf, 98.0 / 256.0, &rl);
        assert(rl.n_branches >= 1 && rl.x_max > rl.x_min);

        SysNyquistData nyq;
        calcSysComputeNyquist(tf, 98.0 / 256.0, &nyq);
        /* (-1, 0) critical point must always lie inside Nyquist viewport */
        assert(nyq.x_min < -1.0 && nyq.x_max > -1.0);
        assert(nyq.y_min < 0.0 && nyq.y_max > 0.0);
    }
}

int main() {
    testParserAndDetection();
    testBodeMarginsAnalytical();
    testRlocusAnalytical();
    testNyquistAndPresets();
    printf("test_sys_plot OK (%d presets)\n", calcSysPresetCount());
    return 0;
}
