#include "CalcEE.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const kCatEn[EE_CAT_COUNT] = {
    "All", "Ckt", "Sig", "Ana", "RF", "Ctrl", "DSP", "Tool"
};

static const char *const kCatZh[EE_CAT_COUNT] = {
    "全部", "电路", "信号", "模电", "高频", "自控", "DSP", "电源"
};

#include "CalcEEDb.inl"

static const int kEeCount = (int)(sizeof(kEeFormulas) / sizeof(kEeFormulas[0]));

const char *calcEeCatName(uint8_t cat, bool chinese) {
    if (cat >= EE_CAT_COUNT) cat = EE_CAT_ALL;
    return chinese ? kCatZh[cat] : kCatEn[cat];
}

const char *calcEeUiStr(EeUiStrId id, bool chinese) {
    switch (id) {
    case EE_STR_NO_MATCH:  return chinese ? "未找到匹配公式" : "No matching formulas";
    case EE_STR_ONE_BLANK: return chinese ? "留空1项反解" : "1 blank=solve";
    case EE_STR_SOLVING:   return chinese ? "正在求解... ON取消" : "Solving... ON:Cancel";
    default:               return "";
    }
}

int calcEeTotalCount(void) {
    return kEeCount;
}

const EeFormulaEntry *calcEeGet(int index) {
    if (index < 0 || index >= kEeCount) return NULL;
    return &kEeFormulas[index];
}

static bool ciStartsWith(const char *s, const char *q) {
    if (s == NULL || q == NULL) return false;
    while (*q != '\0') {
        if (*s == '\0') return false;
        if (tolower((unsigned char)*s) != tolower((unsigned char)*q)) return false;
        s++;
        q++;
    }
    return true;
}

static bool ciContains(const char *s, const char *q) {
    if (q == NULL || *q == '\0') return true;
    if (s == NULL) return false;
    for (; *s != '\0'; s++) {
        if (ciStartsWith(s, q)) return true;
    }
    return false;
}

int calcEeFilter(uint8_t cat, const char *query, uint16_t *out_indices, int max_out) {
    if (out_indices == NULL || max_out <= 0) return 0;
    const char *q = (query != NULL) ? query : "";
    int count = 0;

    /* Pass 1: prefix matches on English name or keywords */
    for (int i = 0; i < kEeCount && count < max_out; i++) {
        if (cat != EE_CAT_ALL && kEeFormulas[i].cat != cat) continue;
        if (q[0] == '\0' || ciStartsWith(kEeFormulas[i].name_en, q) ||
            ciStartsWith(kEeFormulas[i].keywords, q)) {
            out_indices[count++] = (uint16_t)i;
        }
    }
    if (q[0] == '\0') return count;

    /* Pass 2: substring matches across English name, keywords, and pretty formula */
    for (int i = 0; i < kEeCount && count < max_out; i++) {
        if (cat != EE_CAT_ALL && kEeFormulas[i].cat != cat) continue;
        if (ciStartsWith(kEeFormulas[i].name_en, q) || ciStartsWith(kEeFormulas[i].keywords, q)) {
            continue;
        }
        if (ciContains(kEeFormulas[i].name_en, q) ||
            ciContains(kEeFormulas[i].keywords, q) ||
            ciContains(kEeFormulas[i].pretty, q)) {
            out_indices[count++] = (uint16_t)i;
        }
    }
    return count;
}

// Engineering SI Suffix & Imaginary 'j' Input Preprocessor

static bool isIdentChar(char c) {
    return isalnum((unsigned char)c) || c == '_';
}

static bool isIdentStart(char c) {
    return isalpha((unsigned char)c) || c == '_';
}

static const char *siSuffixExp(char c) {
    switch (c) {
    case 'T': return "e12";
    case 'G': return "e9";
    case 'M': return "e6";
    case 'k': case 'K': return "e3";
    case 'm': return "e-3";
    case 'u': return "e-6";
    case 'n': return "e-9";
    case 'p': return "e-12";
    case 'f': return "e-15";
    default:  return NULL;
    }
}

