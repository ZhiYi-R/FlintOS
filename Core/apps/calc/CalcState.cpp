/**
 * @file Core/apps/calc/CalcState.cpp
 * @brief Hardware- and UI-independent calculator state machine implementation.
 */

#include "CalcState.hpp"
#include "CalcDms.hpp"

#include <ctype.h>
#include <float.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "SystemConfig.h"
#include "pal/caps.hpp"
#include "pal/display.hpp"
#include "pal/fs.hpp"
#include "pal/os.hpp"
#include "pal/power.hpp"
#include "pal/sysinfo.hpp"
#include "services/RemoteCalc.hpp"

using K = flint::input::CalcEventKind;
namespace dms = flint::calc::dms;

const CalcStoragePaths CALC_HIST_FILES = {
    "/calc_history.txt", "/calc_history.bak", "/calc_history.tmp"
};

const CalcCharItem kCharsItems[CHARS_COUNT] = {
    { "_",   "_" },      { ":=",  ":=" },     { "->",  "->" },     { "!=",  "!=" },     { "<=",  "<=" },     { ">=",  ">=" },
    { "<",   "<" },      { ">",   ">" },      { "==",  "==" },     { "|",   "|" },      { "'",   "'" },      { "oo",  "oo" },
    { "|_",  "|_" },     { "+-",  "+-" },     { "th",  "theta" },  { "al",  "alpha" },  { "be",  "beta" },   { "ga",  "gamma" },
    { "de",  "delta" },  { "De",  "Delta" },  { "la",  "lambda" }, { "mu",  "mu" },     { "si",  "sigma" },  { "om",  "omega" }
};

std::span<const CalcCharItem> calcCharItems(CalcCharPalette palette) {
    static constexpr CalcCharItem relations[] = {
        {"<", "<"}, {"<=", "<="}, {">", ">"}, {">=", ">="}, {"==", "=="}, {"!=", "!="},
    };
    static constexpr CalcCharItem symbols[] = {
        {"!", "!"}, {"->", "->"}, {"oo", "oo"},
        {dms::text(dms::Mark::Degree), dms::text(dms::Mark::Degree)},
        {dms::text(dms::Mark::Minute), dms::text(dms::Mark::Minute)},
        {dms::text(dms::Mark::Second), dms::text(dms::Mark::Second)},
        {"al", "alpha"}, {"be", "beta"}, {"ga", "gamma"}, {"De", "Delta"}, {"de", "delta"}, {"th", "theta"},
        {"la", "lambda"}, {"mu", "mu"}, {"si", "sigma"}, {"om", "omega"}, {"+-", "+-"}, {"|_", "|_"},
    };
    switch (palette) {
    case CalcCharPalette::Relations: return relations;
    case CalcCharPalette::Symbols: return symbols;
    default: return kCharsItems;
    }
}

const char *const kMatOpNames[MAT_OP_COUNT] = {
    "Raw", "rref", "det", "inv", "tran", "eig"
};
const char *const kMatOpPrefix[MAT_OP_COUNT] = {
    "", "rref(", "det(", "inv(", "tran(", "eigenvals("
};

const char *const kListOpNames[LIST_OP_COUNT] = {
    "Raw", "mean", "std", "med", "sum", "sort", "var"
};
const char *const kListOpPrefix[LIST_OP_COUNT] = {
    "", "mean(", "stddev(", "median(", "sum(", "sort(", "variance("
};

const CalcTemplateItem kCasTemplates[CAS_TEMPLATE_COUNT] = {
    { "diff(,x)",       "diff(,x)",       3 },
    { "int(,x)",        "int(,x)",        3 },
    { "solve(=0,x)",    "solve(=0,x)",    5 },
    { "factor()",       "factor()",       1 },
    { "expand()",       "expand()",       1 },
    { "simplify()",     "simplify()",     1 },
    { "limit(,x,0)",    "limit(,x,0)",    5 },
    { "series(,x,0,5)", "series(,x,0,5)", 7 },
    { "subst(,x=)",     "subst(,x=)",     4 },
    { "partfrac()",     "partfrac()",     1 }
};

const CalcTemplateItem kFuncTemplates[FUNC_TEMPLATE_COUNT] = {
    { "sqrt()",      "sqrt()",      1 },
    { "abs()",       "abs()",       1 },
    { "pi",          "pi",          0 },
    { "e",           "e",           0 },
    { "i",           "i",           0 },
    { "infinity",    "infinity",    0 },
    { "sum(,x,1,10)", "sum(,x,1,10)", 8 },
    { "det()",       "det()",       1 },
    { "rref()",      "rref()",      1 },
    { "approx()",    "approx()",    1 }
};

const char *const kMenuItems[MENU_ITEM_COUNT] = {
    "CAS Catalog",
    "EE Formulas (%s)",
    "Variables (%s)",
    "Matrix Editor (%s)",
    "List Editor (%s)",
    "Plot f1..f4 (%s)",
    "2D Math View",
    "Modes (%s)",
    "Clear History",
    "Restart CAS"
};

const char *const kPlotCalc[PLOT_CALC_COUNT] = {
    "Root (f = 0)",
    "Minimum",
    "Maximum",
    "Intersect",
    "Slope dy/dx  [Trace:5 live]",
    "Jump x  [Plot:6 / 0=zero]",
    "Window Setup",
    "Value Table (NUM)",
    "Signed integral  [Plot:9]",
    "Bode / RLocus / Nyquist"
};

const double kTableSteps[TABLE_STEP_COUNT] = {
    0.1, 0.25, 0.5, 1.0, 0.7853981633974483, 1.5707963267948966
};
const char *const kTableStepLabels[TABLE_STEP_COUNT] = {
    "0.1", "0.25", "0.5", "1", "pi/4", "pi/2"
};

const uint8_t kDisplayDigits[DISPLAY_DIGITS_COUNT] = {0, 6, 9, 12, 13};


namespace {

static CalcStepResult *s_res = nullptr;

static inline void noteClearShift() {
    if (s_res != nullptr) s_res->clear_shift = true;
}

static inline void noteClearAlpha() {
    if (s_res != nullptr) s_res->clear_alpha = true;
}

static inline void noteRefreshInd(bool force) {
    if (s_res != nullptr) {
        s_res->effects |= CALC_FX_REFRESH_IND;
        if (force) s_res->effects |= CALC_FX_FORCE_IND;
    }
}

static inline void setToast(CalcState *st, const char *msg) {
    if (st == NULL || msg == NULL) return;
    st->toast_kind = (strncmp(msg, "Pair:", 5) == 0) ? CalcState::TOAST_PAIR
                   : (strncmp(msg, "F<>D:", 5) == 0) ? CalcState::TOAST_F2D
                   : CalcState::TOAST_GENERAL;
    calcCopyStrSafe(st->toast_msg, sizeof(st->toast_msg), msg);
    st->toast_until_ms = flint::pal::os::ticks_ms() + CALC_TOAST_DURATION_MS;
    st->dirty_mask |= CALC_DIRTY_HIST;
}

static inline void resetCursorBlink(CalcState *st) {
    if (st == NULL) return;
    st->cursor_visible = true;
    st->last_blink_ms = flint::pal::os::ticks_ms();
}

}  // namespace

void calcCopyStrSafe(char *dst, size_t dst_sz, const char *src) {
    if (dst == NULL || dst_sz == 0U) return;
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    size_t n = strlen(src);
    if (n >= dst_sz) n = dst_sz - 1U;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

void calcFormatCompactNum(double v, char *out, size_t out_sz) {
    if (out == NULL || out_sz == 0U) return;
    if (!isfinite(v)) {
        calcCopyStrSafe(out, out_sz, "undef");
        return;
    }
    double av = fabs(v);
    if (av == 0.0) {
        calcCopyStrSafe(out, out_sz, "0");
        return;
    }
    char value[32];
    calc_decimal::format(value, v, av >= 1e5 || av < 1e-3 ? 3 : 4);
    calcCopyStrSafe(out, out_sz, value);
}

int calcEditorAdjacent(const CalcEditor *ed) {
    const int p=ed->cursor;
    const char left=p ? ed->buf[p-1] : 0, right=ed->buf[p];
    return editorClose(left) ? p-1 : editorRight(right) || editorClose(right) ? p :
           editorRight(left) ? p-1 : -1;
}

int calcEditorPartner(CalcEditor *ed,int at) {
    if (ed->right_match && (at==ed->right_match || at==ed->left_match))
        return at==ed->right_match ? ed->left_match : ed->right_match;
    int other=editorMate(ed->buf,ed->len,at);
    if (other>=0) {
        ed->left_match=at<other ? at : other;
        ed->right_match=at<other ? other : at;
    }
    return other;
}

EditorMarks calcEditorMarks(CalcEditor *ed,int width) {
    const int at=calcEditorAdjacent(ed);
    if (at<0) return {-1,-1};
    const int other=calcEditorPartner(ed,at);
    if (other==-2) return {-1,-1};
    auto col=[&](int n) -> int8_t {
        const int x=n-ed->scroll;
        return x>=0 && x<width ? x : -1;
    };
    const int8_t mate=other<0 ? -2 : other<ed->scroll ? -3 :
                      other>=ed->scroll+width ? -4 : col(other);
    return {col(at),mate};
}



static void editorUpdateScroll(CalcEditor *ed, int vis_chars) {
    if (ed == NULL || vis_chars <= 1) return;
    if (ed->cursor < 0) ed->cursor = 0;
    if (ed->cursor > ed->len) ed->cursor = ed->len;
    if (ed->scroll < 0) ed->scroll = 0;
    if (ed->cursor < ed->scroll) {
        ed->scroll = ed->cursor;
    } else if (ed->cursor > ed->scroll + vis_chars) {
        ed->scroll = ed->cursor - vis_chars;
    }
    // At the last column leave room for a closing-delimiter preview.
    // Show the selected delimiter itself, even at either viewport edge.
    if (ed->cursor==ed->scroll+vis_chars &&
        (editorRight(ed->buf[ed->cursor]) || editorClose(ed->buf[ed->cursor])))
        ++ed->scroll;
    if (ed->scroll && ed->cursor==ed->scroll && editorClose(ed->buf[ed->cursor-1]))
        --ed->scroll;
    int max_scroll = ed->len - vis_chars;
    if (max_scroll < 0) max_scroll = 0;
    if (ed->scroll > max_scroll) {
        ed->scroll = max_scroll;
    }
    while (ed->scroll < ed->cursor && dms::continuation(ed->buf[ed->scroll])) ++ed->scroll;
}

// Preserve the editable inside edge: (|abc) <-> (abc|). An empty pair
// exits to the right. Never consume a generated closer just by navigating.
static bool editorJumpPair(CalcEditor *ed,int width) {
    int at=calcEditorAdjacent(ed);
    if (at<0) at=editorEnclosing(ed->buf,ed->cursor);
    if (at<0 || calcEditorPartner(ed,at)<0) return false;
    const int l=ed->left_match, r=ed->right_match;
    ed->cursor=at==l ? r : l+1;
    if (r==l+1 && at==l) ++ed->cursor;
    if (r-l<width) {
        if (ed->scroll>l) ed->scroll=l;
        if (ed->scroll+width<=r) ed->scroll=r-width+1;
    } else {
        // Include a few surrounding characters when both ends cannot fit.
        ed->scroll=at==l ? r-width+4 : l-3;
    }
    editorUpdateScroll(ed,width);
    return true;
}

static void editorClear(CalcEditor *ed) {
    if (ed == NULL) return;
    ed->changed(0);
    ed->generated.clear();
    ed->buf[0] = '\0';
    ed->len = 0;
    ed->cursor = 0;
    ed->scroll = 0;
}

static void editorSetText(CalcEditor *ed, const char *text, int vis_chars) {
    if (ed == NULL) return;
    ed->changed(0);
    ed->generated.clear();
    calcCopyStrSafe(ed->buf, sizeof(ed->buf), text);
    ed->len = (int)strlen(ed->buf);
    ed->cursor = ed->len;
    ed->scroll = 0;
    editorUpdateScroll(ed, vis_chars);
}

static bool editorInsert(CalcEditor *ed, const char *text, int cursor_back, int vis_chars) {
    if (!ed || !text || !*text) return false;
    const int n=strlen(text), at=ed->cursor;
    if (n>=(int)sizeof(ed->buf)) return false;
    // When nearly full, reclaim only an untouched generated suffix. This
    // keeps all typed digits and lets ENTER report a missing closer instead
    // of submitting a shorter but apparently valid number.
    int keep=ed->len;
    while (keep+n>=(int)sizeof(ed->buf)) {
        if (keep<=at || !ed->generated.has(keep-1)) return false;
        --keep;
    }
    while (ed->len>keep) ed->generated.remove(--ed->len);
    ed->buf[ed->len]=0;
    if (!insertCalcText(ed->buf,sizeof(ed->buf),ed->len,ed->cursor,text,cursor_back)) return false;
    if (at<ed->changed_from) ed->changed_from=at;
    if (ed->right_match) {
        // Plain digits or letters before the same mate cannot change
        // delimiter nesting or quoted strings. All other edits rescan.
        if (n==1 && at>ed->left_match && at<=ed->right_match && keep>ed->right_match &&
            ed->buf[at-1]!='\\' &&
            !editorClose(*text) && !editorRight(*text) && *text!='"' && *text!='\\')
            ++ed->right_match;
        else ed->right_match=0;
    }
    ed->generated.insert(at,keep,n);
    // A nonzero cursor_back is used only by calculator-owned templates.
    if (cursor_back>0 && !editorInString(ed->buf,at)) {
        for (int i=ed->cursor;i<at+n;++i)
            if (editorRight(ed->buf[i])) ed->generated.add(i);
    }
    editorUpdateScroll(ed,vis_chars);
    return true;
}

static bool editorType(CalcEditor *ed,const char *text,int back,int width) {
    const int at=ed->cursor;
    const char ch=text[0];
    // The common keypad path appends one literal at the end, or just
    // before the final synthesized mate. No full insert/strlen/memmove.
    if (!back && !text[1] && !editorClose(ch) && ed->len+1<(int)sizeof(ed->buf) &&
        (at==ed->len || (ed->len==at+1 && ed->generated.has(at) &&
                         !editorRight(ch) && ch!='"' && ch!='\\'))) {
        if (at!=ed->len) {
            ed->buf[at+1]=ed->buf[at];
            ed->generated.remove(at);
            ed->generated.add(at+1);
            if (at>0 && ed->right_match==at && ed->buf[at-1]!='\\') ++ed->right_match;
            else ed->right_match=0;
        }
        if (at<ed->changed_from) ed->changed_from=at;
        ed->buf[at]=ch;
        ed->buf[++ed->len]=0;
        ed->cursor=at+1;
        editorUpdateScroll(ed,width);
        return true;
    }
    // A validated mate is necessarily outside quoted text. This also
    // reuses the highlighted pair instead of scanning a long draft twice.
    if (!text[1] && ed->buf[at]==ch && ed->generated.has(at) && calcEditorPartner(ed,at)>=0) {
        ed->generated.remove(at);
        ++ed->cursor;
        editorUpdateScroll(ed,width);
        return true;
    }
    if (!text[1] && editorClose(ch) && !editorInString(ed->buf,at)) {
        const char right=editorClose(ch), next=ed->buf[at];
        // Before an operand retain normal single-character insertion,
        // allowing a user to wrap part of a formula deliberately.
        if (right && (!next || next==',' || next==' ' || editorRight(next))) {
            const char pair[]={ch,right,0};
            if (ed->len+2<(int)sizeof(ed->buf))
                return editorInsert(ed,pair,1,width);
        }
    }
    return editorInsert(ed,text,back,width);
}

bool calcUseNaturalEditor(const CalcState *st) {
    return st != NULL && st->natural_mode && st->mode == MODE_CALC && !st->plot_editing_fx;
}

static void syncNatToLinear(CalcState *st) {
    if (!st) return;
    char tmp[CALC_EXPR_MAX];
    if (!st->nat.toGiacString(tmp, sizeof(tmp))) tmp[0] = '\0';
    editorSetText(&st->editor, tmp, st->vp.ed_vis_chars);
}

static void clearMainEditor(CalcState *st) {
    if (!st) return;
    editorClear(&st->editor);
    st->nat.clear();
}

static void setMainEditorText(CalcState *st, const char *text) {
    if (!st) return;
    editorSetText(&st->editor, text, st->vp.ed_vis_chars);
    if (st->natural_mode) {
        st->nat.fromString(text ? text : "");
        syncNatToLinear(st);
    }
}

static bool insertMainEditorParsed(CalcState *st, const char *text) {
    if (!st || !text) return false;
    if (calcUseNaturalEditor(st)) {
        if (!st->nat.insertParsedString(text)) return false;
        syncNatToLinear(st);
        return true;
    }
    return editorInsert(&st->editor, text, 0, st->vp.ed_vis_chars);
}

int calcEditorBoxH(CalcState *st) {
    if (!st || !st->natural_mode) return st->vp.linear_ed_h;
    return st->nat.desiredBoxHeight(st->vp.nat_min_h, st->vp.nat_max_h);
}

int calcHistBottomY(CalcState *st) {
    int bh = calcEditorBoxH(st);
    int ed_box_y = (st->vp.softkey_y - 2) - bh;
    return ed_box_y - 2;
}

static bool insertEditorResult(CalcState *st, const char *text) {
    if (insertMainEditorParsed(st, text)) return true;
    setToast(st, "Too long to copy - use ans");
    return false;
}

static bool editorBackspace(CalcEditor *ed, int vis_chars) {
    if (ed == NULL || ed->cursor <= 0 || ed->len <= 0) return false;
    int at=ed->cursor-1;
    while (at>0 && dms::continuation(ed->buf[at])) --at;
    const bool pair=ed->generated.has(ed->cursor) &&
        editorClose(ed->buf[at])==ed->buf[ed->cursor] && !editorInString(ed->buf,at);
    const int count=pair ? 2 : ed->cursor-at;
    ed->changed(at);
    ed->generated.erase(at,ed->len,count);
    memmove(ed->buf+at,ed->buf+at+count,ed->len-at-count+1);
    ed->cursor=at;
    ed->len-=count;
    ed->buf[ed->len] = '\0';
    editorUpdateScroll(ed, vis_chars);
    return true;
}

static void editorMoveCursor(CalcEditor *ed, int delta, int vis_chars) {
    if (ed == NULL) return;
    ed->cursor += delta;
    if (ed->cursor < 0) ed->cursor = 0;
    if (ed->cursor > ed->len) ed->cursor = ed->len;
    while (ed->cursor > 0 && ed->cursor < ed->len && dms::continuation(ed->buf[ed->cursor])) ed->cursor += delta < 0 ? -1 : 1;
    editorUpdateScroll(ed, vis_chars);
}

// History Management & Persistence (/calc_history.txt)

void calcHistEnsureVisible(CalcState *st) {
    if (st == NULL) return;
    int max_scroll = st->hist_count - st->vp.hist_visible;
    if (max_scroll < 0) max_scroll = 0;
    if (st->hist_focus >= 0 && st->hist_focus < st->hist_count) {
        if (st->hist_focus < st->hist_scroll) {
            st->hist_scroll = st->hist_focus;
        } else if (st->hist_focus >= st->hist_scroll + st->vp.hist_visible) {
            st->hist_scroll = st->hist_focus - st->vp.hist_visible + 1;
        }
    } else {
        st->hist_scroll = max_scroll;
    }
    if (st->hist_scroll < 0) st->hist_scroll = 0;
    if (st->hist_scroll > max_scroll) st->hist_scroll = max_scroll;
}

// Never revive an older answer on a failed/cancelled request, deletion or
// reload. The view follows the newest physical card through index moves.
static void retireResultView(CalcState *st) {
    if (st->hist_count<=0) return;
    auto &last=st->hist[st->hist_count-1];
    // A taller secondary view must not permanently enlarge an archived card.
    if (last.view!=CalcHistoryText::View::Archived && last.layout_valid &&
        st->live_layout.height>last.layout.primary.height) last.layout_valid=false;
    st->live_layout={};
    last.view=CalcHistoryText::View::Archived;
    st->live_matrix="";
    st->live_shape=0;
    if (st->hist_focus>=0 || st->popup==POPUP_PRETTY) st->dirty_mask|=CALC_DIRTY_SOFT;
}

static void histAppend(CalcState *st, const char *expr, const char *res,
                       const char *alternate, bool is_error, bool is_approx, bool restored=false,
                       MatrixPreview matrix=MatrixPreview::None, uint8_t matrix_digits=0) {
    if (st == NULL || expr == NULL || res == NULL) return;
    retireResultView(st);
    if (st->hist_count >= CALC_HIST_MAX) {
        st->hist.erase(0, CALC_HIST_MAX);
        if (st->popup == POPUP_PRETTY) {
            if (st->pretty_hist_idx > 0) --st->pretty_hist_idx;
            else {
                // The viewed oldest item was evicted by an in-flight job.
                st->pretty_pan_x = st->pretty_pan_y = 0;
                st->pretty_bounds = {};
            }
        }
        st->hist_count = CALC_HIST_MAX - 1;
        if (st->hist_focus > 0) st->hist_focus--;
    }
    CalcHistEntry *e = &st->hist[st->hist_count++];
    calcCopyStrSafe(e->expr, sizeof(e->expr), expr);
    const bool ready=matrix==MatrixPreview::Ready && !restored && alternate && *alternate;
    if (ready) st->live_matrix=alternate;
    e->matrix=ready ? MatrixPreview::Ready : matrix==MatrixPreview::Ready ? MatrixPreview::None : matrix;
    e->matrix_digits=matrix_digits;
    if (!e->setResult(res, ready ? "" : alternate)) {
        e->setResult("Result too large", NULL);
        is_error = true;
    }
    e->is_error = is_error;
    e->is_approx = is_approx;
    e->view = (is_error && !ready) || restored ? CalcHistoryText::View::Archived : CalcHistoryText::View::Original;
    e->layout_valid = false;
    e->layout_inner_w = 0;
    if (st->hist_focus <= 0) st->hist_hscroll = 0;
    calcHistEnsureVisible(st);
}

static bool parseHistoryLine(CalcState *st, char *line) {
    if (st == NULL || line == NULL) return false;
    size_t n = strlen(line);
    while (n > 0U && (line[n - 1U] == '\r' || line[n - 1U] == '\n')) {
        line[--n] = '\0';
    }
    if (n == 0U) return true;

    char *tab = strchr(line, '\t');
    if (tab == NULL) return false;
    *tab = '\0';

    bool is_error = false;
    bool is_approx = false;
    const char *expr = line;
    const char *res = tab + 1;
    const char *alternate = "";

    /* Accept legacy two-field and mode-tagged three/four-field records. */
    if ((line[0] == 'E' || line[0] == 'A' || line[0] == '!') && line[1] == '\0') {
        char *tab2 = strchr(tab + 1, '\t');
        if (tab2 != NULL) {
            *tab2 = '\0';
            is_error = (line[0] == '!');
            is_approx = (line[0] == 'A');
            expr = tab + 1;
            res = tab2 + 1;
            char *tab3 = strchr(tab2 + 1, '\t');
            if (tab3 != NULL) {
                *tab3 = '\0';
                alternate = tab3 + 1;
            }
        }
    }
    // Empty or extra fields must not disappear when a later session
    // saves. Preserve old two-field lines, including variables E and A.
    if (!*expr || !*res || strchr(res, '\t') || strchr(alternate, '\t')) return false;

    /* Repair any legacy UTF-8 math bytes (e.g. π = 0xCF 0x80) stored in older history files */
    char norm_expr[CALC_HIST_EXPR_MAX];
    char norm_res[CALC_HIST_RES_MAX];
    char norm_alt[CALC_CONVERSION_MAX];
    bool truncated = false;
    calcNormalizeMathUtf8(expr, norm_expr, sizeof(norm_expr), &truncated, true);
    if (truncated || !norm_expr[0]) return false;
    calcNormalizeMathUtf8(res, norm_res, sizeof(norm_res), &truncated);
    if (truncated || !norm_res[0]) return false;
    calcNormalizeMathUtf8(alternate, norm_alt, sizeof(norm_alt), &truncated);
    if (truncated || (*norm_alt && strlen(norm_res) >= CALC_CONVERSION_MAX)) return false;

    histAppend(st, norm_expr, norm_res, norm_alt, is_error, is_approx, true);
    return true;
}

struct HistoryReader {
    CalcState *st;
    char *line;
    size_t len;
    bool bad;

    static void consume(void *user, const char *data, size_t n) {
        auto &r = *static_cast<HistoryReader *>(user);
        if (!data) {
            r.st->hist_count = 0;
            r.bad = false;
            r.len = 0;
            return;
        }
        for (size_t i = 0; i < n && !r.bad; ++i) {
            char c = data[i];
            if (c == '\n') {
                if (r.len) {
                    r.line[r.len] = 0;
                    if (!parseHistoryLine(r.st, r.line)) r.bad = true;
                    r.len = 0;
                }
            } else if (c != '\r') {
                if (!c || r.len + 1 >= CALC_HIST_LINE_MAX) r.bad = true;
                else r.line[r.len++] = c;
            }
        }
    }
};

void calcLoadHistory(CalcState *st) {
    // Only used before the first frame. The UI's variable mailbox is idle,
    // and the CAS worker has separate storage. Avoid a second FAT read and
    // a large allocation alongside concurrent variable restoration.
    st->history_io[0] = 0;
    char *chunk = st->history_io;
    static_assert(sizeof(st->vars_list) >= CALC_HIST_LINE_MAX + 1024,
                  "history startup scratch");
    HistoryReader reader{st, chunk + 1024, 0, false};
    const CalcStorageReader stream{chunk, 1024, &reader, HistoryReader::consume};
    const auto status = flint::pal::fs::is_mounted()
        ? calcStorageStream(CALC_HIST_FILES, CALC_HIST_FILE_MAX, stream)
        : CalcLoadStatus::Failed;
    if (status == CalcLoadStatus::Loaded && reader.len) HistoryReader::consume(&reader, "\n", 1);
    st->vars_list.count = 0;
    st->history_read_failed = status == CalcLoadStatus::Failed || reader.bad;
    if (st->history_read_failed) {
        st->hist_count = 0;
        setToast(st, "History read failed - session only");
    }
    st->history_dirty = false;
    st->hist_focus = -1;
    calcHistEnsureVisible(st);
}

void calcSaveHistory(CalcState *st) {
    if (!st->history_dirty || st->history_read_failed || !flint::pal::fs::is_mounted()) return;
    size_t length = 0;
    for (int i = 0; i < st->hist_count; ++i) {
        const CalcHistEntry &e = st->hist[i];
        const char *alt = e.savedAlternate();
        length += 4 + strlen(e.expr) + strlen(e.result) + (*alt ? 1 + strlen(alt) : 0);
    }
    if (length > CALC_HIST_FILE_MAX) return;
    char *lease = (char *)flint::pal::os::try_borrow_cas_scratch(length + 1);
    char *buf = lease ? lease : (char *)malloc(length + 1);
    if (!buf) return;
    char *p = buf;
    auto field = [&](const char *src) {
        *p++ = '\t';
        for (; *src; ++src) {
            char c = *src;
            *p++ = c == '\t' || c == '\r' || c == '\n' ? ' ' : c;
        }
    };
    for (int i = 0; i < st->hist_count; ++i) {
        const CalcHistEntry &e = st->hist[i];
        *p++ = e.is_error ? '!' : (e.is_approx ? 'A' : 'E');
        field(e.expr);
        field(e.result);
        const char *alt = e.savedAlternate();
        if (*alt) field(alt);
        *p++ = '\n';
    }
    if (calcStorageSave(CALC_HIST_FILES, buf, length, CALC_HIST_FILE_MAX,
                        st->history_io, 1024))
        st->history_dirty = false;
    if (lease) flint::pal::os::release_cas_scratch();
    else free(buf);
}

// Plot Math & Resampling Helpers

bool calcPlotSlotEnabled(const CalcState *st, int slot) {
    return st != NULL && slot >= 0 && slot < CALC_PLOT_SLOTS &&
           st->plot_enabled[slot] &&
           st->plot_expr[slot][0] != '\0';
}

int calcFirstActivePlotSlot(const CalcState *st) {
    if (st == NULL) return -1;
    for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
        if (calcPlotSlotEnabled(st, s)) return s;
    }
    return -1;
}

static int nextActivePlotSlot(const CalcState *st, int cur, int dir) {
    if (st == NULL) return -1;
    if (cur < 0 || cur >= CALC_PLOT_SLOTS) return calcFirstActivePlotSlot(st);
    for (int step = 1; step <= CALC_PLOT_SLOTS; step++) {
        int s = (cur + dir * step + CALC_PLOT_SLOTS * 4) % CALC_PLOT_SLOTS;
        if (calcPlotSlotEnabled(st, s)) return s;
    }
    return -1;
}

int calcActivePlotCount(const CalcState *st) {
    int n = 0;
    if (st == NULL) return 0;
    for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
        if (calcPlotSlotEnabled(st, s)) n++;
    }
    return n;
}

static void applyAutoYRange(CalcState *st, float ymin_f, float ymax_f) {
    double ymin = (double)ymin_f;
    double ymax = (double)ymax_f;
    if (!isfinite(ymin) || !isfinite(ymax) || ymin > ymax) {
        st->plot_y_min = st->vp.default_ymin();
        st->plot_y_max = st->vp.default_ymax();
        return;
    }
    double span = ymax - ymin;
    if (span < 1e-6) {
        double mid = 0.5 * (ymin + ymax);
        double pad = (fabs(mid) > 1.0) ? (fabs(mid) * 0.25) : 1.0;
        st->plot_y_min = mid - pad;
        st->plot_y_max = mid + pad;
    } else {
        st->plot_y_min = ymin;
        st->plot_y_max = ymax;
    }
}

bool calcPlotSamplesMatchView(const CalcState *st, int slot);

static bool applyMergedAutoYRange(CalcState *st) {
    if (st == NULL) return false;
    float ymin = 1e30f;
    float ymax = -1e30f;
    bool found = false;
    for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
        if (!calcPlotSamplesMatchView(st, s) || st->plot_data[s].is_implicit) {
            continue;
        }
        float a = st->plot_data[s].y_min_auto;
        float b = st->plot_data[s].y_max_auto;
        if (!isfinite(a) || !isfinite(b) || a > b) continue;
        if (!found || a < ymin) ymin = a;
        if (!found || b > ymax) ymax = b;
        found = true;
    }
    if (!found) return false;
    applyAutoYRange(st, ymin, ymax);
    return true;
}

static bool usableAxis(double lo, double hi, int count) {
    const double span = hi - lo;
    if (!(span > 0) || !isfinite(span) || !isfinite(count / span)) return false;
    // Testing just the first/last addition accepts a step barely over
    // half an ULP. Interior columns can still repeat (1e15..1e15+20).
    // Bound the largest *inward* binary64 gap, not the outward gap at
    // a power of two. Exactly one representable value per column is OK.
    static_assert(sizeof(double)==8 && DBL_MANT_DIG==53, "binary64 axes");
    double edge = fabs(lo) > fabs(hi) ? fabs(lo) : fabs(hi), prev;
    uint64_t bits;
    memcpy(&bits, &edge, sizeof(bits));
    --bits;
    memcpy(&prev, &bits, sizeof(prev));
    return span >= (edge - prev) * (count-1);
}

