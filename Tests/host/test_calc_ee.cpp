#include "CalcEE.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static bool isValidUtf8AsciiOrCjk(const char *s) {
    const unsigned char *p = (const unsigned char *)s;
    while (*p != 0) {
        if (*p < 0x80) {
            p++;
            continue;
        }
        /* Must be 3-byte UTF-8 CJK in gen_cjk_font.py ranges */
        if ((p[0] & 0xF0) != 0xE0 || (p[1] & 0xC0) != 0x80 || (p[2] & 0xC0) != 0x80) {
            return false;
        }
        uint32_t cp = ((uint32_t)(p[0] & 0x0F) << 12) |
                      ((uint32_t)(p[1] & 0x3F) << 6) |
                      ((uint32_t)(p[2] & 0x3F));
        bool ok = (cp >= 0x4E00 && cp <= 0x9FFF) ||
                  (cp >= 0x3000 && cp <= 0x303F) ||
                  (cp >= 0xFF01 && cp <= 0xFF5E);
        if (!ok) return false;
        p += 3;
    }
    return true;
}

static bool isKnownMathIdent(const char *tok) {
    static const char *const kBuiltins[] = {
        "pi", "e", "i", "sin", "cos", "tan", "asin", "acos", "atan",
        "exp", "ln", "log10", "sqrt", "abs"
    };
    for (size_t i = 0; i < sizeof(kBuiltins) / sizeof(kBuiltins[0]); i++) {
        if (strcmp(tok, kBuiltins[i]) == 0) return true;
    }
    return false;
}

/* Verifies every identifier in an EE_KIND_EQ RHS is either a math builtin or params[1..N-1].sym. */
static void assertEqIdentifiersBound(const EeFormulaEntry *e) {
    const char *s = e->expr;
    size_t i = 0;
    size_t len = strlen(s);
    while (i < len) {
        if ((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= 'A' && s[i] <= 'Z') || s[i] == '_') {
            /* Skip scientific exponent 'e' immediately following a digit (e.g. 1.38e-23) */
            if ((s[i] == 'e' || s[i] == 'E') && i > 0 && s[i - 1] >= '0' && s[i - 1] <= '9') {
                i++;
                continue;
            }
            size_t start = i;
            while (i < len && ((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= 'A' && s[i] <= 'Z') ||
                               (s[i] >= '0' && s[i] <= '9') || s[i] == '_')) {
                i++;
            }
            char tok[32];
            size_t tlen = i - start;
            assert(tlen < sizeof(tok));
            memcpy(tok, s + start, tlen);
            tok[tlen] = '\0';

            if (isKnownMathIdent(tok)) continue;
            bool matched = false;
            for (int k = 1; k < e->param_count; k++) {
                if (strcmp(e->params[k].sym, tok) == 0) {
                    matched = true;
                    break;
                }
            }
            if (!matched) {
                fprintf(stderr, "Unbound identifier '%s' in formula '%s' (%s)\n",
                        tok, e->name_en, e->expr);
            }
            assert(matched);
        } else {
            i++;
        }
    }
}