static bool appendStr(char *out, size_t cap, size_t *pos, const char *s) {
    size_t len = strlen(s);
    if (*pos + len >= cap) return false;
    memcpy(out + *pos, s, len);
    *pos += len;
    out[*pos] = '\0';
    return true;
}

static bool appendChar(char *out, size_t cap, size_t *pos, char c) {
    if (*pos + 1U >= cap) return false;
    out[*pos] = c;
    (*pos)++;
    out[*pos] = '\0';
    return true;
}

bool calcEePreprocessInput(const char *raw, char *out, size_t cap) {
    if (out == NULL || cap < 2U) return false;
    out[0] = '\0';
    if (raw == NULL) return false;

    const char *s = raw;
    while (*s == ' ' || *s == '\t') s++;
    size_t slen = strlen(s);
    while (slen > 0U && (s[slen - 1U] == ' ' || s[slen - 1U] == '\t')) slen--;
    if (slen == 0U) return false;

    size_t pos = 0;
    size_t i = 0;
    while (i < slen) {
        char c = s[i];

        if ((isdigit((unsigned char)c) || (c == '.' && i + 1U < slen && isdigit((unsigned char)s[i + 1U]))) &&
            (i == 0U || !isIdentChar(s[i - 1U]))) {
            size_t start = i;
            bool has_dot = false;
            bool has_exp = false;
            while (i < slen) {
                char nc = s[i];
                if (isdigit((unsigned char)nc)) {
                    i++;
                } else if (nc == '.' && !has_dot && !has_exp) {
                    has_dot = true;
                    i++;
                } else if ((nc == 'e' || nc == 'E') && !has_exp) {
                    size_t j = i + 1U;
                    if (j < slen && (s[j] == '+' || s[j] == '-')) j++;
                    if (j < slen && isdigit((unsigned char)s[j])) {
                        has_exp = true;
                        i = j;
                    } else {
                        break;
                    }
                } else {
                    break;
                }
            }
            size_t num_len = i - start;
            char tail = (i < slen) ? s[i] : '\0';
            bool tail_isolated = (i + 1U >= slen) || !isIdentChar(s[i + 1U]);

            const char *exp_str = (!has_exp && tail_isolated) ? siSuffixExp(tail) : NULL;
            if (exp_str != NULL) {
                if (!appendChar(out, cap, &pos, '(')) return false;
                for (size_t k = 0; k < num_len; k++) {
                    if (!appendChar(out, cap, &pos, s[start + k])) return false;
                }
                if (!appendStr(out, cap, &pos, exp_str)) return false;
                if (!appendChar(out, cap, &pos, ')')) return false;
                i++;
                continue;
            }
            if ((tail == 'j' || tail == 'J') && tail_isolated) {
                if (!appendChar(out, cap, &pos, '(')) return false;
                for (size_t k = 0; k < num_len; k++) {
                    if (!appendChar(out, cap, &pos, s[start + k])) return false;
                }
                if (!appendStr(out, cap, &pos, "*i)")) return false;
                i++;
                continue;
            }
            for (size_t k = 0; k < num_len; k++) {
                if (!appendChar(out, cap, &pos, s[start + k])) return false;
            }
            continue;
        }

        if (c == 'j' && (i == 0U || !isIdentChar(s[i - 1U])) &&
            (i + 1U >= slen || !isIdentChar(s[i + 1U]))) {
            if (!appendChar(out, cap, &pos, 'i')) return false;
            i++;
            continue;
        }

        if (!appendChar(out, cap, &pos, c)) return false;
        i++;
    }
    return pos > 0U;
}

// Expression Substitution Helpers

static bool isBlankStr(const char *s) {
    if (s == NULL) return true;
    while (*s == ' ' || *s == '\t') s++;
    return *s == '\0';
}

static bool hasIsolatedImagI(const char *s) {
    if (s == NULL) return false;
    size_t len = strlen(s);
    for (size_t i = 0; i < len; i++) {
        if (s[i] == 'i' &&
            (i == 0U || !isIdentChar(s[i - 1U])) &&
            (i + 1U >= len || !isIdentChar(s[i + 1U]))) {
            return true;
        }
    }
    return false;
}