// Pan is a transaction: never publish one overflowing endpoint to the
// sampler or discard a precise Trace position on a rejected move.
static bool panAxis(CalcState *st, double &lo, double &hi, int direction, int count) {
    const double delta = direction * 0.15 * (hi - lo);
    const double next_lo = lo + delta, next_hi = hi + delta;
    if (!usableAxis(next_lo, next_hi, count) || next_lo == lo || next_hi == hi) {
        setToast(st, "Pan: range/precision limit");
        return false;
    }
    lo = next_lo;
    hi = next_hi;
    st->plot_autofit_pending = st->plot_autocenter_pending = false;
    st->plot_y_fitted = false;
    return true;
}

double calcTableStep(const CalcState *st) {
    return st->table_custom_step > 0.0 ? st->table_custom_step :
           kTableSteps[st->table_step_idx % TABLE_STEP_COUNT];
}

double calcTableCoordinate(double anchor, double step, int row) {
    return row == 0 ? anchor : anchor + step * (double)row;
}

double calcTableX(const CalcState *st) {
    return calcTableCoordinate(st->table_x0, calcTableStep(st), st->table_row);
}

static bool usableTable(double anchor, double step, int row = 0) {
    if (!(step > 0) || !isfinite(step) || row > INT32_MAX - 6) return false;
    // Validate exactly the expression used to render each visible row
    // plus the next page boundary, including the interior rounding cases.
    double prev = calcTableCoordinate(anchor, step, row);
    if (!isfinite(prev)) return false;
    for (int i = 1; i <= 6; ++i) {
        const double next = calcTableCoordinate(anchor, step, row + i);
        if (!(next > prev) || !isfinite(next)) return false;
        prev = next;
    }
    return true;
}

// On a 12-character axis, a valid dx can be much smaller than the
// displayed unit in the last place. Avoid changing scale for ordinary
// tables; 5 significant digits suffice for the narrowest fallback cell.
uint8_t calcTableDigits(const CalcState *st, int delta) {
    if (st->table_detail) return 17;
    const double mag = fabs(calcTableX(st)), step = calcTableStep(st);
    if (mag * 1.25e-4 < step) return 9;
    if (mag * 1e-12 > step) return 0;
    // Only in the transition band: confirm that *all* actual labels fit
    // without aliasing. Changing format forces a full repaint below.
    // During a valid one-row scroll five labels from a 12-digit frame
    // already passed both checks. Recheck the incoming adjacent pair.
    if (st->table_digits != 12) delta = 0;
    char prev[13] = {}, value[32];
    for (int r=delta > 0 ? 4 : 0; r<(delta < 0 ? 2 : 6); ++r) {
        const double x = calcTableCoordinate(st->table_x0, step, st->table_row+r);
        calc_decimal::format(value, x, 12);
        if (strlen(value) >= sizeof(prev) || !strcmp(value, prev)) return 0;
        strcpy(prev, value);
    }
    return 12;
}

int calcTableBand(int row) { return (row / 1000) * 1000; }

double calcTableBase(const CalcState *st) {
    // Keep the same origin while moving inside a band. Use actual rounded
    // grid coordinates, not r*dx (which can be different by one ULP).
    return calcTableCoordinate(st->table_x0, calcTableStep(st), calcTableBand(st->table_row));
}

static void tableChoose(CalcState *st, int slot) {
    if (!calcPlotSlotEnabled(st, slot)) slot = calcFirstActivePlotSlot(st);
    int before = 0;
    for (int i = 0; i < slot; ++i) before += calcPlotSlotEnabled(st, i);
    st->table_col_offset = before > 0 && before + 1 == calcActivePlotCount(st) ? before-1 : before;
    st->table_fn = slot;
    st->dirty_mask = CALC_DIRTY_FULL;
}

static void applySquareYRange(CalcState *st, double center_y) {
    if (st == NULL) return;
    double x_span = st->plot_x_max - st->plot_x_min;
    if (!(x_span > 0.0) || !isfinite(x_span)) {
        st->plot_x_min = PLOT_DEFAULT_XMIN;
        st->plot_x_max = PLOT_DEFAULT_XMAX;
        x_span = PLOT_DEFAULT_XMAX - PLOT_DEFAULT_XMIN;
    }
    double half_y = 0.5 * x_span * st->vp.pixel_aspect();
    if (!usableAxis(center_y - half_y, center_y + half_y, st->vp.plot_h)) center_y = 0;
    st->plot_y_min = center_y - half_y;
    st->plot_y_max = center_y + half_y;
    st->plot_autofit_pending = st->plot_autocenter_pending = false;
    st->plot_y_fitted = false;
}

static void ensureSquareCurveVisible(CalcState *st) {
    if (st == NULL) return;
    double raw_min = 1e30, raw_max = -1e30;
    bool any_visible = false;
    bool any_finite = false;
    for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
        if (!calcPlotSamplesMatchView(st, s)) continue;
        const CalcPlotData &d = st->plot_data[s];
        if (d.is_implicit || d.count <= 0) continue;
        for (int i = 0; i < d.count; i++) {
            double y = (double)d.samples.y[i];
            if (!isfinite(y)) continue;
            any_finite = true;
            if (y >= st->plot_y_min && y <= st->plot_y_max) {
                any_visible = true;
                break;
            }
            if (y < raw_min) raw_min = y;
            if (y > raw_max) raw_max = y;
        }
        if (any_visible) return;
    }
    if (!any_finite || any_visible) return;

    double half_y = 0.5 * (st->plot_y_max - st->plot_y_min);
    if (!(half_y > 0.0)) return;
    double cy = 0.5 * (raw_min + raw_max);
    if ((raw_max - raw_min) > 1.6 * half_y) {
        cy = (raw_min > st->plot_y_max) ? (raw_min + 0.6 * half_y) : (raw_max - 0.6 * half_y);
    }
    applySquareYRange(st, cy);
}

static void queuePlotCompile(CalcState *st, int slot) {
    if (slot < 0 || slot >= CALC_PLOT_SLOTS) return;
    if (st->plot_pending && st->plot_pending_slot == slot &&
        st->plot_pending_revision == st->plot_revision[slot] &&
        st->plot_pending_deg == st->deg_mode &&
        st->pending_x_min == st->plot_x_min && st->pending_x_max == st->plot_x_max &&
        st->pending_y_min == st->plot_y_min && st->pending_y_max == st->plot_y_max) {
        // SYMB -> PLOT -> NUM may request the very same in-flight result.
        st->plot_compile_queue &= (uint8_t)~(1U << slot);
        return;
    }
    st->plot_compile_queue |= (uint8_t)(1U << slot);
}

bool calcPlotSlotPending(const CalcState *st, int slot) {
    return ((st->plot_compile_queue & (1U << slot)) != 0U) ||
           (st->plot_pending && st->plot_pending_slot == slot);
}

static void startQueuedPlotCompile(CalcState *st) {
    if (st->plot_compile_queue == 0U || st->plot_pending ||
        !st->engine.isReady() || st->engine.isBusy()) return;

    /* Drain the 4 slots independently. A new viewport replaces a queued
     * request for a slot while leaving other slots' requests intact. */
    for (int slot = 0; slot < CALC_PLOT_SLOTS; ++slot) {
        uint8_t bit = (uint8_t)(1U << slot);
        if ((st->plot_compile_queue & bit) == 0U) continue;
        if (!calcPlotSlotEnabled(st, slot)) {
            st->plot_compile_queue &= (uint8_t)~bit;
            continue;
        }
        // The slot is invalidated on every edit and CAS reset. Reuse only
        // the program of a previously accepted result at the same angle mode.
        const bool reuse = st->plot_data[slot].used_fast_rpn &&
                           st->plot_deg_compiled[slot] == st->deg_mode &&
                           st->engine.isImplicitPlot(slot) && st->engine.hasFastPlot(slot);
        if (!st->engine.beginPlotCompile(st->plot_expr[slot], st->deg_mode,
                                         st->plot_x_min, st->plot_x_max,
                                         st->plot_y_min, st->plot_y_max,
                                         st->vp.plot_w, slot, reuse)) return;
        st->plot_compile_queue &= (uint8_t)~bit;
        if (!reuse) st->plot_data[slot].used_fast_rpn = false;
        st->plot_pending = true;
        st->plot_pending_slot = slot;
        st->pending_x_min = st->plot_x_min;
        st->pending_x_max = st->plot_x_max;
        st->pending_y_min = st->plot_y_min;
        st->pending_y_max = st->plot_y_max;
        st->plot_pending_revision = st->plot_revision[slot];
        st->plot_pending_deg = st->deg_mode;
        noteRefreshInd(false);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
}

bool calcPlotSamplesMatchView(const CalcState *st, int slot) {
    const CalcPlotData &data = st->plot_data[slot];
    if (!calcPlotSlotEnabled(st, slot) || !data.valid ||
        st->plot_deg_compiled[slot] != st->deg_mode || calcPlotSlotPending(st, slot) ||
        data.x_min != st->plot_x_min || data.x_max != st->plot_x_max) {
        return false;
    }
    if (data.is_implicit &&
        (data.y_min != st->plot_y_min || data.y_max != st->plot_y_max)) {
        return false;
    }
    return true;
}

bool calcPlotRpnReady(const CalcState *st, int slot) {
    return !st->reset_pending && !calcPlotSlotPending(st, slot) &&
           st->plot_deg_compiled[slot] == st->deg_mode && st->plot_data[slot].used_fast_rpn &&
           st->engine.hasFastPlot(slot);
}

static void invalidatePlotSlot(CalcState *st, int slot) {
    if (slot < 0 || slot >= CALC_PLOT_SLOTS) return;
    if (slot == st->measured_slot) st->measured_slot = -1;
    ++st->plot_revision[slot];
    st->plot_data[slot].valid = false;
    st->plot_data[slot].used_fast_rpn = false;
    st->plot_data[slot].is_implicit = false;
    st->plot_data[slot].err_msg[0] = '\0';
    st->plot_data[slot].releaseImplicitBits();
}

static bool anyPlotImplicit(const CalcState *st) {
    if (st == NULL) return false;
    for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
        if (calcPlotSlotEnabled(st, s) &&
            (st->plot_data[s].is_implicit || st->engine.isImplicitPlot(s))) {
            return true;
        }
    }
    return false;
}

// Auto Y and automatic centering belong to the viewport. A failed last
// slot must not suppress the usable curves, or cause that slot to be retried.
// Known implicit bitmaps do not contribute a y range; fit before drawing
// them again when the remaining explicit curves are already available.
static void settlePlotView(CalcState *st) {
    if (!st->plot_autofit_pending && !st->plot_autocenter_pending) return;
    for (int slot = 0; slot < CALC_PLOT_SLOTS; ++slot) {
        if (calcPlotSlotEnabled(st, slot) && calcPlotSlotPending(st, slot) &&
            !st->plot_data[slot].is_implicit) return;
    }
    const bool fit = st->plot_autofit_pending;
    st->plot_autofit_pending = st->plot_autocenter_pending = false;
    const double lo = st->plot_y_min, hi = st->plot_y_max;
    if (fit) {
        if (!applyMergedAutoYRange(st)) {
            setToast(st, "Auto Y needs a real y=f(x)");
            return;
        }
        st->plot_y_fitted = true;
    } else if (!st->plot_y_fitted) {
        ensureSquareCurveVisible(st);
    }
    if (lo == st->plot_y_min && hi == st->plot_y_max) return;
    for (int slot = 0; slot < CALC_PLOT_SLOTS; ++slot) {
        const CalcPlotData &data = st->plot_data[slot];
        if (calcPlotSlotEnabled(st, slot) && data.valid && data.is_implicit &&
            !calcPlotSamplesMatchView(st, slot)) {
            queuePlotCompile(st, slot);
        }
    }
}

static void resamplePlot(CalcState *st) {
    if (st == NULL) return;
    for (int slot = 0; slot < CALC_PLOT_SLOTS; ++slot) {
        if (!calcPlotSlotEnabled(st, slot) || calcPlotSamplesMatchView(st, slot)) continue;
        if (calcPlotRpnReady(st, slot) && !st->engine.isImplicitPlot(slot)) {
            st->engine.evalPlotFast(st->plot_x_min, st->plot_x_max,
                                    st->vp.plot_w, st->deg_mode, &st->plot_data[slot], slot,
                                    st->plot_sort_scratch);
        } else {
            queuePlotCompile(st, slot);
        }
    }
    settlePlotView(st);
    startQueuedPlotCompile(st);
    st->dirty_mask = CALC_DIRTY_FULL;
}

double calcPlotPixelToX(const CalcState *st, int px) {
    if (px <= 0) return st->plot_x_min;
    if (px >= st->vp.plot_w-1) return st->plot_x_max;
    return st->plot_x_min +
           ((double)px / (double)(st->vp.plot_w - 1)) * (st->plot_x_max - st->plot_x_min);
}

double calcTraceX(const CalcState *st) {
    if (!isfinite(st->trace_exact_x)) return calcPlotPixelToX(st,st->trace_px);
    // A Jump/NUM/solver result need not be a sampled column. Step from
    // that point, never an accumulated sum or a rounded screen x. The
    // anchor is exact on return. Both view limits remain reachable.
    const int delta = st->trace_px - st->anchor_px;
    if (!delta) return st->trace_exact_x;
    if (st->trace_px <= 0) return st->plot_x_min;
    if (st->trace_px >= st->vp.plot_w-1) return st->plot_x_max;
    const double step = (st->plot_x_max-st->plot_x_min)/(st->vp.plot_w-1);
    const double x = st->trace_exact_x + delta*step;
    return x < st->plot_x_min ? st->plot_x_min : (x > st->plot_x_max ? st->plot_x_max : x);
}

bool calcPlotEvalAtX(const CalcState *st, int slot, double x, double *y_out) {
    if (!calcPlotSlotEnabled(st, slot) ||
        st->reset_pending || calcPlotSlotPending(st, slot) ||
        st->plot_deg_compiled[slot] != st->deg_mode) return false;
    if (calcPlotRpnReady(st, slot)) {
        return st->engine.evalPlotPointFast(x, st->deg_mode, y_out, slot);
    }
    const CalcPlotData &data = st->plot_data[slot];
    if (!data.valid || data.count < 2 || !(data.x_max > data.x_min) ||
        !(x >= data.x_min && x <= data.x_max)) return false;
    if (slot == st->measured_slot && x == st->measured_x) {
        *y_out = st->measured_y;
        return true;
    }
    double pos = (x - data.x_min) / (data.x_max - data.x_min) * (data.count - 1);
    int idx = (int)pos;
    double y = data.samples.y[idx];
    if (!isfinite(y)) return false;

    if (idx < data.count - 1 && pos != idx) {
        double next = data.samples.y[idx + 1];
        if (!isfinite(next)) return false;
        y += (pos - idx) * (next - y);
    }
    *y_out = y;
    return true;
}

static bool plotGetImplicitTraceY(const CalcState *st, int slot, int px,
                                    double x, double *y_out) {
    const CalcPlotData &data = st->plot_data[slot];
    const int iw = data.impl_w;
    const int ih = data.impl_h;
    if (!calcPlotSamplesMatchView(st, slot) || !data.is_implicit || (unsigned)px >= (unsigned)iw) {
        return false;
    }

    const uint8_t *bits = data.implicit_bits;
    double run_mid_py[12];
    int run_cnt = 0;
    int py = 0;
    while (py < ih && run_cnt < 12) {
        while (py < ih && !calcPlotImplTestBit(bits, px, py, iw, ih)) {
            py++;
        }
        if (py >= ih) break;
        int start_py = py;
        while (py < ih && calcPlotImplTestBit(bits, px, py, iw, ih)) {
            py++;
        }
        run_mid_py[run_cnt++] = 0.5 * (double)(start_py + py - 1);
    }

    if (run_cnt == 0) return false;
    int idx = st->plot_trace_branch % run_cnt;
    if (idx < 0) idx += run_cnt;

    double y_span = st->plot_y_max - st->plot_y_min;
    if (!(y_span > 0.0)) return false;
    double dy_px = y_span / (double)(ih - 1);
    double y_center = st->plot_y_max - run_mid_py[idx] * dy_px;

    if (calcPlotRpnReady(st, slot) && st->engine.isImplicitPlot(slot)) {
        double y0 = y_center - 2.0 * dy_px;
        double y1 = y_center + 2.0 * dy_px;
        const int steps = 16;
        double step = (y1 - y0) / (double)steps;
        double prev_y = y0, prev_f = 0.0;
        bool prev_ok = false;
        double best_y = y_center, best_abs_f = 1e300;
        for (int s = 0; s <= steps; s++) {
            double cy = y0 + step * (double)s;
            double cf = 0.0;
            if (!st->engine.evalImplicitPointFast(x, cy, st->deg_mode, &cf, slot)) {
                prev_ok = false;
                continue;
            }
            if (fabs(cf) < best_abs_f) {
                best_abs_f = fabs(cf);
                best_y = cy;
            }
            if (prev_ok && (cf == 0.0 || (cf < 0.0) != (prev_f < 0.0))) {
                double a = prev_y, fa = prev_f;
                double b = cy;
                for (int it = 0; it < 16; it++) {
                    double m = 0.5 * (a + b);
                    double fm = 0.0;
                    if (!st->engine.evalImplicitPointFast(x, m, st->deg_mode, &fm, slot)) break;
                    if (fm == 0.0) { a = b = m; break; }
                    if ((fa < 0.0) != (fm < 0.0)) { b = m; }
                    else { a = m; fa = fm; }
                }
                *y_out = 0.5 * (a + b);
                return true;
            }
            prev_y = cy;
            prev_f = cf;
            prev_ok = true;
        }
        *y_out = best_y;
        return true;
    }

    *y_out = y_center;
    return true;
}

static void openPlotSetupPopup(CalcState *st);
static void enterTableMode(CalcState *st, bool explicit_setup = false);
static void openJumpXPopup(CalcState *st);
static void openIntegral(CalcState *st, int slot);

static int plotGetImplicitBranchCount(const CalcState *st, int slot, int px) {
    if (st == NULL || slot < 0 || slot >= CALC_PLOT_SLOTS) return 0;
    const CalcPlotData &data = st->plot_data[slot];
    const int iw = data.impl_w;
    const int ih = data.impl_h;
    if (!calcPlotSamplesMatchView(st, slot) || !data.is_implicit ||
        data.implicit_bits == NULL || (unsigned)px >= (unsigned)iw) {
        return 0;
    }
    const uint8_t *bits = data.implicit_bits;
    int run_cnt = 0;
    int py = 0;
    while (py < ih && run_cnt < 12) {
        while (py < ih && !calcPlotImplTestBit(bits, px, py, iw, ih)) py++;
        if (py >= ih) break;
        while (py < ih && calcPlotImplTestBit(bits, px, py, iw, ih)) py++;
        run_cnt++;
    }
    return run_cnt;
}

bool calcPlotGetTracePoint(const CalcState *st, double *x_out, double *y_out) {
    double x = calcTraceX(st);
    if (x_out != NULL) *x_out = x;

    int fn = calcPlotSlotEnabled(st, st->plot_trace_fn) ? st->plot_trace_fn : calcFirstActivePlotSlot(st);
    double y = NAN;
    if (fn >= 0) {
        if (st->plot_data[fn].is_implicit) {
            if (!plotGetImplicitTraceY(st, fn, st->trace_px, x, &y)) {
                y = NAN;
            }
        } else if (!calcPlotEvalAtX(st, fn, x, &y)) {
            y = NAN;
        }
    }
    if (y_out != NULL) *y_out = y;
    return isfinite(y);
}

static void plotJumpTraceToX(CalcState *st, double x) {
    double span = st->plot_x_max - st->plot_x_min;
    if (!(span > 0.0)) return;
    if (!isfinite(x) || x < st->plot_x_min || x > st->plot_x_max) return;
    int px = (int)lround(((x - st->plot_x_min) / span) * (double)(st->vp.plot_w - 1));
    if (px < 0) px = 0;
    if (px >= st->vp.plot_w) px = st->vp.plot_w - 1;
    static_assert(CALC_PLOT_MAX_SAMPLES <= 65535, "Trace anchor must fit in uint16_t");
    st->trace_exact_x = x;
    st->anchor_px = px;
    st->trace_px = px;
    st->plot_trace_mode = true;
}

static void showPlotAnalysis(CalcState *st, int slot, const CalcRootResult &r) {
    if (r.action == PLOT_INTEGRAL) {
        // Keep the bounds and result available for correction and reversal.
        // No Trace jump, interpolated point, history entry, or new Ans.
        if (st->popup != POPUP_INTEGRAL) return;
        char *answer = st->form_buf[2];
        if (r.found && !r.aborted) {
            char value[32];
            calc_decimal::format(value, r.integral, 8);
            answer[0] = '~';
            answer[1] = ' ';
            calcCopyStrSafe(answer+2, sizeof(st->form_buf[2])-2, value);
        } else {
            const char *why = r.aborted ? "Cancelled" :
                r.integral_status == INTEGRAL_DOMAIN ? "Domain error or pole" :
                r.integral_status == INTEGRAL_UNSUPPORTED ? "Try int() in Calc" :
                "Unresolved: check bounds";
            calcCopyStrSafe(answer, sizeof(st->form_buf[2]), why);
        }
        return;
    }
    if (r.aborted) {
        setToast(st, "Cancelled");
        return;
    }
    if (!r.found) {
        const char *err = r.action == PLOT_ROOT ? "No root found" :
                          r.action == PLOT_INTERSECTION ? "No intersection found" :
                          r.action == PLOT_SLOPE ? "No stable slope here" : "No stable extremum";
        setToast(st, err);
        return;
    }
    if (!st->plot_data[slot].is_implicit && !calcPlotRpnReady(st, slot)) {
        st->measured_slot = slot;
        st->measured_x = r.x;
        st->measured_y = r.y;
    }
    char sx[16], sy[16];
    calcFormatCompactNum(r.x, sx, sizeof(sx));
    if (r.action == PLOT_SLOPE) {
        calcFormatCompactNum(r.slope, sy, sizeof(sy));
        snprintf(st->scratch, sizeof(st->scratch), "f%d'(%s) = %s", slot + 1, sx, sy);
    } else {
        st->plot_trace_fn = slot;
        plotJumpTraceToX(st, r.x);
        calcFormatCompactNum(r.y, sy, sizeof(sy));
        const bool zh = (config_get_language() == LANG_CHINESE);
        const char *what = r.action == PLOT_ROOT ? (zh ? "零点" : "Root") :
                           r.action == PLOT_INTERSECTION ? (zh ? "交点" : "Isect") :
                           r.action == PLOT_MINIMUM ? (zh ? "极小" : "Min") : (zh ? "极大" : "Max");
        snprintf(st->scratch, sizeof(st->scratch), "%s x=%s y=%s", what, sx, sy);
    }
    setToast(st, st->scratch);
}

static void enterSysPlotMode(CalcState *st, const char *expr_override = NULL,
                             SysPlotKind kind = SYSPLOT_BODE, bool keep_kind = true);