static void testDatabaseIntegrity() {
    int total = calcEeTotalCount();
    assert(total >= 180);
    assert(total <= 256);

    int per_cat[EE_CAT_COUNT] = {};
    int plot_count = 0;
    for (int i = 0; i < total; i++) {
        const EeFormulaEntry *e = calcEeGet(i);
        assert(e != NULL);
        assert(e->cat > EE_CAT_ALL && e->cat < EE_CAT_COUNT);
        per_cat[e->cat]++;
        assert(e->name_en != NULL && e->name_en[0] != '\0');
        assert(e->name_zh != NULL && e->name_zh[0] != '\0');
        assert(isValidUtf8AsciiOrCjk(e->name_zh));
        assert(e->keywords != NULL && e->keywords[0] != '\0');
        assert(e->pretty != NULL && e->pretty[0] != '\0');
        assert(e->expr != NULL && e->expr[0] != '\0');
        assert(e->param_count <= EE_MAX_PARAMS);
        for (int k = 0; k < e->param_count; k++) {
            assert(e->params[k].sym != NULL && e->params[k].sym[0] != '\0');
            assert(e->params[k].unit != NULL);
            assert(e->params[k].def_val != NULL);
        }

        if (e->kind == EE_KIND_EQ) {
            assert(e->param_count >= 2);
            assertEqIdentifiersBound(e);
            /* Verify default forward solve expression builds without overflow */
            const char *ptrs[EE_MAX_PARAMS];
            for (int k = 0; k < EE_MAX_PARAMS; k++) {
                ptrs[k] = (k < e->param_count) ? e->params[k].def_val : "";
            }
            char expr[192], err[48];
            int target = -1;
            bool ok = calcEeBuildSolveExpr(e, ptrs, 0, expr, sizeof(expr), &target, err, sizeof(err));
            if (!ok) {
                fprintf(stderr, "Default solve build failed for '%s': %s\n", e->name_en, err);
            }
            assert(ok);
            assert(target == 0);
            for (int k = 1; k < e->param_count; k++) {
                for (int m = 0; m < EE_MAX_PARAMS; m++) {
                    if (m == k) ptrs[m] = "";
                    else if (m == 0) ptrs[m] = (e->params[0].def_val[0] != '\0') ? e->params[0].def_val : "1";
                    else if (m < e->param_count) ptrs[m] = e->params[m].def_val;
                    else ptrs[m] = "";
                }
                target = -1;
                ok = calcEeBuildSolveExpr(e, ptrs, 0, expr, sizeof(expr), &target, err, sizeof(err));
                if (!ok) {
                    fprintf(stderr, "Default reverse solve build failed for '%s' (%s): %s\n",
                            e->name_en, e->params[k].sym, err);
                }
                assert(ok);
                assert(target == k);
            }
        } else if (e->kind == EE_KIND_TMPL) {
            char expr[192], err[48];
            int target = 0;
            bool ok = calcEeBuildSolveExpr(e, NULL, 0, expr, sizeof(expr), &target, err, sizeof(err));
            if (!ok) {
                fprintf(stderr, "Default tmpl build failed for '%s': %s\n", e->name_en, err);
            }
            assert(ok);
            assert(target == -1);
        }

        if (e->plot_f1 != NULL) {
            plot_count++;
            char f1[192], f2[192], err[48];
            double x0 = 0.0, x1 = 0.0;
            bool ok = calcEeBuildPlotExprs(e, NULL, f1, sizeof(f1), f2, sizeof(f2), &x0, &x1, err, sizeof(err));
            if (!ok) {
                fprintf(stderr, "Default plot build failed for '%s': %s\n", e->name_en, err);
            }
            assert(ok);
            assert(x1 > x0);
        }
    }
    assert(plot_count >= 8);
    for (int c = EE_CAT_CKT; c < EE_CAT_COUNT; c++) {
        assert(per_cat[c] >= 20);
        assert(isValidUtf8AsciiOrCjk(calcEeCatName((uint8_t)c, true)));
    }
    assert(isValidUtf8AsciiOrCjk(calcEeUiStr(EE_STR_NO_MATCH, true)));
    assert(isValidUtf8AsciiOrCjk(calcEeUiStr(EE_STR_ONE_BLANK, true)));
    assert(isValidUtf8AsciiOrCjk(calcEeUiStr(EE_STR_SOLVING, true)));
}

static void testFilterAndSearch() {
    uint16_t matches[256];
    int all_n = calcEeFilter(EE_CAT_ALL, "", matches, 256);
    assert(all_n == calcEeTotalCount());

    int ckt_n = calcEeFilter(EE_CAT_CKT, "", matches, 256);
    assert(ckt_n >= 24);

    int rf_n = calcEeFilter(EE_CAT_RF, "", matches, 256);
    assert(rf_n >= 30);

    int bode_n = calcEeFilter(EE_CAT_ALL, "bode", matches, 256);
    assert(bode_n >= 2);

    int buck_n = calcEeFilter(EE_CAT_ALL, "buck", matches, 256);
    assert(buck_n >= 3);
    assert(strstr(calcEeGet(matches[0])->name_en, "Buck") != NULL);

    int z_n = calcEeFilter(EE_CAT_DSP, "ztrans", matches, 256);
    assert(z_n >= 2);

    int f555_n = calcEeFilter(EE_CAT_TOOL, "555", matches, 256);
    assert(f555_n == 3);
}