static bool substEqSymbols(const char *rhs,
                           const EeFormulaEntry *entry,
                           const char vals[EE_MAX_PARAMS][48],
                           int skip_idx,
                           const char *target_placeholder,
                           char *out, size_t cap) {
    size_t pos = 0;
    out[0] = '\0';
    size_t i = 0;
    size_t rlen = strlen(rhs);

    while (i < rlen) {
        if (isIdentStart(rhs[i])) {
            if ((rhs[i] == 'e' || rhs[i] == 'E') && i > 0U && isdigit((unsigned char)rhs[i - 1U])) {
                if (!appendChar(out, cap, &pos, rhs[i])) return false;
                i++;
                continue;
            }
            size_t start = i;
            while (i < rlen && isIdentChar(rhs[i])) i++;
            size_t tok_len = i - start;

            int matched = -1;
            for (int k = 0; k < entry->param_count; k++) {
                const char *sym = entry->params[k].sym;
                if (sym != NULL && strlen(sym) == tok_len &&
                    memcmp(rhs + start, sym, tok_len) == 0) {
                    matched = k;
                    break;
                }
            }
            if (matched == skip_idx && target_placeholder != NULL) {
                if (!appendStr(out, cap, &pos, target_placeholder)) return false;
            } else if (matched >= 0 && matched != skip_idx) {
                if (!appendChar(out, cap, &pos, '(')) return false;
                if (!appendStr(out, cap, &pos, vals[matched])) return false;
                if (!appendChar(out, cap, &pos, ')')) return false;
            } else {
                for (size_t m = 0; m < tok_len; m++) {
                    if (!appendChar(out, cap, &pos, rhs[start + m])) return false;
                }
            }
        } else {
            if (!appendChar(out, cap, &pos, rhs[i])) return false;
            i++;
        }
    }
    return true;
}

static bool substDollarSlots(const char *tmpl,
                             const char vals[EE_MAX_PARAMS][48],
                             int param_count,
                             char *out, size_t cap) {
    if (tmpl == NULL || out == NULL || cap < 2U) return false;
    size_t pos = 0;
    out[0] = '\0';
    for (size_t i = 0; tmpl[i] != '\0'; i++) {
        if (tmpl[i] == '$' && tmpl[i + 1] >= '0' && tmpl[i + 1] <= '4') {
            int idx = tmpl[i + 1] - '0';
            i++;
            if (idx < param_count && vals[idx][0] != '\0') {
                if (!appendStr(out, cap, &pos, vals[idx])) return false;
            } else {
                return false;
            }
        } else {
            if (!appendChar(out, cap, &pos, tmpl[i])) return false;
        }
    }
    return pos > 0U;
}

static void setErr(char *err_out, size_t err_cap, const char *msg) {
    if (err_out == NULL || err_cap == 0U) return;
    snprintf(err_out, err_cap, "%s", msg);
}