static void runPlotAnalysis(CalcState *st, int action) {
    if (st == NULL) return;
    double a0 = st->plot_x_min;
    double b0 = st->plot_x_max;
    if (!(b0 > a0)) return;

    if (action == 5) { /* Jump to x=... */
        openJumpXPopup(st);
        return;
    }
    if (action == 6) { /* Window Setup */
        openPlotSetupPopup(st);
        return;
    }
    if (action == 7) { /* Value Table (NUM) */
        enterTableMode(st);
        return;
    }
    if (action == 9) { /* Bode / RLocus / Nyquist */
        enterSysPlotMode(st);
        return;
    }

    int fk = calcPlotSlotEnabled(st, st->plot_trace_fn) ? st->plot_trace_fn : calcFirstActivePlotSlot(st);
    if (fk < 0) {
        setToast(st, "No active curve");
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    st->plot_trace_fn = fk;

    if (action == 8) {
        openIntegral(st, fk);
        return;
    }
    const CalcPlotAction op = static_cast<CalcPlotAction>(action);
    const bool intersection = op == PLOT_INTERSECTION;
    CalcRootResult direct{};
    const bool measure = op == PLOT_SLOPE || op == PLOT_MINIMUM || op == PLOT_MAXIMUM;
    int fj = intersection ? nextActivePlotSlot(st, fk, 1) : fk;
    if (st->plot_pending || st->plot_compile_queue != 0U || st->engine.isBusy()) {
        setToast(st, "Wait for calculation");
    } else if (!calcPlotSamplesMatchView(st, fk)) {
        setToast(st, "Active curve invalid");
    } else if (intersection && (fj < 0 || fj == fk || !calcPlotSamplesMatchView(st, fj))) {
        setToast(st, "Enable 2+ curves in SYMB");
    } else if (intersection && st->plot_data[fk].is_implicit && st->plot_data[fj].is_implicit) {
        setToast(st, "Need 1 explicit y=f(x)");
    } else if (measure && (st->plot_data[fk].is_implicit || st->engine.isImplicitPlot(fk))) {
        setToast(st, "Use explicit y=f(x)");
    } else if (!measure && calcPlotRpnReady(st, fk) && (!intersection || calcPlotRpnReady(st, fj)) &&
               st->engine.tryDirectRoot(intersection, fk, fj, st->deg_mode, a0, b0, calcTraceX(st), direct)) {
        // A bounded inverse verified with the original RPN needs no CAS
        // round trip. A following NUM in this key batch sees the new x.
        showPlotAnalysis(st, fk, direct);
    } else if (measure && calcPlotRpnReady(st, fk)) {
        showPlotAnalysis(st, fk, st->engine.measureFastPlot(
            op, st->plot_data[fk], st->deg_mode, calcTraceX(st)));
    } else {
        const double near_x = calcTraceX(st);
        st->plot_root_slot1 = fk;
        st->plot_root_slot2 = fj;
        // Only the worker may touch Giac; measure the actual curve function.
        const bool sent = measure
            ? st->engine.beginPlotMeasure(op, fk, st->deg_mode, a0, b0, near_x)
            : st->engine.beginPlotRootForSlots(intersection, fk, fj, st->deg_mode, a0, b0, near_x);
        if (sent) {
            st->follow_root = true;
            setToast(st, measure ? "Measuring..." :
                     intersection ? "Finding intersect..." : "Finding root...");
        } else setToast(st, "CAS unavailable");
    }
    st->dirty_mask = CALC_DIRTY_FULL;
}

double calcNiceGridStep(double span, int target_lines) {
    if (!(span > 0.0) || !isfinite(span) || target_lines <= 0) return 1.0;
    double raw = span / (double)target_lines;
    if (!(raw > 0.0) || !isfinite(raw)) return 1.0;
    double p10 = pow(10.0, floor(log10(raw)));
    if (!(p10 > 0.0) || !isfinite(p10)) return 1.0;
    double norm = raw / p10;
    double nice;
    if (norm <= 1.5) nice = 1.0;
    else if (norm <= 3.5) nice = 2.0;
    else if (norm <= 7.5) nice = 5.0;
    else nice = 10.0;
    return nice * p10;
}

bool calcPlotMapY(const CalcState *st, double y, double y_min, double y_max, int *py_out) {
    if (st == NULL || py_out == NULL || !isfinite(y)) return false;
    double span = y_max - y_min;
    if (!(span > 0.0) || !isfinite(span)) return false;
    double t = (y_max - y) / span;
    if (t < -4.0) t = -4.0;
    if (t > 5.0) t = 5.0;
    *py_out = (int)lround(t * (double)(st->vp.plot_h - 1));
    return true;
}

static inline int calcFastPlotRound_unused(double v) {
    // Cancellation in clipped high-dynamic-range segments can overshoot.
    if (!(v > -32768.0)) return -32768;
    if (v > 32768.0) return 32768;
    return (v >= 0.0) ? (int)(v + 0.5) : (int)(v - 0.5);
}


static void closePopup(CalcState *st) {
    if (st == NULL) return;
    noteClearShift();
    st->ee_eval_active = false;
    st->popup = POPUP_NONE;
    st->dirty_mask = CALC_DIRTY_FULL;
}

CalcEditor *calcActiveEditor(CalcState *st, int *vis_chars_out) {
    if ((st->mode == MODE_SYMB || st->mode == MODE_PLOT) && st->plot_editing_fx) {
        if (vis_chars_out != NULL) *vis_chars_out = st->vp.symb_vis_chars;
        return &st->plot_edit;
    }
    if (vis_chars_out != NULL) *vis_chars_out = st->vp.ed_vis_chars;
    return &st->editor;
}

static void returnToCalc(CalcState *st) {
    closePopup(st);
    noteClearAlpha();
    st->plot_editing_fx = false;
    st->mode = MODE_CALC;
    st->hist_focus = -1;
    st->hist_hscroll = 0;
    resetCursorBlink(st);
    noteRefreshInd(false);
}

static void enterSymbMode(CalcState *st) {
    if (st == NULL) return;
    closePopup(st);
    noteClearShift();
    noteClearAlpha();
    st->hist_focus = -1;
    st->mode = MODE_SYMB;
    st->plot_editing_fx = false;
    if (st->symb_sel < 0 || st->symb_sel >= CALC_PLOT_SLOTS) st->symb_sel = 0;
    st->dirty_mask = CALC_DIRTY_FULL;
}

// Every entry path (including setup, history and SYMB) needs current samples.
static bool requirePlotSlot(CalcState *st) {
    if (!calcPlotSlotEnabled(st, st->plot_trace_fn)) {
        st->plot_trace_fn = calcFirstActivePlotSlot(st);
        st->plot_trace_branch = 0;
    }
    if (st->plot_trace_fn >= 0) return true;
    enterSymbMode(st);
    setToast(st, "Enter or enable a curve");
    return false;
}

static void enterTableMode(CalcState *st, bool explicit_setup) {
    closePopup(st);
    noteClearShift(); noteClearAlpha();
    st->hist_focus = -1;
    if (!requirePlotSlot(st)) return;
    if (!explicit_setup && st->mode == MODE_PLOT && st->plot_trace_mode) {
        const double x = calcTraceX(st); // includes off-pixel exact roots and Jump X
        if (!usableTable(x, calcTableStep(st))) {
            setToast(st, "Trace x needs larger dx: SH+NUM");
            return;
        }
        st->table_x0 = x;
        st->table_row = 0;
    }
    if (st->mode != MODE_TABLE) st->table_detail = false;
    if (st->mode != MODE_TABLE || !calcPlotSlotEnabled(st, st->table_fn)) {
        tableChoose(st, st->mode == MODE_SYMB && calcPlotSlotEnabled(st, st->symb_sel) ?
                        st->symb_sel : st->plot_trace_fn);
    }
    st->mode = MODE_TABLE;
    resamplePlot(st);
}

// A table row may lie outside the old graph. Recenter only when necessary,
// and reject unrepresentable windows without destroying either view.
static void tableToPlot(CalcState *st) {
    const double x = calcTableX(st);
    const bool outside = x < st->plot_x_min || x > st->plot_x_max;
    const double half = (st->plot_x_max - st->plot_x_min) * 0.5;
    if (!isfinite(x) || (outside && !usableAxis(x - half, x + half, st->vp.plot_w))) {
        setToast(st, "X needs a wider window");
        return;
    }
    if (!requirePlotSlot(st)) return;
    if (outside) {
        st->plot_x_min = x - half;
        st->plot_x_max = x + half;
    }
    if (calcPlotSlotEnabled(st, st->table_fn) && st->plot_trace_fn != st->table_fn) {
        st->plot_trace_fn = st->table_fn;
        st->plot_trace_branch = 0;
    }
    st->mode = MODE_PLOT;
    plotJumpTraceToX(st, x);
    resamplePlot(st);
}

static bool ensureSysPlot(CalcState *st) {
    if (st == NULL) return false;
    if (st->sys_plot != NULL) return true;
    st->sys_plot = new (std::nothrow) SysPlotSession();
    if (st->sys_plot == NULL) {
        setToast(st, "Out of memory");
        return false;
    }
    memset(st->sys_plot, 0, sizeof(*st->sys_plot));
    st->sys_plot->kind = SYSPLOT_BODE;
    const SysTfPreset *p0 = calcSysPresetGet(0);
    calcCopyStrSafe(st->sys_plot->expr, sizeof(st->sys_plot->expr),
                (p0 != NULL) ? p0->expr : "10/(s*(s+1)*(s+5))");
    calcSysParseTf(st->sys_plot->expr, &st->sys_plot->tf, NULL, 0);
    return true;
}

static void recomputeSysPlot(CalcState *st, bool reset_view) {
    if (st == NULL || st->sys_plot == NULL || !st->sys_plot->tf.valid) return;
    SysPlotSession *sp = st->sys_plot;
    if (reset_view) {
        sp->bode_lmin = 0.0;
        sp->bode_lmax = 0.0;
        sp->plane_custom = false;
    }
    if (sp->kind == SYSPLOT_BODE) {
        calcSysComputeBode(sp->tf, sp->bode_lmin, sp->bode_lmax, &sp->bode);
        sp->bode_lmin = sp->bode.log_w_min;
        sp->bode_lmax = sp->bode.log_w_max;
        if (reset_view) sp->trace_idx = SYS_BODE_N / 2;
        if (sp->trace_idx >= SYS_BODE_N) sp->trace_idx = SYS_BODE_N - 1;
    } else if (sp->kind == SYSPLOT_RLOCUS) {
        calcSysComputeRlocus(sp->tf, st->vp.pixel_aspect(), &sp->rlocus);
        if (!sp->plane_custom) {
            sp->plane_xmin = sp->rlocus.x_min;
            sp->plane_xmax = sp->rlocus.x_max;
            sp->plane_ymin = sp->rlocus.y_min;
            sp->plane_ymax = sp->rlocus.y_max;
        }
        if (reset_view) {
            sp->trace_idx = SYS_RL_STEPS / 3;
            sp->rl_branch = 0;
        }
        if (sp->trace_idx >= SYS_RL_STEPS) sp->trace_idx = SYS_RL_STEPS - 1;
        if (sp->rlocus.n_branches > 0 && sp->rl_branch >= sp->rlocus.n_branches) {
            sp->rl_branch = 0;
        }
    } else {
        calcSysComputeNyquist(sp->tf, st->vp.pixel_aspect(), &sp->nyq);
        if (!sp->plane_custom) {
            sp->plane_xmin = sp->nyq.x_min;
            sp->plane_xmax = sp->nyq.x_max;
            sp->plane_ymin = sp->nyq.y_min;
            sp->plane_ymax = sp->nyq.y_max;
        }
        if (reset_view) sp->trace_idx = SYS_NYQ_N / 2;
        if (sp->trace_idx >= SYS_NYQ_N) sp->trace_idx = SYS_NYQ_N - 1;
    }
}

static void enterSysPlotMode(CalcState *st, const char *expr_override,
                             SysPlotKind kind, bool keep_kind) {
    if (st == NULL || !ensureSysPlot(st)) return;
    SysPlotSession *sp = st->sys_plot;
    if (!keep_kind) sp->kind = kind;

    const char *src = expr_override;
    if (src == NULL || src[0] == '\0') {
        if (calcUseNaturalEditor(st)) syncNatToLinear(st);
        if (calcSysExprUsesS(st->editor.buf)) src = st->editor.buf;
        else if (st->hist_focus >= 0 && st->hist_focus < st->hist_count &&
                 calcSysExprUsesS(st->hist[st->hist_focus].expr)) {
            src = st->hist[st->hist_focus].expr;
        } else if (calcSysExprUsesS(st->plot_expr[0])) {
            src = st->plot_expr[0];
        }
    }

    if (src != NULL && src[0] != '\0') {
        char err[64];
        if (calcSysParseTf(src, &sp->tmp_tf, err, sizeof(err), (config_get_language() == LANG_CHINESE))) {
            calcCopyStrSafe(sp->expr, sizeof(sp->expr), src);
            sp->tf = sp->tmp_tf;
        } else if (expr_override != NULL) {
            setToast(st, err[0] ? err : "Invalid G(s)");
        }
    }

    closePopup(st);
    noteClearShift();
    noteClearAlpha();
    st->hist_focus = -1;
    st->plot_editing_fx = false;
    st->mode = MODE_SYSPLOT;
    recomputeSysPlot(st, true);
    st->dirty_mask = CALC_DIRTY_FULL;
}

static void openSysPlotTfPopup(CalcState *st) {
    if (st == NULL || !ensureSysPlot(st)) return;
    closePopup(st);
    noteClearShift();
    noteClearAlpha();
    st->sys_plot->editing_tf = true;
    st->sys_plot->preset_sel = 0;
    calcCopyStrSafe(st->sys_plot->edit_buf, sizeof(st->sys_plot->edit_buf), st->sys_plot->expr);
    st->popup = POPUP_SYSPLOT_TF;
    st->dirty_mask = CALC_DIRTY_FULL;
}

static void openSysPlotInfoPopup(CalcState *st) {
    if (st == NULL || st->sys_plot == NULL) return;
    SysPlotSession *sp = st->sys_plot;
    sp->info_n_poles = calcSysPolyRoots(sp->tf.den, sp->info_poles);
    sp->info_n_zeros = calcSysPolyRoots(sp->tf.num, sp->info_zeros);
    if (sp->kind == SYSPLOT_BODE) {
        sp->info_has_pm = sp->bode.has_pm;
        sp->info_w_gc = sp->bode.w_gc;
        sp->info_pm_deg = sp->bode.pm_deg;
        sp->info_has_gm = sp->bode.has_gm;
        sp->info_w_pc = sp->bode.w_pc;
        sp->info_gm_db = sp->bode.gm_db;
    } else {
        SysBodeData *bd = new (std::nothrow) SysBodeData();
        if (bd != NULL) {
            calcSysComputeBode(sp->tf, 0.0, 0.0, bd);
            sp->info_has_pm = bd->has_pm;
            sp->info_w_gc = bd->w_gc;
            sp->info_pm_deg = bd->pm_deg;
            sp->info_has_gm = bd->has_gm;
            sp->info_w_pc = bd->w_pc;
            sp->info_gm_db = bd->gm_db;
            delete bd;
        }
    }
    closePopup(st);
    noteClearShift();
    noteClearAlpha();
    st->popup = POPUP_SYSPLOT_INFO;
    st->dirty_mask = CALC_DIRTY_FULL;
}

static void enterPlotMode(CalcState *st) {
    if (st == NULL) return;
    if (calcUseNaturalEditor(st)) syncNatToLinear(st);
    const char *candidate = st->hist_focus >= 0 && st->hist_focus < st->hist_count
                                ? st->hist[st->hist_focus].expr : st->editor.buf;
    const char *c_trim = candidate;
    while (*c_trim == ' ') ++c_trim;
    if (*c_trim != '\0' && calcSysExprUsesS(c_trim)) {
        enterSysPlotMode(st, c_trim);
        return;
    }
    if (*c_trim == '\0' && calcPlotSlotEnabled(st, 0) && calcSysExprUsesS(st->plot_expr[0])) {
        enterSysPlotMode(st, st->plot_expr[0]);
        return;
    }
    closePopup(st);
    noteClearShift();
    noteClearAlpha();
    st->hist_focus = -1;
    st->mode = MODE_PLOT;
    st->plot_editing_fx = false;
    st->plot_trace_mode = true;
    st->trace_exact_x = NAN;
    st->plot_trace_branch = 0;

    // Import only an explicit choice. Disabled slots still belong to the user.
    while (*candidate == ' ') ++candidate;
    if (!*candidate || strstr(candidate, ":=") || strchr(candidate, '[')) candidate = NULL;

    if (candidate != NULL) {
        int target = -1;
        for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
            if (st->plot_expr[s][0] != '\0' && strcmp(st->plot_expr[s], candidate) == 0) {
                target = s;
                break;
            }
        }
        if (target < 0) {
            for (int s = 0; s < CALC_PLOT_SLOTS; ++s) {
                if (!st->plot_expr[s][0]) { target = s; break; }
            }
            if (target < 0) {
                enterSymbMode(st);
                setToast(st, "Slots full - clear one first");
                return;
            }
            calcCopyStrSafe(st->plot_expr[target], sizeof(st->plot_expr[target]), candidate);
            invalidatePlotSlot(st, target);
            st->plot_autocenter_pending = !st->plot_y_fitted;
        }
        st->plot_enabled[target] = true;
        st->plot_trace_fn = target;
    }
    if (requirePlotSlot(st)) resamplePlot(st);
}

static void zoomPlot(CalcState *st, double factor) {
    if (st == NULL) return;
    double cx = st->plot_x_min + 0.5 * (st->plot_x_max - st->plot_x_min);
    double cy = st->plot_y_min + 0.5 * (st->plot_y_max - st->plot_y_min);

    if (st->plot_trace_mode) {
        double tx = cx;
        double ty = cy;
        if (calcPlotGetTracePoint(st, &tx, &ty)) {
            cx = tx;
            if (ty >= st->plot_y_min && ty <= st->plot_y_max) {
                cy = ty;
            }
        } else {
            cx = tx;
        }
    }

    double hx = 0.5 * (st->plot_x_max - st->plot_x_min) * factor;
    double hy = 0.5 * (st->plot_y_max - st->plot_y_min) * factor;
    if (hx < 1e-6) hx = 1e-6;
    if (hx > 1e8) hx = 1e8;
    if (hy < 1e-6) hy = 1e-6;
    if (hy > 1e8) hy = 1e8;

    if (!usableAxis(cx - hx, cx + hx, st->vp.plot_w) || !usableAxis(cy - hy, cy + hy, st->vp.plot_h)) {
        setToast(st, "Zoom: range/precision limit");
        return;
    }
    st->plot_x_min = cx - hx;
    st->plot_x_max = cx + hx;
    st->plot_y_min = cy - hy;
    st->plot_y_max = cy + hy;
    if (st->plot_trace_mode) {
        // Even-width LCD: resetting to the sample under column 128
        // would walk a stationary cursor by half a pixel on every zoom.
        plotJumpTraceToX(st,cx);
    } else st->trace_exact_x = NAN; // Pan zoom changed the abscissa scale.
    st->plot_y_fitted = false;
    st->plot_autofit_pending = st->plot_autocenter_pending = false;
    resamplePlot(st);
}

// Async CAS Evaluation Helpers

static bool startEval(CalcState *st, const char *expr, bool approx) {
    if (st == NULL || expr == NULL) return false;
    bool from_editor = expr == st->editor.buf;
    while (*expr == ' ') expr++;
    if (*expr == '\0') return false;

    if (!st->engine.isReady()) {
        setToast(st, "CAS initializing...");
        return false;
    }
    if (st->eval_pending || st->engine.isBusy()) {
        setToast(st, "Busy - press [ON] to cancel");
        return false;
    }

    st->engine.setNumberDisplay(config_get_calc_digits(), config_get_calc_scientific());
    if (st->engine.beginEval(expr, approx, st->deg_mode)) {
        calcCopyStrSafe(st->pending_expr, sizeof(st->pending_expr), expr);
        retireResultView(st);
        st->eval_pending = true;
        st->eval_from_editor = from_editor;
    } else {
        st->eval_pending = false;
        setToast(st, "CAS engine busy");
    }
    noteRefreshInd(false);
    st->dirty_mask |= (CALC_DIRTY_TOP | CALC_DIRTY_HIST | CALC_DIRTY_ED);
    return st->eval_pending;
}

// F<>D is a display command, never a mode change, eval or history edit.
// The engine supplied both strings at the original evaluation. In DEC the
// second may be a genuine exact form; never rationalise rounded text.
static bool toggleResultView(CalcState *st, int idx) {
    if (st->eval_pending || st->engine.isBusy()) {
        setToast(st,"F<>D: wait for result");
        return false;
    }
    if (idx<0 || idx>=st->hist_count) {
        setToast(st,"F<>D: calculate a result first");
        return false;
    }
    auto &e=st->hist[idx];
    if (idx!=st->hist_count-1 || e.view==CalcHistoryText::View::Archived) {
        setToast(st,idx!=st->hist_count-1 ? "F<>D: latest result only" : "F<>D: need a new result");
        return false;
    }
    if (e.matrix==MatrixPreview::Ready) {
        e.view=e.view==CalcHistoryText::View::Original ? CalcHistoryText::View::Other
                                                     : CalcHistoryText::View::Original;
        if (e.is_error) st->dirty_mask|=CALC_DIRTY_SOFT;
    } else if (!e.toggle(e.view)) {
        const char *why=e.is_approx ? "F<>D: no exact form saved" : "F<>D: no alternate form";
        switch (e.matrix) {
        case MatrixPreview::NoExact: why="F<>D: no exact form saved"; break;
        case MatrixPreview::Shape: why="F<>D: up to 8x8 or 24 real items"; break;
        case MatrixPreview::Unsupported: why="F<>D: simple real cells only"; break;
        case MatrixPreview::TooLong: why="F<>D: preview too long"; break;
        case MatrixPreview::Range: why="F<>D: unstable or out of range"; break;
        case MatrixPreview::NoChange: why="F<>D: already numeric"; break;
        default: break;
        }
        setToast(st,why);
        return false;
    }
    // A panned input, toast or modal also needs pixels outside the answer.
    const bool isolated=st->mode==MODE_CALC && st->popup==POPUP_NONE &&
                        !st->hist_hscroll && !st->toast_until_ms;
    st->hist_hscroll=0;
    st->toast_until_ms=0;
    st->dirty_mask|=isolated ? CALC_DIRTY_RESULT : CALC_DIRTY_HIST;
    return true;
}

static void handleResultView(CalcState *st) {
    toggleResultView(st,st->hist_focus<0 ? st->hist_count-1 : st->hist_focus);
}

static void refreshCatalogFilter(CalcState *st) {
    if (st == NULL) return;
    st->cat_match_count = calcCatalogFilter(st->cat_id, st->cat_query, st->cat_matches, 140);
    st->popup_sel = 0;
    st->cat_scroll = 0;
}

static void openCatalogPopup(CalcState *st) {
    if (st == NULL) return;
    noteClearShift();
    st->popup = POPUP_CATALOG;
    st->cat_id = CAT_ALL;
    st->cat_query[0] = '\0';
    st->cat_query_len = 0;
    refreshCatalogFilter(st);
    st->dirty_mask = CALC_DIRTY_FULL;
}

static void refreshEeFilter(CalcState *st) {
    st->ee.match_count = calcEeFilter(st->ee.cat_id, st->ee.query, st->ee.matches,
                                      (int)(sizeof(st->ee.matches) / sizeof(st->ee.matches[0])));
    st->popup_sel = 0;
    st->ee.scroll = 0;
}

static void openEePopup(CalcState *st) {
    if (st == NULL) return;
    closePopup(st);
    noteClearShift();
    noteClearAlpha();
    memset(&st->ee, 0, sizeof(st->ee));
    st->ee.cat_id = EE_CAT_ALL;
    st->ee.active_idx = -1;
    st->ee.solve_target = -1;
    st->popup = POPUP_EE;
    refreshEeFilter(st);
    st->dirty_mask = CALC_DIRTY_FULL;
}

static void loadEeDefaults(CalcState *st, const EeFormulaEntry *e) {
    if (st == NULL || e == NULL) return;
    for (int i = 0; i < EE_MAX_PARAMS; i++) {
        st->ee.fields[i][0] = '\0';
        if (i < e->param_count && e->params[i].def_val != NULL) {
            calcCopyStrSafe(st->ee.fields[i], sizeof(st->ee.fields[i]), e->params[i].def_val);
        }
    }
    st->ee.result_banner[0] = '\0';
    st->ee.result_raw[0] = '\0';
    st->ee.last_expr[0] = '\0';
    st->ee.solve_ok = false;
    st->ee.solve_target = -1;
}

static void insertEeFormulaIntoCalc(CalcState *st, const EeFormulaEntry *e) {
    if (st == NULL || e == NULL) return;
    char built[CALC_EXPR_MAX];
    const char *text = (e->kind == EE_KIND_CONST) ? e->expr : e->pretty;
    if (e->kind == EE_KIND_TMPL &&
        calcEeBuildSolveExpr(e, NULL, 0, built, sizeof(built), NULL, NULL, 0)) {
        text = built;
    }
    int vis_chars = st->vp.ed_vis_chars;
    CalcEditor *ed = calcActiveEditor(st, &vis_chars);
    closePopup(st);
    noteClearAlpha();
    st->hist_focus = -1;
    if (calcUseNaturalEditor(st) && ed == &st->editor) {
        if (!insertMainEditorParsed(st, text)) setToast(st, "Editor full");
    } else if (!editorInsert(ed, text, 0, vis_chars)) {
        setToast(st, "Editor full");
    }
    resetCursorBlink(st);
}

static void openEeSolvePopup(CalcState *st, int formula_idx) {
    const EeFormulaEntry *e = calcEeGet(formula_idx);
    if (st == NULL || e == NULL) return;
    if (e->kind == EE_KIND_CONST) {
        insertEeFormulaIntoCalc(st, e);
        return;
    }
    st->ee.active_idx = formula_idx;
    st->ee.field_sel = 0;
    st->ee.field_scroll = 0;
    st->ee.solve_pending = false;
    loadEeDefaults(st, e);
    /* Focus first empty field if any (typically LHS params[0] for EQ) */
    for (int i = 0; i < e->param_count; i++) {
        if (st->ee.fields[i][0] == '\0') {
            st->ee.field_sel = (uint8_t)i;
            break;
        }
    }
    noteClearShift();
    noteClearAlpha();
    st->popup = POPUP_EE_SOLVE;
    st->dirty_mask = CALC_DIRTY_FULL;
}

static void triggerEeSolve(CalcState *st) {
    if (st == NULL) return;
    const EeFormulaEntry *e = calcEeGet(st->ee.active_idx);
    if (e == NULL) return;
    if (st->engine.isBusy()) {
        setToast(st, "Wait for CAS");
        return;
    }
    if (!st->engine.isReady()) {
        setToast(st, "CAS starting...");
        return;
    }
    const char *ptrs[EE_MAX_PARAMS];
    for (int i = 0; i < EE_MAX_PARAMS; i++) ptrs[i] = st->ee.fields[i];

    char expr[CALC_EXPR_MAX];
    char err[64];
    int target = -1;
    if (!calcEeBuildSolveExpr(e, ptrs, (int)st->ee.field_sel, expr, sizeof(expr),
                              &target, err, sizeof(err), (config_get_language() == LANG_CHINESE))) {
        calcCopyStrSafe(st->ee.result_banner, sizeof(st->ee.result_banner),
                    err[0] ? err : ("Invalid input"));
        st->ee.solve_ok = false;
        st->dirty_mask |= CALC_DIRTY_POPUP;
        return;
    }

    calcCopyStrSafe(st->ee.last_expr, sizeof(st->ee.last_expr), expr);
    calcCopyStrSafe(st->pending_expr, sizeof(st->pending_expr), expr);
    st->ee.solve_target = (int8_t)target;
    st->ee.solve_ok = false;
    st->ee.result_banner[0] = '\0';
    st->ee.result_raw[0] = '\0';

    /* Always evaluate EE formulas in RAD mode (all angle formulas use explicit *180/pi). */
    st->engine.setNumberDisplay(config_get_calc_digits(), config_get_calc_scientific());
    if (st->engine.beginEval(expr, false, false)) {
        st->eval_pending = true;
        st->eval_from_editor = false;
        st->ee_eval_active = true;
        st->ee.solve_pending = true;
        noteRefreshInd(false);
        st->dirty_mask |= (CALC_DIRTY_TOP | CALC_DIRTY_POPUP | CALC_DIRTY_SOFT);
    } else {
        setToast(st, "CAS busy");
    }
}

static void triggerEePlot(CalcState *st) {
    if (st == NULL) return;
    const EeFormulaEntry *e = calcEeGet(st->ee.active_idx);
    if (e == NULL || e->plot_f1 == NULL) return;

    const char *ptrs[EE_MAX_PARAMS];
    for (int i = 0; i < EE_MAX_PARAMS; i++) ptrs[i] = st->ee.fields[i];

    char f1[CALC_EXPR_MAX];
    char f2[CALC_EXPR_MAX];
    char err[64];
    double xmin = 0.0, xmax = 10.0;
    if (!calcEeBuildPlotExprs(e, ptrs, f1, sizeof(f1), f2, sizeof(f2),
                              &xmin, &xmax, err, sizeof(err), (config_get_language() == LANG_CHINESE))) {
        calcCopyStrSafe(st->ee.result_banner, sizeof(st->ee.result_banner),
                    err[0] ? err : ("Cannot plot"));
        st->dirty_mask |= CALC_DIRTY_POPUP;
        return;
    }

    /* EE Bode phase and step responses expect radians. */
    if (st->deg_mode) {
        st->deg_mode = false;
        config_set_calc_deg(false);
    }
    calcCopyStrSafe(st->plot_expr[0], sizeof(st->plot_expr[0]), f1);
    st->plot_enabled[0] = true;
    invalidatePlotSlot(st, 0);
    if (f2[0] != '\0') {
        calcCopyStrSafe(st->plot_expr[1], sizeof(st->plot_expr[1]), f2);
        st->plot_enabled[1] = true;
        invalidatePlotSlot(st, 1);
    } else {
        st->plot_enabled[1] = false;
    }
    st->plot_enabled[2] = false;
    st->plot_enabled[3] = false;

    st->plot_x_min = xmin;
    st->plot_x_max = xmax;
    st->plot_y_fitted = false;
    st->plot_autofit_pending = true;
    st->plot_autocenter_pending = false;
    st->plot_trace_fn = 0;
    st->trace_px = st->vp.plot_w / 2;
    st->trace_exact_x = NAN;

    closePopup(st);
    noteClearAlpha();
    enterPlotMode(st);
    setToast(st, f2[0] ? "f1:Mag(dB) f2:Phase(deg)" : "EE curve plotted");
}

static void openVarsPopup(CalcState *st) {
    if (st == NULL) return;
    noteClearShift();
    if (!st->engine.isReady() || st->engine.isBusy() || st->vars_pending ||
        st->purge_pending || !st->engine.beginListVars()) {
        setToast(st, "Wait for CAS");
        return;
    }
    st->vars_pending = true;
    st->vars_list.count = 0;
    st->popup = POPUP_VARS;
    st->popup_sel = 0;
    st->vars_scroll = 0;
    st->dirty_mask = CALC_DIRTY_FULL;
}

static void resetPrettyView(CalcState *st) {
    st->pretty_pan_x = st->pretty_pan_y = 0;
    st->pretty_bounds = {};
    st->dirty_mask = CALC_DIRTY_FULL;
}

static void openPrettyPopup(CalcState *st, int hist_idx) {
    if (st == NULL || st->hist_count <= 0) {
        setToast(st, "No result to view");
        return;
    }
    if (hist_idx < 0 || hist_idx >= st->hist_count) {
        hist_idx = st->hist_count - 1;
    }
    closePopup(st);
    noteClearShift();
    st->popup = POPUP_PRETTY;
    st->pretty_hist_idx = hist_idx;
    st->pretty_view_mode = 0;
    resetPrettyView(st);
}

static void revealGridRow(GridEditor &ed, int list_vis_rows) {
    if (ed.r < ed.scroll) ed.scroll = ed.r;
    if (ed.r >= ed.scroll + list_vis_rows) ed.scroll = ed.r - (list_vis_rows - 1);
}

static bool requestGrid(CalcState *st, CalcGridCommand cmd, bool omit = false) {
    GridEditor &ed = st->grid;
    const CalcGrid &g = ed.data;
    if (cmd == GRID_SAVE && !g.matrix && !omit) {
        // ENTER after the last value adds an optional empty tail. A blank
        // *before* data instead moves every later X/Y pair up by one row.
        // Keep the historical packing rule only after explicit confirmation.
        int last = g.rows;
        while (last && !g.cells[last-1][0]) --last;
        if (!last) {
            ed.after_save = 0;
            setToast(st, "List empty - enter a value");
            return false;
        }
        for (int i=0; i<last; ++i) if (!g.cells[i][0]) {
            ed.r = i;
            revealGridRow(ed, st->vp.list_vis_rows);
            ed.confirm = GRID_PROMPT_OMIT;
            ed.omit_shown = false;
            st->dirty_mask = CALC_DIRTY_FULL;
            return false;
        }
    }
    ed.data.cmd = cmd;
    if (!st->engine.beginGrid(ed.data, st->deg_mode)) {
        ed.after_save = 0;
        setToast(st, "Wait for CAS");
        return false;
    }
    ed.pending = true;
    st->dirty_mask = CALC_DIRTY_FULL;
    return true;
}

static void openGrid(CalcState *st, bool matrix) {
    closePopup(st);
    st->grid = GridEditor{};
    st->grid.data.matrix = matrix;
    st->grid.data.slot = st->last_slot[matrix];
    if (!requestGrid(st, GRID_INDEX)) return;
    noteClearAlpha();
    st->popup = matrix ? POPUP_MATRIX : POPUP_LIST;
    st->toast_until_ms = 0;
}

static void openCharsPopup(CalcState *st, CalcCharPalette palette = CalcCharPalette::Standard) {
    if (st == NULL) return;
    closePopup(st);
    noteClearShift();
    st->char_palette = palette;
    st->popup = POPUP_CHARS;
    st->popup_sel = 0;
    st->dirty_mask = CALC_DIRTY_FULL;
}

static void formatSetupValue(double v, char *out, size_t size) {
    // Keep simple decimals readable and preserve the original double on OK.
    char value[32];
    calc_decimal::format(value, v, 12);
    if (strtod(value, NULL) != v) calc_decimal::format(value, v, 17);
    calcCopyStrSafe(out, size, value);
}

static void openPlotSetupPopup(CalcState *st) {
    if (st == NULL) return;
    closePopup(st);
    noteClearShift();
    st->popup = POPUP_PLOT_SETUP;
    st->form_sel = 0;
    formatSetupValue(st->plot_x_min, st->form_buf[0], sizeof(st->form_buf[0]));
    formatSetupValue(st->plot_x_max, st->form_buf[1], sizeof(st->form_buf[1]));
    formatSetupValue(st->plot_y_min, st->form_buf[2], sizeof(st->form_buf[2]));
    formatSetupValue(st->plot_y_max, st->form_buf[3], sizeof(st->form_buf[3]));
    st->dirty_mask = CALC_DIRTY_FULL;
}

static void openNumSetupPopup(CalcState *st) {
    if (st == NULL) return;
    closePopup(st);
    noteClearShift();
    st->popup = POPUP_NUM_SETUP;
    st->form_sel = 0;
    double x = st->mode == MODE_PLOT && st->plot_trace_mode ? calcTraceX(st) : calcTableX(st);
    formatSetupValue(x, st->form_buf[0], sizeof(st->form_buf[0]));
    double step = calcTableStep(st);
    formatSetupValue(step, st->form_buf[1], sizeof(st->form_buf[1]));
    st->dirty_mask = CALC_DIRTY_FULL;
}

// A clean, settled graph can keep its image under a new overlay.
bool calcCanOverlayPlot(const CalcState *st) {
    const int slot = st->plot_trace_fn;
    return st->mode==MODE_PLOT && st->popup==POPUP_NONE && !st->toast_until_ms &&
        !(st->dirty_mask & ~CALC_DIRTY_TOP) && !st->plot_pending && !st->plot_compile_queue &&
        !st->engine.isBusy() && calcPlotSlotEnabled(st,slot) && calcPlotSamplesMatchView(st,slot);
}

static void openIntegral(CalcState *st, int slot) {
    if (st->plot_pending || st->plot_compile_queue || st->engine.isBusy())
        setToast(st, "Wait for calculation");
    else if (!calcPlotSamplesMatchView(st, slot))
        setToast(st, "Active curve invalid");
    else if (st->plot_data[slot].is_implicit || st->engine.isImplicitPlot(slot))
        setToast(st, "Use explicit y=f(x)");
    else if (!calcPlotRpnReady(st, slot))
        setToast(st, "Use Calc int(expr,x,a,b)");
    else {
        const bool clean = calcCanOverlayPlot(st);
        st->popup = POPUP_INTEGRAL;
        st->form_sel = 0;
        st->toast_until_ms = 0;
        st->follow_root = false;
        st->plot_root_slot1 = slot;
        formatSetupValue(st->plot_x_min, st->form_buf[0], sizeof(st->form_buf[0]));
        formatSetupValue(st->plot_x_max, st->form_buf[1], sizeof(st->form_buf[1]));
        st->form_buf[2][0] = 0;
        st->dirty_mask = clean ? CALC_DIRTY_TOP | CALC_DIRTY_POPUP | CALC_DIRTY_SOFT : CALC_DIRTY_FULL;
        return;
    }
    st->dirty_mask = CALC_DIRTY_FULL;
}

static void openJumpXPopup(CalcState *st) {
    if (st == NULL) return;
    const bool clean = calcCanOverlayPlot(st);
    noteClearShift();
    st->popup = POPUP_JUMP_X;
    st->form_sel = 0;
    st->form_buf[0][0] = '\0';
    st->dirty_mask = clean ? CALC_DIRTY_TOP | CALC_DIRTY_POPUP | CALC_DIRTY_SOFT : CALC_DIRTY_FULL;
}



static void openModesPopup(CalcState *st) {
    if (st == NULL) return;
    closePopup(st);
    noteClearShift();
    st->popup = POPUP_MODES;
    st->popup_sel = 0;
    st->dirty_mask = CALC_DIRTY_FULL;
}

static void openHelpPopup(CalcState *st) {
    if (st == NULL) return;
    closePopup(st);
    noteClearShift();
    st->popup = POPUP_HELP;
    st->help_page = 0;
    st->dirty_mask = CALC_DIRTY_FULL;
}




// ---------------------------------------------------------------------------
// Semantic Event Input Handlers (hardware-independent)
// ---------------------------------------------------------------------------

static inline int eventDigitIndex(const flint::input::CalcEvent &ev) {
    return (ev.kind == flint::input::CalcEventKind::QuickIndex && ev.arg < 10U)
               ? static_cast<int>(ev.arg)
               : -1;
}