static void testPreprocessInput() {
    char out[96];

    assert(calcEePreprocessInput("10k", out, sizeof(out)));
    assert(strcmp(out, "(10e3)") == 0);

    assert(calcEePreprocessInput("4.7u", out, sizeof(out)));
    assert(strcmp(out, "(4.7e-6)") == 0);

    assert(calcEePreprocessInput("100n", out, sizeof(out)));
    assert(strcmp(out, "(100e-9)") == 0);

    assert(calcEePreprocessInput("22p", out, sizeof(out)));
    assert(strcmp(out, "(22e-12)") == 0);

    assert(calcEePreprocessInput("50m", out, sizeof(out)));
    assert(strcmp(out, "(50e-3)") == 0);

    assert(calcEePreprocessInput("2.4G", out, sizeof(out)));
    assert(strcmp(out, "(2.4e9)") == 0);

    assert(calcEePreprocessInput("10M", out, sizeof(out)));
    assert(strcmp(out, "(10e6)") == 0);

    assert(calcEePreprocessInput("1.5T", out, sizeof(out)));
    assert(strcmp(out, "(1.5e12)") == 0);

    assert(calcEePreprocessInput("100f", out, sizeof(out)));
    assert(strcmp(out, "(100e-15)") == 0);

    /* Complex EE 'j' forms */
    assert(calcEePreprocessInput("75+25j", out, sizeof(out)));
    assert(strcmp(out, "75+(25*i)") == 0);

    assert(calcEePreprocessInput("50+j*20", out, sizeof(out)));
    assert(strcmp(out, "50+i*20") == 0);

    /* Never corrupt scientific notation or identifiers containing j/k/m */
    assert(calcEePreprocessInput("1.5e-6", out, sizeof(out)));
    assert(strcmp(out, "1.5e-6") == 0);

    assert(calcEePreprocessInput("Tj+Rja+kB", out, sizeof(out)));
    assert(strcmp(out, "Tj+Rja+kB") == 0);

    /* Mixed expression */
    assert(calcEePreprocessInput("1/(2*pi*10k*10n)", out, sizeof(out)));
    assert(strcmp(out, "1/(2*pi*(10e3)*(10e-9))") == 0);

    /* Blank fails */
    assert(!calcEePreprocessInput("   ", out, sizeof(out)));
}

static const EeFormulaEntry *findByName(const char *name_en) {
    for (int i = 0; i < calcEeTotalCount(); i++) {
        const EeFormulaEntry *e = calcEeGet(i);
        if (strcmp(e->name_en, name_en) == 0) return e;
    }
    return NULL;
}