bool calcEeBuildSolveExpr(const EeFormulaEntry *entry,
                          const char *const *field_vals,
                          int focus_idx,
                          char *expr_out, size_t expr_cap,
                          int *out_target_idx,
                          char *err_out, size_t err_cap,
                          bool chinese) {
    if (entry == NULL || expr_out == NULL || expr_cap < 8U) return false;
    expr_out[0] = '\0';
    if (err_out != NULL && err_cap > 0U) err_out[0] = '\0';
    if (out_target_idx != NULL) *out_target_idx = -1;

    if (entry->kind == EE_KIND_CONST) {
        snprintf(expr_out, expr_cap, "%s", entry->expr);
        return true;
    }

    char vals[EE_MAX_PARAMS][48];
    memset(vals, 0, sizeof(vals));

    if (entry->kind == EE_KIND_TMPL) {
        for (int k = 0; k < entry->param_count && k < EE_MAX_PARAMS; k++) {
            const char *raw = (field_vals != NULL && !isBlankStr(field_vals[k]))
                                  ? field_vals[k]
                                  : entry->params[k].def_val;
            if (isBlankStr(raw)) {
                setErr(err_out, err_cap, chinese ? "请填满全部参数" : "Fill all slots");
                return false;
            }
            if (!calcEePreprocessInput(raw, vals[k], sizeof(vals[k]))) {
                setErr(err_out, err_cap, chinese ? "输入过长" : "Input too long");
                return false;
            }
        }
        if (!substDollarSlots(entry->expr, vals, entry->param_count, expr_out, expr_cap)) {
            setErr(err_out, err_cap, chinese ? "表达式过长" : "Expr too long");
            return false;
        }
        return true;
    }

    int blank_count = 0;
    int first_blank = -1;
    for (int k = 0; k < entry->param_count && k < EE_MAX_PARAMS; k++) {
        if (field_vals == NULL || isBlankStr(field_vals[k])) {
            blank_count++;
            if (first_blank < 0) first_blank = k;
        }
    }

    if (blank_count > 1) {
        setErr(err_out, err_cap, chinese ? "仅留1个待求空栏" : "Leave only 1 blank");
        return false;
    }

    int target = (blank_count == 1)
                     ? first_blank
                     : ((focus_idx >= 0 && focus_idx < entry->param_count) ? focus_idx : 0);

    for (int k = 0; k < entry->param_count && k < EE_MAX_PARAMS; k++) {
        if (k == target) continue;
        if (!calcEePreprocessInput(field_vals[k], vals[k], sizeof(vals[k]))) {
            setErr(err_out, err_cap, chinese ? "参数格式无效" : "Bad parameter");
            return false;
        }
    }

    if (out_target_idx != NULL) *out_target_idx = target;

    char rhs_sub[224];
    if (!substEqSymbols(entry->expr, entry, vals, target, (target == 0) ? NULL : "eevar",
                        rhs_sub, sizeof(rhs_sub))) {
        setErr(err_out, err_cap, chinese ? "表达式过长" : "Expr too long");
        return false;
    }

    if (target == 0) {
        int n = snprintf(expr_out, expr_cap, "approx(%s)", rhs_sub);
        if (n < 0 || (size_t)n >= expr_cap) {
            setErr(err_out, err_cap, chinese ? "表达式过长" : "Expr too long");
            return false;
        }
        return true;
    }

    const char *solver = (hasIsolatedImagI(vals[0]) || hasIsolatedImagI(rhs_sub)) ? "csolve" : "solve";
    int n = snprintf(expr_out, expr_cap, "approx(%s(evalf((%s)=(%s)),eevar))",
                     solver, vals[0], rhs_sub);
    if (n < 0 || (size_t)n >= expr_cap) {
        setErr(err_out, err_cap, chinese ? "表达式过长" : "Expr too long");
        return false;
    }
    return true;
}

// Engineering SI Output Formatter & E24 Standard Value Hint

static const double kE24Mantissas[24] = {
    1.0, 1.1, 1.2, 1.3, 1.5, 1.6, 1.8, 2.0,
    2.2, 2.4, 2.7, 3.0, 3.3, 3.6, 3.9, 4.3,
    4.7, 5.1, 5.6, 6.2, 6.8, 7.5, 8.2, 9.1
};

bool calcEeNearestE24(double val, double *e24_val_out, double *err_pct_out) {
    if (!isfinite(val) || val <= 0.0) return false;
    double exp10 = floor(log10(val));
    double scale = pow(10.0, exp10);

    double best_val = kE24Mantissas[0] * scale;
    double best_rel = fabs(best_val - val) / val;

    for (int i = 0; i < 24; i++) {
        double cand = kE24Mantissas[i] * scale;
        double rel = fabs(cand - val) / val;
        if (rel < best_rel) {
            best_rel = rel;
            best_val = cand;
        }
    }
    double next_dec = 10.0 * scale;
    if (fabs(next_dec - val) / val < best_rel) {
        best_val = next_dec;
    }

    if (e24_val_out != NULL) *e24_val_out = best_val;
    if (err_pct_out != NULL) *err_pct_out = ((best_val - val) / val) * 100.0;
    return true;
}