static bool handleSimpleCellInput(CalcState *st, char *buf, size_t cap,
                                  const flint::input::CalcEvent &ev) {
    using flint::input::CalcEventKind;
    using flint::input::CalcMathAction;
    if (buf == NULL || cap < 2U) return false;
    bool shifted = ev.alt;
    size_t len = strlen(buf);

    if (ev.kind == CalcEventKind::Backspace) {
        if (shifted) {
            buf[0] = '\0';
            noteClearShift();
        } else if (len > 0U) {
            buf[len - 1U] = '\0';
        }
        return true;
    }

    if (!shifted && ev.kind == CalcEventKind::TextChar && ev.ch != 0) {
        if (len + 1U >= cap) { setToast(st, "Field full"); return true; }
        buf[len] = ev.ch;
        buf[len + 1U] = '\0';
        return true;
    }

    if (ev.kind != CalcEventKind::MathAction) return false;
    const CalcMathAction act = ev.math;
    const char *ins = NULL;
    if (shifted) {
        switch (act) {
        case CalcMathAction::ConstPi:    ins = "pi"; break;
        case CalcMathAction::ConstE:     ins = "e"; break;
        case CalcMathAction::Sqrt:       ins = "sqrt("; break;
        case CalcMathAction::ConstImagI: ins = "i"; break;
        case CalcMathAction::RParen:     ins = ")"; break;
        default:                         break;
        }
        if (ins != NULL) noteClearShift();
        else return false;
    } else {
        switch (act) {
        case CalcMathAction::Digit0:   ins = "0"; break;
        case CalcMathAction::Digit1:   ins = "1"; break;
        case CalcMathAction::Digit2:   ins = "2"; break;
        case CalcMathAction::Digit3:   ins = "3"; break;
        case CalcMathAction::Digit4:   ins = "4"; break;
        case CalcMathAction::Digit5:   ins = "5"; break;
        case CalcMathAction::Digit6:   ins = "6"; break;
        case CalcMathAction::Digit7:   ins = "7"; break;
        case CalcMathAction::Digit8:   ins = "8"; break;
        case CalcMathAction::Digit9:   ins = "9"; break;
        case CalcMathAction::Dot:      ins = "."; break;
        case CalcMathAction::Negate:   ins = "-"; break;
        case CalcMathAction::Sub:      ins = "-"; break;
        case CalcMathAction::Add:      ins = "+"; break;
        case CalcMathAction::Mul:      ins = "*"; break;
        case CalcMathAction::Div:      ins = "/"; break;
        case CalcMathAction::Fraction: ins = "/"; break;
        case CalcMathAction::Power:    ins = "^"; break;
        case CalcMathAction::LParen:   ins = "("; break;
        case CalcMathAction::RParen:   ins = ")"; break;
        case CalcMathAction::VarX:     ins = "x"; break;
        default:                       return false;
        }
    }

    size_t add = strlen(ins);
    if (len + add < cap) {
        memcpy(buf + len, ins, add + 1U);
    } else {
        setToast(st, "Field full");
    }
    return true;
}

static bool handleEeCellInput(CalcState *st, char *buf, size_t cap,
                              const flint::input::CalcEvent &ev) {
    using flint::input::CalcEventKind;
    using flint::input::CalcMathAction;
    if (buf == NULL || cap < 2U) return false;
    bool shifted = ev.alt;
    size_t len = strlen(buf);
    const char *extra = NULL;

    if (ev.kind == CalcEventKind::MathAction) {
        const CalcMathAction act = ev.math;
        if (shifted) {
            switch (act) {
            case CalcMathAction::Equal:    extra = "="; break;
            case CalcMathAction::LBracket: extra = "["; break;
            case CalcMathAction::RBracket: extra = "]"; break;
            case CalcMathAction::Exp:      extra = "exp("; break;
            case CalcMathAction::LBrace:   extra = "'"; break;
            default:                       break;
            }
            if (extra != NULL) noteClearShift();
        } else {
            switch (act) {
            case CalcMathAction::Comma:  extra = ","; break;
            case CalcMathAction::Sin:    extra = "sin("; break;
            case CalcMathAction::Cos:    extra = "cos("; break;
            case CalcMathAction::Tan:    extra = "tan("; break;
            case CalcMathAction::Ln:     extra = "ln("; break;
            case CalcMathAction::Log10:  extra = "log10("; break;
            case CalcMathAction::Square: extra = "^2"; break;
            default:                     break;
            }
        }
    }
    if (extra != NULL) {
        size_t add = strlen(extra);
        if (len + add < cap) {
            memcpy(buf + len, extra, add + 1U);
        } else {
            setToast(st, "Field full");
        }
        return true;
    }
    return handleSimpleCellInput(st, buf, cap, ev);
}


static bool handleEditorKey(CalcState *st, CalcEditor *ed, int vis_chars,
                            const flint::input::CalcEvent &ev, bool allow_auto_ans) {
    bool shifted = ev.alt;

    if (ev.kind == flint::input::CalcEventKind::NavLeft) {
        if (shifted) {
            ed->cursor = 0;
            editorUpdateScroll(ed, vis_chars);
            noteClearShift();
        } else {
            editorMoveCursor(ed, -1, vis_chars);
        }
        return true;
    }
    if (ev.kind == flint::input::CalcEventKind::NavRight) {
        if (shifted) {
            ed->cursor = ed->len;
            editorUpdateScroll(ed, vis_chars);
            noteClearShift();
        } else {
            editorMoveCursor(ed, 1, vis_chars);
        }
        return true;
    }
    if (ev.kind == flint::input::CalcEventKind::ClearInput) {
        editorClear(ed);
        noteClearShift();
        return true;
    }
    if (ev.kind == flint::input::CalcEventKind::Backspace) {
        if (shifted) {
            editorClear(ed);
            noteClearShift();
        } else {
            editorBackspace(ed, vis_chars);
        }
        return true;
    }

    /* Sticky ALPHA mode (when not overridden by one-shot SHIFT) */
    if (!shifted && ev.kind == flint::input::CalcEventKind::TextChar && ev.ch != 0) {
        char ch = ev.ch;
        {
            char tmp[2] = { ch, '\0' };
            if (!editorInsert(ed, tmp, 0, vis_chars)) setToast(st, "Editor full");
            return true;
        }
    }

    if (ev.kind != flint::input::CalcEventKind::MathAction) return false;
    using CalcAction = flint::input::CalcMathAction;
    const CalcAction act = ev.math;
    const char *ins = NULL;
    int back = 0;
    bool auto_ans = false;

    if (shifted) {
        if (act == CalcAction::OpenChars || act == CalcAction::OpenRelations ||
            act == CalcAction::OpenSymbols) {
            openCharsPopup(st, act == CalcAction::OpenRelations ? CalcCharPalette::Relations :
                               act == CalcAction::OpenSymbols ? CalcCharPalette::Symbols :
                               CalcCharPalette::Standard);
            return true;
        }
        if (act == CalcAction::OpenCas) {
            noteClearShift();
            st->popup = POPUP_CAS;
            st->popup_sel = 0;
            st->dirty_mask = CALC_DIRTY_FULL;
            return true;
        }
        if (act == CalcAction::OpenFunc) {
            noteClearShift();
            st->popup = POPUP_FUNC;
            st->popup_sel = 0;
            st->dirty_mask = CALC_DIRTY_FULL;
            return true;
        }
        if (act == CalcAction::OpenMatrixGrid && ed == &st->editor) {
            openGrid(st, true);
            return true;
        }
        if (act == CalcAction::OpenListGrid && ed == &st->editor) {
            openGrid(st, false);
            return true;
        }
        if (act == CalcAction::OpenHelp && ed == &st->editor) {
            openHelpPopup(st);
            return true;
        }
        if (act == CalcAction::Copy) { /* Copy */
            noteClearShift();
            if (ed->len > 0) {
                calcCopyStrSafe(st->clipboard, sizeof(st->clipboard), ed->buf);
                setToast(st, "Copied editor");
            } else if (st->hist_count > 0 && !st->hist[st->hist_count - 1].displayError()) {
                const char *res = st->hist[st->hist_count - 1].visibleResult(st->live_matrix);
                if (strlen(res) >= sizeof(st->clipboard)) {
                    setToast(st, "Result too long - use ans");
                } else {
                    calcCopyStrSafe(st->clipboard, sizeof(st->clipboard), res);
                    setToast(st, "Copied last result");
                }
            } else {
                setToast(st, "Nothing to copy");
            }
            st->dirty_mask |= CALC_DIRTY_TOP;
            return true;
        }
        if (act == CalcAction::Paste) { /* Paste */
            noteClearShift();
            if (st->clipboard[0] != '\0') {
                if (!editorInsert(ed, st->clipboard, 0, vis_chars)) setToast(st, "Editor full");
            } else {
                setToast(st, "Clipboard empty");
            }
            st->dirty_mask |= CALC_DIRTY_TOP;
            return true;
        }
        if (act == CalcAction::ShowMem) { /* Mem */
            noteClearShift();
            flint::pal::sysinfo::MemStats ms{};
            flint::pal::sysinfo::get_mem_stats(ms);
            uint32_t used_kb = ms.heap_used_bytes / 1024U;
            uint32_t tot_kb = ms.heap_total_bytes / 1024U;
            uint32_t free_kb = (tot_kb > used_kb) ? (tot_kb - used_kb) : 0U;
            snprintf(st->scratch, sizeof(st->scratch),
                     ((config_get_language() == LANG_CHINESE) ? "剩余内存: %lu/%lu KB" : "RAM free: %lu/%lu KB"),
                     (unsigned long)free_kb, (unsigned long)tot_kb);
            setToast(st, st->scratch);
            st->dirty_mask |= CALC_DIRTY_TOP;
            return true;
        }

        switch (act) {
        case CalcAction::Sqrt:       ins = "sqrt()";      back = 1; break;
        case CalcAction::NthRoot:    ins = "^(1/)";       back = 1; break;
        case CalcAction::Asin:       ins = "asin()";      back = 1; break;
        case CalcAction::Acos:       ins = "acos()";      back = 1; break;
        case CalcAction::Atan:       ins = "atan()";      back = 1; break;
        case CalcAction::Exp:        ins = "exp()";       back = 1; break;
        case CalcAction::Pow10:      ins = "10^()";       back = 1; break;
        case CalcAction::ConstE:     ins = "e";           break;
        case CalcAction::DegToRad:   ins = "*pi/180";     break;
        case CalcAction::DmsMark: {
            int pos = ed->cursor;
            const auto mark = dms::next_mark([&]() -> int {
                if (pos <= 0) return 0;
                --pos;
                while (pos > 0 && dms::continuation(ed->buf[pos])) --pos;
                const auto token = dms::read(ed->buf + pos);
                return token != dms::Mark::None ? static_cast<int>(token)
                                              : static_cast<unsigned char>(ed->buf[pos]);
            });
            if (mark == dms::Mark::None) { noteClearShift(); return true; }
            ins = dms::text(mark);
            break;
        }
        case CalcAction::RParen:     ins = ")";           break;
        case CalcAction::Abs:        ins = "abs()";       back = 1; break;
        case CalcAction::Equal:      ins = "=";           break;
        case CalcAction::Sum:        ins = kFuncTemplates[6].text; back = kFuncTemplates[6].cursor_back; break;
        case CalcAction::Angle:      ins = "|_";          break;
        case CalcAction::Factorial:  ins = "!";           break;
        case CalcAction::Reciprocal: ins = "^(-1)";       break;
        case CalcAction::Assign:     ins = ":=";          break;
        case CalcAction::ConstImagI: ins = "i";           break;
        case CalcAction::ConstPi:    ins = "pi";          break;
        case CalcAction::LBracket:   ins = "[";           break;
        case CalcAction::RBracket:   ins = "]";           break;
        case CalcAction::LBrace:     ins = "{";           break;
        case CalcAction::RBrace:     ins = "}";           break;
        case CalcAction::ParenPair:  ins = "()";          back = 1; break;
        case CalcAction::BracketPair:ins = "[]";          back = 1; break;
        case CalcAction::BracePair:  ins = "{}";          back = 1; break;
        case CalcAction::SciExp:     ins = "E";           break;
        case CalcAction::Space:      ins = " ";           break;
        case CalcAction::Underscore: ins = "_";           break;
        case CalcAction::Ans:        ins = "ans";         break;
        default:                     break;
        }
        if (ins != NULL) {
            noteClearShift();
            if (!editorType(ed, ins, back, vis_chars)) setToast(st, "Editor full");
            return true;
        }
        return false;
    }

    if (act == CalcAction::OpenCas) {
        st->popup = POPUP_CAS;
        st->popup_sel = 0;
        st->dirty_mask = CALC_DIRTY_FULL;
        return true;
    }
    if (act == CalcAction::OpenFunc) {
        st->popup = POPUP_FUNC;
        st->popup_sel = 0;
        st->dirty_mask = CALC_DIRTY_FULL;
        return true;
    }
    if (act == CalcAction::Fraction && ed == &st->editor && ed->len == 0 && allow_auto_ans) {
        handleResultView(st);
        return true;
    }

    switch (act) {
    case CalcAction::Digit0:   ins = "0"; break;
    case CalcAction::Digit1:   ins = "1"; break;
    case CalcAction::Digit2:   ins = "2"; break;
    case CalcAction::Digit3:   ins = "3"; break;
    case CalcAction::Digit4:   ins = "4"; break;
    case CalcAction::Digit5:   ins = "5"; break;
    case CalcAction::Digit6:   ins = "6"; break;
    case CalcAction::Digit7:   ins = "7"; break;
    case CalcAction::Digit8:   ins = "8"; break;
    case CalcAction::Digit9:   ins = "9"; break;
    case CalcAction::Dot:      ins = "."; break;
    case CalcAction::Comma:    ins = ","; break;
    case CalcAction::LParen:     ins = "("; break;
    case CalcAction::RParen:     ins = ")"; break;
    case CalcAction::ParenPair:  ins = "()"; back = 1; break;
    case CalcAction::BracketPair:ins = "[]"; back = 1; break;
    case CalcAction::BracePair:  ins = "{}"; back = 1; break;
    case CalcAction::SciExp:     ins = "E"; break;
    case CalcAction::Space:      ins = " "; break;
    case CalcAction::Underscore: ins = "_"; break;
    case CalcAction::Add:      ins = "+"; auto_ans = true; break;
    case CalcAction::Sub:      ins = "-"; auto_ans = true; break;
    case CalcAction::Mul:      ins = "*"; auto_ans = true; break;
    case CalcAction::Div:      ins = "/"; auto_ans = true; break;
    case CalcAction::Fraction: ins = "/"; break;
    case CalcAction::Square:   ins = "^2"; auto_ans = true; break;
    case CalcAction::Power:    ins = "^";  auto_ans = true; break;
    case CalcAction::Sin:      ins = "sin()";   back = 1; break;
    case CalcAction::Cos:      ins = "cos()";   back = 1; break;
    case CalcAction::Tan:      ins = "tan()";   back = 1; break;
    case CalcAction::Ln:       ins = "ln()";    back = 1; break;
    case CalcAction::Log10:    ins = "log10()"; back = 1; break;
    case CalcAction::VarX:     ins = "x"; break;
    case CalcAction::Negate:   ins = "-"; break;
    default:                   return false;
    }

    if (auto_ans && allow_auto_ans && ed->len == 0 && st->engine.hasAnswer()) {
        editorInsert(ed, "ans", 0, vis_chars);
    }
    if (!editorType(ed, ins, back, vis_chars)) setToast(st, "Editor full");
    return true;
}

/* Natural 2D editor keymap translation (HP Prime-style textbook input) */


static bool handleNaturalKey(CalcState *st, const flint::input::CalcEvent &ev, bool allow_auto_ans) {
    bool shifted = ev.alt;
    CalcNaturalEditor &nat = st->nat;

    if (ev.kind == flint::input::CalcEventKind::NavLeft) {
        if (shifted) {
            nat.moveHome();
            noteClearShift();
        } else {
            nat.moveLeft();
        }
        return true;
    }
    if (ev.kind == flint::input::CalcEventKind::NavRight) {
        if (shifted) {
            nat.moveEnd();
            noteClearShift();
        } else {
            nat.moveRight();
        }
        return true;
    }
    if (ev.kind == flint::input::CalcEventKind::ClearInput) {
        clearMainEditor(st);
        noteClearShift();
        return true;
    }
    if (ev.kind == flint::input::CalcEventKind::Backspace) {
        if (shifted) {
            clearMainEditor(st);
            noteClearShift();
        } else {
            nat.backspace();
            syncNatToLinear(st);
        }
        return true;
    }

    if (!shifted && ev.kind == flint::input::CalcEventKind::TextChar && ev.ch != 0) {
        char ch = ev.ch;
        {
            if (!nat.insertChar(ch)) setToast(st, "Editor full");
            else syncNatToLinear(st);
            return true;
        }
    }

    if (ev.kind != flint::input::CalcEventKind::MathAction) return false;
    using CalcAction = flint::input::CalcMathAction;
    const CalcAction act = ev.math;

    if (shifted) {
        if (act == CalcAction::OpenChars || act == CalcAction::OpenRelations ||
            act == CalcAction::OpenSymbols) {
            openCharsPopup(st, act == CalcAction::OpenRelations ? CalcCharPalette::Relations :
                               act == CalcAction::OpenSymbols ? CalcCharPalette::Symbols :
                               CalcCharPalette::Standard);
            return true;
        }
        if (act == CalcAction::OpenCas) {
            noteClearShift();
            st->popup = POPUP_CAS;
            st->popup_sel = 0;
            st->dirty_mask = CALC_DIRTY_FULL;
            return true;
        }
        if (act == CalcAction::OpenFunc) {
            noteClearShift();
            st->popup = POPUP_FUNC;
            st->popup_sel = 0;
            st->dirty_mask = CALC_DIRTY_FULL;
            return true;
        }
        if (act == CalcAction::OpenMatrixGrid) { openGrid(st, true); return true; }
        if (act == CalcAction::OpenListGrid) { openGrid(st, false); return true; }
        if (act == CalcAction::OpenHelp) { openHelpPopup(st); return true; }
        if (act == CalcAction::Copy) { /* Copy */
            noteClearShift();
            syncNatToLinear(st);
            if (st->editor.len > 0) {
                calcCopyStrSafe(st->clipboard, sizeof(st->clipboard), st->editor.buf);
                setToast(st, "Copied editor");
            } else if (st->hist_count > 0 && !st->hist[st->hist_count - 1].displayError()) {
                const char *res = st->hist[st->hist_count - 1].visibleResult(st->live_matrix);
                if (strlen(res) >= sizeof(st->clipboard)) {
                    setToast(st, "Result too long - use ans");
                } else {
                    calcCopyStrSafe(st->clipboard, sizeof(st->clipboard), res);
                    setToast(st, "Copied last result");
                }
            } else {
                setToast(st, "Nothing to copy");
            }
            st->dirty_mask |= CALC_DIRTY_TOP;
            return true;
        }
        if (act == CalcAction::Paste) { /* Paste */
            noteClearShift();
            if (st->clipboard[0] != '\0') {
                if (!insertMainEditorParsed(st, st->clipboard)) setToast(st, "Editor full");
            } else {
                setToast(st, "Clipboard empty");
            }
            st->dirty_mask |= CALC_DIRTY_TOP;
            return true;
        }
        if (act == CalcAction::ShowMem) {
            noteClearShift();
            flint::pal::sysinfo::MemStats ms{};
            flint::pal::sysinfo::get_mem_stats(ms);
            uint32_t used_kb = ms.heap_used_bytes / 1024U;
            uint32_t tot_kb = ms.heap_total_bytes / 1024U;
            uint32_t free_kb = (tot_kb > used_kb) ? (tot_kb - used_kb) : 0U;
            snprintf(st->scratch, sizeof(st->scratch),
                     ((config_get_language() == LANG_CHINESE) ? "剩余内存: %lu/%lu KB" : "RAM free: %lu/%lu KB"),
                     (unsigned long)free_kb, (unsigned long)tot_kb);
            setToast(st, st->scratch);
            st->dirty_mask |= CALC_DIRTY_TOP;
            return true;
        }

        bool handled = true;
        bool ok = true;
        switch (act) {
        case CalcAction::Sqrt:       ok = nat.insertSqrt(); break;
        case CalcAction::NthRoot:    ok = nat.insertNthRoot(true); break;
        case CalcAction::Asin:       ok = nat.insertFunction("asin"); break;
        case CalcAction::Acos:       ok = nat.insertFunction("acos"); break;
        case CalcAction::Atan:       ok = nat.insertFunction("atan"); break;
        case CalcAction::Exp:        ok = nat.insertChar('e') && nat.insertSuperscript(NULL); break;
        case CalcAction::Pow10:      ok = nat.insertText("10") && nat.insertSuperscript(NULL); break;
        case CalcAction::ConstE:     ok = nat.insertChar('e'); break;
        case CalcAction::DegToRad:   ok = nat.insertChar('*') && nat.insertSym(NAT_SYM_PI) &&
                                          nat.insertFraction(true) && nat.insertText("180"); break;
        case CalcAction::DmsMark:    ok = nat.insertDmsMark(); break;
        case CalcAction::RParen:     ok = nat.closeParen(0) || nat.insertChar(')'); break;
        case CalcAction::Abs:        ok = nat.insertAbs(); break;
        case CalcAction::Equal:      ok = nat.insertChar('='); break;
        case CalcAction::Sum:        ok = nat.insertSum(true); break;
        case CalcAction::Angle:      ok = nat.insertSym(NAT_SYM_ANGLE); break;
        case CalcAction::Factorial:  ok = nat.insertChar('!'); break;
        case CalcAction::Reciprocal: ok = nat.insertSuperscript("-1"); break;
        case CalcAction::Assign:     ok = nat.insertSym(NAT_SYM_ASSIGN); break;
        case CalcAction::ConstImagI: ok = nat.insertChar('i'); break;
        case CalcAction::ConstPi:    ok = nat.insertSym(NAT_SYM_PI); break;
        case CalcAction::LBracket:   ok = nat.insertParen(1); break;
        case CalcAction::RBracket:   nat.closeParen(1); break;
        case CalcAction::LBrace:     ok = nat.insertParen(2); break;
        case CalcAction::RBrace:     nat.closeParen(2); break;
        case CalcAction::ParenPair:  ok = nat.insertParen(0); break;
        case CalcAction::BracketPair:ok = nat.insertParen(1); break;
        case CalcAction::BracePair:  ok = nat.insertParen(2); break;
        case CalcAction::SciExp:     ok = nat.insertChar('E'); break;
        case CalcAction::Space:      ok = nat.insertChar(' '); break;
        case CalcAction::Underscore: ok = nat.insertChar('_'); break;
        case CalcAction::Ans:        ok = nat.insertText("ans"); break;
        default:                     handled = false; break;
        }
        if (handled) {
            noteClearShift();
            if (!ok) setToast(st, "Editor full");
            else syncNatToLinear(st);
            return true;
        }
        return false;
    }

    if (act == CalcAction::OpenCas) {
        st->popup = POPUP_CAS;
        st->popup_sel = 0;
        st->dirty_mask = CALC_DIRTY_FULL;
        return true;
    }
    if (act == CalcAction::OpenFunc) {
        st->popup = POPUP_FUNC;
        st->popup_sel = 0;
        st->dirty_mask = CALC_DIRTY_FULL;
        return true;
    }
    if (act == CalcAction::Fraction && nat.isEmpty() && allow_auto_ans) {
        handleResultView(st);
        return true;
    }

    bool auto_ans = (act == CalcAction::Add || act == CalcAction::Sub || act == CalcAction::Mul ||
                     act == CalcAction::Div || act == CalcAction::Square || act == CalcAction::Power);
    if (auto_ans && allow_auto_ans && nat.isEmpty() && st->engine.hasAnswer()) {
        (void)nat.insertText("ans");
    }

    bool ok = true;
    switch (act) {
    case CalcAction::Digit0:   ok = nat.insertChar('0'); break;
    case CalcAction::Digit1:   ok = nat.insertChar('1'); break;
    case CalcAction::Digit2:   ok = nat.insertChar('2'); break;
    case CalcAction::Digit3:   ok = nat.insertChar('3'); break;
    case CalcAction::Digit4:   ok = nat.insertChar('4'); break;
    case CalcAction::Digit5:   ok = nat.insertChar('5'); break;
    case CalcAction::Digit6:   ok = nat.insertChar('6'); break;
    case CalcAction::Digit7:   ok = nat.insertChar('7'); break;
    case CalcAction::Digit8:   ok = nat.insertChar('8'); break;
    case CalcAction::Digit9:   ok = nat.insertChar('9'); break;
    case CalcAction::Dot:      ok = nat.insertChar('.'); break;
    case CalcAction::Comma:    ok = nat.insertChar(','); break;
    case CalcAction::LParen:     ok = nat.insertParen(0); break;
    case CalcAction::RParen:     nat.closeParen(0); break;
    case CalcAction::ParenPair:  ok = nat.insertParen(0); break;
    case CalcAction::BracketPair:ok = nat.insertParen(1); break;
    case CalcAction::BracePair:  ok = nat.insertParen(2); break;
    case CalcAction::SciExp:     ok = nat.insertChar('E'); break;
    case CalcAction::Space:      ok = nat.insertChar(' '); break;
    case CalcAction::Underscore: ok = nat.insertChar('_'); break;
    case CalcAction::Add:      ok = nat.insertChar('+'); break;
    case CalcAction::Sub:      ok = nat.insertChar('-'); break;
    case CalcAction::Mul:      ok = nat.insertChar('*'); break;
    case CalcAction::Div:      ok = nat.insertFraction(true); break;
    case CalcAction::Fraction: ok = nat.insertFraction(true); break;
    case CalcAction::Square:   ok = nat.insertSuperscript("2"); break;
    case CalcAction::Power:    ok = nat.insertSuperscript(NULL); break;
    case CalcAction::Sin:      ok = nat.insertFunction("sin"); break;
    case CalcAction::Cos:      ok = nat.insertFunction("cos"); break;
    case CalcAction::Tan:      ok = nat.insertFunction("tan"); break;
    case CalcAction::Ln:       ok = nat.insertFunction("ln"); break;
    case CalcAction::Log10:    ok = nat.insertFunction("log10"); break;
    case CalcAction::VarX:     ok = nat.insertChar('x'); break;
    case CalcAction::Negate:   ok = nat.insertChar('-'); break;
    default:                   return false;
    }

    if (!ok) setToast(st, "Editor full");
    else syncNatToLinear(st);
    return true;
}



static void applyNatTemplatePopup(CalcState *st, int idx) {
    if (idx < 0 || idx >= NAT_TMPL_COUNT) return;
    closePopup(st);
    st->hist_focus = -1;
    if (calcUseNaturalEditor(st)) {
        if (!st->nat.insertTemplate((NatTemplateId)idx, true)) setToast(st, "Editor full");
        else syncNatToLinear(st);
    } else {
        static const char *const kFallbackText[NAT_TMPL_COUNT] = {
            "/", "^", "sqrt()", "surd(,)", "int(,x,,)", "int(,x)",
            "diff(,x)", "sum(,k,,)", "product(,k,,)", "limit(,x,)", "logb(,)", "[[,],[,]]"
        };
        static const int kFallbackBack[NAT_TMPL_COUNT] = {
            0, 0, 1, 2, 5, 3, 3, 5, 5, 4, 2, 7
        };
        int vis_chars = st->vp.ed_vis_chars;
        CalcEditor *ed = calcActiveEditor(st, &vis_chars);
        if (!editorInsert(ed, kFallbackText[idx], kFallbackBack[idx], vis_chars))
            setToast(st, "Editor full");
    }
    resetCursorBlink(st);
    st->dirty_mask = CALC_DIRTY_FULL;
}

// Popup Action & Key Handling

static void applyTemplatePopup(CalcState *st, int idx) {
    bool is_cas = (st->popup == POPUP_CAS);
    const CalcTemplateItem *items =
        is_cas ? kCasTemplates : kFuncTemplates;
    int count = is_cas ? CAS_TEMPLATE_COUNT : FUNC_TEMPLATE_COUNT;
    if (idx < 0 || idx >= count) return;

    int vis_chars = st->vp.ed_vis_chars;
    CalcEditor *ed = calcActiveEditor(st, &vis_chars);
    closePopup(st);
    st->hist_focus = -1;
    if (calcUseNaturalEditor(st) && ed == &st->editor) {
        bool ok = true;
        if (is_cas) {
            switch (idx) {
            case 0: ok = st->nat.insertDiff(true); break;
            case 1: ok = st->nat.insertDefInt(true); break;
            case 2: ok = st->nat.insertFunction("solve") && st->nat.insertText("=0,x") &&
                         st->nat.moveLeft() && st->nat.moveLeft() && st->nat.moveLeft() && st->nat.moveLeft(); break;
            case 3: ok = st->nat.insertFunction("factor"); break;
            case 4: ok = st->nat.insertFunction("expand"); break;
            case 5: ok = st->nat.insertFunction("simplify"); break;
            case 6: ok = st->nat.insertLimit(true); break;
            case 7: ok = st->nat.insertFunction("series") && st->nat.insertText(",x,0,5") &&
                         st->nat.moveLeft() && st->nat.moveLeft() && st->nat.moveLeft() &&
                         st->nat.moveLeft() && st->nat.moveLeft() && st->nat.moveLeft(); break;
            case 8: ok = st->nat.insertFunction("subst") && st->nat.insertText(",x=") &&
                         st->nat.moveLeft() && st->nat.moveLeft() && st->nat.moveLeft(); break;
            case 9: ok = st->nat.insertFunction("partfrac"); break;
            default: ok = false; break;
            }
        } else {
            switch (idx) {
            case 0: ok = st->nat.insertSqrt(); break;
            case 1: ok = st->nat.insertAbs(); break;
            case 2: ok = st->nat.insertSym(NAT_SYM_PI); break;
            case 3: ok = st->nat.insertChar('e'); break;
            case 4: ok = st->nat.insertChar('i'); break;
            case 5: ok = st->nat.insertSym(NAT_SYM_INF); break;
            case 6: ok = st->nat.insertSum(true); break;
            case 7: ok = st->nat.insertFunction("det"); break;
            case 8: ok = st->nat.insertFunction("rref"); break;
            case 9: ok = st->nat.insertFunction("approx"); break;
            default: ok = false; break;
            }
        }
        if (!ok) setToast(st, "Editor full");
        else syncNatToLinear(st);
    } else if (!editorInsert(ed, items[idx].text, items[idx].cursor_back, vis_chars)) {
        setToast(st, "Editor full");
    }
    resetCursorBlink(st);
    st->dirty_mask = CALC_DIRTY_FULL;
}