static void testSolveBuilder() {
    const EeFormulaEntry *rc = findByName("RC 1st Low-Pass");
    assert(rc != NULL);

    char expr[192];
    char err[48];
    int target = -1;

    /* Forward solve: fc blank */
    const char *fwd[5] = { "", "10k", "10n", "", "" };
    assert(calcEeBuildSolveExpr(rc, fwd, 0, expr, sizeof(expr), &target, err, sizeof(err)));
    assert(target == 0);
    assert(strcmp(expr, "approx(1/(2*pi*((10e3))*((10e-9))))") == 0);

    /* Reverse solve: R blank */
    const char *rev[5] = { "1k", "", "10n", "", "" };
    assert(calcEeBuildSolveExpr(rc, rev, 0, expr, sizeof(expr), &target, err, sizeof(err)));
    assert(target == 1);
    assert(strcmp(expr, "approx(solve(evalf(((1e3))=(1/(2*pi*eevar*((10e-9))))),eevar))") == 0);

    /* All filled: re-solve focused field (C = index 2) */
    const char *all[5] = { "1k", "10k", "10n", "", "" };
    assert(calcEeBuildSolveExpr(rc, all, 2, expr, sizeof(expr), &target, err, sizeof(err)));
    assert(target == 2);
    assert(strcmp(expr, "approx(solve(evalf(((1e3))=(1/(2*pi*((10e3))*eevar))),eevar))") == 0);

    /* LC Resonance Freq reverse solve for L and C */
    const EeFormulaEntry *lc = findByName("LC Resonance Freq");
    assert(lc != NULL);
    const char *lc_l[5] = { "15.92M", "", "100p", "", "" };
    assert(calcEeBuildSolveExpr(lc, lc_l, 0, expr, sizeof(expr), &target, err, sizeof(err)));
    assert(target == 1);
    assert(strcmp(expr, "approx(solve(evalf(((15.92e6))=(1/(2*pi*sqrt(eevar*((100e-12)))))),eevar))") == 0);
    const char *lc_c[5] = { "15.92M", "1u", "", "", "" };
    assert(calcEeBuildSolveExpr(lc, lc_c, 0, expr, sizeof(expr), &target, err, sizeof(err)));
    assert(target == 2);
    assert(strcmp(expr, "approx(solve(evalf(((15.92e6))=(1/(2*pi*sqrt(((1e-6))*eevar)))),eevar))") == 0);

    /* Reserved Giac keyword parameter 'If' mapped to eevar */
    const EeFormulaEntry *led = findByName("LED Series Resistor");
    assert(led != NULL);
    const char *led_if[5] = { "300", "5", "2.0", "", "" };
    assert(calcEeBuildSolveExpr(led, led_if, 0, expr, sizeof(expr), &target, err, sizeof(err)));
    assert(target == 3);
    assert(strstr(expr, "eevar") != NULL && strstr(expr, ",If)") == NULL);

    /* Two blanks rejected (EN + ZH) */
    const char *two_blank[5] = { "", "", "10n", "", "" };
    assert(!calcEeBuildSolveExpr(rc, two_blank, 0, expr, sizeof(expr), &target, err, sizeof(err)));
    assert(strstr(err, "1 blank") != NULL);
    assert(!calcEeBuildSolveExpr(rc, two_blank, 0, expr, sizeof(expr), &target, err, sizeof(err), true));
    assert(isValidUtf8AsciiOrCjk(err) && static_cast<unsigned char>(err[0]) >= 0x80U);

    /* CAS template */
    const EeFormulaEntry *lap = findByName("Laplace Transform");
    assert(lap != NULL);
    const char *lap_vals[5] = { "cos(w*t)", "", "", "", "" };
    assert(calcEeBuildSolveExpr(lap, lap_vals, 0, expr, sizeof(expr), &target, err, sizeof(err)));
    assert(target == -1);
    assert(strcmp(expr, "laplace(cos(w*t),t,s)") == 0);

    /* Complex Reflection Coeff with 'j' */
    const EeFormulaEntry *gamma = findByName("Reflection Coeff");
    assert(gamma != NULL);
    const char *g_vals[5] = { "", "75+25j", "50", "", "" };
    assert(calcEeBuildSolveExpr(gamma, g_vals, 0, expr, sizeof(expr), &target, err, sizeof(err)));
    assert(target == 0);
    assert(strcmp(expr, "approx(((75+(25*i))-(50))/((75+(25*i))+(50)))") == 0);

    /* Complex reverse solve selects csolve */
    const char *g_rev[5] = { "0.2+0.2j", "", "50", "", "" };
    assert(calcEeBuildSolveExpr(gamma, g_rev, 0, expr, sizeof(expr), &target, err, sizeof(err)));
    assert(target == 1);
    assert(strcmp(expr, "approx(csolve(evalf((0.2+(0.2*i))=((eevar-(50))/(eevar+(50)))),eevar))") == 0);
}