static void formatEngCore(double val, bool space_before_pfx, int sig_digits, char *out, size_t cap) {
    if (!isfinite(val)) {
        snprintf(out, cap, "undef");
        return;
    }
    if (val == 0.0) {
        snprintf(out, cap, "0");
        return;
    }

    static const int kExps[] = { -15, -12, -9, -6, -3, 0, 3, 6, 9, 12 };
    static const char *const kPfx[] = { "f", "p", "n", "u", "m", "", "k", "M", "G", "T" };
    const int n_pfx = (int)(sizeof(kExps) / sizeof(kExps[0]));

    double av = fabs(val);
    int e3 = (int)floor(log10(av) / 3.0) * 3;
    if (e3 < -15 || e3 > 12) {
        snprintf(out, cap, "%.4g", val);
        return;
    }

    int idx = (e3 + 15) / 3;
    if (idx < 0) idx = 0;
    if (idx >= n_pfx) idx = n_pfx - 1;
    double scaled = val / pow(10.0, (double)kExps[idx]);
    if (fabs(scaled) >= 999.95 && idx + 1 < n_pfx) {
        idx++;
        scaled = val / pow(10.0, (double)kExps[idx]);
    }

    char numbuf[32];
    snprintf(numbuf, sizeof(numbuf), "%.*g", sig_digits, scaled);
    if (kPfx[idx][0] != '\0') {
        snprintf(out, cap, "%s%s%s", numbuf, space_before_pfx ? " " : "", kPfx[idx]);
    } else {
        snprintf(out, cap, "%s", numbuf);
    }
}

void calcEeFormatEngScalar(double val, char *out, size_t cap) {
    formatEngCore(val, true, 4, out, cap);
}

static bool parseRealToken(const char *tok, double *out_val) {
    if (tok == NULL) return false;
    while (*tok == ' ' || *tok == '\t') tok++;
    if (*tok == '\0') return false;
    char *end = NULL;
    double v = strtod(tok, &end);
    if (end == tok || !isfinite(v)) return false;
    while (*end == ' ' || *end == '\t') end++;
    if (*end != '\0') return false;
    *out_val = v;
    return true;
}

static bool extractGiacScalar(const char *raw, bool prefer_positive, double *out_val) {
    if (raw == NULL || raw[0] == '\0') return false;
    const char *s = raw;
    while (*s == ' ' || *s == '\t') s++;
    if (strncmp(s, "list[", 5) == 0) s += 4;

    if (parseRealToken(s, out_val)) return true;

    if (*s != '[') return false;
    const char *end = strrchr(s, ']');
    if (end == NULL || end <= s + 1) return false;

    bool found_any = false;
    double best = 0.0;
    const char *p = s + 1;
    while (p < end) {
        const char *comma = p;
        int depth = 0;
        while (comma < end) {
            if (*comma == '(' || *comma == '[') depth++;
            else if (*comma == ')' || *comma == ']') depth--;
            else if (*comma == ',' && depth == 0) break;
            comma++;
        }
        size_t tlen = (size_t)(comma - p);
        if (tlen > 0U && tlen < 48U) {
            char tok[48];
            memcpy(tok, p, tlen);
            tok[tlen] = '\0';
            double v = 0.0;
            if (parseRealToken(tok, &v)) {
                if (!found_any) {
                    best = v;
                    found_any = true;
                } else if (prefer_positive && best <= 0.0 && v > 0.0) {
                    best = v;
                }
            }
        }
        p = (comma < end) ? (comma + 1) : end;
    }
    if (!found_any) return false;
    *out_val = best;
    return true;
}

static bool unitSupportsE24(const char *unit) {
    if (unit == NULL) return false;
    return strcmp(unit, "Ohm") == 0 || strcmp(unit, "F") == 0 || strcmp(unit, "H") == 0;
}