static void applyMenuAction(CalcState *st, int idx) {
    if ((idx == 8 || idx == 9) && st->popup != POPUP_CONFIRM) {
        st->popup = POPUP_CONFIRM;
        st->popup_sel = idx;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    closePopup(st);
    switch (idx) {
    case 0: /* CAS Catalog */
        openCatalogPopup(st);
        return;
    case 1: /* EE Formulas (SH+F5) */
        openEePopup(st);
        return;
    case 2: /* Variables (VARS) */
        openVarsPopup(st);
        return;
    case 3: /* Matrix Editor */
        openGrid(st, true);
        return;
    case 4: /* List Editor */
        openGrid(st, false);
        return;
    case 5: /* Plot f1..f4 (SYMB) */
        enterSymbMode(st);
        return;
    case 6: /* 2D Math View */
        openPrettyPopup(st, (st->hist_focus >= 0) ? st->hist_focus : (st->hist_count - 1));
        return;
    case 7: /* Modes */
        openModesPopup(st);
        return;
    case 8: /* Clear History */
        st->hist_count = 0;
        st->hist_focus = -1;
        st->hist_scroll = 0;
        st->hist_hscroll = 0;
        st->history_dirty = true;
        setToast(st, "History cleared");
        break;
    case 9: /* Restart CAS */
        if (st->engine.isBusy()) {
            setToast(st, "Wait for CAS");
        } else if (st->engine.beginReset()) {
            retireResultView(st);
            st->reset_pending = true;
            setToast(st, "Resetting CAS...");
        } else setToast(st, "CAS not ready");
        break;
    default:
        break;
    }
    st->dirty_mask = CALC_DIRTY_FULL;
}



static void useGrid(CalcState *st, uint32_t slot_cmd) {
    GridEditor &ed = st->grid;
    const CalcGrid &g = ed.data;
    const char *op = g.matrix ? kMatOpPrefix[ed.op] : kListOpPrefix[ed.op];
    char name[3], expr[24];
    g.name(name);
    snprintf(expr, sizeof(expr), "%s%s%s", op, name, *op ? ")" : "");
    if (slot_cmd == 3U && st->editor.len + strlen(expr) >= sizeof(st->editor.buf)) {
        setToast(st, "Editor full");
        return;
    }
    if (ed.editing && (ed.dirty || !g.sizes[g.slot])) {
        ed.after_save = slot_cmd;
        requestGrid(st, GRID_SAVE);
        return;
    }
    if (!g.sizes[g.slot]) { setToast(st, "Empty slot"); return; }
    if (slot_cmd == 3U) {
        if (!insertMainEditorParsed(st, expr)) {
            setToast(st, "Editor full");
            return;
        }
    } else if (!startEval(st, expr, st->approx_mode)) return;
    // A catalog can also be reached from a plot/table via VIEWS.
    returnToCalc(st);
}

static bool finishGrid(CalcState *st) {
    GridEditor &ed = st->grid;
    CalcGrid &g = ed.data;
    ed.pending = false;
    st->dirty_mask = CALC_DIRTY_FULL;
    noteRefreshInd(false);
    if (g.cmd == GRID_STATS && g.error != GRID_RESTORE_FAILED && g.error != GRID_CANCELLED) {
        if (g.error == GRID_OK) {
            memcpy(&ed.report, g.cells, sizeof(ed.report)); // unaligned mailbox
            ed.point = 0;
            ed.stats = ed.report.ySlot ? STAT_FIT : STAT_X;
            st->toast_until_ms = 0;
        } else {
            const bool zh = (config_get_language() == LANG_CHINESE);
            if (g.error == GRID_LENGTH)
                snprintf(st->scratch, sizeof(st->scratch),
                         zh ? "L%d: 须与 L%d 等长" : "L%d: need same length as L%d", g.cols, g.slot+1);
            else if (g.error == GRID_BAD_SHAPE)
                snprintf(st->scratch, sizeof(st->scratch),
                         zh ? "L%d: 需 1-24 个数值" : "L%d: need 1-24 numbers", g.cols);
            else
                snprintf(st->scratch, sizeof(st->scratch), "L%d[%d]: %s", g.cols, g.rows,
                         g.error == GRID_PRECISION
                             ? (zh ? "超出精度" : "outside precision")
                             : (zh ? "须为有限实数" : "need a finite real"));
            setToast(st, st->scratch);
        }
        return false;
    }
    if (g.error != GRID_OK) {
        ed.after_save = 0;
        if (g.cmd == GRID_INDEX) closePopup(st);
        setToast(st, g.error == GRID_RESTORE_FAILED ? "VARS read failed - reopen Calc" :
                     g.error == GRID_SLOT_LIMIT ? "M/L too large - simplify or clear" :
                     g.error == GRID_IO ? "Save failed - check storage" :
                     g.error == GRID_CANCELLED ? "Cancelled" :
                     g.error == GRID_BAD_SHAPE ? "Cannot edit - use VARS" :
                     g.error == GRID_TOO_LONG ? "Cell result too large" : "Check cell values");
        return false;
    }
    st->toast_until_ms = 0;
    if (g.cmd == GRID_READ) {
        ed.editing = true;
        ed.r = ed.c = ed.scroll = 0;
    }
    if (g.cmd != GRID_SAVE && g.cmd != GRID_CLEAR) return false;
    ed.dirty = ed.editing = false;
    if (g.cmd == GRID_SAVE && ed.after_save) {
        const uint32_t slot_cmd = ed.after_save;
        ed.after_save = 0;
        useGrid(st, slot_cmd);
    } else {
        const bool zh = (config_get_language() == LANG_CHINESE);
        snprintf(st->scratch, sizeof(st->scratch), "%c%d %s", g.matrix ? 'M' : 'L', g.slot+1,
                 g.cmd == GRID_SAVE ? (zh ? "已保存" : "saved") : (zh ? "已清空" : "cleared"));
        setToast(st, st->scratch);
    }
    return true;
}

static void markPopupMove(CalcState *st, int old_focus, int old_scroll = 0) {
    if (!(st->dirty_mask & CALC_DIRTY_POPUP)) {
        st->old_focus = old_focus;
        st->old_scroll = old_scroll;
    }
    st->dirty_mask |= CALC_DIRTY_POPUP;
}



static void statsKey(CalcState *st, const flint::input::CalcEvent &ev) {
    GridEditor &ed = st->grid;
    const int move_dir = (ev.kind == K::NavLeft) ? -1 : (ev.kind == K::NavRight) ? 1 :
                         (ev.kind == K::NavUp) ? -2 : (ev.kind == K::NavDown) ? 2 : 0;
    if (ed.stats == STAT_GRAPH && move_dir != 0 && calc_stats::move_point(move_dir, ed.report.n, ed.point)) {
        // Frontend upgrades CALC_DIRTY_POPUP to CALC_DIRTY_FULL if its trace buffer is invalid.
        if (!st->toast_until_ms && st->dirty_mask != CALC_DIRTY_FULL)
            st->dirty_mask |= CALC_DIRTY_POPUP;
        else {
            st->toast_until_ms = 0;
            st->dirty_mask = CALC_DIRTY_FULL;
        }
        return;
    }
    const int digit = eventDigitIndex(ev);
    int y = -1;
    st->dirty_mask = CALC_DIRTY_FULL;
    st->toast_until_ms = 0;
    if ((ev.kind == K::SoftAction && ev.arg == 5U)) ed.stats = STAT_OFF;
    else if (!ed.stats) y = 0;
    else if (digit >= 0 && digit < 9) y = digit+1;
    else if ((ev.kind == K::SoftAction && ev.arg == 4U)) {
        const int from = ed.report.ySlot ? ed.report.ySlot-1 : ed.data.slot;
        for (int i=1; i<=9; ++i) {
            const int slot = (from+i)%9;
            if (slot != ed.data.slot && ed.data.sizes[slot] == ed.report.n) {
                y = slot + 1;
                break;
            }
        }
        if (y < 0) setToast(st, "Need another list of same length");
    } else if (ev.kind == K::SoftAction && ev.arg < 4U) {
        ed.stats = calc_stats::select_page(static_cast<int>(ev.arg), ed.stats, ed.report.ySlot != 0);
    } else if (ev.kind == K::OpenTable) {
        ed.stats = calc_stats::select_page(-1, ed.stats, ed.report.ySlot != 0);
    }
    if (y >= 0) {
        ed.data.cols = y;
        requestGrid(st, GRID_STATS);
    }
}



static void gridKey(CalcState *st, const flint::input::CalcEvent &ev) {
    GridEditor &ed = st->grid;
    CalcGrid &g = ed.data;
    if (ed.pending) return;
    if (!g.matrix && !ed.editing && !ed.confirm && (ed.stats || ev.kind == K::OpenTable)) {
        statsKey(st, ev);
        return;
    }
    const bool advance = ed.editing && ev.kind == K::Confirm && (g.matrix || ed.r + 1 < g.rows);
    const bool move = advance || ev.kind == K::NavLeft || ev.kind == K::NavRight || ev.kind == K::NavUp || ev.kind == K::NavDown;
    // Once the unsaved marker is visible, typing affects only one cell.
    // A queued move may have changed a different cell in the same frame.
    const bool cell_edit = ed.editing && ed.dirty && !(st->dirty_mask & CALC_DIRTY_POPUP) &&
        !((ev.kind == K::SoftAction && ev.arg == 0U)) && !((ev.kind == K::SoftAction && ev.arg == 1U)) && !((ev.kind == K::SoftAction && ev.arg == 2U)) && !((ev.kind == K::SoftAction && ev.arg == 3U)) &&
        !((ev.kind == K::SoftAction && ev.arg == 4U)) && !((ev.kind == K::SoftAction && ev.arg == 5U)) && !(ev.kind == K::Confirm);
    // A single empty tail changes the length label, scrolling window
    // and selection. Existing cell contents and the plot below are intact.
    const bool append = ed.editing && !g.matrix && !ev.alt && !st->dirty_mask &&
        ((ev.kind == K::SoftAction && ev.arg == 0U) || (ev.kind == K::Confirm && ed.r == g.rows-1));
    if ((move || cell_edit || append) && !ed.confirm && !st->toast_until_ms)
        markPopupMove(st, !ed.editing ? g.slot : g.matrix ? 5*ed.r + ed.c : ed.r, ed.scroll);
    else st->dirty_mask = CALC_DIRTY_FULL;
    st->toast_until_ms = 0;
    if (ed.confirm == GRID_PROMPT_OMIT) {
        // ENTER normally advances. Never accept a second queued F5 until
        // the prompt has been presented between the two keypresses.
        if ((ev.kind == K::SoftAction && ev.arg == 4U) && ed.omit_shown) {
            ed.confirm = GRID_PROMPT_NONE;
            requestGrid(st, GRID_SAVE, true);
        } else if ((ev.kind == K::SoftAction && ev.arg == 5U) || ev.kind == K::Confirm) {
            ed.confirm = GRID_PROMPT_NONE;
            ed.after_save = 0;
        }
        return;
    }
    if (ed.confirm) {
        if ((ev.kind == K::SoftAction && ev.arg == 5U)) ed.confirm = GRID_PROMPT_NONE;
        if ((ev.kind == K::SoftAction && ev.arg == 4U) || ev.kind == K::Confirm) {
            ed.confirm = GRID_PROMPT_NONE;
            if (ed.editing) ed.dirty = ed.editing = false;
            else requestGrid(st, GRID_CLEAR);
        }
        return;
    }
    if ((ev.kind == K::SoftAction && ev.arg == 5U)) {
        if (!ed.editing) closePopup(st);
        else if (ed.dirty) ed.confirm = GRID_PROMPT_DELETE;
        else ed.editing = false;
        return;
    }
    if ((ev.kind == K::SoftAction && ev.arg == 2U)) {
        ed.op = (ed.op + 1) % (g.matrix ? MAT_OP_COUNT : LIST_OP_COUNT);
        return;
    }
    if ((ev.kind == K::SoftAction && ev.arg == 3U) || ((ev.kind == K::SoftAction && ev.arg == 4U) && (!ed.editing || ev.alt))) {
        useGrid(st, static_cast<uint32_t>(ev.arg));
        return;
    }
    if (!ed.editing) {
        int digit = eventDigitIndex(ev);
        bool direct = digit >= 0 && digit < 9;
        if (direct) g.slot = digit;
        if (ev.kind == K::NavLeft) g.slot = (g.slot+8)%9;
        if (ev.kind == K::NavRight) g.slot = (g.slot+1)%9;
        if (ev.kind == K::NavUp) g.slot = (g.slot+6)%9;
        if (ev.kind == K::NavDown) g.slot = (g.slot+3)%9;
        st->last_slot[g.matrix] = g.slot;
        if ((ev.kind == K::SoftAction && ev.arg == 1U) || ev.kind == K::Backspace) {
            if (g.sizes[g.slot]) ed.confirm = GRID_PROMPT_DELETE;
            else setToast(st, "Empty slot");
        } else if (direct || ev.kind == K::Confirm || (ev.kind == K::SoftAction && ev.arg == 0U)) {
            if (g.sizes[g.slot] == 255) setToast(st, "Cannot edit - use VARS");
            else if (g.sizes[g.slot]) requestGrid(st, GRID_READ);
            else {
                memset(g.cells, 0, sizeof(g.cells));
                g.rows = g.cols = g.matrix ? 2 : 1;
                ed.editing = true;
                ed.r = ed.c = ed.scroll = 0;
            }
        }
        return;
    }
    if ((ev.kind == K::SoftAction && ev.arg == 4U)) {
        ed.after_save = 0;
        if (ed.dirty || !g.sizes[g.slot]) requestGrid(st, GRID_SAVE);
        else ed.editing = false;
        return;
    }
    if (g.matrix && ((ev.kind == K::SoftAction && ev.arg == 0U) || (ev.kind == K::SoftAction && ev.arg == 1U))) {
        uint8_t &n = (ev.kind == K::SoftAction && ev.arg == 0U) ? g.rows : g.cols;
        if (ev.alt ? n == 1 : n == 5) {
            setToast(st, ev.alt ? "Minimum 1" : "Max 5 - SHIFT to shrink");
            return;
        }
        n += ev.alt ? -1 : 1;
        if (ed.r >= g.rows) ed.r = g.rows - 1;
        if (ed.c >= g.cols) ed.c = g.cols - 1;
        ed.dirty = true;
    } else if (!g.matrix && ((ev.kind == K::SoftAction && ev.arg == 0U) || (ev.kind == K::Confirm && ed.r == g.rows-1))) {
        if (g.rows == 24) { setToast(st, "Max 24 items"); return; }
        if ((ev.kind == K::SoftAction && ev.arg == 0U) && ev.alt) {
            memmove(g.cells[ed.r+1], g.cells[ed.r], (g.rows-ed.r)*sizeof(g.cells[0]));
            ++g.rows;
            g.cells[ed.r][0] = 0;
            ed.dirty = true;
        } else {
            g.cells[g.rows][0] = 0;
            ed.r = g.rows++;
        }
    } else if (!g.matrix && (ev.kind == K::SoftAction && ev.arg == 1U)) {
        if (g.rows > 1) {
            --g.rows;
            memmove(g.cells[ed.r], g.cells[ed.r+1], (g.rows-ed.r)*sizeof(g.cells[0]));
            if (ed.r == g.rows) --ed.r;
            if (ed.scroll && ed.scroll + st->vp.list_vis_rows > g.rows) --ed.scroll;
        } else g.cells[0][0] = 0;
        ed.dirty = true;
    } else if (ev.kind == K::Confirm) {
        if (++ed.c >= g.cols) { ed.c = 0; ed.r = (ed.r+1)%g.rows; }
    } else if (ev.alt && ev.kind == K::NavUp) ed.r = 0;
    else if (ev.alt && ev.kind == K::NavDown) ed.r = g.rows-1;
    else if (!g.matrix && (ev.kind == K::NavLeft || ev.kind == K::NavRight)) {
        const int step = ev.kind == K::NavRight ? 5 : -5;
        ed.r += step;
        if (ed.r < 0) ed.r = 0;
        if (ed.r >= g.rows) ed.r = g.rows-1;
        ed.scroll += step;
        if (ed.scroll > g.rows - st->vp.list_vis_rows) ed.scroll = g.rows - st->vp.list_vis_rows;
        if (ed.scroll < 0) ed.scroll = 0;
    } else if (ev.kind == K::NavRight) ed.c = (ed.c+1)%g.cols;
    else if (ev.kind == K::NavLeft) ed.c = (ed.c+g.cols-1)%g.cols;
    else if (ev.kind == K::NavUp) ed.r = (ed.r+g.rows-1)%g.rows;
    else if (ev.kind == K::NavDown) ed.r = (ed.r+1)%g.rows;
    else {
        char *cell = g.cell(ed.r, ed.c);
        size_t before = strlen(cell);
        if (handleSimpleCellInput(st, cell, sizeof(g.cells[0]), ev) && strlen(cell) != before)
            ed.dirty = true;
    }
    revealGridRow(ed, st->vp.list_vis_rows);
}



static void switchSymbToPlot(CalcState *st);

static void openPlotAnalysisPopup(CalcState *st) {
    const bool clean = calcCanOverlayPlot(st);
    st->popup = POPUP_PLOT_CALC;
    st->popup_sel = 0;
    st->dirty_mask = clean ? (CALC_DIRTY_TOP | CALC_DIRTY_POPUP | CALC_DIRTY_SOFT) : CALC_DIRTY_FULL;
}

static void invalidateModalBody(CalcState *st) {
    if (st->toast_until_ms || (st->dirty_mask & ~(CALC_DIRTY_TOP | CALC_DIRTY_POPUP)))
        st->dirty_mask = CALC_DIRTY_FULL;
    else st->dirty_mask |= CALC_DIRTY_POPUP;
}

static void selectView(CalcState *st, const flint::input::CalcEvent &ev) {
    const int direct = eventDigitIndex(ev);
    if (ev.kind == K::NavLeft || ev.kind == K::NavRight || ev.kind == K::NavUp || ev.kind == K::NavDown) {
        const int delta = (ev.kind == K::NavLeft) ? 5 : (ev.kind == K::NavRight) ? 1 : (ev.kind == K::NavUp) ? 4 : 2;
        markPopupMove(st, st->popup_sel);
        st->popup_sel = (st->popup_sel + delta) % 6;
        return;
    }
    if (!((ev.kind == K::SoftAction && ev.arg == 4U)) && !(ev.kind == K::Confirm) && (direct < 0 || direct >= 6)) return;
    const int choice = direct >= 0 ? direct : st->popup_sel;
    closePopup(st);
    // Switching views must not import Calc's draft into f1..f4. Only
    // pressing PLOT directly from Calc explicitly requests that behavior.
    switch (choice) {
    case 0: returnToCalc(st); break;
    case 1: enterSymbMode(st); break;
    case 2:
        if (st->mode == MODE_TABLE) tableToPlot(st);
        else if (st->mode != MODE_PLOT) switchSymbToPlot(st);
        break;
    case 3: if (st->mode != MODE_TABLE) enterTableMode(st); break;
    case 4: case 5: openGrid(st, choice == 4); break;
    }
}



static void movePicker(CalcState *st,int next,int scroll=0) {
    const bool catalog=st->popup==POPUP_CATALOG;
    if (next==st->popup_sel && (!catalog || scroll==st->cat_scroll)) return;
    if (st->toast_until_ms || (st->dirty_mask & ~(CALC_DIRTY_POPUP|CALC_DIRTY_TOP)))
        st->dirty_mask=CALC_DIRTY_FULL;
    else markPopupMove(st,st->popup_sel,catalog ? st->cat_scroll : 0);
    st->popup_sel=next;
    if (catalog) st->cat_scroll=scroll;
}

static void jumpPlotX(CalcState *st, double x) {
    const bool outside = x < st->plot_x_min || x > st->plot_x_max;
    const double half = 0.5*(st->plot_x_max - st->plot_x_min);
    if (!isfinite(x) || (outside && !usableAxis(x-half, x+half, st->vp.plot_w))) {
        setToast(st, "X needs a wider window");
        return;
    }
    if (st->popup == POPUP_JUMP_X) closePopup(st);
    if (!st->plot_trace_mode || st->toast_until_ms || st->plot_pending ||
        st->plot_compile_queue || st->engine.isBusy()) st->dirty_mask = CALC_DIRTY_FULL;
    st->toast_until_ms = 0;
    if (outside) {
        st->plot_x_min = x-half;
        st->plot_x_max = x+half;
        resamplePlot(st);
    }
    plotJumpTraceToX(st,x);
    st->dirty_mask |= CALC_DIRTY_TRACE;
}



static void handlePopupKey(CalcState *st, const flint::input::CalcEvent &ev) {
    if (gridPopup(st->popup)) {
        gridKey(st, ev);
        return;
    }
    if ((ev.kind == K::SoftAction && ev.arg == 5U)) {
        if (st->popup == POPUP_EE_SOLVE) {
            if (st->ee.solve_pending && st->engine.isBusy()) {
                st->engine.abortCurrent();
            }
            st->ee_eval_active = false;
            st->ee.solve_pending = false;
            noteClearAlpha();
            st->popup = POPUP_EE;
            st->dirty_mask = CALC_DIRTY_FULL;
            return;
        }
        closePopup(st);
        return;
    }
    if ((ev.kind == K::OpenTemplates && st->popup == POPUP_TMPL) ||
        (ev.kind == K::OpenCas       && st->popup == POPUP_CAS) ||
        (ev.kind == K::OpenFunc      && st->popup == POPUP_FUNC) ||
        (ev.kind == K::OpenMenu      && st->popup == POPUP_MENU) ||
        (ev.kind == K::OpenEe        && st->popup == POPUP_EE) ||
        (ev.kind == K::OpenHelp      && st->popup == POPUP_HELP) ||
        (ev.kind == K::OpenPretty    && st->popup == POPUP_PRETTY)) {
        noteClearShift();
        closePopup(st);
        return;
    }

    if (st->popup == POPUP_SYSPLOT_TF && st->sys_plot != NULL) {
        SysPlotSession *sp = st->sys_plot;
        const int n_pr = calcSysPresetCount();
        if ((ev.kind == K::SoftAction && ev.arg == 0U)) {
            sp->edit_buf[0] = '\0';
            sp->editing_tf = true;
            invalidateModalBody(st);
            st->dirty_mask |= CALC_DIRTY_SOFT;
            return;
        }
        if ((ev.kind == K::SoftAction && ev.arg == 1U)) {
            sp->editing_tf = !sp->editing_tf;
            invalidateModalBody(st);
            st->dirty_mask |= CALC_DIRTY_SOFT;
            return;
        }
        if (ev.kind == K::NavUp) {
            if (!sp->editing_tf) {
                if (sp->preset_sel > 0) {
                    sp->preset_sel--;
                } else {
                    sp->editing_tf = true;
                }
                invalidateModalBody(st);
                st->dirty_mask |= CALC_DIRTY_SOFT;
            }
            return;
        }
        if (ev.kind == K::NavDown) {
            if (sp->editing_tf) {
                sp->editing_tf = false;
                sp->preset_sel = 0;
            } else if (sp->preset_sel + 1 < n_pr) {
                sp->preset_sel++;
            }
            invalidateModalBody(st);
            st->dirty_mask |= CALC_DIRTY_SOFT;
            return;
        }
        if (ev.kind == K::Confirm || (ev.kind == K::SoftAction && ev.arg == 4U)) {
            const char *chosen = sp->editing_tf
                                     ? sp->edit_buf
                                     : calcSysPresetGet(sp->preset_sel)->expr;
            char err[64];
            if (!calcSysParseTf(chosen, &sp->tmp_tf, err, sizeof(err), (config_get_language() == LANG_CHINESE))) {
                setToast(st, err[0] ? err : "Invalid G(s)");
                st->dirty_mask = CALC_DIRTY_FULL;
                return;
            }
            calcCopyStrSafe(sp->expr, sizeof(sp->expr), chosen);
            sp->tf = sp->tmp_tf;
            closePopup(st);
            noteClearAlpha();
            recomputeSysPlot(st, true);
            st->dirty_mask = CALC_DIRTY_FULL;
            return;
        }
        if (sp->editing_tf) {
            if (ev.kind == K::MathAction && ev.math == flint::input::CalcMathAction::VarX && !ev.alt) {
                size_t len = strlen(sp->edit_buf);
                if (len + 1U < sizeof(sp->edit_buf)) {
                    sp->edit_buf[len] = 's';
                    sp->edit_buf[len + 1U] = '\0';
                    invalidateModalBody(st);
                }
            } else if (handleEeCellInput(st, sp->edit_buf, sizeof(sp->edit_buf), ev)) {
                invalidateModalBody(st);
            }
        }
        return;
    }

    if (st->popup == POPUP_SYSPLOT_INFO && st->sys_plot != NULL) {
        if ((ev.kind == K::SoftAction && ev.arg == 0U) || (ev.kind == K::SoftAction && ev.arg == 1U) || (ev.kind == K::SoftAction && ev.arg == 2U)) {
            st->sys_plot->kind = (ev.arg == 0U) ? SYSPLOT_BODE
                                 : (ev.arg == 1U) ? SYSPLOT_RLOCUS : SYSPLOT_NYQUIST;
            closePopup(st);
            recomputeSysPlot(st, true);
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if ((ev.kind == K::SoftAction && ev.arg == 3U)) {
            openSysPlotTfPopup(st);
        } else if (ev.kind == K::Confirm) {
            closePopup(st);
        }
        return;
    }

    if (st->popup == POPUP_EE) {
        const int vis = st->vp.ee_vis_rows;
        if (ev.kind == K::NavLeft || (ev.kind == K::SoftAction && ev.arg == 0U)) {
            st->ee.cat_id = (uint8_t)((st->ee.cat_id + EE_CAT_COUNT - 1) % EE_CAT_COUNT);
            refreshEeFilter(st);
            invalidateModalBody(st);
            st->dirty_mask |= CALC_DIRTY_SOFT;
            return;
        }
        if (ev.kind == K::NavRight || (ev.kind == K::SoftAction && ev.arg == 1U)) {
            st->ee.cat_id = (uint8_t)((st->ee.cat_id + 1) % EE_CAT_COUNT);
            refreshEeFilter(st);
            invalidateModalBody(st);
            st->dirty_mask |= CALC_DIRTY_SOFT;
            return;
        }
        if ((ev.kind == K::SoftAction && ev.arg == 2U)) {
            if (st->ee.query_len > 0) {
                st->ee.query[0] = '\0';
                st->ee.query_len = 0;
                refreshEeFilter(st);
            } else if (st->ee.match_count > 0) {
                const int n = st->ee.match_count;
                const int step = ev.alt ? -vis : vis;
                int next = st->popup_sel + step;
                if (next >= n) next = (st->popup_sel == n - 1) ? 0 : (n - 1);
                if (next < 0) next = (st->popup_sel == 0) ? (n - 1) : 0;
                int scroll = next - (next % vis);
                if (scroll > n - vis && n > vis) scroll = n - vis;
                if (scroll < 0) scroll = 0;
                st->popup_sel = next;
                st->ee.scroll = scroll;
            }
            invalidateModalBody(st);
            st->dirty_mask |= CALC_DIRTY_SOFT;
            return;
        }
        if (ev.kind == K::NavUp || ev.kind == K::NavDown) {
            const int n = st->ee.match_count;
            if (n <= 0) return;
            int next = st->popup_sel;
            if (ev.alt) next = (ev.kind == K::NavUp) ? 0 : (n - 1);
            else next = (ev.kind == K::NavUp) ? ((next + n - 1) % n) : ((next + 1) % n);
            int scroll = st->ee.scroll;
            if (next < scroll) scroll = next;
            if (next >= scroll + vis) scroll = next - vis + 1;
            if (scroll < 0) scroll = 0;
            if (scroll > n - vis && n > vis) scroll = n - vis;
            st->popup_sel = next;
            st->ee.scroll = scroll;
            invalidateModalBody(st);
            st->dirty_mask |= CALC_DIRTY_SOFT;
            return;
        }
        if ((ev.kind == K::SoftAction && ev.arg == 3U) && st->ee.match_count > 0 && st->popup_sel < st->ee.match_count) {
            insertEeFormulaIntoCalc(st, calcEeGet((int)st->ee.matches[st->popup_sel]));
            return;
        }
        if ((ev.kind == K::Confirm || (ev.kind == K::SoftAction && ev.arg == 4U)) &&
            st->ee.match_count > 0 && st->popup_sel < st->ee.match_count) {
            openEeSolvePopup(st, (int)st->ee.matches[st->popup_sel]);
            return;
        }
        if (ev.kind == K::Backspace) {
            if (st->ee.query_len > 0) {
                st->ee.query[--st->ee.query_len] = '\0';
                refreshEeFilter(st);
                invalidateModalBody(st);
                st->dirty_mask |= CALC_DIRTY_SOFT;
            }
            return;
        }
        if (ev.kind == K::TextChar && ev.ch >= 'a' && ev.ch <= 'z' &&
            st->ee.query_len + 1 < (int)sizeof(st->ee.query)) {
            char ch = ev.ch;
            st->ee.query[st->ee.query_len++] = ch;
            st->ee.query[st->ee.query_len] = '\0';
            refreshEeFilter(st);
            invalidateModalBody(st);
            st->dirty_mask |= CALC_DIRTY_SOFT;
        }
        return;
    }

    if (st->popup == POPUP_EE_SOLVE) {
        const EeFormulaEntry *e = calcEeGet(st->ee.active_idx);
        if (e == NULL) { closePopup(st); return; }
        if (st->ee.solve_pending) return;

        int n = e->param_count;
        if (ev.kind == K::NavUp && n > 0) {
            st->ee.field_sel = (uint8_t)((st->ee.field_sel + n - 1) % n);
            invalidateModalBody(st);
            return;
        }
        if (ev.kind == K::NavDown && n > 0) {
            st->ee.field_sel = (uint8_t)((st->ee.field_sel + 1) % n);
            invalidateModalBody(st);
            return;
        }
        if ((ev.kind == K::SoftAction && ev.arg == 0U)) {
            if (ev.alt) {
                for (int i = 0; i < EE_MAX_PARAMS; i++) st->ee.fields[i][0] = '\0';
            } else if (st->ee.field_sel < EE_MAX_PARAMS) {
                st->ee.fields[st->ee.field_sel][0] = '\0';
            }
            st->ee.result_banner[0] = '\0';
            st->ee.solve_ok = false;
            invalidateModalBody(st);
            st->dirty_mask |= CALC_DIRTY_SOFT;
            return;
        }
        if ((ev.kind == K::SoftAction && ev.arg == 1U)) { /* ToCalc: copy solved value or active formula to Calc editor */
            const char *txt = (st->ee.solve_ok && st->ee.result_raw[0] != '\0')
                                  ? st->ee.result_raw
                                  : (st->ee.last_expr[0] != '\0' ? st->ee.last_expr : e->pretty);
            int vis_chars = st->vp.ed_vis_chars;
            CalcEditor *ed = calcActiveEditor(st, &vis_chars);
            closePopup(st);
            noteClearAlpha();
            st->hist_focus = -1;
            if (calcUseNaturalEditor(st) && ed == &st->editor) {
                if (!insertMainEditorParsed(st, txt)) setToast(st, "Editor full");
            } else if (!editorInsert(ed, txt, 0, vis_chars)) {
                setToast(st, "Editor full");
            }
            resetCursorBlink(st);
            return;
        }
        if ((ev.kind == K::SoftAction && ev.arg == 2U)) {
            if (e->plot_f1 != NULL) {
                triggerEePlot(st);
            } else {
                loadEeDefaults(st, e);
                invalidateModalBody(st);
                st->dirty_mask |= CALC_DIRTY_SOFT;
            }
            return;
        }
        if ((ev.kind == K::SoftAction && ev.arg == 3U)) {
            if (st->ee.solve_ok && st->ee.result_raw[0] != '\0') {
                histAppend(st, st->ee.last_expr, st->ee.result_raw, "", false, false);
                st->history_dirty = true;
                closePopup(st);
                noteClearAlpha();
                openPrettyPopup(st, st->hist_count - 1);
            } else {
                insertEeFormulaIntoCalc(st, e);
            }
            return;
        }
        if (ev.kind == K::Confirm || (ev.kind == K::SoftAction && ev.arg == 4U)) {
            triggerEeSolve(st);
            return;
        }
        if (st->ee.field_sel < EE_MAX_PARAMS &&
            handleEeCellInput(st, st->ee.fields[st->ee.field_sel],
                              sizeof(st->ee.fields[0]), ev)) {
            st->ee.result_banner[0] = '\0';
            st->ee.solve_ok = false;
            invalidateModalBody(st);
            st->dirty_mask |= CALC_DIRTY_SOFT;
        }
        return;
    }

    if (st->popup == POPUP_VIEWS) {
        selectView(st, ev);
        return;
    }
    if (st->popup == POPUP_CONFIRM) {
        if (ev.kind == K::Confirm || (ev.kind == K::SoftAction && ev.arg == 4U)) applyMenuAction(st, st->popup_sel);
        return;
    }

    if (st->popup == POPUP_TMPL) {
        const int cols = 4;
        if (ev.kind == K::NavLeft) {
            movePicker(st, (st->popup_sel + NAT_TMPL_COUNT - 1) % NAT_TMPL_COUNT);
        } else if (ev.kind == K::NavRight) {
            movePicker(st, (st->popup_sel + 1) % NAT_TMPL_COUNT);
        } else if (ev.kind == K::NavUp) {
            movePicker(st, (st->popup_sel + NAT_TMPL_COUNT - cols) % NAT_TMPL_COUNT);
        } else if (ev.kind == K::NavDown) {
            movePicker(st, (st->popup_sel + cols) % NAT_TMPL_COUNT);
        } else if (ev.kind == K::Confirm || (ev.kind == K::SoftAction && ev.arg == 4U)) {
            applyNatTemplatePopup(st, st->popup_sel);
        }
        return;
    }

    if (st->popup == POPUP_CHARS) {
        const auto choices = calcCharItems(st->char_palette);
        const int count = static_cast<int>(choices.size());
        const int cols = 6;
        if (ev.kind == K::NavLeft) {
            st->popup_sel = (st->popup_sel + count - 1) % count;
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (ev.kind == K::NavRight) {
            st->popup_sel = (st->popup_sel + 1) % count;
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (ev.kind == K::NavUp) {
            st->popup_sel = (st->popup_sel + count - cols) % count;
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (ev.kind == K::NavDown) {
            st->popup_sel = (st->popup_sel + cols) % count;
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (ev.kind == K::Confirm || (ev.kind == K::SoftAction && ev.arg == 4U)) {
            const char *tok = choices[st->popup_sel % count].token;
            int vis_chars = st->vp.ed_vis_chars;
            CalcEditor *ed = calcActiveEditor(st, &vis_chars);
            closePopup(st);
            st->hist_focus = -1;
            if (calcUseNaturalEditor(st) && ed == &st->editor) {
                bool ok = (strcmp(tok, "oo") == 0) ? st->nat.insertSym(NAT_SYM_INF)
                                                   : st->nat.insertParsedString(tok);
                if (!ok) setToast(st, "Editor full");
                else syncNatToLinear(st);
            } else if (!editorInsert(ed, tok, 0, vis_chars)) {
                setToast(st, "Editor full");
            }
            resetCursorBlink(st);
        }
        return;
    }

    if (st->popup == POPUP_PLOT_SETUP) {
        if (ev.kind == K::NavUp) {
            st->form_sel = (st->form_sel + 3) % 4;
            invalidateModalBody(st);
        } else if (ev.kind == K::NavDown) {
            st->form_sel = (st->form_sel + 1) % 4;
            invalidateModalBody(st);
        } else if ((ev.kind == K::SoftAction && ev.arg == 0U)) { /* Std [-10,10] */
            calcCopyStrSafe(st->form_buf[0], sizeof(st->form_buf[0]), "-10");
            calcCopyStrSafe(st->form_buf[1], sizeof(st->form_buf[1]), "10");
            calcCopyStrSafe(st->form_buf[2], sizeof(st->form_buf[2]), "-10");
            calcCopyStrSafe(st->form_buf[3], sizeof(st->form_buf[3]), "10");
            invalidateModalBody(st);
        } else if ((ev.kind == K::SoftAction && ev.arg == 1U)) { /* Trig [-2*pi, 2*pi] */
            calcCopyStrSafe(st->form_buf[0], sizeof(st->form_buf[0]), "-2*pi");
            calcCopyStrSafe(st->form_buf[1], sizeof(st->form_buf[1]), "2*pi");
            calcCopyStrSafe(st->form_buf[2], sizeof(st->form_buf[2]), "-2");
            calcCopyStrSafe(st->form_buf[3], sizeof(st->form_buf[3]), "2");
            invalidateModalBody(st);
        } else if ((ev.kind == K::SoftAction && ev.arg == 2U)) { /* 1:1 from Xmin..Xmax */
            double x0 = PLOT_DEFAULT_XMIN, x1 = PLOT_DEFAULT_XMAX;
            if (calcEvalSimpleNumeric(st->form_buf[0], st->deg_mode, &x0) &&
                calcEvalSimpleNumeric(st->form_buf[1], st->deg_mode, &x1) && x1 > x0) {
                double hy = 0.5 * (x1 - x0) * st->vp.pixel_aspect();
                formatSetupValue(-hy, st->form_buf[2], sizeof(st->form_buf[2]));
                formatSetupValue(hy, st->form_buf[3], sizeof(st->form_buf[3]));
            }
            invalidateModalBody(st);
        } else if ((ev.kind == K::SoftAction && ev.arg == 3U)) {
            st->form_buf[st->form_sel][0] = '\0';
            invalidateModalBody(st);
        } else if (ev.kind == K::Confirm || (ev.kind == K::SoftAction && ev.arg == 4U)) {
            double v[4];
            bool ok = true;
            for (int i = 0; i < 4; i++) {
                if (!calcEvalSimpleNumeric(st->form_buf[i], st->deg_mode, &v[i])) ok = false;
            }
            if (!ok || !(v[0]<v[1]) || !(v[2]<v[3]) ||
                !isfinite(v[1]-v[0]) || !isfinite(v[3]-v[2])) {
                setToast(st, "Invalid window range");
                return;
            }
            if (!usableAxis(v[0], v[1], st->vp.plot_w)) { setToast(st, "X too narrow: widen range"); return; }
            if (!usableAxis(v[2], v[3], st->vp.plot_h)) {
                setToast(st, "Y too narrow: widen range");
                return;
            }
            st->plot_x_min = v[0];
            st->plot_x_max = v[1];
            st->plot_y_min = v[2];
            st->plot_y_max = v[3];
            st->plot_y_fitted = true;
            st->plot_autofit_pending = st->plot_autocenter_pending = false;
            st->trace_px = st->vp.plot_w / 2;
            st->trace_exact_x = NAN;
            closePopup(st);
            if (!requirePlotSlot(st)) return;
            st->mode = MODE_PLOT;
            resamplePlot(st);
        } else if (handleSimpleCellInput(st, st->form_buf[st->form_sel], sizeof(st->form_buf[0]), ev)) {
            invalidateModalBody(st);
        }
        return;
    }

    if (st->popup == POPUP_INTEGRAL) {
        char *cell = st->form_buf[st->form_sel];
        char *answer = st->form_buf[2];
        const size_t size = sizeof(st->form_buf[0]);
        if (ev.kind == K::NavUp || ev.kind == K::NavDown) {
            st->form_sel = 1 - st->form_sel;
            invalidateModalBody(st);
            return;
        }
        if ((ev.kind == K::SoftAction && ev.arg == 0U)) cell[0] = 0;
        else if ((ev.kind == K::SoftAction && ev.arg == 1U)) formatSetupValue(calcTraceX(st), cell, size);
        else if ((ev.kind == K::SoftAction && ev.arg == 2U)) {
            calcCopyStrSafe(st->form_buf[0], size, "0");
            calcCopyStrSafe(st->form_buf[1], size, "1");
        } else if ((ev.kind == K::SoftAction && ev.arg == 3U)) {
            for (size_t i=0; i<size; ++i) std::swap(st->form_buf[0][i],st->form_buf[1][i]);
        } else if (ev.kind == K::Confirm || (ev.kind == K::SoftAction && ev.arg == 4U)) {
            double a, b;
            const int slot = st->plot_root_slot1;
            if (!calcEvalSimpleNumeric(st->form_buf[0], st->deg_mode, &a) ||
                !calcEvalSimpleNumeric(st->form_buf[1], st->deg_mode, &b) || !isfinite(b-a))
                calcCopyStrSafe(answer, size, "Invalid bounds");
            else if (!calcPlotSlotEnabled(st,slot) || !calcPlotSamplesMatchView(st,slot) ||
                     !calcPlotRpnReady(st,slot) ||
                     !st->engine.beginPlotMeasure(PLOT_INTEGRAL, slot, st->deg_mode, a, b, calcTraceX(st)))
                calcCopyStrSafe(answer, size, "Curve unavailable");
            else {
                st->follow_root = true;
                answer[0] = 0;
            }
            invalidateModalBody(st);
            if (st->follow_root) {
                st->dirty_mask |= CALC_DIRTY_SOFT;
                if (st->plot_trace_slope) st->dirty_mask |= CALC_DIRTY_TOP;
            }
            return;
        } else if (!handleSimpleCellInput(st, cell, size, ev)) return;
        answer[0] = 0;
        invalidateModalBody(st);
        return;
    }

    if (st->popup == POPUP_NUM_SETUP) {
        if (ev.kind == K::NavUp || ev.kind == K::NavDown) {
            st->form_sel = 1 - st->form_sel;
            invalidateModalBody(st);
        } else if ((ev.kind == K::SoftAction && ev.arg == 0U)) {
            st->form_buf[st->form_sel][0] = '\0';
            invalidateModalBody(st);
        } else if (ev.kind == K::Confirm || (ev.kind == K::SoftAction && ev.arg == 4U)) {
            double x0 = 0.0, dx = 0.0;
            if (!calcEvalSimpleNumeric(st->form_buf[0], st->deg_mode, &x0) ||
                !calcEvalSimpleNumeric(st->form_buf[1], st->deg_mode, &dx) || !usableTable(x0, dx)) {
                setToast(st, "Invalid table setup");
                return;
            }
            st->table_x0 = x0;
            st->table_custom_step = dx;
            st->table_row = 0;
            enterTableMode(st, true);
        } else if (handleSimpleCellInput(st, st->form_buf[st->form_sel], sizeof(st->form_buf[0]), ev)) {
            invalidateModalBody(st);
        }
        return;
    }

    if (st->popup == POPUP_JUMP_X) {
        if ((ev.kind == K::SoftAction && ev.arg == 0U)) {
            st->form_buf[0][0] = '\0';
            invalidateModalBody(st);
        } else if (ev.kind == K::Confirm || (ev.kind == K::SoftAction && ev.arg == 4U)) {
            double tx = 0.0;
            if (!calcEvalSimpleNumeric(st->form_buf[0], st->deg_mode, &tx)) {
                setToast(st, "Invalid x value");
                return;
            }
            jumpPlotX(st,tx);
        } else if (handleSimpleCellInput(st, st->form_buf[0], sizeof(st->form_buf[0]), ev)) {
            invalidateModalBody(st);
        }
        return;
    }

    if (st->popup == POPUP_MODES) {
        if (ev.kind == K::NavUp) {
            movePicker(st,(st->popup_sel + MODE_ROWS - 1) % MODE_ROWS);
        } else if (ev.kind == K::NavDown) {
            movePicker(st,(st->popup_sel + 1) % MODE_ROWS);
        } else if (ev.kind == K::Confirm || (ev.kind == K::SoftAction && ev.arg == 4U) || ev.kind == K::NavLeft || ev.kind == K::NavRight) {
            switch (st->popup_sel) {
            case MODE_ANGLE:
                st->deg_mode = !st->deg_mode;
                config_set_calc_deg(st->deg_mode);
                if (st->mode == MODE_TABLE || st->mode == MODE_PLOT) resamplePlot(st);
                break;
            case MODE_FORMAT:
                st->approx_mode = !st->approx_mode;
                config_set_calc_approx(st->approx_mode);
                break;
            case MODE_PRETTY:
                st->pretty_mode = !st->pretty_mode;
                config_set_calc_pretty(st->pretty_mode);
                break;
            case MODE_NATURAL:
                st->natural_mode = !st->natural_mode;
                config_set_calc_natural(st->natural_mode);
                if (st->natural_mode) {
                    st->nat.fromString(st->editor.buf);
                } else {
                    syncNatToLinear(st);
                }
                break;
            case MODE_CONTRAST: {
                if constexpr (!flint::pal::caps().has_contrast) {
                    break;
                } else {
                    int c = config_get_contrast();
                    if (ev.kind == K::NavLeft) c -= flint::pal::display::kSpec.contrast.step;
                    else if (ev.kind == K::NavRight) c += flint::pal::display::kSpec.contrast.step;
                    else c = (c >= flint::pal::display::kSpec.contrast.max - flint::pal::display::kSpec.contrast.step) ? flint::pal::display::kSpec.contrast.def : (c + flint::pal::display::kSpec.contrast.step * 2);
                    c = flint::pal::display::kSpec.contrast.clamp(c);
                    config_set_contrast(c);
                    flint::pal::display::set_contrast((uint32_t)c);
                    break;
                }
            }
            case MODE_NOTATION:
                config_set_calc_display(config_get_calc_digits(), !config_get_calc_scientific());
                break;
            case MODE_DIGITS: {
                const int count = sizeof(kDisplayDigits) / sizeof(kDisplayDigits[0]);
                const int digits = config_get_calc_digits();
                int i = 0;
                while (i<count && kDisplayDigits[i]!=digits) ++i;
                i = (i + (ev.kind == K::NavLeft ? count-1 : 1)) % count;
                config_set_calc_display(kDisplayDigits[i], config_get_calc_scientific());
                break;
            }
            default:
                break;
            }
            st->dirty_mask = CALC_DIRTY_FULL;
        }
        return;
    }

    if (st->popup == POPUP_HELP) {
        if (ev.kind == K::NavLeft || ev.kind == K::NavRight || (ev.kind == K::SoftAction && ev.arg == 0U)) {
            st->help_page ^= 1;
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (ev.kind == K::Confirm) {
            closePopup(st);
        }
        return;
    }

    if (st->popup == POPUP_PLOT_CALC) {
        int d = eventDigitIndex(ev);
        if (d >= 0 && d < PLOT_CALC_COUNT) {
            closePopup(st);
            runPlotAnalysis(st, d);
            return;
        }
        if (ev.kind == K::NavUp) {
            st->popup_sel = (st->popup_sel + PLOT_CALC_COUNT - 1) % PLOT_CALC_COUNT;
            invalidateModalBody(st);
        } else if (ev.kind == K::NavDown) {
            st->popup_sel = (st->popup_sel + 1) % PLOT_CALC_COUNT;
            invalidateModalBody(st);
        } else if (ev.kind == K::Confirm || (ev.kind == K::SoftAction && ev.arg == 4U)) {
            int sel = st->popup_sel;
            closePopup(st);
            runPlotAnalysis(st, sel);
        }
        return;
    }

    if (st->popup == POPUP_PRETTY) {
        const int idx = st->pretty_hist_idx;
        if (idx < 0 || idx >= st->hist_count) { closePopup(st); return; }
        const CalcHistEntry &entry = st->hist[idx];
        const bool input = st->pretty_view_mode == 2 || entry.displayError();
        const bool horizontal = ev.kind == K::NavLeft || ev.kind == K::NavRight;
        if (horizontal || ev.kind == K::NavUp || ev.kind == K::NavDown) {
            const int size = horizontal ? st->pretty_bounds.width : st->pretty_bounds.height;
            const int span = horizontal ? st->vp.pretty_w : st->pretty_last_res_h;
            const int limit = size > span ? size - span + 8 : 0;
            const bool forward = ev.kind == K::NavRight || ev.kind == K::NavDown;
            const int step = horizontal ? 16 : 12;
            int &pos = horizontal ? st->pretty_pan_x : st->pretty_pan_y;
            int next = ev.alt ? (forward ? limit : 0) : pos + (forward ? step : -step);
            if (next < 0) next = 0;
            if (next > limit) next = limit;
            if (pos != next) {
                pos = next;
                invalidateModalBody(st);
            }
        } else if ((ev.kind == K::SoftAction && ev.arg == 1U)) {
            st->pretty_view_mode = (st->pretty_view_mode + 1) % 3;
            resetPrettyView(st);
        } else if ((ev.kind == K::SoftAction && ev.arg == 3U) || (ev.kind == K::SoftAction && ev.arg == 4U)) {
            const int next = idx + ((ev.kind == K::SoftAction && ev.arg == 3U) ? -1 : 1);
            if (next >= 0 && next < st->hist_count) {
                st->pretty_hist_idx = next;
                // Restore the viewed card on Back, but do not turn a
                // SHIFT+F4 preview from the editor into a history selection.
                if (st->hist_focus >= 0) {
                    st->hist_focus = next;
                    st->hist_hscroll = 0;
                    calcHistEnsureVisible(st);
                }
                resetPrettyView(st);
            }
        } else if ((ev.kind == K::SoftAction && ev.arg == 0U) || ev.kind == K::Confirm) {
            // A syntax error leaves its editable draft in place. Recalling
            // that same input must not concatenate "1+" twice.
            const bool sameDraft = entry.displayError() && !strcmp(st->editor.buf,entry.expr);
            if (!sameDraft && !insertEditorResult(st, input ? entry.expr : entry.visibleResult(st->live_matrix))) return;
            closePopup(st);
            st->hist_focus = -1;
            st->hist_hscroll = 0;
            resetCursorBlink(st);
        } else if ((ev.kind == K::SoftAction && ev.arg == 2U) && st->pretty_view_mode!=2 && entry.canFlip()) {
            if (toggleResultView(st, idx)) resetPrettyView(st);
        }
        return;
    }

    if (st->popup == POPUP_VARS) {
        if (st->vars_pending || st->purge_pending) return;
        const int vis = st->vp.vars_vis_rows;
        if ((ev.kind == K::Confirm || (ev.kind == K::SoftAction && ev.arg == 0U) || ev.kind == K::Backspace || (ev.kind == K::SoftAction && ev.arg == 3U)) &&
            st->popup_sel >= 0 && st->popup_sel < st->vars_list.count &&
            st->vars_list.items[st->popup_sel].truncated_name) {
            // A displayed prefix can name a different, shorter CAS variable.
            closePopup(st);
            setToast(st, "Name too long for VARS");
            return;
        }
        if (ev.kind == K::NavUp && st->vars_list.count > 0) {
            if (st->popup_sel > 0) st->popup_sel--;
            if (st->popup_sel < st->vars_scroll) st->vars_scroll = st->popup_sel;
            st->dirty_mask |= CALC_DIRTY_HIST;
        } else if (ev.kind == K::NavDown && st->vars_list.count > 0) {
            if (st->popup_sel + 1 < st->vars_list.count) st->popup_sel++;
            if (st->popup_sel >= st->vars_scroll + vis) st->vars_scroll = st->popup_sel - vis + 1;
            st->dirty_mask |= CALC_DIRTY_HIST;
        } else if ((ev.kind == K::Confirm || (ev.kind == K::SoftAction && ev.arg == 0U)) &&
                   st->vars_list.count > 0 && st->popup_sel < st->vars_list.count) {
            int vis_chars = st->vp.ed_vis_chars;
            CalcEditor *ed = calcActiveEditor(st, &vis_chars);
            const char *vname = st->vars_list.items[st->popup_sel].name;
            if (calcUseNaturalEditor(st) && ed == &st->editor) {
                if (!st->nat.insertText(vname)) setToast(st, "Editor full");
                else syncNatToLinear(st);
            } else if (!editorInsert(ed, vname, 0, vis_chars)) {
                setToast(st, "Editor full");
            }
            closePopup(st);
            st->hist_focus = -1;
            resetCursorBlink(st);
        } else if ((ev.kind == K::Backspace || (ev.kind == K::SoftAction && ev.arg == 3U)) &&
                   st->vars_list.count > 0 && st->popup_sel < st->vars_list.count &&
                   !st->engine.isBusy()) {
            if (st->engine.beginPurgeVar(st->vars_list.items[st->popup_sel].name)) {
                st->purge_pending = true;
                st->dirty_mask |= CALC_DIRTY_HIST;
            }
        }
        return;
    }

    if (st->popup == POPUP_CATALOG) {
        const int vis = st->vp.catalog_rows;
        if (ev.kind == K::NavLeft || (ev.kind == K::SoftAction && ev.arg == 0U)) {
            st->cat_id = (uint8_t)((st->cat_id + CAT_COUNT - 1) % CAT_COUNT);
            refreshCatalogFilter(st);
            st->dirty_mask |= CALC_DIRTY_HIST;
            return;
        }
        if (ev.kind == K::NavRight || (ev.kind == K::SoftAction && ev.arg == 1U)) {
            st->cat_id = (uint8_t)((st->cat_id + 1) % CAT_COUNT);
            refreshCatalogFilter(st);
            st->dirty_mask |= CALC_DIRTY_HIST;
            return;
        }
        if ((ev.kind == K::SoftAction && ev.arg == 2U)) {
            st->cat_query[0] = '\0';
            st->cat_query_len = 0;
            refreshCatalogFilter(st);
            st->dirty_mask |= CALC_DIRTY_HIST;
            return;
        }
        if (ev.kind == K::NavUp || ev.kind == K::NavDown || (ev.kind == K::SoftAction && ev.arg == 3U)) {
            const int n=st->cat_match_count;
            if (!n) return;
            int next=st->popup_sel, scroll=st->cat_scroll;
            if ((ev.kind == K::SoftAction && ev.arg == 3U)) {
                const int step=ev.alt ? -vis : vis;
                next+=step;
                scroll+=step;
            } else if (ev.alt) {
                next=ev.kind == K::NavUp ? 0 : n-1;
            } else next+=ev.kind == K::NavUp ? -1 : 1;
            if (next<0) next=0;
            if (next>=n) next=n-1;
            if (scroll>n-vis) scroll=n-vis;
            if (scroll<0) scroll=0;
            if (next<scroll) scroll=next;
            if (next>=scroll+vis) scroll=next-vis+1;
            movePicker(st,next,scroll);
            return;
        }
        if ((ev.kind == K::Confirm || (ev.kind == K::SoftAction && ev.arg == 4U)) &&
            st->cat_match_count > 0 && st->popup_sel < st->cat_match_count) {
            const CalcCatalogEntry *e = calcCatalogGet((int)st->cat_matches[st->popup_sel]);
            int vis_chars = st->vp.ed_vis_chars;
            CalcEditor *ed = calcActiveEditor(st, &vis_chars);
            closePopup(st);
            st->hist_focus = -1;
            if (e != NULL) {
                if (calcUseNaturalEditor(st) && ed == &st->editor) {
                    bool ok = true;
                    if (strcmp(e->name, "integrate") == 0) ok = st->nat.insertDefInt(true);
                    else if (strcmp(e->name, "diff") == 0) ok = st->nat.insertDiff(true);
                    else if (strcmp(e->name, "limit") == 0) ok = st->nat.insertLimit(true);
                    else if (strcmp(e->name, "sum") == 0) ok = st->nat.insertSum(true);
                    else if (strcmp(e->name, "product") == 0) ok = st->nat.insertProd(true);
                    else if (strcmp(e->name, "sqrt") == 0) ok = st->nat.insertSqrt();
                    else if (strcmp(e->name, "abs") == 0) ok = st->nat.insertAbs();
                    else if (strchr(e->tmpl, '(') != NULL) {
                        ok = st->nat.insertFunction(e->name);
                    } else {
                        ok = st->nat.insertText(e->tmpl);
                    }
                    if (!ok) setToast(st, "Editor full");
                    else syncNatToLinear(st);
                } else if (!editorInsert(ed, e->tmpl, e->cursor_back, vis_chars)) {
                    setToast(st, "Editor full");
                }
            }
            resetCursorBlink(st);
            return;
        }
        if (ev.kind == K::Backspace) {
            if (st->cat_query_len > 0) {
                st->cat_query[--st->cat_query_len] = '\0';
                refreshCatalogFilter(st);
                st->dirty_mask |= CALC_DIRTY_HIST;
            }
            return;
        }
        /* Direct letter typing filters catalog without needing ALPHA toggle */
        if (ev.kind == K::TextChar && ev.ch >= 'a' && ev.ch <= 'z' &&
            st->cat_query_len + 1 < (int)sizeof(st->cat_query)) {
            char ch = ev.ch;
            st->cat_query[st->cat_query_len++] = ch;
            st->cat_query[st->cat_query_len] = '\0';
            refreshCatalogFilter(st);
            st->dirty_mask |= CALC_DIRTY_HIST;
        }
        return;
    }

    if ((ev.kind == K::SoftAction && ev.arg == 0U)) {
        st->popup = (st->popup == POPUP_CAS) ? POPUP_NONE : POPUP_CAS;
        st->popup_sel = 0;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if ((ev.kind == K::SoftAction && ev.arg == 1U)) {
        openCatalogPopup(st);
        return;
    }
    if ((ev.kind == K::SoftAction && ev.arg == 4U) && st->plot_editing_fx) {
        applyTemplatePopup(st, st->popup_sel);
        return;
    }
    if ((ev.kind == K::SoftAction && ev.arg == 4U)) {
        st->popup = (st->popup == POPUP_MENU) ? POPUP_NONE : POPUP_MENU;
        st->popup_sel = 0;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }

    if (st->popup == POPUP_MENU) {
        int d = eventDigitIndex(ev);
        if (d >= 0 && d < MENU_ITEM_COUNT) {
            applyMenuAction(st, d);
            return;
        }
        if (ev.kind == K::NavUp) {
            movePicker(st,(st->popup_sel + MENU_ITEM_COUNT - 1) % MENU_ITEM_COUNT);
        } else if (ev.kind == K::NavDown) {
            movePicker(st,(st->popup_sel + 1) % MENU_ITEM_COUNT);
        } else if (ev.kind == K::Confirm) {
            applyMenuAction(st, st->popup_sel);
        }
        return;
    }

    /* 2-column grid (POPUP_CAS / POPUP_FUNC) */
    int count = (st->popup == POPUP_CAS) ? CAS_TEMPLATE_COUNT : FUNC_TEMPLATE_COUNT;
    int d = eventDigitIndex(ev);
    if (d >= 0 && d < count) {
        applyTemplatePopup(st, d);
        return;
    }
    if (ev.kind == K::NavLeft) {
        movePicker(st,(st->popup_sel + count - 1) % count);
    } else if (ev.kind == K::NavRight) {
        movePicker(st,(st->popup_sel + 1) % count);
    } else if (ev.kind == K::NavUp) {
        movePicker(st,(st->popup_sel + count - 2) % count);
    } else if (ev.kind == K::NavDown) {
        movePicker(st,(st->popup_sel + 2) % count);
    } else if (ev.kind == K::Confirm) {
        applyTemplatePopup(st, st->popup_sel);
    }
}



static void switchSymbToPlot(CalcState *st) {
    int first = calcFirstActivePlotSlot(st);
    if (first >= 0 && calcSysExprUsesS(st->plot_expr[first])) {
        enterSysPlotMode(st, st->plot_expr[first]);
        return;
    }
    closePopup(st);
    noteClearShift();
    noteClearAlpha();
    st->plot_editing_fx = false;
    st->mode = MODE_PLOT;
    st->plot_trace_mode = true;
    st->trace_exact_x = NAN;
    st->plot_trace_branch = 0;
    if (requirePlotSlot(st)) resamplePlot(st);
}



static void handleSymbKey(CalcState *st, const flint::input::CalcEvent &ev) {
    if (st->popup != POPUP_NONE) {
        handlePopupKey(st, ev);
        return;
    }

    if (st->plot_editing_fx) {
        if ((ev.kind == K::SoftAction && ev.arg == 5U)) {
            st->plot_editing_fx = false;
            st->dirty_mask = CALC_DIRTY_FULL;
            return;
        }
        if ((ev.kind == K::SoftAction && ev.arg == 0U)) {
            editorClear(&st->plot_edit);
            resetCursorBlink(st);
            st->dirty_mask |= CALC_DIRTY_ED;
            return;
        }
        if ((ev.kind == K::SoftAction && ev.arg == 1U)) {
            noteClearShift();
            st->popup = POPUP_FUNC;
            st->popup_sel = 0;
            st->dirty_mask = CALC_DIRTY_FULL;
            return;
        }
        if ((ev.kind == K::SoftAction && ev.arg == 2U)) {
            if (!editorInsert(&st->plot_edit, "y", 0, st->vp.symb_vis_chars)) setToast(st, "Editor full");
            resetCursorBlink(st);
            st->dirty_mask |= CALC_DIRTY_ED;
            return;
        }
        if ((ev.kind == K::SoftAction && ev.arg == 3U)) {
            if (!editorInsert(&st->plot_edit, "=", 0, st->vp.symb_vis_chars)) setToast(st, "Editor full");
            resetCursorBlink(st);
            st->dirty_mask |= CALC_DIRTY_ED;
            return;
        }
        if (ev.kind == K::OpenTemplates) {
            noteClearShift();
            st->popup = POPUP_TMPL;
            st->popup_sel = 0;
            st->dirty_mask = CALC_DIRTY_FULL;
            return;
        }
        if (ev.kind == K::OpenFunc) {
            noteClearShift();
            st->popup = POPUP_FUNC;
            st->popup_sel = 0;
            st->dirty_mask = CALC_DIRTY_FULL;
            return;
        }
        if (ev.kind == K::OpenCas) {
            noteClearShift();
            st->popup = POPUP_CAS;
            st->popup_sel = 0;
            st->dirty_mask = CALC_DIRTY_FULL;
            return;
        }
        if (ev.kind == K::ClearInput) {
            noteClearShift();
            editorClear(&st->plot_edit);
            resetCursorBlink(st);
            st->dirty_mask |= CALC_DIRTY_ED;
            return;
        }
        if (!ev.alt) {
            if (ev.kind == K::OpenCatalog) {
                openCatalogPopup(st);
                return;
            }
            if (ev.kind == K::OpenVars) {
                openVarsPopup(st);
                return;
            }
        }
        if ((ev.kind == K::Confirm && !ev.alt) || (ev.kind == K::SoftAction && ev.arg == 4U)) {
            int slot = st->plot_edit_slot;
            const char *s = st->plot_edit.buf;
            while (*s == ' ') s++;
            st->plot_editing_fx = false;
            if (strcmp(st->plot_expr[slot], s) != 0 || (*s != '\0' && !st->plot_enabled[slot])) {
                calcCopyStrSafe(st->plot_expr[slot], sizeof(st->plot_expr[slot]), s);
                bool non_empty = (*s != '\0');
                st->plot_enabled[slot] = non_empty;
                invalidatePlotSlot(st, slot);
                if (non_empty) {
                    st->plot_trace_fn = slot;
                    queuePlotCompile(st, slot);
                    startQueuedPlotCompile(st);
                } else {
                    st->plot_compile_queue &= (uint8_t)~(1U << slot);
                    if (!calcPlotSlotEnabled(st, st->plot_trace_fn)) {
                        st->plot_trace_fn = calcFirstActivePlotSlot(st);
                    }
                }
            }
            st->dirty_mask = CALC_DIRTY_FULL;
            return;
        }
        if (handleEditorKey(st, &st->plot_edit, st->vp.symb_vis_chars, ev, false)) {
            resetCursorBlink(st);
            st->dirty_mask |= CALC_DIRTY_ED;
        } else if (ev.alt) {
            noteClearShift();
            st->dirty_mask |= CALC_DIRTY_TOP;
        }
        return;
    }

    bool shifted = ev.alt;
    

    if (shifted) {
        if (ev.kind == K::OpenPlot) { openPlotSetupPopup(st); return; }
        if (ev.kind == K::OpenTable)  { openNumSetupPopup(st); return; }
        if (ev.kind == K::OpenSymb) { openModesPopup(st); return; }
    }

    if (ev.kind == K::NavUp) {
        st->symb_sel = (st->symb_sel + CALC_PLOT_SLOTS - 1) % CALC_PLOT_SLOTS;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (ev.kind == K::NavDown) {
        st->symb_sel = (st->symb_sel + 1) % CALC_PLOT_SLOTS;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if ((ev.kind == K::SoftAction && ev.arg == 0U) || ev.kind == K::Confirm) {
        st->plot_edit_slot = st->symb_sel;
        editorSetText(&st->plot_edit, st->plot_expr[st->symb_sel], st->vp.symb_vis_chars);
        st->plot_editing_fx = true;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (ev.kind == K::SoftAction && ev.arg == 1U) {
        int s = st->symb_sel;
        if (st->plot_expr[s][0] != '\0') {
            st->plot_enabled[s] = !st->plot_enabled[s];
            if (st->plot_enabled[s] && !calcPlotSamplesMatchView(st, s)) {
                queuePlotCompile(st, s);
                startQueuedPlotCompile(st);
            } else if (!st->plot_enabled[s]) {
                st->plot_compile_queue &= (uint8_t)~(1U << s);
                if (st->plot_trace_fn == s) st->plot_trace_fn = calcFirstActivePlotSlot(st);
            }
            st->dirty_mask = CALC_DIRTY_FULL;
        }
        return;
    }
    if ((ev.kind == K::SoftAction && ev.arg == 2U) || ev.kind == K::Backspace) {
        int s = st->symb_sel;
        st->plot_expr[s][0] = '\0';
        st->plot_enabled[s] = false;
        st->plot_compile_queue &= (uint8_t)~(1U << s);
        invalidatePlotSlot(st, s);
        if (st->plot_trace_fn == s) st->plot_trace_fn = calcFirstActivePlotSlot(st);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (ev.kind == K::SoftAction && ev.arg == 3U) {
        openPlotSetupPopup(st);
        return;
    }
    if ((ev.kind == K::SoftAction && ev.arg == 4U) || ev.kind == K::OpenPlot) {
        switchSymbToPlot(st);
        return;
    }
    if (ev.kind == K::OpenTable) {
        enterTableMode(st);
        return;
    }
    if (ev.kind == K::OpenMenu) {
        noteClearShift();
        st->popup = POPUP_MENU;
        st->popup_sel = 0;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (ev.kind == K::SoftAction && ev.arg == 5U) {
        st->mode = MODE_CALC;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    /* Direct typing starts inline editing of the selected slot */
    st->plot_edit_slot = st->symb_sel;
    editorClear(&st->plot_edit);
    if (handleEditorKey(st, &st->plot_edit, st->vp.symb_vis_chars, ev, false)) {
        st->plot_editing_fx = true;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
    } else if (shifted) {
        noteClearShift();
        st->dirty_mask |= CALC_DIRTY_TOP;
    }
}


static void handleTableKey(CalcState *st, const flint::input::CalcEvent &ev) {
    if (st->popup != POPUP_NONE) {
        handlePopupKey(st, ev);
        return;
    }

    bool shifted = ev.alt;
    if (shifted) {
        noteClearShift();
        if (ev.kind == K::OpenTable) { openNumSetupPopup(st); return; }
        if (ev.kind == K::OpenPlot)  { openPlotSetupPopup(st); return; }
        if (ev.kind == K::OpenSymb)  { openModesPopup(st); return; }
        st->dirty_mask |= CALC_DIRTY_TOP;
    }

    const double step = calcTableStep(st);
    const int qd = eventDigitIndex(ev);
    if (!shifted && qd >= 0 && qd < 4) {
        if (calcPlotSlotEnabled(st, qd)) tableChoose(st, qd);
        else setToast(st, "Curve empty/off (SYMB)");
        return;
    }
    if (ev.kind == K::NavUp || ev.kind == K::NavDown ||
        (ev.kind == K::SoftAction && (ev.arg == 0U || ev.arg == 1U))) {
        const int delta = (ev.kind == K::NavUp) ? -1 : (ev.kind == K::NavDown) ? 1 :
                          (ev.arg == 0U) ? -6 : 6;
        const int64_t next = (int64_t)st->table_row + delta;
        if (next < INT32_MIN || next > INT32_MAX - 6 ||
            !usableTable(st->table_x0, step, (int)next)) {
            setToast(st, "Table limit");
            return;
        }
        st->table_row = (int)next;
        if ((delta == 1 || delta == -1) && st->dirty_mask == 0 && !st->toast_until_ms &&
            !st->plot_pending && !st->plot_compile_queue && !st->engine.isBusy()) {
            st->table_delta = (int8_t)delta;
            st->dirty_mask = CALC_DIRTY_TABLE;
        } else st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (ev.kind == K::SoftAction && ev.arg == 2U) {
        st->table_x0 = 0.0;
        st->table_row = 0;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (ev.kind == K::NavLeft || ev.kind == K::NavRight ||
        (ev.kind == K::SoftAction && ev.arg == 3U)) {
        const int delta = (ev.kind == K::NavLeft) ? (TABLE_STEP_COUNT - 1) : 1;
        const int next = (st->table_step_idx + delta) % TABLE_STEP_COUNT;
        const double x = calcTableX(st);
        if (!usableTable(x, kTableSteps[next])) {
            setToast(st, "Table limit");
            return;
        }
        st->table_x0 = x;
        st->table_row = 0;
        st->table_custom_step = 0.0;
        st->table_step_idx = next;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (ev.kind == K::SoftAction && ev.arg == 4U) {
        int n = calcActivePlotCount(st);
        if (n > 2 && st->table_detail) {
            tableChoose(st, nextActivePlotSlot(st, st->table_fn, 1));
        } else if (n > 2) {
            st->table_col_offset = (st->table_col_offset + 1) % (n - 1);
            int slot = calcFirstActivePlotSlot(st);
            for (int i = 0; i < st->table_col_offset; ++i)
                slot = nextActivePlotSlot(st, slot, 1);
            tableChoose(st, slot);
        } else tableToPlot(st);
        return;
    }
    if (ev.kind == K::OpenSymb) { enterSymbMode(st); return; }
    if (ev.kind == K::OpenPlot || ev.kind == K::Confirm) { tableToPlot(st); return; }
    if (ev.kind == K::OpenTable) {
        st->table_detail = !st->table_detail;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (ev.kind == K::SoftAction && ev.arg == 5U) {
        if (st->table_detail) {
            st->table_detail = false;
            st->dirty_mask = CALC_DIRTY_FULL;
            return;
        }
        st->mode = MODE_PLOT;
        if (requirePlotSlot(st)) resamplePlot(st);
    }
}


static void selectTrace(CalcState *st, int slot, int branch) {
    // A transition from Pan also changes the softkeys. Never downgrade a
    // pending full paint (e.g. pan/zoom in the same keyboard burst).
    if (st->plot_trace_mode && !st->plot_pending && !st->plot_compile_queue &&
        !st->engine.isBusy() && !st->toast_until_ms)
        st->dirty_mask |= CALC_DIRTY_TRACE;
    else st->dirty_mask = CALC_DIRTY_FULL;
    // All visible curves share the same scale and abscissa. Keep the
    // original anchor (a rebase would introduce roundoff after a cycle);
    // measured y is always keyed separately by slot and x.
    st->plot_trace_mode = true;
    st->plot_trace_fn = slot;
    st->plot_trace_branch = branch;
}



static void handlePlotKey(CalcState *st, const flint::input::CalcEvent &ev) {
    if (st->popup != POPUP_NONE) {
        handlePopupKey(st, ev);
        return;
    }

    bool shifted = ev.alt;
    const bool is_repeat = ev.is_repeat;
    if (shifted) noteClearShift();

    if (shifted) {
        if (ev.kind == K::OpenPlot)  { openPlotSetupPopup(st); return; }
        if (ev.kind == K::OpenTable) { openNumSetupPopup(st); return; }
        if (ev.kind == K::OpenSymb)  { openModesPopup(st); return; }
    }

    const int qd = eventDigitIndex(ev);
    if (!shifted && !is_repeat && qd == 9) { jumpPlotX(st, 0.0); return; }
    if (!shifted && !is_repeat && qd == 5) { openJumpXPopup(st); return; }
    if (!shifted && !is_repeat && qd == 8) { runPlotAnalysis(st, 8); return; }
    if (!shifted && !is_repeat && qd == 4) {
        st->plot_trace_slope = !st->plot_trace_slope;
        if (!st->plot_trace_mode || st->toast_until_ms) {
            st->plot_trace_mode = true;
            st->toast_until_ms = 0;
            st->dirty_mask = CALC_DIRTY_FULL;
        } else st->dirty_mask |= CALC_DIRTY_TOP;
        return;
    }

    if (!shifted && qd >= 0 && qd < 4) {
        if (calcPlotSlotEnabled(st, qd)) {
            selectTrace(st, qd, 0);
        } else {
            const bool zh = (config_get_language() == LANG_CHINESE);
            snprintf(st->scratch, sizeof(st->scratch),
                     zh ? "f%d 为空或未启用" : "f%d empty/off (SYMB)", qd + 1);
            setToast(st, st->scratch);
            st->dirty_mask = CALC_DIRTY_FULL;
        }
        return;
    }

    if (ev.kind == K::SoftAction && ev.arg == 0U) {
        st->plot_trace_mode = !st->plot_trace_mode;
        st->plot_trace_slope = false;
        st->dirty_mask = CALC_DIRTY_FULL;
    } else if ((ev.kind == K::SoftAction && ev.arg == 1U) || ev.kind == K::ZoomIn) {
        zoomPlot(st, 0.65);
    } else if ((ev.kind == K::SoftAction && ev.arg == 2U) || ev.kind == K::ZoomOut) {
        zoomPlot(st, 1.54);
    } else if (ev.kind == K::SoftAction && ev.arg == 3U) {
        if (shifted) {
            openPlotAnalysisPopup(st);
        } else if (st->plot_autofit_pending) {
            st->plot_autofit_pending = false;
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (st->plot_y_fitted) {
            double cy = (st->plot_y_min <= 0.0 && st->plot_y_max >= 0.0)
                            ? 0.0 : 0.5 * (st->plot_y_min + st->plot_y_max);
            applySquareYRange(st, cy);
            ensureSquareCurveVisible(st);
            if (anyPlotImplicit(st)) resamplePlot(st);
            else st->dirty_mask = CALC_DIRTY_FULL;
        } else {
            st->plot_autofit_pending = true;
            st->plot_autocenter_pending = false;
            settlePlotView(st);
            startQueuedPlotCompile(st);
            st->dirty_mask = CALC_DIRTY_FULL;
        }
    } else if (ev.kind == K::Backspace) {
        st->plot_x_min = PLOT_DEFAULT_XMIN;
        st->plot_x_max = PLOT_DEFAULT_XMAX;
        st->plot_y_fitted = false;
        applySquareYRange(st, 0.0);
        st->trace_px = st->vp.plot_w / 2;
        st->trace_exact_x = NAN;
        st->plot_autocenter_pending = true;
        resamplePlot(st);
    } else if (ev.kind == K::OpenCatalog || ev.kind == K::OpenPlotAnalysis) {
        openPlotAnalysisPopup(st);
    } else if (ev.kind == K::OpenTable) {
        enterTableMode(st);
    } else if ((ev.kind == K::SoftAction && ev.arg == 4U) || ev.kind == K::OpenSymb) {
        enterSymbMode(st);
    } else if (ev.kind == K::SoftAction && ev.arg == 5U) {
        if (shifted) {
            enterSysPlotMode(st);
        } else {
            st->mode = MODE_CALC;
            resetCursorBlink(st);
            st->dirty_mask = CALC_DIRTY_FULL;
        }
    } else if (ev.kind == K::NavLeft) {
        if (st->plot_trace_mode) {
            int step = shifted ? 10 : 1;
            st->trace_px -= step;
            if (st->trace_px < 0) st->trace_px = 0;
            st->dirty_mask |= CALC_DIRTY_TRACE;
        } else if (panAxis(st, st->plot_x_min, st->plot_x_max, -1, st->vp.plot_w)) {
            st->trace_exact_x = NAN;
            resamplePlot(st);
        }
    } else if (ev.kind == K::NavRight) {
        if (st->plot_trace_mode) {
            int step = shifted ? 10 : 1;
            st->trace_px += step;
            if (st->trace_px >= st->vp.plot_w) st->trace_px = st->vp.plot_w - 1;
            st->dirty_mask |= CALC_DIRTY_TRACE;
        } else if (panAxis(st, st->plot_x_min, st->plot_x_max, 1, st->vp.plot_w)) {
            st->trace_exact_x = NAN;
            resamplePlot(st);
        }
    } else if (ev.kind == K::NavUp || ev.kind == K::NavDown) {
        int dir = (ev.kind == K::NavUp) ? -1 : 1;
        int cur = calcPlotSlotEnabled(st, st->plot_trace_fn) ? st->plot_trace_fn : calcFirstActivePlotSlot(st);
        if (!shifted && st->plot_trace_mode && cur >= 0) {
            const int branches = st->plot_data[cur].is_implicit
                                 ? plotGetImplicitBranchCount(st, cur, st->trace_px) : 0;
            if (branches > 1) {
                int b = (st->plot_trace_branch % branches + branches) % branches;
                if (b + dir >= 0 && b + dir < branches) {
                    selectTrace(st, cur, b + dir);
                    return;
                }
            }
            if (branches > 1 || calcActivePlotCount(st) > 1) {
                int next = nextActivePlotSlot(st, cur, dir);
                if (next >= 0) {
                    int count = dir < 0 && st->plot_data[next].is_implicit
                              ? (next == cur ? branches : plotGetImplicitBranchCount(st, next, st->trace_px))
                              : 0;
                    selectTrace(st, next, count > 1 ? count - 1 : 0);
                    return;
                }
            }
        }
        if (!panAxis(st, st->plot_y_min, st->plot_y_max, (ev.kind == K::NavUp) ? 1 : -1, st->vp.plot_h)) return;
        if (anyPlotImplicit(st)) {
            resamplePlot(st);
            return;
        }
        st->dirty_mask = CALC_DIRTY_FULL;
    } else if (ev.kind == K::PlotPanNorm) {
        if (ev.dx != 0) {
            st->trace_px += ev.dx;
            if (st->trace_px < 0) st->trace_px = 0;
            if (st->trace_px >= st->vp.plot_w) st->trace_px = st->vp.plot_w - 1;
            st->dirty_mask |= CALC_DIRTY_TRACE;
        }
    } else if (ev.kind == K::TraceSetCol) {
        int col = ev.dx;
        if (col < 0) col = 0;
        if (col >= st->vp.plot_w) col = st->vp.plot_w - 1;
        st->trace_px = col;
        st->plot_trace_mode = true;
        st->dirty_mask |= CALC_DIRTY_TRACE;
    } else if (shifted) {
        st->dirty_mask |= CALC_DIRTY_TOP;
    }
}


static void handleSysPlotKey(CalcState *st, const flint::input::CalcEvent &ev) {
    if (st->popup != POPUP_NONE) {
        handlePopupKey(st, ev);
        return;
    }
    if (!ensureSysPlot(st)) return;
    SysPlotSession *sp = st->sys_plot;
    const bool shifted = ev.alt;
    const bool is_repeat = ev.is_repeat;

    if (ev.kind == K::SoftAction && ev.arg == 0U) {
        sp->kind = SYSPLOT_BODE;
        recomputeSysPlot(st, true);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (ev.kind == K::SoftAction && ev.arg == 1U) {
        sp->kind = SYSPLOT_RLOCUS;
        recomputeSysPlot(st, true);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (ev.kind == K::SoftAction && ev.arg == 2U) {
        sp->kind = SYSPLOT_NYQUIST;
        recomputeSysPlot(st, true);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if ((ev.kind == K::SoftAction && ev.arg == 3U) || (!is_repeat && ev.kind == K::Confirm)) {
        openSysPlotTfPopup(st);
        return;
    }
    if (ev.kind == K::SoftAction && ev.arg == 4U) {
        if (shifted && sp->kind == SYSPLOT_BODE) {
            sp->use_hz = !sp->use_hz;
            st->dirty_mask = CALC_DIRTY_FULL;
        } else {
            openSysPlotInfoPopup(st);
        }
        return;
    }
    if (ev.kind == K::SoftAction && ev.arg == 5U) {
        st->mode = MODE_CALC;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (ev.kind == K::OpenSymb) { enterSymbMode(st); return; }
    if (ev.kind == K::OpenPlot) {
        if (shifted) openSysPlotTfPopup(st);
        else {
            st->mode = MODE_PLOT;
            st->dirty_mask = CALC_DIRTY_FULL;
            resamplePlot(st);
        }
        return;
    }
    if (ev.kind == K::NavLeft || ev.kind == K::NavRight) {
        int dir = (ev.kind == K::NavRight) ? 1 : -1;
        int step = shifted ? 8 : 1;
        int max_n = (sp->kind == SYSPLOT_BODE) ? SYS_BODE_N
                    : (sp->kind == SYSPLOT_RLOCUS) ? SYS_RL_STEPS : SYS_NYQ_N;
        sp->trace_idx += dir * step;
        if (sp->trace_idx < 0) sp->trace_idx = 0;
        if (sp->trace_idx >= max_n) sp->trace_idx = max_n - 1;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (ev.kind == K::NavUp || ev.kind == K::NavDown) {
        if (sp->kind == SYSPLOT_RLOCUS && sp->rlocus.n_branches > 1) {
            int nb = sp->rlocus.n_branches;
            sp->rl_branch = (sp->rl_branch + ((ev.kind == K::NavDown) ? 1 : (nb - 1))) % nb;
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (sp->kind == SYSPLOT_BODE) {
            sp->use_hz = !sp->use_hz;
            st->dirty_mask = CALC_DIRTY_FULL;
        }
        return;
    }
    if (ev.kind == K::ZoomIn || ev.kind == K::ZoomOut) {
        bool zoom_in = (ev.kind == K::ZoomIn);
        if (sp->kind == SYSPLOT_BODE) {
            double mid = 0.5 * (sp->bode_lmin + sp->bode_lmax);
            double half = 0.5 * (sp->bode_lmax - sp->bode_lmin) * (zoom_in ? 0.7 : 1.4);
            if (half < 0.75) half = 0.75;
            if (half > 5.0) half = 5.0;
            sp->bode_lmin = mid - half;
            sp->bode_lmax = mid + half;
            recomputeSysPlot(st, false);
        } else {
            double cx = 0.5 * (sp->plane_xmin + sp->plane_xmax);
            double cy = 0.5 * (sp->plane_ymin + sp->plane_ymax);
            double f = zoom_in ? 0.65 : 1.5;
            double hx = 0.5 * (sp->plane_xmax - sp->plane_xmin) * f;
            double hy = 0.5 * (sp->plane_ymax - sp->plane_ymin) * f;
            if (hx > 1e-4 && hx < 1e6) {
                sp->plane_xmin = cx - hx;
                sp->plane_xmax = cx + hx;
                sp->plane_ymin = cy - hy;
                sp->plane_ymax = cy + hy;
                sp->plane_custom = true;
            }
        }
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if ((ev.kind == K::QuickIndex && ev.arg == 9U) || ev.kind == K::Backspace) {
        recomputeSysPlot(st, true);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
}


static void handleHistoryBrowseKey(CalcState *st, const flint::input::CalcEvent &ev) {
    bool shifted = ev.alt;

    if (ev.kind == K::NavUp) {
        if (shifted) { noteClearShift(); st->dirty_mask |= CALC_DIRTY_TOP; }
        if (st->hist_focus > 0) {
            if (st->hist[st->hist_focus].canFlip()) st->dirty_mask |= CALC_DIRTY_SOFT;
            st->hist_focus = shifted ? 0 : st->hist_focus - 1;
            st->hist_hscroll = 0;
            calcHistEnsureVisible(st);
            st->dirty_mask |= CALC_DIRTY_HIST;
        }
        return;
    }
    if (ev.kind == K::NavDown) {
        if (shifted) { noteClearShift(); st->dirty_mask |= CALC_DIRTY_TOP; }
        if (st->hist_focus + 1 < st->hist_count || shifted) {
            st->hist_focus = shifted ? st->hist_count - 1 : st->hist_focus + 1;
            if (st->hist[st->hist_focus].canFlip()) st->dirty_mask |= CALC_DIRTY_SOFT;
            st->hist_hscroll = 0;
            calcHistEnsureVisible(st);
            st->dirty_mask |= CALC_DIRTY_HIST;
        } else {
            st->hist_focus = -1;
            st->hist_hscroll = 0;
            resetCursorBlink(st);
            st->dirty_mask = CALC_DIRTY_FULL;
        }
        return;
    }
    if (ev.kind == K::NavLeft || ev.kind == K::NavRight) {
        const int step = shifted ? 10 : 3;
        if (shifted) { noteClearShift(); st->dirty_mask |= CALC_DIRTY_TOP; }
        const bool stable = !(st->dirty_mask & ~(CALC_DIRTY_TOP | CALC_DIRTY_PAN));
        const int end = stable ? st->hist_end : UINT16_MAX;
        int next = st->hist_hscroll + ((ev.kind == K::NavRight) ? step : -step);
        if (next < 0) next = 0;
        if (next > end) next = end;
        if (next != st->hist_hscroll) {
            st->hist_hscroll = (uint16_t)next;
            st->dirty_mask |= stable ? CALC_DIRTY_PAN : CALC_DIRTY_HIST;
        }
        return;
    }
    if (ev.kind == K::SoftAction && ev.arg == 0U) {
        noteClearShift();
        setMainEditorText(st, st->hist[st->hist_focus].expr);
        st->hist_focus = -1;
        st->hist_hscroll = 0;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (ev.kind == K::SoftAction && ev.arg == 1U) {
        noteClearShift();
        if (!st->hist[st->hist_focus].displayError()) {
            if (!insertEditorResult(st, st->hist[st->hist_focus].visibleResult(st->live_matrix))) return;
        }
        st->hist_focus = -1;
        st->hist_hscroll = 0;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (ev.kind == K::SoftAction && ev.arg == 2U) {
        noteClearShift();
        handleResultView(st);
        return;
    }
    if ((ev.kind == K::SoftAction && ev.arg == 3U) || ev.kind == K::OpenPretty) {
        noteClearShift();
        openPrettyPopup(st, st->hist_focus);
        return;
    }
    if (ev.kind == K::MathAction && ev.math == flint::input::CalcMathAction::Copy) {
        noteClearShift();
        const int idx = st->hist_focus;
        if (idx >= 0 && idx < st->hist_count) {
            const auto &h = st->hist[idx];
            if (!h.displayError()) {
                const char *res = h.visibleResult(st->live_matrix);
                if (strlen(res) < sizeof(st->clipboard)) {
                    calcCopyStrSafe(st->clipboard, sizeof(st->clipboard), res);
                    setToast(st, "Copied result");
                } else {
                    setToast(st, "Result too long - use ans");
                }
            } else {
                calcCopyStrSafe(st->clipboard, sizeof(st->clipboard), h.expr);
                setToast(st, "Copied expression");
            }
            st->dirty_mask |= CALC_DIRTY_TOP;
        }
        return;
    }
    if ((ev.kind == K::SoftAction && ev.arg == 4U) || ev.kind == K::Backspace) {
        noteClearShift();
        int idx = st->hist_focus;
        if (idx >= 0 && idx < st->hist_count) {
            st->dirty_mask |= CALC_DIRTY_SOFT;
            st->hist.erase(idx, st->hist_count);
            st->hist_count--;
            st->history_dirty = true;
            st->hist_hscroll = 0;
            if (st->hist_count == 0) {
                st->hist_focus = -1;
                st->dirty_mask = CALC_DIRTY_FULL;
            } else {
                if (st->hist_focus >= st->hist_count) st->hist_focus = st->hist_count - 1;
                st->dirty_mask |= CALC_DIRTY_HIST;
            }
            calcHistEnsureVisible(st);
        }
        return;
    }
    if (ev.kind == K::SoftAction && ev.arg == 5U) {
        noteClearShift();
        st->hist_focus = -1;
        st->hist_hscroll = 0;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (ev.kind == K::ConfirmAlt) {
        noteClearShift();
        if (!st->hist[st->hist_focus].displayError()) {
            if (!insertEditorResult(st, st->hist[st->hist_focus].visibleResult(st->live_matrix))) return;
        }
        st->hist_focus = -1;
        st->hist_hscroll = 0;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (ev.kind == K::Confirm) {
        if (shifted) {
            noteClearShift();
            if (!st->hist[st->hist_focus].displayError()) {
                if (!insertEditorResult(st, st->hist[st->hist_focus].visibleResult(st->live_matrix))) return;
            }
        } else {
            setMainEditorText(st, st->hist[st->hist_focus].expr);
        }
        st->hist_focus = -1;
        st->hist_hscroll = 0;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (ev.kind == K::OpenSymb) { noteClearShift(); enterSymbMode(st); return; }
    if (ev.kind == K::OpenPlot) { noteClearShift(); enterPlotMode(st); return; }
    if (ev.kind == K::OpenTable) { noteClearShift(); st->hist_focus = -1; enterTableMode(st); return; }

    /* Seamless return to editor if user starts typing while browsing history */
    st->hist_focus = -1;
    st->hist_hscroll = 0;
    if (calcUseNaturalEditor(st) ? handleNaturalKey(st, ev, true)
                                 : handleEditorKey(st, &st->editor, st->vp.ed_vis_chars, ev, true)) {
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
    } else if (shifted) {
        noteClearShift();
        st->dirty_mask = CALC_DIRTY_FULL;
    }
}


static bool autoCloseParens(CalcState *st) {
    CalcEditor &ed = st->editor;
    static_assert(sizeof(st->scratch)>=sizeof(ed.buf), "bracket depth");
    int depth = 0;
    bool quoted = false;
    for (int i=0; i<ed.len; ++i) {
        const char c = ed.buf[i];
        if (c=='"') quoted = !quoted;
        else if (quoted) {
            if (c=='\\' && i+1<ed.len) ++i;
        } else if (c=='(' || c=='[' || c=='{') {
            st->scratch[depth++] = c=='(' ? ')' : c=='[' ? ']' : '}';
        } else if (c==')' || c==']' || c=='}') {
            if (!depth || st->scratch[--depth]!=c) return true;
        }
    }
    if (quoted || !depth) return true;
    if (ed.len+depth >= (int)sizeof(ed.buf)) {
        setToast(st, "No room to close brackets");
        return false;
    }
    ed.changed(ed.len);
    while (depth) {
        ed.generated.add(ed.len);
        ed.buf[ed.len++] = st->scratch[--depth];
    }
    ed.buf[ed.len] = 0;
    ed.cursor = ed.len;
    editorUpdateScroll(&ed, st->vp.ed_vis_chars);
    return true;
}



static void handleCalcKey(CalcState *st, const flint::input::CalcEvent &ev) {
    if (st->popup != POPUP_NONE) {
        handlePopupKey(st, ev);
        return;
    }
    if (st->hist_focus >= 0 && st->hist_focus < st->hist_count) {
        handleHistoryBrowseKey(st, ev);
        return;
    }

    if (ev.kind == K::SoftAction) {
        switch (ev.arg) {
        case 0U: {
            bool shifted_f1 = ev.alt;
            noteClearShift();
            st->popup = shifted_f1 ? POPUP_TMPL : POPUP_CAS;
            st->popup_sel = 0;
            st->dirty_mask = CALC_DIRTY_FULL;
            return;
        }
        case 1U:
            noteClearShift();
            st->popup = POPUP_FUNC;
            st->popup_sel = 0;
            st->dirty_mask = CALC_DIRTY_FULL;
            return;
        case 2U:
            if (ev.alt && calcUseNaturalEditor(st)) {
                noteClearShift();
                if (st->nat.insertMatrixCol()) {
                    syncNatToLinear(st);
                    setToast(st, "Matrix: +Col");
                    st->dirty_mask = CALC_DIRTY_FULL;
                    return;
                }
            }
            noteClearShift();
            handleResultView(st);
            return;
        case 3U:
            if (ev.alt) {
                noteClearShift();
                openPrettyPopup(st, st->hist_count - 1);
                return;
            }
            st->deg_mode = !st->deg_mode;
            config_set_calc_deg(st->deg_mode);
            st->dirty_mask |= (CALC_DIRTY_TOP | CALC_DIRTY_SOFT);
            return;
        case 4U: {
            bool shifted_f5 = ev.alt;
            noteClearShift();
            if (shifted_f5) {
                openEePopup(st);
                return;
            }
            st->popup = POPUP_MENU;
            st->popup_sel = 0;
            st->dirty_mask = CALC_DIRTY_FULL;
            return;
        }
        case 5U: {
            bool shifted_f6 = ev.alt;
            noteClearShift();
            if (shifted_f6) {
                enterSysPlotMode(st);
                return;
            }
            enterPlotMode(st);
            return;
        }
        default: break;
        }
    }

    if (ev.kind == K::OpenSymb) {
        if (ev.alt) openModesPopup(st);
        else enterSymbMode(st);
        return;
    }
    if (ev.kind == K::OpenPlot) {
        if (ev.alt) openPlotSetupPopup(st);
        else enterPlotMode(st);
        return;
    }
    if (ev.kind == K::OpenTable) {
        if (ev.alt) openNumSetupPopup(st);
        else enterTableMode(st);
        return;
    }
    if (ev.kind == K::OpenTemplates) {
        noteClearShift();
        st->popup = POPUP_TMPL;
        st->popup_sel = 0;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (ev.kind == K::OpenCas) {
        noteClearShift();
        st->popup = POPUP_CAS;
        st->popup_sel = 0;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (ev.kind == K::OpenFunc) {
        noteClearShift();
        st->popup = POPUP_FUNC;
        st->popup_sel = 0;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (ev.kind == K::OpenMenu) {
        noteClearShift();
        st->popup = POPUP_MENU;
        st->popup_sel = 0;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (ev.kind == K::OpenEe) {
        noteClearShift();
        openEePopup(st);
        return;
    }
    if (ev.kind == K::OpenPretty) {
        noteClearShift();
        openPrettyPopup(st, st->hist_count - 1);
        return;
    }
    if (ev.kind == K::ClearInput) {
        noteClearShift();
        clearMainEditor(st);
        resetCursorBlink(st);
        st->dirty_mask |= CALC_DIRTY_ED;
        return;
    }
    if (!ev.alt && ev.kind == K::OpenCatalog) { openCatalogPopup(st); return; }
    if (!ev.alt && ev.kind == K::OpenVars)    { openVarsPopup(st); return; }

    if (ev.kind == K::NavUp) {
        if (calcUseNaturalEditor(st) && st->nat.moveUp()) {
            resetCursorBlink(st);
            st->dirty_mask |= CALC_DIRTY_ED;
            return;
        }
        if (st->hist_count > 0) {
            st->hist_focus = st->hist_count - 1;
            st->hist_hscroll = 0;
            calcHistEnsureVisible(st);
            st->dirty_mask = CALC_DIRTY_FULL;
        }
        return;
    }
    if (ev.kind == K::NavDown) {
        if (calcUseNaturalEditor(st)) {
            if (!st->nat.moveDown()) st->nat.moveEnd();
        } else {
            st->editor.cursor = st->editor.len;
            editorUpdateScroll(&st->editor, st->vp.ed_vis_chars);
        }
        resetCursorBlink(st);
        st->dirty_mask |= CALC_DIRTY_ED;
        return;
    }
    if (ev.kind == K::ConfirmAlt) {
        noteClearShift();
        if (calcUseNaturalEditor(st)) {
            if (st->nat.isEmpty()) {
                handleResultView(st);
                return;
            }
            if (st->nat.jumpToFirstEmptySlot()) {
                setToast(st, "Fill empty box");
                resetCursorBlink(st);
                st->dirty_mask |= (CALC_DIRTY_HIST | CALC_DIRTY_ED);
                return;
            }
            syncNatToLinear(st);
            if (st->editor.len > 0) {
                startEval(st, st->editor.buf, true);
            }
            return;
        }
        if (st->editor.len > 0 && autoCloseParens(st)) {
            startEval(st, st->editor.buf, true);
        } else if (st->editor.len == 0) {
            handleResultView(st);
        }
        return;
    }
    if (ev.kind == K::Confirm && !ev.alt) {
        if (calcUseNaturalEditor(st)) {
            if (st->nat.isEmpty()) return;
            if (st->nat.jumpToFirstEmptySlot()) {
                setToast(st, "Fill empty box");
                resetCursorBlink(st);
                st->dirty_mask |= (CALC_DIRTY_HIST | CALC_DIRTY_ED);
                return;
            }
            syncNatToLinear(st);
            if (st->editor.len > 0) {
                startEval(st, st->editor.buf, st->approx_mode);
            }
            return;
        }
        if (st->editor.len > 0 && autoCloseParens(st)) {
            startEval(st, st->editor.buf, st->approx_mode);
        }
        return;
    }

    const bool had_shift = ev.alt;
    const bool prev_cleared = s_res ? s_res->clear_shift : false;
    bool handled = calcUseNaturalEditor(st)
                       ? handleNaturalKey(st, ev, true)
                       : handleEditorKey(st, &st->editor, st->vp.ed_vis_chars, ev, true);
    if (handled) {
        resetCursorBlink(st);
        st->dirty_mask |= CALC_DIRTY_ED;
        if ((s_res ? s_res->clear_shift : false) != prev_cleared) {
            st->dirty_mask |= CALC_DIRTY_TOP;
        }
    } else if (had_shift) {
        noteClearShift();
        st->dirty_mask |= CALC_DIRTY_TOP;
    }
}


static void pollEngineResults(CalcState *st) {
    if (st == NULL) return;

    bool context_changed = false;
    if (gridPopup(st->popup) && st->grid.pending && st->engine.takeGrid(&st->grid.data))
        context_changed = finishGrid(st);
    if (st->engine.takeEvalResult(&st->tmp_eval)) {
        context_changed = true;
        st->eval_pending = false;
        if (st->ee_eval_active && st->popup == POPUP_EE_SOLVE) {
            st->ee_eval_active = false;
            st->ee.solve_pending = false;
            const EeFormulaEntry *e = calcEeGet(st->ee.active_idx);
            if (st->tmp_eval.status == CALC_ERR_ABORTED) {
                calcCopyStrSafe(st->ee.result_banner, sizeof(st->ee.result_banner), ("Cancelled"));
                st->ee.solve_ok = false;
            } else if (st->tmp_eval.status != CALC_OK) {
                const char *err_s = st->tmp_eval.output[0] ? st->tmp_eval.output : "Solve error";
                calcCopyStrSafe(st->ee.result_banner, sizeof(st->ee.result_banner), (err_s));
                st->ee.solve_ok = false;
            } else if (e != NULL) {
                const char *raw = st->tmp_eval.output[0] ? st->tmp_eval.output : "0";
                calcCopyStrSafe(st->ee.result_raw, sizeof(st->ee.result_raw), raw);
                char refill[36];
                calcEeFormatResult(e, (int)st->ee.solve_target, raw,
                                   st->ee.result_banner, sizeof(st->ee.result_banner),
                                   refill, sizeof(refill), (config_get_language() == LANG_CHINESE));
                if (st->ee.solve_target >= 0 && st->ee.solve_target < e->param_count &&
                    refill[0] != '\0') {
                    calcCopyStrSafe(st->ee.fields[st->ee.solve_target],
                                sizeof(st->ee.fields[0]), refill);
                    st->ee.field_sel = (uint8_t)st->ee.solve_target;
                }
                st->ee.solve_ok = true;
            }
            noteRefreshInd(false);
            st->dirty_mask |= (CALC_DIRTY_TOP | CALC_DIRTY_POPUP | CALC_DIRTY_SOFT);
            return;
        }
        st->ee_eval_active = false;
        if (st->toast_kind == CalcState::TOAST_F2D) {
            st->toast_until_ms = 0;
            st->toast_kind = CalcState::TOAST_NONE;
        }
        if (st->hist_focus>=0 || st->popup==POPUP_PRETTY) st->dirty_mask|=CALC_DIRTY_SOFT;
        if (st->tmp_eval.status == CALC_ERR_ABORTED) {
            setToast(st, "Cancelled");
        } else {
            bool is_err = (st->tmp_eval.status != CALC_OK);
            const char *out_str = st->tmp_eval.output;
            if (out_str[0] == '\0') {
                if (st->tmp_eval.status == CALC_ERR_SYNTAX) out_str = "Syntax error";
                else if (st->tmp_eval.status == CALC_ERR_MEMORY) out_str = "Out of memory";
                else if (st->tmp_eval.status == CALC_ERR_EVAL) out_str = "Eval error";
                else out_str = "0";
            }

            const auto &out=st->tmp_eval;
            const bool matrix=out.matrix==MatrixPreview::Ready;
            histAppend(st, st->pending_expr, out_str, matrix ? st->engine.matrixView() : out.alternate,
                       is_err, out.is_approx, false, out.matrix, out.matrix_digits);
            if (matrix) st->live_shape=out.matrix_shape;
            if (matrix && is_err) setToast(st,"F3: preview; Ans kept");
            st->history_dirty = true;
            const char *current = st->editor.buf;
            while (*current == ' ') current++;
            if (st->eval_from_editor && !is_err && strcmp(current, st->pending_expr) == 0) {
                clearMainEditor(st);
            }
        }
        if (st->remote_eval_active) {
            if (st->remote_has_saved_deg) {
                st->deg_mode = st->remote_saved_deg;
                st->remote_has_saved_deg = false;
            }
            st->remote_eval_active = false;
            flint::services::remote_calc::complete(st->tmp_eval);
        }
        resetCursorBlink(st);
        noteRefreshInd(false);
        st->dirty_mask |= (CALC_DIRTY_TOP | CALC_DIRTY_HIST | CALC_DIRTY_ED);
    }

    // There is no second command in flight alongside a pending eval.
    // In launcher mode consume its result, but never queue a resample.
    if (st->home_wait) return;

    /* Detect async CAS context init completion */
    if (!st->cas_was_ready && st->engine.isReady()) {
        st->cas_was_ready = true;
        if (st->engine.varsReadFailed()) setToast(st, "VARS read failed - session only");
        st->dirty_mask |= CALC_DIRTY_TOP;
    }

    if (st->engine.takeVarsList(&st->vars_list)) {
        st->vars_pending = false;
        noteRefreshInd(false);
        if (st->popup == POPUP_VARS && st->popup_sel >= st->vars_list.count) {
            st->popup_sel = (st->vars_list.count > 0) ? (st->vars_list.count - 1) : 0;
            if (st->vars_scroll > st->popup_sel) st->vars_scroll = st->popup_sel;
        }
        st->dirty_mask |= CALC_DIRTY_HIST;
    }

    if (st->engine.takePurgeDone()) {
        context_changed = true;
        st->purge_pending = false;
        noteRefreshInd(false);
        st->vars_list.count = 0;
        if (st->popup == POPUP_VARS && st->engine.beginListVars()) {
            st->vars_pending = true;
        }
        st->dirty_mask |= CALC_DIRTY_HIST;
    }

    if (CalcPlotData *result = st->engine.takePlotResult()) {
        st->plot_pending = false;
        int slot = (result->slot >= 0 && result->slot < CALC_PLOT_SLOTS) ? result->slot : 0;
        if (calcPlotSlotEnabled(st, slot) && !calcPlotSlotPending(st, slot) &&
            st->plot_pending_revision == st->plot_revision[slot]) {
            if (result->aborted) {
                setToast(st, "Plot cancelled");
            } else if (st->plot_pending_deg == st->deg_mode &&
                       result->x_min == st->plot_x_min && result->x_max == st->plot_x_max &&
                       (!result->is_implicit ||
                        (result->y_min == st->plot_y_min && result->y_max == st->plot_y_max))) {
                if (slot == st->measured_slot) st->measured_slot = -1;
                st->plot_data[slot].adoptResult(*result);
                st->plot_deg_compiled[slot] = st->plot_pending_deg;
                if (!st->plot_data[slot].valid && st->plot_data[slot].err_msg[0] != '\0' &&
                    calcActivePlotCount(st) > 1) {
                    snprintf(st->scratch, sizeof(st->scratch), "f%d: %s",
                             slot + 1, (st->plot_data[slot].err_msg));
                    setToast(st, st->scratch);
                }
            } else if (st->plot_pending_deg == st->deg_mode) {
                /* Viewport changed while compiling (e.g. vertical pan on implicit plot) */
                queuePlotCompile(st, slot);
            }
        }
        settlePlotView(st);
        noteRefreshInd(false);
        st->dirty_mask = CALC_DIRTY_FULL;
    }

    CalcRootResult root;
    const bool got_root = st->engine.takePlotRoot(&root);
    if (got_root) {
        noteRefreshInd(false);
        if (root.action == PLOT_INTEGRAL && st->popup == POPUP_INTEGRAL && st->follow_root) {
            invalidateModalBody(st);
            st->dirty_mask |= CALC_DIRTY_SOFT;
            if (st->plot_trace_slope) st->dirty_mask |= CALC_DIRTY_TOP;
        } else st->dirty_mask = CALC_DIRTY_FULL;
    }
    if (got_root && st->follow_root && st->mode == MODE_PLOT &&
        !st->plot_pending && st->plot_compile_queue == 0U &&
        calcPlotSlotEnabled(st, st->plot_root_slot1) &&
        (root.action != PLOT_INTERSECTION || calcPlotSlotEnabled(st, st->plot_root_slot2))) {
        showPlotAnalysis(st, st->plot_root_slot1, root);
    }
    if (got_root) st->follow_root = false;

    if (context_changed) {
        // Even a fast RPN program may contain folded values of CAS variables.
        for (int slot = 0; slot < CALC_PLOT_SLOTS; ++slot) {
            if (st->engine.plotUsesCas(slot))
                invalidatePlotSlot(st, slot);
        }
    }
    if (st->engine.takeResetDone()) {
        context_changed = true;
        st->reset_pending = false;
        for (int slot = 0; slot < CALC_PLOT_SLOTS; ++slot) invalidatePlotSlot(st, slot);
        setToast(st, "CAS restarted");
        noteRefreshInd(false);
        st->dirty_mask |= (CALC_DIRTY_TOP | CALC_DIRTY_HIST);
    }

    if (context_changed && (st->mode == MODE_PLOT || st->mode == MODE_TABLE))
        resamplePlot(st);
    else
        startQueuedPlotCompile(st);
}


bool calcIsBusy(const CalcState *st) {
    return st != nullptr && st->engine.isBusy();
}

CalcState::CalcState()
    : engine(),
      vp(),
      mode(MODE_CALC),
      popup(POPUP_NONE),
      popup_sel(0),
      char_palette(CalcCharPalette::Standard),
      deg_mode(false),
      approx_mode(false),
      pretty_mode(true),
      natural_mode(true),
      nat_box_h(16),
      hist_count(0),
      hist_focus(-1),
      hist_scroll(0),
      hist_hscroll(0),
      history_dirty(false),
      eval_pending(false),
      reset_pending(false),
      vars_pending(false),
      purge_pending(false),
      cas_was_ready(false),
      cat_id(CAT_ALL),
      cat_query_len(0),
      cat_match_count(0),
      cat_scroll(0),
      vars_scroll(0),
      pretty_hist_idx(-1),
      pretty_view_mode(0),
      pretty_pan_x(0),
      pretty_pan_y(0),
      pretty_last_res_h(44),
      plot_revision{},
      plot_pending(false),
      plot_pending_slot(0),
      plot_pending_revision(0U),
      plot_pending_deg(false),
      plot_autofit_pending(false),
      plot_compile_queue(0U),
      plot_trace_mode(true),
      plot_trace_fn(0),
      plot_trace_branch(0),
      plot_root_slot1(0),
      plot_root_slot2(1),
      plot_editing_fx(false),
      plot_edit_slot(0),
      symb_sel(0),
      plot_y_fitted(false),
      plot_autocenter_pending(false),
      plot_x_min(PLOT_DEFAULT_XMIN),
      plot_x_max(PLOT_DEFAULT_XMAX),
      plot_y_min(vp.default_ymin()),
      plot_y_max(vp.default_ymax()),
      trace_px(vp.plot_w / 2),
      table_x0(0.0),
      table_step_idx(2),
      table_custom_step(0.0),
      table_col_offset(0),
      form_sel(0),
      help_page(0),
      cursor_visible(true),
      last_blink_ms(0U),
      last_sec(0U),
      last_hm(0xFFFFFFFFU),
      last_batt_dv(0xFFFFFFFFU),
      last_service_ms(0U),
      last_clock_session(false),
      last_busy_ms(0U),
      busy_anim(0U),
      toast_until_ms(0U),
      exit_code(CALC_EXIT_HOME),
      running(true),
      dirty_mask(CALC_DIRTY_FULL) {
    memset(&editor, 0, sizeof(editor));
    nat.init();
    memset(&plot_edit, 0, sizeof(plot_edit));
    memset(pending_expr, 0, sizeof(pending_expr));
    memset(&tmp_eval, 0, sizeof(tmp_eval));
    memset(cat_query, 0, sizeof(cat_query));
    memset(cat_matches, 0, sizeof(cat_matches));
    memset(&vars_list, 0, sizeof(vars_list));
    memset(&pretty_bounds, 0, sizeof(pretty_bounds));
    memset(plot_expr, 0, sizeof(plot_expr));
    memset(clipboard, 0, sizeof(clipboard));
    memset(form_buf, 0, sizeof(form_buf));
    memset(toast_msg, 0, sizeof(toast_msg));
    memset(scratch, 0, sizeof(scratch));
    for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
        plot_enabled[s] = false;
        plot_deg_compiled[s] = false;
    }
    strncpy(plot_expr[0], "sin(x)", sizeof(plot_expr[0]) - 1U);
    plot_enabled[0] = true;
    anchor_px = static_cast<uint16_t>(vp.plot_w / 2);
}

CalcState::~CalcState() {
    delete sys_plot;
    sys_plot = nullptr;
}

void CalcState::init(const CalcViewport &viewport) {
    vp = viewport;
    deg_mode = config_get_calc_deg();
    approx_mode = config_get_calc_approx();
    pretty_mode = config_get_calc_pretty();
    natural_mode = config_get_calc_natural();
    nat_box_h = calcEditorBoxH(this);
    plot_y_min = vp.default_ymin();
    plot_y_max = vp.default_ymax();
    trace_px = vp.plot_w / 2;
    anchor_px = static_cast<uint16_t>(vp.plot_w / 2);
    engine.setPlotDims(vp.plot_w, vp.plot_h);
}

bool CalcState::start_engine() {
    if (!engine.start()) return false;
    remote_eval_active = false;
    remote_has_saved_deg = false;
    flint::services::remote_calc::set_calc_active(true);
    calcLoadHistory(this);
    last_sec = flint::pal::power::rtc_get_sec();
    last_hm = (last_sec / 60U) % 1440U;
    if constexpr (flint::pal::caps().has_battery) {
        const auto batt = flint::pal::power::battery_status();
        last_batt_dv = batt.external_power ? 0U : (batt.mv / 100U);
    } else {
        last_batt_dv = 0U;
    }
    last_blink_ms = flint::pal::os::ticks_ms();
    last_busy_ms = last_blink_ms;
    last_service_ms = last_blink_ms;
    return true;
}

void CalcState::stop_engine() {
    if (remote_eval_active) {
        if (remote_has_saved_deg) {
            deg_mode = remote_saved_deg;
            remote_has_saved_deg = false;
        }
        CalcEvalResult aborted{};
        aborted.status = CALC_ERR_ABORTED;
        calcCopyStrSafe(aborted.output, sizeof(aborted.output), "Cancelled");
        remote_eval_active = false;
        flint::services::remote_calc::complete(aborted);
    }
    flint::services::remote_calc::set_calc_active(false);
    engine.stop();
}

CalcInputContext CalcState::input_context() const noexcept {
    if (home_wait) return CalcInputContext::HomeWait;
    if (popup == POPUP_INTEGRAL && follow_root) return CalcInputContext::IntegralBusy;
    if (gridPopup(popup) && grid.pending) return CalcInputContext::GridPending;
    if (popup == POPUP_CATALOG || popup == POPUP_EE) return CalcInputContext::FilterSearch;
    if (popup == POPUP_NONE) {
        if (mode == MODE_CALC || mode == MODE_SYMB) return CalcInputContext::TextEditor;
        return CalcInputContext::NavOrQuick;
    }
    if (popup == POPUP_EE_SOLVE || popup == POPUP_PLOT_SETUP || popup == POPUP_NUM_SETUP ||
        popup == POPUP_JUMP_X || popup == POPUP_INTEGRAL || popup == POPUP_SYSPLOT_TF ||
        (gridPopup(popup) && grid.editing)) {
        return CalcInputContext::TextEditor;
    }
    return CalcInputContext::NavOrQuick;
}

CalcStepResult CalcState::dispatch(const flint::input::CalcEvent &ev) {
    CalcStepResult res{};
    CalcStepResult *prev_res = s_res;
    s_res = &res;
    res.effects |= CALC_FX_NOTIFY_ACTIVITY;

    if (mode != MODE_PLOT) plot_trace_slope = false;

    if (home_wait) {
        if (ev.kind == K::ReturnToCalc) {
            home_wait = false;
            res.effects |= CALC_FX_REFRESH_IND | CALC_FX_FORCE_IND;
            dirty_mask = CALC_DIRTY_FULL;
        } else if (ev.kind == K::CancelOrBack && !home_cancel && engine.isBusy()) {
            engine.abortCurrent();
            home_cancel = true;
            res.home_overlay_key = CALC_HOME_KEY_ON;
            res.effects |= CALC_FX_DRAW_HOME_OVERLAY;
        } else if (ev.kind == K::GoHome || ev.kind == K::NavUp || ev.kind == K::NavDown ||
                   ev.kind == K::NavLeft || ev.kind == K::NavRight) {
            res.home_overlay_key = (ev.kind == K::NavUp) ? CALC_HOME_KEY_UP :
                                   (ev.kind == K::NavDown) ? CALC_HOME_KEY_DOWN :
                                   (ev.kind == K::NavLeft) ? CALC_HOME_KEY_LEFT :
                                   (ev.kind == K::NavRight) ? CALC_HOME_KEY_RIGHT :
                                   CALC_HOME_KEY_HOME;
            res.effects |= CALC_FX_DRAW_HOME_OVERLAY;
        }
        s_res = prev_res;
        return res;
    }

    if (popup == POPUP_INTEGRAL && follow_root) {
        if (!ev.is_repeat && (ev.kind == K::CancelOrBack || (ev.kind == K::SoftAction && ev.arg == 5U)) &&
            engine.isBusy()) {
            engine.abortCurrent();
        }
        s_res = prev_res;
        return res;
    }

    if (gridPopup(popup) && grid.pending) {
        if (ev.kind == K::CancelOrBack && !ev.alt &&
            (grid.data.cmd == GRID_SAVE || grid.data.cmd == GRID_STATS)) {
            engine.abortCurrent();
        }
        res.clear_shift = true;
        s_res = prev_res;
        return res;
    }

    if (gridPopup(popup) && grid.editing && grid.dirty &&
        (ev.kind == K::ReturnToCalc || ev.kind == K::GoHome || ev.kind == K::RequestShutdown)) {
        res.clear_shift = true;
        grid.confirm = GRID_PROMPT_NONE;
        grid.after_save = 0;
        setToast(this, "F5: Save    F6: Back");
        res.effects |= CALC_FX_REFRESH_IND;
        dirty_mask |= CALC_DIRTY_TOP | CALC_DIRTY_SOFT;
        s_res = prev_res;
        return res;
    }

    if (gridPopup(popup) && !ev.alt &&
        (ev.kind == K::CancelOrBack || ev.kind == K::OpenViews)) {
        gridKey(this, flint::input::CalcEvent::soft(5U));
        res.effects |= CALC_FX_REFRESH_IND;
        s_res = prev_res;
        return res;
    }

    if (!ev.is_repeat && ev.kind == K::RequestShutdown) {
        res.clear_shift = true;
        exit_code = CALC_EXIT_SHUTDOWN;
        running = false;
        s_res = prev_res;
        return res;
    }

    if (ev.kind != K::CancelOrBack) follow_root = false;

    if (ev.alt && (ev.kind == K::GoHome || ev.kind == K::OpenViews ||
                   ev.kind == K::OpenModes || ev.kind == K::OpenHelp) &&
        (popup == POPUP_MATRIX || popup == POPUP_LIST ||
         popup == POPUP_PLOT_SETUP || popup == POPUP_NUM_SETUP ||
         popup == POPUP_JUMP_X || popup == POPUP_INTEGRAL)) {
        res.clear_shift = true;
        if (gridPopup(popup)) dirty_mask |= CALC_DIRTY_SOFT;
        setToast(this, "Finish editing or press F6");
        res.effects |= CALC_FX_REFRESH_IND;
        dirty_mask |= CALC_DIRTY_TOP;
        s_res = prev_res;
        return res;
    }

    if (!ev.is_repeat && ev.kind == K::OpenModes) {
        openModesPopup(this);
        res.effects |= CALC_FX_REFRESH_IND;
        s_res = prev_res;
        return res;
    }
    if (!ev.is_repeat && ev.kind == K::GoHome) {
        exit_code = CALC_EXIT_HOME;
        if (eval_pending && engine.isBusy()) {
            home_wait = true;
            home_cancel = false;
            res.home_overlay_key = CALC_HOME_KEY_HOME;
            res.effects |= CALC_FX_DRAW_HOME_OVERLAY;
        } else {
            running = false;
        }
        s_res = prev_res;
        return res;
    }
    if (!ev.is_repeat && ev.kind == K::ShowAboutToast) {
        res.clear_shift = true;
        snprintf(scratch, sizeof(scratch), "FlintOS %s | Giac CAS",
                 flint::pal::caps().platform_name);
        setToast(this, scratch);
        res.effects |= CALC_FX_REFRESH_IND;
        dirty_mask |= CALC_DIRTY_TOP;
        s_res = prev_res;
        return res;
    }
    if (!ev.is_repeat && ev.kind == K::ReturnToCalc) {
        returnToCalc(this);
        s_res = prev_res;
        return res;
    }
    if (!ev.is_repeat && ev.kind == K::CancelOrBack) {
        if (engine.isBusy()) {
            plot_compile_queue = 0U;
            plot_autocenter_pending = plot_autofit_pending = false;
            engine.abortCurrent();
            setToast(this, "Cancelling...");
        } else if (popup != POPUP_NONE) {
            closePopup(this);
        } else if (plot_editing_fx) {
            plot_editing_fx = false;
            dirty_mask = CALC_DIRTY_FULL;
        } else if (mode == MODE_CALC && hist_focus >= 0) {
            hist_focus = -1;
            hist_hscroll = 0;
            resetCursorBlink(this);
            dirty_mask = CALC_DIRTY_FULL;
        } else if (mode == MODE_CALC && (editor.len > 0 || !nat.isEmpty())) {
            clearMainEditor(this);
            resetCursorBlink(this);
            dirty_mask |= CALC_DIRTY_ED;
        } else if (mode != MODE_CALC) {
            mode = MODE_CALC;
            resetCursorBlink(this);
            dirty_mask = CALC_DIRTY_FULL;
        }
        res.effects |= CALC_FX_REFRESH_IND;
        s_res = prev_res;
        return res;
    }
    if (!ev.is_repeat && ev.kind == K::OpenHelp) {
        if (popup == POPUP_HELP) closePopup(this);
        else openHelpPopup(this);
        res.effects |= CALC_FX_REFRESH_IND;
        s_res = prev_res;
        return res;
    }
    if (!ev.is_repeat && ev.kind == K::OpenViews) {
        if (popup != POPUP_NONE) {
            closePopup(this);
        } else if (plot_editing_fx) {
            setToast(this, "ENTER: Save    F6: Cancel");
        } else {
            popup = POPUP_VIEWS;
            popup_sel = (mode == MODE_CALC) ? 0 : (mode == MODE_SYMB) ? 1 : (mode == MODE_PLOT) ? 2 : 3;
            toast_until_ms = 0;
            dirty_mask = CALC_DIRTY_FULL;
        }
        res.effects |= CALC_FX_REFRESH_IND;
        s_res = prev_res;
        return res;
    }

    if (ev.is_repeat && ev.kind == K::Backspace &&
        (hist_focus >= 0 || popup == POPUP_VARS || (mode == MODE_SYMB && !plot_editing_fx))) {
        s_res = prev_res;
        return res;
    }

    const bool consume_shift = ev.alt;
    if (consume_shift && ev.kind == K::SoftAction && ev.arg == 1U && popup == POPUP_NONE &&
        ((mode == MODE_CALC && hist_focus < 0) || (mode == MODE_SYMB && plot_editing_fx))) {
        if (calcUseNaturalEditor(this)) {
            if (nat.insertMatrixRow()) {
                syncNatToLinear(this);
                setToast(this, "Matrix: +Row");
                dirty_mask = CALC_DIRTY_FULL;
            } else if (nat.jumpToFirstEmptySlot()) {
                resetCursorBlink(this);
                dirty_mask |= CALC_DIRTY_ED;
            } else {
                setToast(this, "SH+F1: 2D Templates");
                dirty_mask |= CALC_DIRTY_HIST;
            }
        } else {
            int width = vp.ed_vis_chars;
            CalcEditor *ed = calcActiveEditor(this, &width);
            if (!editorJumpPair(ed, width)) setToast(this, "Pair: no matching bracket");
            else {
                if (toast_kind == TOAST_PAIR && toast_until_ms) {
                    toast_until_ms = 0;
                    toast_kind = TOAST_NONE;
                    dirty_mask |= CALC_DIRTY_HIST;
                }
                resetCursorBlink(this);
                dirty_mask |= CALC_DIRTY_ED;
            }
        }
    } else if (mode == MODE_SYMB) {
        handleSymbKey(this, ev);
    } else if (mode == MODE_TABLE) {
        handleTableKey(this, ev);
    } else if (mode == MODE_SYSPLOT) {
        handleSysPlotKey(this, ev);
    } else if (mode == MODE_PLOT) {
        handlePlotKey(this, ev);
    } else {
        handleCalcKey(this, ev);
    }

    if (consume_shift && gridPopup(popup)) dirty_mask |= CALC_DIRTY_SOFT;
    if (consume_shift) {
        res.clear_shift = true;
        dirty_mask |= CALC_DIRTY_TOP;
    }
    res.effects |= CALC_FX_REFRESH_IND;
    s_res = prev_res;
    return res;
}

uint16_t CalcState::poll_engine() {
    CalcStepResult res{};
    CalcStepResult *prev_res = s_res;
    s_res = &res;
    if (remote_eval_active && flint::services::remote_calc::consume_abort()) {
        engine.abortCurrent();
    }
    pollEngineResults(this);
    if (!eval_pending && !engine.isBusy() && !home_wait && running) {
        flint::services::remote_calc::Request rreq{};
        if (flint::services::remote_calc::take_pending(rreq)) {
            closePopup(this);
            plot_editing_fx = false;
            mode = MODE_CALC;
            hist_focus = -1;
            hist_hscroll = 0;
            if (rreq.has_deg_override) {
                remote_has_saved_deg = true;
                remote_saved_deg = deg_mode;
                deg_mode = rreq.deg_override;
            } else {
                remote_has_saved_deg = false;
            }
            remote_eval_active = true;
            eval_from_editor = false;
            startEval(this, rreq.expr, rreq.approx);
            if (!eval_pending) {
                if (remote_has_saved_deg) {
                    deg_mode = remote_saved_deg;
                    remote_has_saved_deg = false;
                }
                CalcEvalResult err{};
                err.status = CALC_ERR_EVAL;
                calcCopyStrSafe(err.output, sizeof(err.output), "Eval start failed");
                remote_eval_active = false;
                flint::services::remote_calc::complete(err);
            }
            dirty_mask = CALC_DIRTY_FULL;
            noteRefreshInd(true);
        }
    }
    s_res = prev_res;
    return res.effects;
}

CalcStepResult CalcState::tick(uint32_t now_ms, uint32_t rtc_sec, bool *woke_from_standby,
                               bool session_clock) {
    (void)woke_from_standby;
    CalcStepResult res{};
    if (toast_until_ms != 0U && static_cast<int32_t>(now_ms - toast_until_ms) >= 0) {
        toast_until_ms = 0U;
        dirty_mask |= CALC_DIRTY_HIST;
    }
    if (engine.isBusy()) {
        if (static_cast<uint32_t>(now_ms - last_busy_ms) >= CALC_BUSY_ANIM_MS) {
            last_busy_ms = now_ms;
            busy_anim = static_cast<uint8_t>((busy_anim + 1U) % 3U);
            dirty_mask |= CALC_DIRTY_TOP;
        }
    }
    const bool has_cursor =
        ((mode == MODE_CALC && hist_focus < 0 && popup == POPUP_NONE && !engine.isBusy()) ||
         (mode == MODE_SYMB && plot_editing_fx && popup == POPUP_NONE));
    if (has_cursor && static_cast<uint32_t>(now_ms - last_blink_ms) >= CALC_CURSOR_BLINK_MS) {
        last_blink_ms = now_ms;
        cursor_visible = !cursor_visible;
        dirty_mask |= CALC_DIRTY_ED;
    }
    /* Two independent 1 Hz events: auto-off service runs on OS time so a dead
       RTC cannot stall it; top-bar redraw follows displayed clock/battery. */
    const bool service_due = (now_ms - last_service_ms) >= 1000U;
    if (service_due) {
        last_service_ms = now_ms;
        res.check_auto_off = !engine.isBusy();
    }
    if (service_due || rtc_sec != last_sec || session_clock != last_clock_session) {
        last_sec = rtc_sec;
        last_clock_session = session_clock;
        if (mode == MODE_CALC) {
            const uint32_t cur_key = ((rtc_sec / 60U) % 1440U) |
                                     (session_clock ? 0x80000000U : 0U);
            uint32_t cur_dv = 0U;
            if constexpr (flint::pal::caps().has_battery) {
                const auto batt = flint::pal::power::battery_status();
                cur_dv = batt.external_power ? 0U : (batt.mv / 100U);
            }
            if (cur_key != last_hm || cur_dv != last_batt_dv) {
                last_hm = cur_key;
                last_batt_dv = cur_dv;
                dirty_mask |= CALC_DIRTY_TOP;
            }
        }
    }
    return res;
}

void CalcState::save_and_cleanup(bool *vars_unsaved_out, bool *vars_read_failed_out,
                                 bool *hist_unsaved_out) {
    if (eval_pending && !engine.isBusy()) poll_engine();
    stop_engine();
    if (vars_unsaved_out) *vars_unsaved_out = engine.varsUnsavedAfterStop();
    if (vars_read_failed_out) *vars_read_failed_out = engine.varsReadFailed();
    calcSaveHistory(this);
    if (hist_unsaved_out) *hist_unsaved_out = history_dirty;
    config_flush_if_dirty();
    calcPrettyReleaseCache();
}