static void testFormattingAndE24() {
    double e24 = 0.0, err_pct = 0.0;
    assert(calcEeNearestE24(1591.55, &e24, &err_pct));
    assert(fabs(e24 - 1600.0) < 1e-6);
    assert(fabs(err_pct - 0.531) < 0.05);

    /* Wrap across decade boundary (9.8k -> 10k) */
    assert(calcEeNearestE24(9800.0, &e24, &err_pct));
    assert(fabs(e24 - 10000.0) < 1e-6);

    const EeFormulaEntry *rc = findByName("RC 1st Low-Pass");
    char banner[96], refill[36];

    /* Positive root extraction + E24 hint for R (index 1, Ohm) */
    calcEeFormatResult(rc, 1, "[-1591.5494,1591.5494]", banner, sizeof(banner), refill, sizeof(refill));
    assert(strstr(banner, "R=1.592kOhm") != NULL);
    assert(strstr(banner, "E24:1.6k") != NULL);
    assert(strcmp(refill, "1.5915k") == 0);

    /* Textbook SI typography for Hz (index 0) */
    calcEeFormatResult(rc, 0, "1591.5494", banner, sizeof(banner), refill, sizeof(refill));
    assert(strcmp(banner, "fc = 1.592 kHz") == 0);

    /* No solution (EN + ZH + [undef]) */
    calcEeFormatResult(rc, 1, "[]", banner, sizeof(banner), refill, sizeof(refill));
    assert(strcmp(banner, "No real solution") == 0);
    assert(refill[0] == '\0');
    calcEeFormatResult(rc, 1, "[undef]", banner, sizeof(banner), refill, sizeof(refill));
    assert(strcmp(banner, "No real solution") == 0);
    assert(refill[0] == '\0');
    calcEeFormatResult(rc, 1, "[]", banner, sizeof(banner), refill, sizeof(refill), true);
    assert(isValidUtf8AsciiOrCjk(banner) && static_cast<unsigned char>(banner[0]) >= 0x80U);

    /* Complex output preserved */
    const EeFormulaEntry *gamma = findByName("Reflection Coeff");
    calcEeFormatResult(gamma, 0, "0.2+0.2*i", banner, sizeof(banner), refill, sizeof(refill));
    assert(strcmp(banner, "G = 0.2+0.2*i") == 0);
}

static void testPlotBuilder() {
    const EeFormulaEntry *rc = findByName("RC 1st Low-Pass");
    assert(rc != NULL);
    const char *vals[5] = { "", "10k", "10n", "", "" };
    char f1[192], f2[192], err[48];
    double xmin = 0.0, xmax = 0.0;
    assert(calcEeBuildPlotExprs(rc, vals, f1, sizeof(f1), f2, sizeof(f2),
                                &xmin, &xmax, err, sizeof(err)));
    assert(strstr(f1, "20*log10") != NULL);
    assert(strstr(f2, "-atan") != NULL);
    /* fc = 1/(2*pi*10k*10n) ~= 1591.55 Hz -> xmin ~= 79.6, xmax ~= 7957.7 */
    assert(xmin > 70.0 && xmin < 90.0);
    assert(xmax > 7800.0 && xmax < 8100.0);

    const EeFormulaEntry *ctrl = findByName("2nd-Order Damped wd");
    assert(ctrl != NULL);
    const char *cvals[5] = { "", "10", "0.3", "", "" };
    assert(calcEeBuildPlotExprs(ctrl, cvals, f1, sizeof(f1), f2, sizeof(f2),
                                &xmin, &xmax, err, sizeof(err)));
    assert(strstr(f1, "sin(") != NULL);
    assert(f2[0] == '\0');
    assert(fabs(xmin - 0.0) < 1e-9);
    assert(fabs(xmax - 2.0) < 1e-6);
}

int main() {
    testDatabaseIntegrity();
    testFilterAndSearch();
    testPreprocessInput();
    testSolveBuilder();
    testFormattingAndE24();
    testPlotBuilder();
    printf("test_calc_ee OK (%d formulas)\n", calcEeTotalCount());
    return 0;
}