void calcEeFormatResult(const EeFormulaEntry *entry,
                        int target_idx,
                        const char *raw_giac_output,
                        char *banner_out, size_t banner_cap,
                        char *refill_out, size_t refill_cap,
                        bool chinese) {
    if (banner_out != NULL && banner_cap > 0U) banner_out[0] = '\0';
    if (refill_out != NULL && refill_cap > 0U) refill_out[0] = '\0';
    if (entry == NULL || raw_giac_output == NULL) return;

    const bool has_target = (target_idx >= 0 && target_idx < entry->param_count);
    const char *sym = has_target ? entry->params[target_idx].sym : NULL;
    const char *unit = has_target ? entry->params[target_idx].unit : "";
    const bool prefer_pos = (entry->flags & EE_FLAG_POSITIVE_SOL) != 0U;

    if (strcmp(raw_giac_output, "[]") == 0 || strcmp(raw_giac_output, "list[]") == 0 ||
        strcmp(raw_giac_output, "[undef]") == 0 || strcmp(raw_giac_output, "list[undef]") == 0) {
        if (banner_out != NULL) {
            snprintf(banner_out, banner_cap, "%s", chinese ? "无实数解" : "No real solution");
        }
        return;
    }

    double scalar = 0.0;
    if (has_target && extractGiacScalar(raw_giac_output, prefer_pos, &scalar)) {
        if (refill_out != NULL && refill_cap > 0U) {
            formatEngCore(scalar, false, 5, refill_out, refill_cap);
        }

        char eng[32];
        formatEngCore(scalar, true, 4, eng, sizeof(eng));

        double e24 = 0.0, err_pct = 0.0;
        if ((entry->flags & EE_FLAG_E24_HINT) != 0U &&
            unitSupportsE24(unit) && scalar > 0.0 &&
            calcEeNearestE24(scalar, &e24, &err_pct)) {
            char eng_compact[32], e24_str[24];
            formatEngCore(scalar, false, 4, eng_compact, sizeof(eng_compact));
            formatEngCore(e24, false, 3, e24_str, sizeof(e24_str));
            if (banner_out != NULL) {
                snprintf(banner_out, banner_cap, "%s=%s%s (E24:%s %+.1f%%)",
                         sym, eng_compact, unit, e24_str, err_pct);
            }
            return;
        }

        if (banner_out != NULL) {
            if (unit[0] != '\0') {
                bool has_pfx = (strchr(eng, ' ') != NULL);
                snprintf(banner_out, banner_cap, "%s = %s%s%s",
                         sym, eng, has_pfx ? "" : " ", unit);
            } else {
                snprintf(banner_out, banner_cap, "%s = %s", sym, eng);
            }
        }
        return;
    }

    const char *clean = raw_giac_output;
    if (strncmp(clean, "list[", 5) == 0) clean += 4;
    if (banner_out != NULL) {
        if (has_target) {
            snprintf(banner_out, banner_cap, "%s = %s", sym, clean);
        } else {
            snprintf(banner_out, banner_cap, "= %s", clean);
        }
    }
    if (refill_out != NULL && refill_cap > 0U && has_target && clean[0] != '[') {
        snprintf(refill_out, refill_cap, "%s", clean);
    }
}

// Plot Expression Builder (Bode Mag/Phase, Step Response, Bandpass, Sa, Butter)

static bool parsePositiveNumeric(const char *pre_val, double *out_val) {
    double v = 0.0;
    if (parseRealToken(pre_val, &v) && v > 0.0) {
        *out_val = v;
        return true;
    }
    if (pre_val != NULL && pre_val[0] == '(') {
        size_t len = strlen(pre_val);
        if (len >= 3U && pre_val[len - 1U] == ')' && len < 46U) {
            char inner[48];
            memcpy(inner, pre_val + 1, len - 2U);
            inner[len - 2U] = '\0';
            if (parseRealToken(inner, &v) && v > 0.0) {
                *out_val = v;
                return true;
            }
        }
    }
    return false;
}

bool calcEeBuildPlotExprs(const EeFormulaEntry *entry,
                          const char *const *field_vals,
                          char *f1_out, size_t f1_cap,
                          char *f2_out, size_t f2_cap,
                          double *xmin_out, double *xmax_out,
                          char *err_out, size_t err_cap,
                          bool chinese) {
    if (f1_out != NULL && f1_cap > 0U) f1_out[0] = '\0';
    if (f2_out != NULL && f2_cap > 0U) f2_out[0] = '\0';
    if (err_out != NULL && err_cap > 0U) err_out[0] = '\0';

    if (entry == NULL || entry->plot_f1 == NULL) {
        setErr(err_out, err_cap, chinese ? "此公式不支持绘图" : "No plot for formula");
        return false;
    }

    char vals[EE_MAX_PARAMS][48];
    memset(vals, 0, sizeof(vals));
    for (int k = 0; k < entry->param_count && k < EE_MAX_PARAMS; k++) {
        const char *raw = (field_vals != NULL && !isBlankStr(field_vals[k]))
                              ? field_vals[k]
                              : entry->params[k].def_val;
        if (!isBlankStr(raw)) {
            if (!calcEePreprocessInput(raw, vals[k], sizeof(vals[k]))) {
                setErr(err_out, err_cap, chinese ? "参数格式无效" : "Bad parameter");
                return false;
            }
        }
    }

    if (!substDollarSlots(entry->plot_f1, vals, entry->param_count, f1_out, f1_cap)) {
        setErr(err_out, err_cap, chinese ? "请先填写右侧参数" : "Fill RHS params first");
        return false;
    }
    if (entry->plot_f2 != NULL && f2_out != NULL && f2_cap > 0U) {
        if (!substDollarSlots(entry->plot_f2, vals, entry->param_count, f2_out, f2_cap)) {
            f2_out[0] = '\0';
        }
    }

    double xmin = entry->plot_xmin;
    double xmax = entry->plot_xmax;

    if ((entry->flags & EE_FLAG_PLOT_BODE) != 0U) {
        double p1 = 0.0, p2 = 0.0, p3 = 0.0, p4 = 0.0;
        double fc = 0.0;
        if (entry->param_count == 3 &&
            parsePositiveNumeric(vals[1], &p1) && parsePositiveNumeric(vals[2], &p2)) {
            fc = 1.0 / (2.0 * 3.14159265358979323846 * p1 * p2);
        } else if (entry->param_count == 5 &&
                   parsePositiveNumeric(vals[1], &p1) && parsePositiveNumeric(vals[2], &p2) &&
                   parsePositiveNumeric(vals[3], &p3) && parsePositiveNumeric(vals[4], &p4)) {
            fc = 1.0 / (2.0 * 3.14159265358979323846 * sqrt(p1 * p2 * p3 * p4));
        }
        if (fc > 0.0 && isfinite(fc)) {
            xmin = fc * 0.05;
            xmax = fc * 5.0;
        }
    } else if ((entry->flags & EE_FLAG_PLOT_BAND) != 0U) {
        double f0 = 0.0, q = 0.0;
        if (parsePositiveNumeric(vals[1], &f0) && parsePositiveNumeric(vals[2], &q)) {
            double span = f0 / (q > 0.5 ? q : 0.5) * 3.0;
            xmin = (f0 - span > f0 * 0.1) ? (f0 - span) : (f0 * 0.1);
            xmax = f0 + span;
        }
    } else if ((entry->flags & EE_FLAG_PLOT_SINC) != 0U) {
        double tau = 0.0;
        if (parsePositiveNumeric(vals[2], &tau)) {
            xmin = 0.01 / tau;
            xmax = 4.0 / tau;
        }
    } else if ((entry->flags & EE_FLAG_PLOT_BUTTER) != 0U) {
        double fc = 0.0;
        if (parsePositiveNumeric(vals[2], &fc)) {
            xmin = fc * 0.05;
            xmax = fc * 3.0;
        }
    } else if ((entry->flags & EE_FLAG_PLOT_TIME) != 0U) {
        double a = 0.0, b = 0.0;
        if (entry->param_count == 5 &&
            parsePositiveNumeric(vals[2], &a) && parsePositiveNumeric(vals[3], &b)) {
            /* RC step (R*C) vs RL step (L/R) distinguished by param[3].sym */
            double tau = (strcmp(entry->params[3].sym, "L") == 0) ? (b / a) : (a * b);
            xmin = 0.0;
            xmax = 5.0 * tau;
        } else if (entry->param_count == 3 &&
                   parsePositiveNumeric(vals[1], &a) && parsePositiveNumeric(vals[2], &b) && b < 1.0) {
            xmin = 0.0;
            xmax = 6.0 / (a * b);
        }
    }

    if (!(xmax > xmin) || !isfinite(xmax - xmin)) {
        xmin = 0.0;
        xmax = 10.0;
    }
    if (xmin_out != NULL) *xmin_out = xmin;
    if (xmax_out != NULL) *xmax_out = xmax;
    return true;
}
