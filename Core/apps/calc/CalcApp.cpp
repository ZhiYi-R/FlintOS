#include "CalcApp.h"
#include "CalcCatalog.h"
#include "CalcEE.h"
#include "CalcSysPlot.h"
#include "CalcEngine.h"
#include "CalcStatsView.h"
#include "CalcDecimal.h"
#include "CalcHistory.h"
#include "CalcPairs.h"
#include "CalcPretty.h"
#include "CalcNaturalEdit.h"
#include "CalcPlotProjection.h"

#include "SystemConfig.h"
#include "SystemUI.h"
#include "UICore.h"
#include "UI_Config.h"
#include "UI_Language.h"
#include "CalcStorage.h"
#include "pal/compiler.hpp"
#include "pal/pal.hpp"

extern "C" {
void SystemNotifyUserActivity(void);
bool SystemCheckAutoPowerOff(void);
}

/* Global display dimensions linked by Giac CAS (derived from active PAL DisplaySpec). */
extern const int LCD_WIDTH_PX = LCD_PIX_W;
extern const int LCD_HEIGHT_PX = LCD_PIX_H;

#include <ctype.h>
#include <float.h>
#include <math.h>
#include <new>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CALC_DRAW_FAST FLINT_HOT_ARM

namespace {

static constexpr bool kCompact = flint::pal::display::kCompact;
static constexpr bool kIsMono1 = (flint::pal::display::kFormat == flint::pal::PixelFormat::Mono1bpp);
static constexpr uint8_t kLightDivCol = kIsMono1 ? UI_COL_BORDER : UI_COL_PILL_BG;
static constexpr auto kContrast = flint::pal::display::kSpec.contrast;

static constexpr int MENU_ROWS = kCompact ? 2 : 6;
static constexpr int CATALOG_ROWS = kCompact ? 2 : 5;
static constexpr int EE_VIS_ROWS = kCompact ? 2 : 4;
static constexpr int VARS_VIS_ROWS = kCompact ? 2 : 5;
static constexpr int LIST_VIS_ROWS = kCompact ? 2 : 5;
static constexpr int PLOT_CALC_VIS_ROWS = kCompact ? 2 : 6;
static constexpr int TABLE_VIS_ROWS = kCompact ? 3 : 6;
static constexpr int PRETTY_X = kCompact ? 4 : 10;
static constexpr int PRETTY_Y = kCompact ? (UI_CONTENT_Y + 12) : 32;
static constexpr int PRETTY_W = LCD_PIX_W - (kCompact ? 8 : 20);
static constexpr int PRETTY_H = kCompact ? (UI_CONTENT_H - 14) : 73;

/* ============================================================================
 * Constants & Layout Geometry (parameterized by PAL DisplaySpec)
 * ============================================================================ */

static const int CALC_HIST_MAX            = 20;
static const int CALC_HIST_VISIBLE        = kCompact ? 1 : 3;
static const size_t CALC_HIST_EXPR_MAX    = CALC_EXPR_MAX;
static const size_t CALC_HIST_RES_MAX     = CALC_OUT_MAX;
/* E, two tabs, 191 input bytes, 255 result bytes, newline. With an
 * alternate the two shorter strings and their separator fit in 255 bytes. */
static const size_t CALC_HIST_LINE_MAX    = CALC_HIST_EXPR_MAX + CALC_HIST_RES_MAX + 2U;
static const size_t CALC_HIST_FILE_MAX    = CALC_HIST_MAX * CALC_HIST_LINE_MAX + 1U;
static const CalcStoragePaths CALC_HIST_FILES = {
    "/calc_history.txt", "/calc_history.bak", "/calc_history.tmp"
};

/* Partial-redraw dirty bitmask (avoids full-screen DMA on typing/busy ticks) */
static const uint8_t CALC_DIRTY_TOP       = 0x01U;
static const uint8_t CALC_DIRTY_HIST      = 0x02U;
static const uint8_t CALC_DIRTY_ED        = 0x04U;
static const uint8_t CALC_DIRTY_SOFT      = 0x08U;
static const uint8_t CALC_DIRTY_TRACE     = 0x10U;
static const uint8_t CALC_DIRTY_POPUP     = 0x20U;
static const uint8_t CALC_DIRTY_TABLE     = 0x40U;
// Mutually exclusive owners: only a clean Calc result flip can reuse the
// table-row bit. Any transition or mixed frame repaints history instead.
static const uint8_t CALC_DIRTY_RESULT    = CALC_DIRTY_TABLE;
static const uint8_t CALC_DIRTY_PAN       = 0x80U;
static const uint8_t CALC_DIRTY_FULL      = 0x0FU;

/* Calc Mode vertical layout */
static const int CALC_HIST_Y0             = UI_CONTENT_Y;
static const int CALC_ED_BOX_H            = kCompact ? 12 : 16;
static const int CALC_ED_Y0               = kCompact ? (UI_SOFTKEY_Y - CALC_ED_BOX_H - 1) : 93;
static const int CALC_ED_Y1               = UI_SOFTKEY_Y - 1;
static const int CALC_HIST_Y1             = CALC_ED_Y0 - 1;
static const int CALC_HIST_ITEM_H         = kCompact ? 20 : 25;
static const int CALC_HIST_ITEM_STRIDE    = kCompact ? 21 : 26;

static const int CALC_ED_BOX_X            = kCompact ? 2 : 3;
static const int CALC_ED_BOX_Y            = kCompact ? CALC_ED_Y0 : 94;
static const int CALC_ED_BOX_W            = LCD_PIX_W - (kCompact ? 4 : 6);
static const int CALC_ED_TEXT_X           = CALC_ED_BOX_X + (kCompact ? 3 : 4);
static const int CALC_ED_TEXT_Y           = CALC_ED_BOX_Y + 2;
static const int CALC_ED_VIS_CHARS        = kCompact ? ((CALC_ED_BOX_W - 10) / 6) : 40;

/* Plot Mode canvas layout */
static const int PLOT_X0                  = 0;
static const int PLOT_X1                  = LCD_PIX_W - 1;
static const int PLOT_W                   = LCD_PIX_W;
static const int PLOT_Y0                  = UI_CONTENT_Y;
static const int PLOT_Y1                  = UI_CONTENT_Y + UI_CONTENT_H - 1;
static const int PLOT_H                   = UI_CONTENT_H;

static const double PLOT_DEFAULT_XMIN     = -6.5;
static const double PLOT_DEFAULT_XMAX     = 6.5;
static const double PLOT_PIXEL_ASPECT     = (double)(PLOT_H - 1) / (double)(PLOT_W - 1);
static const double PLOT_DEFAULT_YMIN     = -6.5 * PLOT_PIXEL_ASPECT;
static const double PLOT_DEFAULT_YMAX     = 6.5 * PLOT_PIXEL_ASPECT;

/* Key repeat & animation timings */
static const uint32_t KEY_REPEAT_DELAY_MS = 260U;
static const uint32_t KEY_REPEAT_RATE_MS  = 45U;
static const uint32_t CURSOR_BLINK_MS     = 500U;
static const uint32_t BUSY_ANIM_MS        = 250U;
static const uint32_t TOAST_DURATION_MS   = 1100U;

enum CalcMode {
    MODE_CALC    = 0,
    MODE_PLOT    = 1,
    MODE_TABLE   = 2,
    MODE_SYMB    = 3,
    MODE_SYSPLOT = 4
};

enum CalcPopup {
    POPUP_NONE       = 0,
    POPUP_CAS        = 1,
    POPUP_FUNC       = 2,
    POPUP_MENU       = 3,
    POPUP_CATALOG    = 4,
    POPUP_VARS       = 5,
    POPUP_PRETTY     = 6,
    POPUP_PLOT_CALC  = 7,
    POPUP_MATRIX     = 8,
    POPUP_LIST       = 9,
    POPUP_CHARS      = 10,
    POPUP_PLOT_SETUP = 11,
    POPUP_NUM_SETUP  = 12,
    POPUP_MODES      = 13,
    POPUP_HELP       = 14,
    POPUP_JUMP_X     = 15,
    POPUP_CONFIRM,
    POPUP_VIEWS,
    POPUP_INTEGRAL,
    POPUP_TMPL,
    POPUP_EE,
    POPUP_EE_SOLVE,
    POPUP_SYSPLOT_TF,
    POPUP_SYSPLOT_INFO
};

/* Distinct curve shades on Gray4bpp; all solid ink (differentiated by pattern) on Mono1bpp */
static constexpr uint8_t kPlotCurveCol[CALC_PLOT_SLOTS] = {
    kIsMono1 ? UI_COL_INK : 0,
    kIsMono1 ? UI_COL_INK : 68,
    kIsMono1 ? UI_COL_INK : 119,
    kIsMono1 ? UI_COL_INK : 153,
};

struct CalcCharItem {
    const char *label;
    const char *token;
};

static const int CHARS_COUNT = 24;
static const CalcCharItem kCharsItems[CHARS_COUNT] = {
    { "_",   "_" },      { ":=",  ":=" },     { "->",  "->" },     { "!=",  "!=" },     { "<=",  "<=" },     { ">=",  ">=" },
    { "<",   "<" },      { ">",   ">" },      { "==",  "==" },     { "|",   "|" },      { "'",   "'" },      { "oo",  "oo" },
    { "|_",  "|_" },     { "+-",  "+-" },     { "th",  "theta" },  { "al",  "alpha" },  { "be",  "beta" },   { "ga",  "gamma" },
    { "de",  "delta" },  { "De",  "Delta" },  { "la",  "lambda" }, { "mu",  "mu" },     { "si",  "sigma" },  { "om",  "omega" }
};

static const int MAT_OP_COUNT = 6;
static const char *const kMatOpNames[MAT_OP_COUNT] = {
    "Raw", "rref", "det", "inv", "tran", "eig"
};
static const char *const kMatOpPrefix[MAT_OP_COUNT] = {
    "", "rref(", "det(", "inv(", "tran(", "eigenvals("
};
static inline const char *matOpLabel(int op) {
    op = op % MAT_OP_COUNT;
    return (op == 0) ? ui_tr("Raw", "原值") : kMatOpNames[op];
}

static const int LIST_OP_COUNT = 7;
static const char *const kListOpNames[LIST_OP_COUNT] = {
    "Raw", "mean", "std", "med", "sum", "sort", "var"
};
static const char *const kListOpPrefix[LIST_OP_COUNT] = {
    "", "mean(", "stddev(", "median(", "sum(", "sort(", "variance("
};
static inline const char *listOpLabel(int op) {
    op = op % LIST_OP_COUNT;
    return (op == 0) ? ui_tr("Raw", "原值") : kListOpNames[op];
}

enum GridPrompt : uint8_t { GRID_PROMPT_NONE, GRID_PROMPT_DELETE, GRID_PROMPT_OMIT };

struct GridEditor {
    CalcGrid data;
    int r, c, op, scroll;
    bool editing, dirty, pending;
    GridPrompt confirm;
    uint32_t after_save;
    StatsPage stats;
    uint8_t point, painted_rows;
    bool omit_shown;
    CalcStats report;
    stats_view::Trace trace;
};
static_assert(sizeof(GridEditor) <= 1024 + CALC_HIST_LINE_MAX,
              "statistics must share the existing history scratch");

static bool gridPopup(CalcPopup p) { return p == POPUP_MATRIX || p == POPUP_LIST; }

struct CalcTemplateItem {
    const char *label;
    const char *text;
    int cursor_back;
};

static const int CAS_TEMPLATE_COUNT = 10;
static const CalcTemplateItem kCasTemplates[CAS_TEMPLATE_COUNT] = {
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

static const int FUNC_TEMPLATE_COUNT = 10;
static const CalcTemplateItem kFuncTemplates[FUNC_TEMPLATE_COUNT] = {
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

static const int MENU_ITEM_COUNT = 10;
static const char *const kMenuItems[MENU_ITEM_COUNT] = {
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
static const char *const kMenuItemsZh[MENU_ITEM_COUNT] = {
    "CAS 函数目录",
    "电子工程公式 (%s)",
    "用户变量 (%s)",
    "矩阵编辑器 (%s)",
    "列表编辑器 (%s)",
    "2D 函数绘图 (%s)",
    "2D 自然排版查看",
    "模式设置 (%s)",
    "清空历史记录",
    "重启 CAS 引擎"
};
static void formatMenuItem(int idx, bool zh, char *buf, size_t cap) {
    if (idx < 0 || idx >= MENU_ITEM_COUNT) { if (cap > 0) buf[0] = '\0'; return; }
    const char *fmt = zh ? kMenuItemsZh[idx] : kMenuItems[idx];
    const auto &lbl = flint::pal::keymap::labels();
    switch (idx) {
    case 1: snprintf(buf, cap, fmt, lbl.ee_combo); break;
    case 2: snprintf(buf, cap, fmt, lbl.vars); break;
    case 3: snprintf(buf, cap, fmt, lbl.matrix_combo); break;
    case 4: snprintf(buf, cap, fmt, lbl.list_combo); break;
    case 5: snprintf(buf, cap, fmt, lbl.symb); break;
    case 7: snprintf(buf, cap, fmt, lbl.modes_combo); break;
    default: snprintf(buf, cap, "%s", fmt); break;
    }
}
static const int PLOT_CALC_COUNT = 10;
static const char *const kPlotCalc[PLOT_CALC_COUNT] = {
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
static const char *const kPlotCalcZh[PLOT_CALC_COUNT] = {
    "求零点 (f = 0)",
    "局部极小值",
    "局部极大值",
    "曲线交点",
    "斜率 dy/dx [5:实时]",
    "跳转 x [6 / 0=原点]",
    "绘图窗口设置",
    "数值表 (NUM)",
    "数值定积分 [9]",
    "波特 / 根轨迹 / 奈氏图"
};
static const int TABLE_STEP_COUNT = 6;
static const double kTableSteps[TABLE_STEP_COUNT] = {
    0.1, 0.25, 0.5, 1.0, 0.7853981633974483, 1.5707963267948966
};
static const char *const kTableStepLabels[TABLE_STEP_COUNT] = {
    "0.1", "0.25", "0.5", "1", "pi/4", "pi/2"
};

/* ============================================================================
 * Heap-Allocated Calculator State (keeps UI_Task 4 KB stack untouched)
 * ============================================================================ */

// Same signed pixel dimensions as PrettyNode; height == 0 is plain text.
// Do not cache pointers into the single expression arena or enlarge every
// archived card to hold geometry which only the newest answer can use.
struct CalcHistAnswer {
    int16_t width, height, baseline;
    bool small;
};
struct CalcHistCardLayout {
    CalcHistAnswer primary;
    uint8_t card_h, top_h, res_h;
    int8_t top_base; // -1: one linear input row
};
static_assert(sizeof(CalcHistCardLayout)<=12, "bounded history geometry");

struct CalcHistEntry : CalcHistoryText {
    char expr[CALC_HIST_EXPR_MAX];
    bool is_error;
    bool is_approx;
    bool layout_valid;
    View view; // uses the padding before layout_inner_w
    int16_t layout_inner_w;
    MatrixPreview matrix;
    uint8_t matrix_digits; // last byte of padding, no per-card storage growth
    CalcHistCardLayout layout;
    const char *savedAlternate() const { return matrix==MatrixPreview::Ready ? "" : alternate(); }
    const char *visibleResult(const char *live) const {
        return matrix==MatrixPreview::Ready && view==View::Other ? live : shown(view);
    }
    bool visibleApprox() const { return view==View::Other ? is_error || !is_approx : is_approx; }
    bool displayError() const { return is_error && view!=View::Other; }
    bool canFlip() const {
        return view!=View::Archived && (matrix==MatrixPreview::Ready || (!is_error && *alternate()));
    }
};
static_assert(sizeof(CalcHistEntry) == CALC_HIST_RES_MAX + CALC_HIST_EXPR_MAX + 8 +
              sizeof(CalcHistCardLayout), "Do not grow the 20 history cards");

struct CalcEditor {
    char buf[CALC_EXPR_MAX];
    int len;
    int cursor;
    int scroll;
    EditorClosers generated;
    uint8_t changed_from; // first invalidated text byte; 255 after paint
    uint8_t left_match, right_match; // last valid matched pair; right=0 means none
    void changed(int at) {
        if (at<changed_from) changed_from=at;
        right_match=0;
    }
};

static inline int editorAdjacent(const CalcEditor *ed) {
    const int p=ed->cursor;
    const char left=p ? ed->buf[p-1] : 0, right=ed->buf[p];
    return editorClose(left) ? p-1 : editorRight(right) || editorClose(right) ? p :
           editorRight(left) ? p-1 : -1;
}

static CALC_DRAW_FAST int editorPartner(CalcEditor *ed,int at) {
    if (ed->right_match && (at==ed->right_match || at==ed->left_match))
        return at==ed->right_match ? ed->left_match : ed->right_match;
    int other=editorMate(ed->buf,ed->len,at);
    if (other>=0) {
        ed->left_match=at<other ? at : other;
        ed->right_match=at<other ? other : at;
    }
    return other;
}

static CALC_DRAW_FAST EditorMarks editorMarks(CalcEditor *ed,int width) {
    const int at=editorAdjacent(ed);
    if (at<0) return {-1,-1};
    const int other=editorPartner(ed,at);
    if (other==-2) return {-1,-1};
    auto col=[&](int n) -> int8_t {
        const int x=n-ed->scroll;
        return x>=0 && x<width ? x : -1;
    };
    const int8_t mate=other<0 ? -2 : other<ed->scroll ? -3 :
                      other>=ed->scroll+width ? -4 : col(other);
    return {col(at),mate};
}

// Mirror of the last visible *row*, not a second expression buffer.
// This is advanced only after painting, so multiple keys per tick are safe.
struct EditorInk {
    char cells[CALC_ED_VIS_CHARS];
    EditorMarks marks;
    int8_t caret;
    uint8_t offset;
    uint8_t count, hints;
    uint8_t width = 0; // zero = unknown, otherwise Calc (40) or SYMB (36)
};

struct EePopupState {
    uint8_t cat_id;
    uint8_t field_sel;
    uint8_t field_scroll;
    int8_t solve_target;
    bool solve_pending;
    bool solve_ok;
    int active_idx;
    int match_count;
    int scroll;
    char query[20];
    int query_len;
    uint16_t matches[256];
    char fields[EE_MAX_PARAMS][32];
    char result_banner[96];
    char result_raw[112];
    char last_expr[CALC_EXPR_MAX];
};
static_assert(sizeof(EePopupState) <= 1024 + CALC_HIST_LINE_MAX,
              "EE popup must share the existing mutually-exclusive popup union");

struct SysPlotSession {
    SysPlotKind kind;
    bool use_hz;
    bool editing_tf;
    bool plane_custom;
    bool info_has_pm;
    bool info_has_gm;
    int trace_idx;
    int rl_branch;
    int preset_sel;
    int info_n_poles;
    int info_n_zeros;
    double info_w_gc;
    double info_pm_deg;
    double info_w_pc;
    double info_gm_db;
    double bode_lmin;
    double bode_lmax;
    double plane_xmin;
    double plane_xmax;
    double plane_ymin;
    double plane_ymax;
    char expr[CALC_EXPR_MAX];
    char edit_buf[CALC_EXPR_MAX];
    SysTf tf;
    SysTf tmp_tf;
    SysCplx info_poles[SYS_MAX_DEG];
    SysCplx info_zeros[SYS_MAX_DEG];
    union {
        SysBodeData bode;
        SysRlocusData rlocus;
        SysNyquistData nyq;
    };
};

struct CalcState {
    CalcEngine engine;

    CalcMode mode;
    CalcPopup popup;
    int popup_sel;

    bool deg_mode;
    bool approx_mode;
    bool pretty_mode;
    bool natural_mode;
    int nat_box_h;
    int shift; /* 0 = off, 1 = one-shot shift */
    int alpha; /* 0 = off, 1 = A..Z, 2 = a..z */

    CalcHistory<CalcHistEntry, CALC_HIST_MAX> hist;
    int hist_count;
    int hist_focus;   /* -1 = editor focused, 0..hist_count-1 = browsing */
    int hist_scroll;  /* first visible history index */
    uint16_t hist_hscroll; /* shared position; each line clamps independently */
    uint16_t hist_end = 0;
    bool history_dirty;
    // Read-only borrow of the published Eval mailbox. Retired before
    // drawing the next request, including when it fails or is cancelled.
    const char *live_matrix="";
    CalcHistAnswer live_layout{}; // paired only with the current answer
    uint8_t live_shape=0;
    bool history_read_failed = false;

    CalcEditor editor;
    CalcNaturalEditor nat;
    CalcEditor plot_edit;
    EditorInk ink;

    /* Async job state */
    bool eval_pending;
    bool eval_from_editor = false;
    bool ee_eval_active = false;
    char pending_expr[CALC_EXPR_MAX];
    // Both are transient UI-only scratch. The worker owns its own result.
    union {
        CalcEvalResult tmp_eval;
        float plot_sort_scratch[CALC_PLOT_MAX_SAMPLES];
    };

    bool reset_pending;
    bool vars_pending;
    bool purge_pending;
    bool cas_was_ready;

    /* Catalog popup state */
    uint8_t cat_id;
    char cat_query[24];
    int cat_query_len;
    uint16_t cat_matches[140];
    int cat_match_count;
    int cat_scroll;

    /* VARS / Grid / EE popup state */
    // Mutually exclusive popups. Engine mailbox prevents concurrent VARS/grid/EE replies.
    union {
        CalcVarList vars_list;
        GridEditor grid;
        EePopupState ee;
        char history_io[1024 + CALC_HIST_LINE_MAX];
    };
    uint8_t last_slot[2] = {};
    uint8_t old_focus = 0, old_scroll = 0;  // first move since the last painted frame
    int vars_scroll;

    /* 2D Pretty-Print popup state */
    int pretty_hist_idx;
    int pretty_view_mode; /* 0 = Both (expr+res), 1 = Result, 2 = Input */
    int pretty_pan_x;
    int pretty_pan_y;
    int pretty_last_res_h;
    CalcPrettyBounds pretty_bounds;

    /* 2D Multi-Function Plotter state (slots 0..3 = f1..f4) */
    char plot_expr[CALC_PLOT_SLOTS][CALC_EXPR_MAX];
    bool plot_enabled[CALC_PLOT_SLOTS];
    double pending_x_min, pending_x_max, pending_y_min, pending_y_max;
    bool plot_deg_compiled[CALC_PLOT_SLOTS];
    uint32_t plot_revision[CALC_PLOT_SLOTS];
    bool plot_pending;
    int plot_pending_slot;
    uint32_t plot_pending_revision;
    bool plot_pending_deg;
    bool plot_autofit_pending; // one viewport request, independent of slot order
    uint8_t plot_compile_queue;
    bool plot_trace_mode;
    int plot_trace_fn;     /* 0..3 = f1..f4 */
    int plot_trace_branch; /* branch selector on multi-valued implicit plots */
    bool follow_root = false;
    bool plot_trace_slope = false; // Live header only. The marker still follows y.
    int8_t measured_slot = -1; // one exact value for a non-RPN Trace -> NUM handoff
    uint8_t anchor_px = PLOT_W/2; // column of trace_exact_x, not necessarily the current cursor
    int plot_root_slot1;
    int plot_root_slot2;
    bool plot_editing_fx;
    int plot_edit_slot; /* 0..3 = f1..f4 */
    int symb_sel;       /* 0..3 in MODE_SYMB */
    bool plot_y_fitted;
    bool plot_autocenter_pending;
    double plot_x_min;
    double plot_x_max;
    double plot_y_min;
    double plot_y_max;
    int trace_px;
    double trace_exact_x = NAN;
    double measured_x, measured_y;
    int16_t marker_x, marker_y;
    uint8_t marker_bg[37]; // 5x5 square and four three-pixel arms
    int8_t marker_slot = -1; // legend as actually painted, not last input
    CalcPlotData plot_data[CALC_PLOT_SLOTS];

    /* NUM Value Table state */
    double table_x0;
    int table_step_idx;
    double table_custom_step; /* > 0 overrides kTableSteps[] */
    int table_col_offset;
    // Immutable x anchor + integer row avoids both drift and stale row reuse.
    int32_t table_row = 0;
    int8_t table_delta = 0;
    int8_t table_fn = 0;
    uint8_t table_digits = 9;  // 0: x - Base; 17: read out a single row
    bool table_detail = false;

    /* On-demand Control/RF System Plotter (Bode, Root Locus, Nyquist) */
    SysPlotSession *sys_plot = NULL;

    /* Clipboard, setup form & on-demand Matrix/List editors */
    char clipboard[CALC_EXPR_MAX];
    int form_sel;
    char form_buf[4][48];
    int help_page;

    /* UI timers, indicators & feedback */
    bool cursor_visible;
    uint32_t last_blink_ms;
    uint32_t last_sec;
    uint32_t last_hm;
    uint32_t last_batt_dv;
    uint32_t last_busy_ms;
    uint8_t busy_anim;
    flint::pal::display::IndicatorState last_ind;
    bool last_ind_valid;

    enum ToastKind : uint8_t { TOAST_NONE = 0, TOAST_GENERAL, TOAST_PAIR, TOAST_F2D };
    char toast_msg[72];
    uint32_t toast_until_ms;
    uint8_t toast_kind = TOAST_NONE;

    char scratch[256]; /* shared heap formatting buffer */

    int exit_code;
    bool running;
    bool home_wait = false;
    bool home_cancel = false;
    uint8_t dirty_mask;

    CalcState()
        : engine(),
          mode(MODE_CALC),
          popup(POPUP_NONE),
          popup_sel(0),
          deg_mode(false),
          approx_mode(false),
          pretty_mode(true),
          natural_mode(true),
          nat_box_h(CALC_ED_BOX_H),
          shift(0),
          alpha(0),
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
          plot_y_min(PLOT_DEFAULT_YMIN),
          plot_y_max(PLOT_DEFAULT_YMAX),
          trace_px(PLOT_W / 2),
          marker_x(-1), marker_y(-1),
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
          last_busy_ms(0U),
          busy_anim(0U),
          last_ind{},
          last_ind_valid(false),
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
    }

    ~CalcState() {
        delete sys_plot;
        sys_plot = NULL;
    }
};

/* ============================================================================
 * Small Utilities
 * ============================================================================ */

static void drainKeyFifo() {
    flint::pal::input::drain();
}

static bool isRepeatableKey(uint32_t key) {
    return (key == KEY_LEFT || key == KEY_RIGHT ||
            key == KEY_UP || key == KEY_DOWN ||
            key == KEY_BACKSPACE || key == KEY_PLUS ||
            key == KEY_SUBTRACTION);
}

static void copyStrSafe(char *dst, size_t dst_sz, const char *src) {
    if (dst == NULL || dst_sz == 0U) return;
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    size_t n = strlen(src);
    if (n >= dst_sz) {
        n = dst_sz - 1U;
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static void refreshIndicators(CalcState *st, bool force) {
    if (st == NULL) return;
    if constexpr (!flint::pal::caps().has_indicators) {
        (void)force;
        st->last_ind = {};
        st->last_ind_valid = true;
        return;
    } else {
        using namespace flint::pal::display;
        IndicatorState state{};
        if (st->shift != 0) state.shift = ShiftState::Primary;
        if (st->alpha == 1) state.alpha = AlphaState::Upper;
        else if (st->alpha == 2) state.alpha = AlphaState::Lower;
        state.busy = st->engine.isBusy();

        if (force || !st->last_ind_valid || state != st->last_ind) {
            st->last_ind = state;
            st->last_ind_valid = true;
            set_indicators(state);
        }
    }
}

static const char *localizeUiMsg(const char *msg) {
    if (msg == NULL || !ui_is_zh()) return msg;
    struct MsgTr {
        const char *en;
        const char *zh;
    };
    static const MsgTr kMap[] = {
        /* Editor / Clipboard / General */
        { "Editor full",                        "编辑区已满" },
        { "Field full",                         "输入栏已满" },
        { "Copied editor",                      "已复制输入式" },
        { "Copied last result",                 "已复制最新结果" },
        { "Nothing to copy",                    "无可复制内容" },
        { "Clipboard empty",                    "剪贴板为空" },
        { "Too long to copy - use ans",         "过长无法复制，请用 ans" },
        { "Result too long - use ans",          "结果过长，请用 ans" },
        { "Result too large",                   "结果过大" },
        { "History cleared",                    "历史记录已清空" },
        { "History read failed - session only", "历史读取失败，仅本次保存" },
        { "No room to close brackets",          "无空间补全括号" },
        { "Matrix: +Col",                       "矩阵: 增加一列" },
        { "Matrix: +Row",                       "矩阵: 增加一行" },
        { "Fill empty box",                     "请填写空槽位" },
        { "F5: Save    F6: Back",               "F5: 保存   F6: 返回" },
        { "Finish editing or press F6",         "请先完成编辑或按 F6" },
        { "Cancelling...",                      "正在取消..." },
        { "ENTER: Save    F6: Cancel",          "ENTER: 保存   F6: 取消" },
        { "SH+F1: 2D Templates",                "SH+F1: 2D 模板" },
        { "Pair: no matching bracket",          "括号匹配: 无对应括号" },

        /* CAS / Eval / Engine / VARS / F<>D */
        { "Out of memory",                      "内存不足" },
        { "CAS initializing...",                "CAS 正在初始化..." },
        { "Busy - press [ON] to cancel",        "计算中，按 [ON] 取消" },
        { "CAS engine busy",                    "CAS 引擎正忙" },
        { "Wait for CAS",                       "请等待 CAS 就绪" },
        { "CAS starting...",                    "CAS 启动中..." },
        { "CAS busy",                           "CAS 正忙" },
        { "Resetting CAS...",                   "正在重置 CAS..." },
        { "CAS not ready",                      "CAS 未就绪" },
        { "CAS unavailable",                    "CAS 不可用" },
        { "CAS restarted",                      "CAS 已重启" },
        { "No result to view",                  "暂无可查看结果" },
        { "Name too long for VARS",             "变量名过长" },
        { "VARS read failed - session only",    "变量读取失败，仅本次有效" },
        { "Cancelled",                          "已取消" },
        { "Interrupted",                        "计算已中止" },
        { "Solve error",                        "求解失败" },
        { "Syntax error",                       "语法错误" },
        { "Eval error",                         "求值错误" },
        { "Not available",                      "此命令未启用" },
        { "<large>",                            "<大对象>" },
        { "DEC out of range - retry EXACT",     "小数超范围，请改用 EXACT" },
        { "F3: preview; Ans kept",              "F3 可预览；保留原 ans" },
        { "F<>D: wait for result",              "F<>D: 请等待计算完成" },
        { "F<>D: calculate a result first",     "F<>D: 请先计算结果" },
        { "F<>D: latest result only",           "F<>D: 仅支持最新结果" },
        { "F<>D: need a new result",            "F<>D: 请重新计算" },
        { "F<>D: no exact form saved",          "F<>D: 未保存精确形式" },
        { "F<>D: no alternate form",            "F<>D: 无可切换形式" },
        { "F<>D: up to 8x8 or 24 real items",   "F<>D: 限于8x8矩阵或24项实数" },
        { "F<>D: simple real cells only",       "F<>D: 仅支持实数元素" },
        { "F<>D: preview too long",             "F<>D: 预览文本过长" },
        { "F<>D: unstable or out of range",     "F<>D: 数值不稳定或越界" },
        { "F<>D: already numeric",              "F<>D: 已为小数形式" },

        /* Plot / Table / Analysis / Integral / SysPlot / EE */
        { "Pan: range/precision limit",         "平移: 已达范围或精度上限" },
        { "Zoom: range/precision limit",        "缩放: 已达范围或精度上限" },
        { "Auto Y needs a real y=f(x)",         "自动纵轴需显式 y=f(x)" },
        { "Domain error or pole",               "定义域错误或含极点" },
        { "Try int() in Calc",                  "请改用计算器 int() 积分" },
        { "Unresolved: check bounds",           "未能收敛，请检查上下限" },
        { "No root found",                      "当前窗口未找到零点" },
        { "No intersection found",              "当前窗口未找到交点" },
        { "No stable slope here",               "此处导数不稳定" },
        { "No stable extremum",                 "当前窗口未找到极值" },
        { "No active curve",                    "无已启用曲线" },
        { "Wait for calculation",               "请等待计算完成" },
        { "Active curve invalid",               "当前曲线无效" },
        { "Enable 2+ curves in SYMB",           "请在函数中启用至少2条曲线" },
        { "Need 1 explicit y=f(x)",             "至少需1条显式 y=f(x)" },
        { "Use explicit y=f(x)",                "仅支持显式 y=f(x)" },
        { "Measuring...",                       "正在测量..." },
        { "Finding intersect...",               "正在求交点..." },
        { "Finding root...",                    "正在求零点..." },
        { "Enter or enable a curve",            "请先输入或启用曲线" },
        { "Trace x needs larger dx: SH+NUM",    "步长过小，按 SH+NUM 调大" },
        { "X needs a wider window",             "X 窗口过窄，请放宽范围" },
        { "Invalid G(s)",                       "无效的 G(s)" },
        { "Slots full - clear one first",       "曲线槽已满，请先清空一条" },
        { "Use Calc int(expr,x,a,b)",           "请用计算器 int(式,x,a,b)" },
        { "Invalid window range",               "窗口范围无效" },
        { "X too narrow: widen range",          "X 范围过窄，请调宽" },
        { "Y too narrow: widen range",          "Y 范围过窄，请调宽" },
        { "Invalid bounds",                     "积分上下限无效" },
        { "Curve unavailable",                  "曲线不可用" },
        { "Invalid table setup",                "数表参数无效" },
        { "Invalid x value",                    "x 值无效" },
        { "Curve empty/off (SYMB)",             "曲线为空或未启用" },
        { "Table limit",                        "已达数表范围上限" },
        { "Plot cancelled",                     "绘图已取消" },
        { "No real points in range",            "当前范围内无实数点" },
        { "Cannot plot equation",               "无法绘制此方程" },
        { "Cannot plot expression",             "无法绘制此表达式" },
        { "Invalid input",                      "输入无效" },
        { "Cannot plot",                        "无法绘图" },
        { "f1:Mag(dB) f2:Phase(deg)",           "f1:幅频(dB) f2:相频(deg)" },
        { "EE curve plotted",                   "已绘制 EE 曲线" },

        /* Matrix / List / Stats */
        { "List empty - enter a value",         "列表为空，请先输入数值" },
        { "Empty slot",                         "当前槽位为空" },
        { "VARS read failed - reopen Calc",     "变量读取失败，请重开计算器" },
        { "M/L too large - simplify or clear",  "矩阵/列表过大，请简化或清空" },
        { "Save failed - check storage",        "保存失败，请检查存储" },
        { "Cannot edit - use VARS",             "无法编辑，请在变量中查看" },
        { "Cell result too large",              "单元格结果过大" },
        { "Check cell values",                  "请检查单元格数值" },
        { "Need another list of same length",   "需另一个等长列表" },
        { "Minimum 1",                          "最小尺寸为 1" },
        { "Max 5 - SHIFT to shrink",            "最大为 5，配 SHIFT 可缩减" },
        { "Max 24 items",                       "最多 24 项" }
    };
    for (size_t i = 0; i < sizeof(kMap) / sizeof(kMap[0]); ++i) {
        if (strcmp(msg, kMap[i].en) == 0) return kMap[i].zh;
    }
    return msg;
}

static inline void drawUiRaw(UI_Display *disp, int x, int y8, int y12,
                             uint8_t fg, int16_t bg, const char *s) {
    const bool zh = UI_Display::hasNonAscii(s);
    disp->draw_text_raw(x, zh ? y12 : y8, zh ? 12 : 8, fg, bg, s);
}

static inline void drawUiClipped(UI_Display *disp, int x, int y8, int y12, int max_w,
                                 uint8_t fg, int16_t bg, const char *s) {
    const bool zh = UI_Display::hasNonAscii(s);
    disp->draw_text_clipped(x, zh ? y12 : y8, max_w, zh ? 12 : 8, fg, bg, s);
}

static inline void drawUiCentered(UI_Display *disp, int x, int y8, int y12, int w,
                                  uint8_t fg, int16_t bg, const char *s) {
    const bool zh = UI_Display::hasNonAscii(s);
    disp->draw_text_centered(x, zh ? y12 : y8, w, zh ? 12 : 8, fg, bg, s);
}

static inline void drawUiRight(UI_Display *disp, int right_x, int y8, int y12,
                               uint8_t fg, int16_t bg, const char *s) {
    const bool zh = UI_Display::hasNonAscii(s);
    const uint8_t f = zh ? 12 : 8;
    int tw = disp->measure_text_px(s, f);
    disp->draw_text_raw(right_x - tw, zh ? y12 : y8, f, fg, bg, s);
}

static void setToast(CalcState *st, const char *msg) {
    if (st == NULL || msg == NULL) return;
    st->toast_kind = (strncmp(msg, "Pair:", 5) == 0) ? CalcState::TOAST_PAIR
                   : (strncmp(msg, "F<>D:", 5) == 0) ? CalcState::TOAST_F2D
                   : CalcState::TOAST_GENERAL;
    copyStrSafe(st->toast_msg, sizeof(st->toast_msg), localizeUiMsg(msg));
    st->toast_until_ms = flint::pal::os::ticks_ms() + TOAST_DURATION_MS;
    st->dirty_mask |= CALC_DIRTY_HIST;
}

static void resetCursorBlink(CalcState *st) {
    if (st == NULL) return;
    st->cursor_visible = true;
    st->last_blink_ms = flint::pal::os::ticks_ms();
}

static void formatCompactNum(double v, char *out, size_t out_sz) {
    if (out == NULL || out_sz == 0U) return;
    if (!isfinite(v)) {
        copyStrSafe(out, out_sz, "undef");
        return;
    }
    double av = fabs(v);
    if (av == 0.0) {
        copyStrSafe(out, out_sz, "0");
        return;
    }
    char value[32];
    calc_decimal::format(value, v, av >= 1e5 || av < 1e-3 ? 3 : 4);
    copyStrSafe(out, out_sz, value);
}

/* ============================================================================
 * Expression Editor Helpers
 * ============================================================================ */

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
}

// Preserve the editable inside edge: (|abc) <-> (abc|). An empty pair
// exits to the right. Never consume a generated closer just by navigating.
static bool editorJumpPair(CalcEditor *ed,int width) {
    int at=editorAdjacent(ed);
    if (at<0) at=editorEnclosing(ed->buf,ed->cursor);
    if (at<0 || editorPartner(ed,at)<0) return false;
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
    copyStrSafe(ed->buf, sizeof(ed->buf), text);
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
    if (!text[1] && ed->buf[at]==ch && ed->generated.has(at) && editorPartner(ed,at)>=0) {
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

static inline bool useNaturalEditor(const CalcState *st) {
    return st != NULL && st->natural_mode && st->mode == MODE_CALC && !st->plot_editing_fx;
}

static void syncNatToLinear(CalcState *st) {
    if (!st) return;
    char tmp[CALC_EXPR_MAX];
    if (!st->nat.toGiacString(tmp, sizeof(tmp))) tmp[0] = '\0';
    editorSetText(&st->editor, tmp, CALC_ED_VIS_CHARS);
}

static void clearMainEditor(CalcState *st) {
    if (!st) return;
    editorClear(&st->editor);
    st->nat.clear();
}

static void setMainEditorText(CalcState *st, const char *text) {
    if (!st) return;
    editorSetText(&st->editor, text, CALC_ED_VIS_CHARS);
    if (st->natural_mode) {
        st->nat.fromString(text ? text : "");
        syncNatToLinear(st);
    }
}

static bool insertMainEditorParsed(CalcState *st, const char *text) {
    if (!st || !text) return false;
    if (useNaturalEditor(st)) {
        if (!st->nat.insertParsedString(text)) return false;
        syncNatToLinear(st);
        return true;
    }
    return editorInsert(&st->editor, text, 0, CALC_ED_VIS_CHARS);
}

static int calcEditorBoxH(CalcState *st) {
    if (!st || !st->natural_mode) return CALC_ED_BOX_H;
    return st->nat.desiredBoxHeight(kCompact ? 12 : 18, kCompact ? 22 : 56);
}

static int calcHistBottomY(CalcState *st) {
    if (!st || !st->natural_mode) return CALC_HIST_Y1;
    int bh = calcEditorBoxH(st);
    int ed_box_y = (UI_SOFTKEY_Y - 2) - bh;
    return ed_box_y - 2;
}

static bool insertEditorResult(CalcState *st, const char *text) {
    if (insertMainEditorParsed(st, text)) return true;
    setToast(st, "Too long to copy - use ans");
    return false;
}

static bool editorBackspace(CalcEditor *ed, int vis_chars) {
    if (ed == NULL || ed->cursor <= 0 || ed->len <= 0) return false;
    const int at=ed->cursor-1;
    const bool pair=ed->generated.has(ed->cursor) &&
        editorClose(ed->buf[at])==ed->buf[ed->cursor] && !editorInString(ed->buf,at);
    const int count=pair ? 2 : 1;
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
    editorUpdateScroll(ed, vis_chars);
}

/* ============================================================================
 * History Management & Persistence (/calc_history.txt)
 * ============================================================================ */

static void histEnsureVisible(CalcState *st) {
    if (st == NULL) return;
    int max_scroll = st->hist_count - CALC_HIST_VISIBLE;
    if (max_scroll < 0) max_scroll = 0;
    if (st->hist_focus >= 0 && st->hist_focus < st->hist_count) {
        if (st->hist_focus < st->hist_scroll) {
            st->hist_scroll = st->hist_focus;
        } else if (st->hist_focus >= st->hist_scroll + CALC_HIST_VISIBLE) {
            st->hist_scroll = st->hist_focus - CALC_HIST_VISIBLE + 1;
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
    copyStrSafe(e->expr, sizeof(e->expr), expr);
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
    histEnsureVisible(st);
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
    calcNormalizeMathUtf8(expr, norm_expr, sizeof(norm_expr), &truncated);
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

static void loadHistory(CalcState *st) {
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
    histEnsureVisible(st);
}

static void saveHistory(CalcState *st) {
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

/* ============================================================================
 * Plot Math & Resampling Helpers
 * ============================================================================ */

static bool plotSlotEnabled(const CalcState *st, int slot) {
    return st != NULL && slot >= 0 && slot < CALC_PLOT_SLOTS &&
           st->plot_enabled[slot] &&
           st->plot_expr[slot][0] != '\0';
}

static int firstActivePlotSlot(const CalcState *st) {
    if (st == NULL) return -1;
    for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
        if (plotSlotEnabled(st, s)) return s;
    }
    return -1;
}

static int nextActivePlotSlot(const CalcState *st, int cur, int dir) {
    if (st == NULL) return -1;
    if (cur < 0 || cur >= CALC_PLOT_SLOTS) return firstActivePlotSlot(st);
    for (int step = 1; step <= CALC_PLOT_SLOTS; step++) {
        int s = (cur + dir * step + CALC_PLOT_SLOTS * 4) % CALC_PLOT_SLOTS;
        if (plotSlotEnabled(st, s)) return s;
    }
    return -1;
}

static int activePlotCount(const CalcState *st) {
    int n = 0;
    if (st == NULL) return 0;
    for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
        if (plotSlotEnabled(st, s)) n++;
    }
    return n;
}

static void applyAutoYRange(CalcState *st, float ymin_f, float ymax_f) {
    double ymin = (double)ymin_f;
    double ymax = (double)ymax_f;
    if (!isfinite(ymin) || !isfinite(ymax) || ymin > ymax) {
        st->plot_y_min = PLOT_DEFAULT_YMIN;
        st->plot_y_max = PLOT_DEFAULT_YMAX;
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

static bool plotSamplesMatchView(const CalcState *st, int slot);

static bool applyMergedAutoYRange(CalcState *st) {
    if (st == NULL) return false;
    float ymin = 1e30f;
    float ymax = -1e30f;
    bool found = false;
    for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
        if (!plotSamplesMatchView(st, s) || st->plot_data[s].is_implicit) {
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

static bool usableAxis(double lo, double hi, int count = PLOT_W) {
    const double span = hi - lo;
    if (!(span > 0) || !isfinite(span) || !isfinite(PLOT_W / span)) return false;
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
static bool panAxis(CalcState *st, double &lo, double &hi, int direction, int count=PLOT_W) {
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

static double tableStep(const CalcState *st) {
    return st->table_custom_step > 0.0 ? st->table_custom_step :
           kTableSteps[st->table_step_idx % TABLE_STEP_COUNT];
}

static double tableCoordinate(double anchor, double step, int row) {
    return row == 0 ? anchor : anchor + step * (double)row;
}

static double tableX(const CalcState *st) {
    return tableCoordinate(st->table_x0, tableStep(st), st->table_row);
}

static bool usableTable(double anchor, double step, int row = 0) {
    if (!(step > 0) || !isfinite(step) || row > INT32_MAX - 6) return false;
    // Validate exactly the expression used to render each visible row
    // plus the next page boundary, including the interior rounding cases.
    double prev = tableCoordinate(anchor, step, row);
    if (!isfinite(prev)) return false;
    for (int i = 1; i <= 6; ++i) {
        const double next = tableCoordinate(anchor, step, row + i);
        if (!(next > prev) || !isfinite(next)) return false;
        prev = next;
    }
    return true;
}

// On a 12-character axis, a valid dx can be much smaller than the
// displayed unit in the last place. Avoid changing scale for ordinary
// tables; 5 significant digits suffice for the narrowest fallback cell.
static uint8_t tableDigits(const CalcState *st, int delta = 0) {
    if (st->table_detail) return 17;
    const double mag = fabs(tableX(st)), step = tableStep(st);
    if (mag * 1.25e-4 < step) return 9;
    if (mag * 1e-12 > step) return 0;
    // Only in the transition band: confirm that *all* actual labels fit
    // without aliasing. Changing format forces a full repaint below.
    // During a valid one-row scroll five labels from a 12-digit frame
    // already passed both checks. Recheck the incoming adjacent pair.
    if (st->table_digits != 12) delta = 0;
    char prev[13] = {}, value[32];
    for (int r=delta > 0 ? 4 : 0; r<(delta < 0 ? 2 : 6); ++r) {
        const double x = tableCoordinate(st->table_x0, step, st->table_row+r);
        calc_decimal::format(value, x, 12);
        if (strlen(value) >= sizeof(prev) || !strcmp(value, prev)) return 0;
        strcpy(prev, value);
    }
    return 12;
}

static int tableBand(int row) { return (row / 1000) * 1000; }

static double tableBase(const CalcState *st) {
    // Keep the same origin while moving inside a band. Use actual rounded
    // grid coordinates, not r*dx (which can be different by one ULP).
    return tableCoordinate(st->table_x0, tableStep(st), tableBand(st->table_row));
}

static void tableChoose(CalcState *st, int slot) {
    if (!plotSlotEnabled(st, slot)) slot = firstActivePlotSlot(st);
    int before = 0;
    for (int i = 0; i < slot; ++i) before += plotSlotEnabled(st, i);
    st->table_col_offset = before > 0 && before + 1 == activePlotCount(st) ? before-1 : before;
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
    double half_y = 0.5 * x_span * PLOT_PIXEL_ASPECT;
    if (!usableAxis(center_y - half_y, center_y + half_y, PLOT_H)) center_y = 0;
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
        if (!plotSamplesMatchView(st, s)) continue;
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

static bool plotSlotPending(const CalcState *st, int slot) {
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
        if (!plotSlotEnabled(st, slot)) {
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
                                         PLOT_W, slot, reuse)) return;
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
        refreshIndicators(st, false);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
}

static bool plotSamplesMatchView(const CalcState *st, int slot) {
    const CalcPlotData &data = st->plot_data[slot];
    if (!plotSlotEnabled(st, slot) || !data.valid ||
        st->plot_deg_compiled[slot] != st->deg_mode || plotSlotPending(st, slot) ||
        data.x_min != st->plot_x_min || data.x_max != st->plot_x_max) {
        return false;
    }
    if (data.is_implicit &&
        (data.y_min != st->plot_y_min || data.y_max != st->plot_y_max)) {
        return false;
    }
    return true;
}

static bool plotRpnReady(const CalcState *st, int slot) {
    return !st->reset_pending && !plotSlotPending(st, slot) &&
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
        if (plotSlotEnabled(st, s) &&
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
        if (plotSlotEnabled(st, slot) && plotSlotPending(st, slot) &&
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
        if (plotSlotEnabled(st, slot) && data.valid && data.is_implicit &&
            !plotSamplesMatchView(st, slot)) {
            queuePlotCompile(st, slot);
        }
    }
}

static void resamplePlot(CalcState *st) {
    if (st == NULL) return;
    for (int slot = 0; slot < CALC_PLOT_SLOTS; ++slot) {
        if (!plotSlotEnabled(st, slot) || plotSamplesMatchView(st, slot)) continue;
        if (plotRpnReady(st, slot) && !st->engine.isImplicitPlot(slot)) {
            st->engine.evalPlotFast(st->plot_x_min, st->plot_x_max,
                                    PLOT_W, st->deg_mode, &st->plot_data[slot], slot,
                                    st->plot_sort_scratch);
        } else {
            queuePlotCompile(st, slot);
        }
    }
    settlePlotView(st);
    startQueuedPlotCompile(st);
    st->dirty_mask = CALC_DIRTY_FULL;
}

static double plotPixelToX(const CalcState *st, int px) {
    if (px <= 0) return st->plot_x_min;
    if (px >= PLOT_W-1) return st->plot_x_max;
    return st->plot_x_min +
           ((double)px / (double)(PLOT_W - 1)) * (st->plot_x_max - st->plot_x_min);
}

static double traceX(const CalcState *st) {
    if (!isfinite(st->trace_exact_x)) return plotPixelToX(st,st->trace_px);
    // A Jump/NUM/solver result need not be a sampled column. Step from
    // that point, never an accumulated sum or a rounded screen x. The
    // anchor is exact on return. Both view limits remain reachable.
    const int delta = st->trace_px - st->anchor_px;
    if (!delta) return st->trace_exact_x;
    if (st->trace_px <= 0) return st->plot_x_min;
    if (st->trace_px >= PLOT_W-1) return st->plot_x_max;
    const double step = (st->plot_x_max-st->plot_x_min)/(PLOT_W-1);
    const double x = st->trace_exact_x + delta*step;
    return x < st->plot_x_min ? st->plot_x_min : (x > st->plot_x_max ? st->plot_x_max : x);
}

static bool plotEvalAtX(const CalcState *st, int slot, double x, double *y_out) {
    if (!plotSlotEnabled(st, slot) ||
        st->reset_pending || plotSlotPending(st, slot) ||
        st->plot_deg_compiled[slot] != st->deg_mode) return false;
    if (plotRpnReady(st, slot)) {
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
    if (!plotSamplesMatchView(st, slot) || !data.is_implicit || (unsigned)px >= (unsigned)iw) {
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

    if (plotRpnReady(st, slot) && st->engine.isImplicitPlot(slot)) {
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
    if (!plotSamplesMatchView(st, slot) || !data.is_implicit ||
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

static bool plotGetTracePoint(const CalcState *st, double *x_out, double *y_out) {
    double x = traceX(st);
    if (x_out != NULL) *x_out = x;

    int fn = plotSlotEnabled(st, st->plot_trace_fn) ? st->plot_trace_fn : firstActivePlotSlot(st);
    double y = NAN;
    if (fn >= 0) {
        if (st->plot_data[fn].is_implicit) {
            if (!plotGetImplicitTraceY(st, fn, st->trace_px, x, &y)) {
                y = NAN;
            }
        } else if (!plotEvalAtX(st, fn, x, &y)) {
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
    int px = (int)lround(((x - st->plot_x_min) / span) * (double)(PLOT_W - 1));
    if (px < 0) px = 0;
    if (px >= PLOT_W) px = PLOT_W - 1;
    static_assert(PLOT_W<=256,"Trace anchor must fit in one byte");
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
            copyStrSafe(answer+2, sizeof(st->form_buf[2])-2, value);
        } else {
            const char *why = r.aborted ? "Cancelled" :
                r.integral_status == INTEGRAL_DOMAIN ? "Domain error or pole" :
                r.integral_status == INTEGRAL_UNSUPPORTED ? "Try int() in Calc" :
                "Unresolved: check bounds";
            copyStrSafe(answer, sizeof(st->form_buf[2]), why);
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
    if (!st->plot_data[slot].is_implicit && !plotRpnReady(st, slot)) {
        st->measured_slot = slot;
        st->measured_x = r.x;
        st->measured_y = r.y;
    }
    char sx[16], sy[16];
    formatCompactNum(r.x, sx, sizeof(sx));
    if (r.action == PLOT_SLOPE) {
        formatCompactNum(r.slope, sy, sizeof(sy));
        snprintf(st->scratch, sizeof(st->scratch), "f%d'(%s) = %s", slot + 1, sx, sy);
    } else {
        st->plot_trace_fn = slot;
        plotJumpTraceToX(st, r.x);
        formatCompactNum(r.y, sy, sizeof(sy));
        const char *what = r.action == PLOT_ROOT ? ui_tr("Root", "零点") :
                           r.action == PLOT_INTERSECTION ? ui_tr("Isect", "交点") :
                           r.action == PLOT_MINIMUM ? ui_tr("Min", "极小") : ui_tr("Max", "极大");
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

    int fk = plotSlotEnabled(st, st->plot_trace_fn) ? st->plot_trace_fn : firstActivePlotSlot(st);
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
    } else if (!plotSamplesMatchView(st, fk)) {
        setToast(st, "Active curve invalid");
    } else if (intersection && (fj < 0 || fj == fk || !plotSamplesMatchView(st, fj))) {
        setToast(st, "Enable 2+ curves in SYMB");
    } else if (intersection && st->plot_data[fk].is_implicit && st->plot_data[fj].is_implicit) {
        setToast(st, "Need 1 explicit y=f(x)");
    } else if (measure && (st->plot_data[fk].is_implicit || st->engine.isImplicitPlot(fk))) {
        setToast(st, "Use explicit y=f(x)");
    } else if (!measure && plotRpnReady(st, fk) && (!intersection || plotRpnReady(st, fj)) &&
               st->engine.tryDirectRoot(intersection, fk, fj, st->deg_mode, a0, b0, traceX(st), direct)) {
        // A bounded inverse verified with the original RPN needs no CAS
        // round trip. A following NUM in this key batch sees the new x.
        showPlotAnalysis(st, fk, direct);
    } else if (measure && plotRpnReady(st, fk)) {
        showPlotAnalysis(st, fk, st->engine.measureFastPlot(
            op, st->plot_data[fk], st->deg_mode, traceX(st)));
    } else {
        const double near_x = traceX(st);
        st->plot_root_slot1 = fk;
        st->plot_root_slot2 = fj;
        // Only the worker may touch Giac. Slow curves used to measure the
        // straight lines drawn between 64 samples instead of the function.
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

static double niceGridStep(double span, int target_lines) {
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

static bool plotMapY(double y, double y_min, double y_max, int *py_out) {
    if (!isfinite(y)) return false;
    double span = y_max - y_min;
    if (!(span > 0.0) || !isfinite(span)) return false;
    double t = (y_max - y) / span;
    if (t < -4.0) t = -4.0;
    if (t > 5.0) t = 5.0;
    *py_out = PLOT_Y0 + (int)lround(t * (double)(PLOT_H - 1));
    return true;
}

static inline int fastPlotRound(double v) {
    // Cancellation in clipped high-dynamic-range segments can overshoot.
    if (!(v > -32768.0)) return -32768;
    if (v > 32768.0) return 32768;
    return (v >= 0.0) ? (int)(v + 0.5) : (int)(v - 0.5);
}

static __attribute__((noinline)) CALC_DRAW_FAST void
drawClippedMathSegment(UI_Display *disp,
                       double x0, double y0, double x1, double y1,
                       double x_min, double x_max, double y_min, double y_max,
                       double x_scale, double y_scale,
                       uint8_t col, bool thick) {
    if (!isfinite(x0) || !isfinite(y0) || !isfinite(x1) || !isfinite(y1)) return;
    if ((y0 < y_min && y1 < y_min) || (y0 > y_max && y1 > y_max)) return;
    if ((x0 < x_min && x1 < x_min) || (x0 > x_max && x1 > x_max)) return;

    double dx = x1 - x0;
    double dy = y1 - y0;
    double t0 = 0.0;
    double t1 = 1.0;

    auto clipTest = [&](double p, double q) -> bool {
        if (p == 0.0) return q >= 0.0;
        double r = q / p;
        if (p < 0.0) {
            if (r > t1) return false;
            if (r > t0) t0 = r;
        } else {
            if (r < t0) return false;
            if (r < t1) t1 = r;
        }
        return true;
    };

    // Liang-Barsky is only needed on axes with an outside endpoint.
    // In-view segments dominate dense plots; each skipped pair saves up
    // to two software double divisions on ARM926. Keep the same endpoint
    // reconstruction and rounding for pixel-identical output.
    const bool clip_x = x0 < x_min || x1 < x_min || x0 > x_max || x1 > x_max;
    const bool clip_y = y0 < y_min || y1 < y_min || y0 > y_max || y1 > y_max;
    if ((clip_x && (!clipTest(-dx, x0 - x_min) || !clipTest(dx, x_max - x0))) ||
        (clip_y && (!clipTest(-dy, y0 - y_min) || !clipTest(dy, y_max - y0)))) {
        return;
    }

    double cx0 = x0 + t0 * dx;
    double cy0 = y0 + t0 * dy;
    double cx1 = x0 + t1 * dx;
    double cy1 = y0 + t1 * dy;

    int px0 = PLOT_X0 + fastPlotRound((cx0 - x_min) * x_scale);
    int py0 = PLOT_Y0 + fastPlotRound((y_max - cy0) * y_scale);
    int px1 = PLOT_X0 + fastPlotRound((cx1 - x_min) * x_scale);
    int py1 = PLOT_Y0 + fastPlotRound((y_max - cy1) * y_scale);

    if (px0 < PLOT_X0) px0 = PLOT_X0;
    if (px0 > PLOT_X1) px0 = PLOT_X1;
    if (px1 < PLOT_X0) px1 = PLOT_X0;
    if (px1 > PLOT_X1) px1 = PLOT_X1;
    if (py0 < PLOT_Y0) py0 = PLOT_Y0;
    if (py0 > PLOT_Y1) py0 = PLOT_Y1;
    if (py1 < PLOT_Y0) py1 = PLOT_Y0;
    if (py1 > PLOT_Y1) py1 = PLOT_Y1;

    if (px0 == px1 && py0 == py1) {
        disp->draw_point((uint32_t)px0, (uint32_t)py0, col);
        if (thick && py0 + 1 <= PLOT_Y1) {
            disp->draw_point((uint32_t)px0, (uint32_t)(py0 + 1), col);
        }
        return;
    }

    disp->draw_line((uint32_t)px0, (uint32_t)py0, (uint32_t)px1, (uint32_t)py1, col);
    if (thick) {
        int adx = (px1 >= px0) ? (px1 - px0) : (px0 - px1);
        int ady = (py1 >= py0) ? (py1 - py0) : (py0 - py1);
        if (adx >= ady) {
            int oy = (py0 + 1 <= PLOT_Y1 && py1 + 1 <= PLOT_Y1) ? 1 : -1;
            disp->draw_line((uint32_t)px0, (uint32_t)(py0 + oy),
                            (uint32_t)px1, (uint32_t)(py1 + oy), col);
        } else {
            int ox = (px0 + 1 <= PLOT_X1 && px1 + 1 <= PLOT_X1) ? 1 : -1;
            disp->draw_line((uint32_t)(px0 + ox), (uint32_t)py0,
                            (uint32_t)(px1 + ox), (uint32_t)py1, col);
        }
    }
}

static __attribute__((noinline)) CALC_DRAW_FAST void
drawPoleBranch(UI_Display *disp, const CalcEngine &engine, int slot, bool deg_mode,
               double x_in, double y_in, double x_other, double y_other,
               double x_min, double x_max, double y_min, double y_max,
               double x_scale, double y_scale, uint8_t col, bool thick) {
    if (y_in < y_min || y_in > y_max) return;

    double xg = x_in;
    double yg = y_in;
    double xb = x_other;
    for (int k = 0; k < 10; k++) {
        double xm = 0.5 * (xg + xb);
        double ym = 0.0;
        if (engine.evalPlotPointFast(xm, deg_mode, &ym, slot) &&
            fabs(ym) < 1e30 &&
            ((ym - yg) * (y_other - yg) <= 0.0)) {
            xg = xm;
            yg = ym;
            if (yg < y_min || yg > y_max) break;
        } else {
            xb = xm;
        }
    }
    if (xg != x_in || yg != y_in) {
        drawClippedMathSegment(disp, x_in, y_in, xg, yg,
                               x_min, x_max, y_min, y_max,
                               x_scale, y_scale, col, thick);
    }
}

static void closePopup(CalcState *st) {
    if (st == NULL) return;
    st->shift = 0;
    st->ee_eval_active = false;
    st->popup = POPUP_NONE;
    st->dirty_mask = CALC_DIRTY_FULL;
}

static CalcEditor *activeEditor(CalcState *st, int *vis_chars_out) {
    if ((st->mode == MODE_SYMB || st->mode == MODE_PLOT) && st->plot_editing_fx) {
        if (vis_chars_out != NULL) *vis_chars_out = 36;
        return &st->plot_edit;
    }
    if (vis_chars_out != NULL) *vis_chars_out = CALC_ED_VIS_CHARS;
    return &st->editor;
}

static void returnToCalc(CalcState *st) {
    closePopup(st);
    st->alpha = 0;
    st->plot_editing_fx = false;
    st->mode = MODE_CALC;
    st->hist_focus = -1;
    st->hist_hscroll = 0;
    resetCursorBlink(st);
    refreshIndicators(st, false);
}

static void enterSymbMode(CalcState *st) {
    if (st == NULL) return;
    closePopup(st);
    st->shift = 0;
    st->alpha = 0;
    st->hist_focus = -1;
    st->mode = MODE_SYMB;
    st->plot_editing_fx = false;
    if (st->symb_sel < 0 || st->symb_sel >= CALC_PLOT_SLOTS) st->symb_sel = 0;
    st->dirty_mask = CALC_DIRTY_FULL;
}

// Every entry path (including setup, history and SYMB) needs current samples.
static bool requirePlotSlot(CalcState *st) {
    if (!plotSlotEnabled(st, st->plot_trace_fn)) {
        st->plot_trace_fn = firstActivePlotSlot(st);
        st->plot_trace_branch = 0;
    }
    if (st->plot_trace_fn >= 0) return true;
    enterSymbMode(st);
    setToast(st, "Enter or enable a curve");
    return false;
}

static void enterTableMode(CalcState *st, bool explicit_setup) {
    closePopup(st);
    st->shift = st->alpha = 0;
    st->hist_focus = -1;
    if (!requirePlotSlot(st)) return;
    if (!explicit_setup && st->mode == MODE_PLOT && st->plot_trace_mode) {
        const double x = traceX(st); // includes off-pixel exact roots and Jump X
        if (!usableTable(x, tableStep(st))) {
            setToast(st, "Trace x needs larger dx: SH+NUM");
            return;
        }
        st->table_x0 = x;
        st->table_row = 0;
    }
    if (st->mode != MODE_TABLE) st->table_detail = false;
    if (st->mode != MODE_TABLE || !plotSlotEnabled(st, st->table_fn)) {
        tableChoose(st, st->mode == MODE_SYMB && plotSlotEnabled(st, st->symb_sel) ?
                        st->symb_sel : st->plot_trace_fn);
    }
    st->mode = MODE_TABLE;
    resamplePlot(st);
}

// A table row may lie outside the old graph. Recenter only when necessary,
// and reject unrepresentable windows without destroying either view.
static void tableToPlot(CalcState *st) {
    const double x = tableX(st);
    const bool outside = x < st->plot_x_min || x > st->plot_x_max;
    const double half = (st->plot_x_max - st->plot_x_min) * 0.5;
    if (!isfinite(x) || (outside && !usableAxis(x - half, x + half))) {
        setToast(st, "X needs a wider window");
        return;
    }
    if (!requirePlotSlot(st)) return;
    if (outside) {
        st->plot_x_min = x - half;
        st->plot_x_max = x + half;
    }
    if (plotSlotEnabled(st, st->table_fn) && st->plot_trace_fn != st->table_fn) {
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
    copyStrSafe(st->sys_plot->expr, sizeof(st->sys_plot->expr),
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
        calcSysComputeRlocus(sp->tf, PLOT_PIXEL_ASPECT, &sp->rlocus);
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
        calcSysComputeNyquist(sp->tf, PLOT_PIXEL_ASPECT, &sp->nyq);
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
        if (useNaturalEditor(st)) syncNatToLinear(st);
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
        if (calcSysParseTf(src, &sp->tmp_tf, err, sizeof(err), ui_is_zh())) {
            copyStrSafe(sp->expr, sizeof(sp->expr), src);
            sp->tf = sp->tmp_tf;
        } else if (expr_override != NULL) {
            setToast(st, err[0] ? err : "Invalid G(s)");
        }
    }

    closePopup(st);
    st->shift = 0;
    st->alpha = 0;
    st->hist_focus = -1;
    st->plot_editing_fx = false;
    st->mode = MODE_SYSPLOT;
    recomputeSysPlot(st, true);
    st->dirty_mask = CALC_DIRTY_FULL;
}

static void openSysPlotTfPopup(CalcState *st) {
    if (st == NULL || !ensureSysPlot(st)) return;
    closePopup(st);
    st->shift = 0;
    st->alpha = 0;
    st->sys_plot->editing_tf = true;
    st->sys_plot->preset_sel = 0;
    copyStrSafe(st->sys_plot->edit_buf, sizeof(st->sys_plot->edit_buf), st->sys_plot->expr);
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
    st->shift = 0;
    st->alpha = 0;
    st->popup = POPUP_SYSPLOT_INFO;
    st->dirty_mask = CALC_DIRTY_FULL;
}

static void enterPlotMode(CalcState *st) {
    if (st == NULL) return;
    if (useNaturalEditor(st)) syncNatToLinear(st);
    const char *candidate = st->hist_focus >= 0 && st->hist_focus < st->hist_count
                                ? st->hist[st->hist_focus].expr : st->editor.buf;
    const char *c_trim = candidate;
    while (*c_trim == ' ') ++c_trim;
    if (*c_trim != '\0' && calcSysExprUsesS(c_trim)) {
        enterSysPlotMode(st, c_trim);
        return;
    }
    if (*c_trim == '\0' && plotSlotEnabled(st, 0) && calcSysExprUsesS(st->plot_expr[0])) {
        enterSysPlotMode(st, st->plot_expr[0]);
        return;
    }
    closePopup(st);
    st->shift = 0;
    st->alpha = 0;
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
            copyStrSafe(st->plot_expr[target], sizeof(st->plot_expr[target]), candidate);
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
        if (plotGetTracePoint(st, &tx, &ty)) {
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

    if (!usableAxis(cx - hx, cx + hx) || !usableAxis(cy - hy, cy + hy, PLOT_H)) {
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

/* ============================================================================
 * Async CAS Evaluation Helpers
 * ============================================================================ */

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
        copyStrSafe(st->pending_expr, sizeof(st->pending_expr), expr);
        retireResultView(st);
        st->eval_pending = true;
        st->eval_from_editor = from_editor;
    } else {
        st->eval_pending = false;
        setToast(st, "CAS engine busy");
    }
    refreshIndicators(st, false);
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
    st->shift = 0;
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
    st->shift = 0;
    st->alpha = 0;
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
            copyStrSafe(st->ee.fields[i], sizeof(st->ee.fields[i]), e->params[i].def_val);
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
    int vis_chars = CALC_ED_VIS_CHARS;
    CalcEditor *ed = activeEditor(st, &vis_chars);
    closePopup(st);
    st->alpha = 0;
    st->hist_focus = -1;
    if (useNaturalEditor(st) && ed == &st->editor) {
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
    st->shift = 0;
    st->alpha = 0;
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
                              &target, err, sizeof(err), ui_is_zh())) {
        copyStrSafe(st->ee.result_banner, sizeof(st->ee.result_banner),
                    err[0] ? err : localizeUiMsg("Invalid input"));
        st->ee.solve_ok = false;
        st->dirty_mask |= CALC_DIRTY_POPUP;
        return;
    }

    copyStrSafe(st->ee.last_expr, sizeof(st->ee.last_expr), expr);
    copyStrSafe(st->pending_expr, sizeof(st->pending_expr), expr);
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
        refreshIndicators(st, false);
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
                              &xmin, &xmax, err, sizeof(err), ui_is_zh())) {
        copyStrSafe(st->ee.result_banner, sizeof(st->ee.result_banner),
                    err[0] ? err : localizeUiMsg("Cannot plot"));
        st->dirty_mask |= CALC_DIRTY_POPUP;
        return;
    }

    /* EE Bode phase and step responses expect radians. */
    if (st->deg_mode) {
        st->deg_mode = false;
        config_set_calc_deg(false);
    }
    copyStrSafe(st->plot_expr[0], sizeof(st->plot_expr[0]), f1);
    st->plot_enabled[0] = true;
    invalidatePlotSlot(st, 0);
    if (f2[0] != '\0') {
        copyStrSafe(st->plot_expr[1], sizeof(st->plot_expr[1]), f2);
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
    st->trace_px = PLOT_W / 2;
    st->trace_exact_x = NAN;

    closePopup(st);
    st->alpha = 0;
    enterPlotMode(st);
    setToast(st, f2[0] ? "f1:Mag(dB) f2:Phase(deg)" : "EE curve plotted");
}

static void openVarsPopup(CalcState *st) {
    if (st == NULL) return;
    st->shift = 0;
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
    st->shift = 0;
    st->popup = POPUP_PRETTY;
    st->pretty_hist_idx = hist_idx;
    st->pretty_view_mode = 0;
    resetPrettyView(st);
}

static void revealGridRow(GridEditor &ed) {
    if (ed.r < ed.scroll) ed.scroll = ed.r;
    if (ed.r >= ed.scroll + LIST_VIS_ROWS) ed.scroll = ed.r - (LIST_VIS_ROWS - 1);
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
            revealGridRow(ed);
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
    st->alpha = 0;
    st->popup = matrix ? POPUP_MATRIX : POPUP_LIST;
    st->toast_until_ms = 0;
}

static void openCharsPopup(CalcState *st) {
    if (st == NULL) return;
    closePopup(st);
    st->shift = 0;
    st->popup = POPUP_CHARS;
    st->popup_sel = 0;
    st->dirty_mask = CALC_DIRTY_FULL;
}

static void formatSetupValue(double v, char *out, size_t size) {
    // Keep simple decimals readable and preserve the original double on OK.
    char value[32];
    calc_decimal::format(value, v, 12);
    if (strtod(value, NULL) != v) calc_decimal::format(value, v, 17);
    copyStrSafe(out, size, value);
}

static void openPlotSetupPopup(CalcState *st) {
    if (st == NULL) return;
    closePopup(st);
    st->shift = 0;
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
    st->shift = 0;
    st->popup = POPUP_NUM_SETUP;
    st->form_sel = 0;
    double x = st->mode == MODE_PLOT && st->plot_trace_mode ? traceX(st) : tableX(st);
    formatSetupValue(x, st->form_buf[0], sizeof(st->form_buf[0]));
    double step = tableStep(st);
    formatSetupValue(step, st->form_buf[1], sizeof(st->form_buf[1]));
    st->dirty_mask = CALC_DIRTY_FULL;
}

// A clean, settled graph can keep its image under a new overlay.
static bool canOverlayPlot(const CalcState *st) {
    const int slot = st->plot_trace_fn;
    return st->mode==MODE_PLOT && st->popup==POPUP_NONE && !st->toast_until_ms &&
        !(st->dirty_mask & ~CALC_DIRTY_TOP) && !st->plot_pending && !st->plot_compile_queue &&
        !st->engine.isBusy() && plotSlotEnabled(st,slot) && plotSamplesMatchView(st,slot);
}

static void openIntegral(CalcState *st, int slot) {
    if (st->plot_pending || st->plot_compile_queue || st->engine.isBusy())
        setToast(st, "Wait for calculation");
    else if (!plotSamplesMatchView(st, slot))
        setToast(st, "Active curve invalid");
    else if (st->plot_data[slot].is_implicit || st->engine.isImplicitPlot(slot))
        setToast(st, "Use explicit y=f(x)");
    else if (!plotRpnReady(st, slot))
        setToast(st, "Use Calc int(expr,x,a,b)");
    else {
        const bool clean = canOverlayPlot(st);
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
    const bool clean = canOverlayPlot(st);
    st->shift = 0;
    st->popup = POPUP_JUMP_X;
    st->form_sel = 0;
    st->form_buf[0][0] = '\0';
    st->dirty_mask = clean ? CALC_DIRTY_TOP | CALC_DIRTY_POPUP | CALC_DIRTY_SOFT : CALC_DIRTY_FULL;
}

enum ModeRow {
    MODE_ANGLE, MODE_FORMAT, MODE_PRETTY, MODE_NATURAL, MODE_CONTRAST,
    MODE_NOTATION, MODE_DIGITS, MODE_ROWS
};
static const uint8_t kDisplayDigits[] = {0, 6, 9, 12, 13};

static void openModesPopup(CalcState *st) {
    if (st == NULL) return;
    closePopup(st);
    st->shift = 0;
    st->popup = POPUP_MODES;
    st->popup_sel = 0;
    st->dirty_mask = CALC_DIRTY_FULL;
}

static void openHelpPopup(CalcState *st) {
    if (st == NULL) return;
    closePopup(st);
    st->shift = 0;
    st->popup = POPUP_HELP;
    st->help_page = 0;
    st->dirty_mask = CALC_DIRTY_FULL;
}

/* ============================================================================
 * Rendering: Top Bar, Softkey Bar, Calc View, Popups, Plot View, Table View
 * ============================================================================ */

static void drawCurveSwatch(UI_Display *disp, int x, int y, int slot, bool enabled) {
    if (slot < 0 || slot >= CALC_PLOT_SLOTS) return;
    if (!enabled) {
        disp->draw_rect(x, y, 6, 6, UI_COL_BORDER, UI_COL_WHITE);
        return;
    }
    if constexpr (kIsMono1) {
        disp->draw_rect(x, y, 6, 6, UI_COL_INK, UI_COL_WHITE);
        if (slot == 0) {
            disp->draw_rect(x + 1, y + 1, 4, 4, -1, UI_COL_INK);
        } else if (slot == 1) {
            disp->draw_hline(x + 1, x + 4, y + 3, UI_COL_INK);
        } else if (slot == 2) {
            disp->draw_point(x + 1, y + 3, UI_COL_INK);
            disp->draw_point(x + 2, y + 3, UI_COL_INK);
            disp->draw_point(x + 4, y + 3, UI_COL_INK);
        } else {
            disp->draw_point(x + 1, y + 3, UI_COL_INK);
            disp->draw_point(x + 3, y + 3, UI_COL_INK);
        }
    } else {
        disp->draw_rect(x, y, 6, 6, UI_COL_INK, kPlotCurveCol[slot]);
    }
}

static int drawTopPill(UI_Display *disp, int x, int max_x, const char *text,
                       uint8_t fill_col, uint8_t text_col) {
    int tw = disp->measure_text_px(text, 8);
    int pw = tw + 4;
    if (x + pw > max_x) return x;
    if constexpr (kCompact) {
        disp->draw_text_raw(x, UI_TOPBAR_Y, 8, fill_col == UI_COL_WHITE ? UI_COL_WHITE : UI_COL_WHITE, -1, text);
        return x + tw + 3;
    } else {
        disp->draw_round_rect(x, 2, pw, 10, -1, fill_col);
        disp->draw_text_raw(x + 2, 3, 8, text_col, -1, text);
        return x + pw + 2;
    }
}

static void drawTopBar(UI_Display *disp, CalcState *st, double *trace_y = NULL) {
    disp->setClip(0, UI_TOPBAR_Y, LCD_PIX_W - 1, UI_TOPBAR_Y + UI_TOPBAR_H - 1);
    disp->draw_box(0, UI_TOPBAR_Y, LCD_PIX_W - 1, UI_TOPBAR_Y + UI_TOPBAR_H - 1, -1, UI_COL_INK);
    const int ty8 = kCompact ? UI_TOPBAR_Y : 3;

    if (st->mode == MODE_CALC) {
        /* Right cluster: HH:MM + battery/USB */
        int rx = LCD_PIX_W - (kCompact ? 2 : 5);
        uint32_t sec = flint::pal::power::rtc_get_sec();
        char hm[8];
        snprintf(hm, sizeof(hm), "%02lu:%02lu",
                 (unsigned long)((sec / 3600U) % 24U),
                 (unsigned long)((sec / 60U) % 60U));
        int hm_w = disp->measure_text_px(hm, 8);
        rx -= hm_w;
        disp->draw_text_raw(rx, ty8, 8, UI_COL_WHITE, -1, hm);

        if constexpr (flint::pal::caps().has_battery) {
            rx -= (kCompact ? 4 : 6);
            const auto batt = flint::pal::power::battery_status();
            char bat[16];
            if (batt.external_power) {
                copyStrSafe(bat, sizeof(bat), "USB");
            } else {
                snprintf(bat, sizeof(bat), "%lu.%luV",
                         (unsigned long)(batt.mv / 1000U),
                         (unsigned long)((batt.mv % 1000U) / 100U));
            }
            int bat_w = disp->measure_text_px(bat, 8);
            rx -= bat_w;
            disp->draw_text_raw(rx, ty8, 8, kIsMono1 ? UI_COL_WHITE : UI_COL_PILL_BG, -1, bat);
        }

        int max_left = rx - 4;

        /* Left title + compact status pills */
        int px = kCompact ? 2 : 5;
        if constexpr (!kCompact) {
            const char *title = ui_tr("Calc", "计算");
            disp->draw_text_raw(px, UI_Display::hasNonAscii(title) ? 1 : 0, 12, UI_COL_WHITE, -1, title);
            px += disp->measure_text_px(title, 12) + 4;
        }
        px = drawTopPill(disp, px, max_left, st->deg_mode ? "DEG" : "RAD",
                         UI_COL_PILL_BG, UI_COL_INK);
        px = drawTopPill(disp, px, max_left, st->approx_mode ? (kCompact ? "DEC" : "DEC") : (kCompact ? "EX" : "EXACT"),
                         UI_COL_PILL_BG, UI_COL_INK);

        if (st->shift != 0) {
            const bool nat_edit = useNaturalEditor(st) && st->popup == POPUP_NONE && st->hist_focus < 0 &&
                                  !st->engine.isBusy() && !st->engine.varsReadFailed() && !st->history_read_failed;
            const bool editing = st->popup == POPUP_NONE && st->hist_focus < 0 && st->editor.len &&
                                 !st->engine.isBusy() && !st->engine.varsReadFailed() && !st->history_read_failed;
            const char *sh_lbl = nat_edit ? "SH F1:2D" : (editing ? "SH F2:Pair" : "SH");
            px = drawTopPill(disp, px, max_left, sh_lbl, UI_COL_WHITE, UI_COL_BLACK);
        }
        if (st->alpha == 1) {
            px = drawTopPill(disp, px, max_left, "A-Z", UI_COL_WHITE, UI_COL_BLACK);
        } else if (st->alpha == 2) {
            px = drawTopPill(disp, px, max_left, "a-z", UI_COL_WHITE, UI_COL_BLACK);
        }
        if (!st->engine.isReady()) {
            px = drawTopPill(disp, px, max_left, "CAS...", UI_COL_WHITE, UI_COL_INK);
        } else if (st->engine.isBusy()) {
            static const char *const kBusyStr[3] = { "BUSY.", "BUSY..", "BUSY..." };
            px = drawTopPill(disp, px, max_left, kBusyStr[st->busy_anim % 3U],
                             UI_COL_WHITE, UI_COL_INK);
        } else if (st->engine.varsReadFailed()) {
            drawTopPill(disp, px, max_left, "VARS!", UI_COL_WHITE, UI_COL_INK);
        } else if (st->history_read_failed) {
            drawTopPill(disp, px, max_left, "HIST!", UI_COL_WHITE, UI_COL_INK);
        }
    } else if (st->mode == MODE_SYSPLOT && st->sys_plot != NULL) {
        const SysPlotSession *sp = st->sys_plot;
        if (sp->kind == SYSPLOT_BODE) {
            int i = sp->trace_idx;
            if (i < 0) i = 0;
            if (i >= SYS_BODE_N) i = SYS_BODE_N - 1;
            double frac = (double)i / (double)(SYS_BODE_N - 1);
            double w = pow(10.0, sp->bode.log_w_min + frac * (sp->bode.log_w_max - sp->bode.log_w_min));
            double fv = sp->use_hz ? (w / (2.0 * 3.14159265358979323846)) : w;
            char sw[20];
            calcEeFormatEngScalar(fv, sw, sizeof(sw));
            snprintf(st->scratch, sizeof(st->scratch), "%s=%s%s  %.1fdB  %.0fdeg",
                     sp->use_hz ? "f" : "w", sw, sp->use_hz ? "Hz" : "",
                     (double)sp->bode.mag_db[i], (double)sp->bode.phase_deg[i]);
            disp->draw_text_clipped(4, 3, LCD_PIX_W - 8, 8, UI_COL_WHITE, -1, st->scratch);
        } else if (sp->kind == SYSPLOT_RLOCUS) {
            int i = sp->trace_idx;
            if (i < 0) i = 0;
            if (i >= SYS_RL_STEPS) i = SYS_RL_STEPS - 1;
            int b = (sp->rlocus.n_branches > 0) ? (sp->rl_branch % sp->rlocus.n_branches) : 0;
            double K = sp->rlocus.k_vals[i];
            double sr = (sp->rlocus.n_branches > 0) ? (double)sp->rlocus.re[i][b] : 0.0;
            double si = (sp->rlocus.n_branches > 0) ? (double)sp->rlocus.im[i][b] : 0.0;
            double wn = hypot(sr, si);
            double zeta = (wn > 1e-9) ? (-sr / wn) : 0.0;
            char sk[16];
            formatCompactNum(K, sk, sizeof(sk));
            if (fabs(si) > 1e-3) {
                snprintf(st->scratch, sizeof(st->scratch), "K=%s s=%.2f%+.2fj z=%.2f",
                         sk, sr, si, zeta);
            } else {
                snprintf(st->scratch, sizeof(st->scratch), ui_tr("K=%s  s=%.3f  (real)", "K=%s  s=%.3f (实)"), sk, sr);
            }
            drawUiClipped(disp, 4, 3, 1, LCD_PIX_W - 8, UI_COL_WHITE, -1, st->scratch);
        } else {
            int i = sp->trace_idx;
            if (i < 0) i = 0;
            if (i >= SYS_NYQ_N) i = SYS_NYQ_N - 1;
            char sw[20];
            calcEeFormatEngScalar(sp->nyq.w_vals[i], sw, sizeof(sw));
            if (sp->nyq.finite[i]) {
                double gr = (double)sp->nyq.re[i];
                double gi = (double)sp->nyq.im[i];
                snprintf(st->scratch, sizeof(st->scratch), "w=%s (%.2f%+.2fj) |G|=%.2f",
                         sw, gr, gi, hypot(gr, gi));
            } else {
                snprintf(st->scratch, sizeof(st->scratch), ui_tr("Nyquist  w=%s (pole)", "奈氏图  w=%s (极点)"), sw);
            }
            drawUiClipped(disp, 4, 3, 1, LCD_PIX_W - 8, UI_COL_WHITE, -1, st->scratch);
        }
    } else if (st->mode == MODE_SYMB) {
        const char *title = ui_tr("Symb", "函数");
        disp->draw_text_raw(5, UI_Display::hasNonAscii(title) ? 1 : 0, 12, UI_COL_WHITE, -1, title);
        int rx = LCD_PIX_W - 4;
        const char *ang = st->deg_mode ? "DEG" : "RAD";
        int ang_w = disp->measure_text_px(ang, 8) + 4;
        rx -= ang_w;
        disp->draw_round_rect(rx, 2, ang_w, 10, -1, UI_COL_PILL_BG);
        disp->draw_text_raw(rx + 2, 3, 8, UI_COL_INK, -1, ang);

        if (st->shift != 0) {
            const char *label = st->plot_editing_fx && st->plot_edit.len && st->popup==POPUP_NONE ?
                                "SH F2:Pair" : "SH";
            int sw = disp->measure_text_px(label, 8) + 4;
            rx -= (sw + 2);
            disp->draw_round_rect(rx, 2, sw, 10, -1, UI_COL_WHITE);
            disp->draw_text_raw(rx + 2, 3, 8, UI_COL_BLACK, -1, label);
        } else if (st->alpha != 0) {
            const char *al = (st->alpha == 1) ? "A-Z" : "a-z";
            int aw = disp->measure_text_px(al, 8) + 4;
            rx -= (aw + 2);
            disp->draw_round_rect(rx, 2, aw, 10, -1, UI_COL_WHITE);
            disp->draw_text_raw(rx + 2, 3, 8, UI_COL_BLACK, -1, al);
        }

        int info_x = 5 + disp->measure_text_px(title, 12) + 4;
        int info_w = rx - info_x - 3;
        if (info_w > 12) {
            if (st->plot_editing_fx) {
                snprintf(st->scratch, sizeof(st->scratch),
                         ui_tr("Edit f%d(x) or eq", "编辑 f%d(x) 或方程"), st->plot_edit_slot + 1);
            } else {
                snprintf(st->scratch, sizeof(st->scratch),
                         ui_tr("f1..f4 (%d active)", "f1..f4 (启用 %d)"), activePlotCount(st));
            }
            drawUiClipped(disp, info_x, 3, 1, info_w, UI_COL_PILL_BG, -1, st->scratch);
        }
    } else if (st->mode == MODE_TABLE) {
        const char *ang = st->deg_mode ? "DEG" : "RAD";
        if (st->table_detail) {
            const char *tt = ui_tr("Row", "详情");
            disp->draw_text_raw(5, UI_Display::hasNonAscii(tt) ? 1 : 0, 12, UI_COL_WHITE, -1, tt);
            snprintf(st->scratch, sizeof(st->scratch),
                     ui_tr("NUM:grid   ENTER:f%d   %s", "NUM:表  ENTER:f%d  %s"),
                     st->table_fn + 1, ang);
        } else if (!st->table_digits) {
            char base[32];
            calc_decimal::format(base, tableBase(st), 17);
            snprintf(st->scratch, sizeof(st->scratch),
                     ui_tr("Base=%s  f%d %s", "基值=%s  f%d %s"), base, st->table_fn + 1, ang);
        } else {
            const char *tt = ui_tr("Table", "数表");
            disp->draw_text_raw(5, UI_Display::hasNonAscii(tt) ? 1 : 0, 12, UI_COL_WHITE, -1, tt);
            char sdx[16];
            if (st->table_custom_step > 0.0) formatCompactNum(st->table_custom_step, sdx, sizeof(sdx));
            else copyStrSafe(sdx, sizeof(sdx), kTableStepLabels[st->table_step_idx % TABLE_STEP_COUNT]);
            snprintf(st->scratch, sizeof(st->scratch),
                     ui_tr("NUM:row  f%d  dx=%s  %s", "NUM:行  f%d  dx=%s  %s"),
                     st->table_fn + 1, sdx, ang);
        }
        drawUiRight(disp, LCD_PIX_W - 5, 3, 1, UI_COL_PILL_BG, -1, st->scratch);
    } else {
        /* Plot mode top bar */
        const bool slope = st->plot_trace_mode && st->plot_trace_slope;
        const char *title = slope ? "d/dx" : ui_tr("Plot", "绘图");
        disp->draw_text_raw(5, UI_Display::hasNonAscii(title) ? 1 : 0, 12, UI_COL_WHITE, -1, title);

        /* Right angle pill */
        const char *ang = st->deg_mode ? "DEG" : "RAD";
        int ang_w = disp->measure_text_px(ang, 8) + 4;
        int rx = LCD_PIX_W - 4 - ang_w;
        disp->draw_round_rect(rx, 2, ang_w, 10, -1, UI_COL_PILL_BG);
        disp->draw_text_raw(rx + 2, 3, 8, UI_COL_INK, -1, ang);

        if (st->shift != 0) {
            int sw = disp->measure_text_px("SH", 8) + 4;
            rx -= (sw + 2);
            disp->draw_round_rect(rx, 2, sw, 10, -1, UI_COL_WHITE);
            disp->draw_text_raw(rx + 2, 3, 8, UI_COL_BLACK, -1, "SH");
        }

        int info_x = 5 + disp->measure_text_px(title, 12) + 4;
        int info_w = rx - info_x - 3;
        if (info_w > 12) {
            if (st->plot_trace_mode) {
                const int fn = plotSlotEnabled(st, st->plot_trace_fn) ? st->plot_trace_fn : firstActivePlotSlot(st);
                const double tx = traceX(st);
                double ty = NAN, derivative = NAN;
                // Never run Giac from a paint or interpolate a derivative.
                // Even if the slope is absent, show any valid original point.
                if (slope && fn >= 0 && !st->plot_pending && !st->plot_compile_queue &&
                    !st->engine.isBusy() && plotSamplesMatchView(st, fn) &&
                    plotRpnReady(st, fn) && !st->plot_data[fn].is_implicit) {
                    const auto r = st->engine.measureFastPlot(PLOT_SLOPE, st->plot_data[fn], st->deg_mode, tx);
                    if (r.found) { ty = r.y; derivative = r.slope; }
                }
                if (!isfinite(ty)) plotGetTracePoint(st, NULL, &ty);
                if (trace_y) *trace_y = ty;
                char sx[20], sy[20];
                formatCompactNum(tx, sx, sizeof(sx));
                formatCompactNum(slope ? derivative : ty, sy, sizeof(sy));
                // Mark interpolated and implicit readings, just as NUM
                // marks interpolation. Never present them as an RPN value.
                const bool estimated = !slope && fn >= 0 && isfinite(ty) &&
                    (st->plot_data[fn].is_implicit || (!plotRpnReady(st,fn) &&
                     !(st->measured_slot==fn && tx==st->measured_x)));
                snprintf(st->scratch, sizeof(st->scratch), slope ? "f%d x=%s f'=%s" :
                         estimated ? "f%d x=%s y~%s" : "f%d x=%s y=%s",
                         fn < 0 ? 1 : fn + 1, sx, sy);
                disp->draw_text_clipped(info_x, 3, info_w, 8, UI_COL_WHITE, -1, st->scratch);
            } else {
                int nx = drawTopPill(disp, info_x, rx - 3, "PAN", UI_COL_WHITE, UI_COL_INK);
                int rem_w = rx - nx - 3;
                if (rem_w > 12) {
                    int fn = firstActivePlotSlot(st);
                    if (fn < 0) fn = 0;
                    snprintf(st->scratch, sizeof(st->scratch), "f%d=%s", fn + 1, st->plot_expr[fn]);
                    disp->draw_text_clipped(nx, 3, rem_w, 8, UI_COL_PILL_BG, -1, st->scratch);
                }
            }
        }
    }

    disp->resetClip();
}

static void drawSoftkeyBar(UI_Display *disp, const CalcState *st) {
    const char *labels[UI_SOFTKEY_COUNT] = { "", "", "", "", "", "" };
    int active_idx = -1;
    bool dim_others = false;
    const bool zh = ui_is_zh();

    if (st->popup == POPUP_VIEWS) {
        labels[4] = zh ? "打开" : "Open";
        labels[5] = zh ? "返回" : "Back";
        active_idx = 4;
    } else if (st->popup == POPUP_CONFIRM) {
        labels[4] = zh ? "确定" : "OK";
        labels[5] = zh ? "取消" : "Cancel";
        active_idx = 5;
    } else if (gridPopup(st->popup)) {
        const GridEditor &ed = st->grid;
        const bool mat = ed.data.matrix;
        if (ed.confirm) {
            labels[4] = ed.confirm == GRID_PROMPT_OMIT ? (zh ? "跳过" : "Omit")
                      : ed.editing ? (zh ? "放弃" : "Discard") : (zh ? "清空" : "Clear");
            labels[5] = ed.confirm == GRID_PROMPT_OMIT ? (zh ? "编辑" : "Edit") : (zh ? "取消" : "Cancel");
            active_idx = 5;
        } else if (ed.stats && !ed.pending) {
            labels[0] = stats_view::axisKey(0,ed.stats,ed.report.ySlot);
            labels[1] = stats_view::axisKey(1,ed.stats,ed.report.ySlot);
            if (ed.report.ySlot) {
                labels[2] = zh ? "拟合" : "Fit";
                labels[3] = zh ? "散点" : "Plot";
                active_idx = ed.stats == STAT_BOX_X ? 0 : ed.stats == STAT_BOX_Y ? 1 : ed.stats-1;
            } else {
                active_idx = ed.stats == STAT_BOX_X ? 1 : 0;
            }
            labels[4] = zh ? "换Y" : "Next Y";
            labels[5] = zh ? "返回" : "Back";
        } else if (!ed.pending) {
            labels[0] = !ed.editing ? (zh ? "编辑" : "Edit")
                      : mat ? (st->shift ? (zh ? "减行" : "Row-") : (zh ? "增行" : "Row+"))
                            : (st->shift ? (zh ? "插入" : "Insert") : (zh ? "追加" : "Add"));
            labels[1] = !ed.editing ? (zh ? "清空" : "Clear")
                      : mat ? (st->shift ? (zh ? "减列" : "Col-") : (zh ? "增列" : "Col+"))
                            : (zh ? "删除" : "Del");
            labels[2] = mat ? matOpLabel(ed.op) : listOpLabel(ed.op);
            const bool save_first = ed.editing && (ed.dirty || !ed.data.sizes[ed.data.slot]);
            labels[3] = save_first ? (zh ? "存插" : "S+Ins") : (zh ? "插入" : "Ins");
            labels[4] = ed.editing && !st->shift ? (zh ? "保存" : "Save")
                      : save_first ? (zh ? "存算" : "S+Eval") : (zh ? "求值" : "Eval");
            labels[5] = zh ? "返回" : "Back";
            active_idx = ed.editing ? 4 : 0;
        }
    } else if (st->popup == POPUP_CHARS) {
        labels[4] = zh ? "插入" : "Ins";
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 4;
    } else if (st->popup == POPUP_PLOT_SETUP) {
        labels[0] = zh ? "标准" : "Std";
        labels[1] = zh ? "三角" : "Trig";
        labels[2] = "1:1";
        labels[3] = zh ? "清空" : "Clr";
        labels[4] = zh ? "确定" : "OK";
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 4;
    } else if (st->popup == POPUP_INTEGRAL) {
        if (st->follow_root) {
            labels[5] = zh ? "取消" : "Cancel";
            active_idx = 5;
        } else {
            labels[0] = zh ? "清空" : "Clr";
            labels[1] = zh ? "追踪" : "Trace";
            labels[2] = "0..1";
            labels[3] = zh ? "互换" : "Swap";
            labels[4] = zh ? "计算" : "Run";
            labels[5] = zh ? "关闭" : "Close";
            active_idx = 4;
        }
    } else if (st->popup == POPUP_NUM_SETUP || st->popup == POPUP_JUMP_X) {
        labels[0] = zh ? "清空" : "Clr";
        labels[4] = zh ? "确定" : "OK";
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 4;
    } else if (st->popup == POPUP_MODES) {
        labels[4] = zh ? "切换" : "Tog";
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 5;
    } else if (st->popup == POPUP_HELP) {
        labels[0] = (st->help_page == 0) ? (zh ? "下页" : "Next>") : (zh ? "上页" : "<Prev");
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 5;
    } else if (st->popup == POPUP_PLOT_CALC) {
        labels[4] = zh ? "确定" : "OK";
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 5;
    } else if (st->popup == POPUP_PRETTY) {
        static const char *const kNextEn[3] = { "Res", "In", "Both" };
        static const char *const kNextZh[3] = { "结果", "输入", "全部" };
        const int idx = st->pretty_hist_idx;
        const CalcHistEntry *e = idx >= 0 && idx < st->hist_count ? &st->hist[idx] : NULL;
        const bool input = st->pretty_view_mode == 2 || !e || e->displayError();
        labels[0] = input ? (zh ? "取式" : "CopyE") : (zh ? "取果" : "CopyR");
        labels[1] = (zh ? kNextZh : kNextEn)[st->pretty_view_mode % 3];
        labels[2] = e && st->pretty_view_mode!=2 && e->canFlip() ? "F<>D" : "";
        labels[3] = (st->pretty_hist_idx > 0) ? (zh ? "上条" : "<Prev") : "";
        labels[4] = (st->pretty_hist_idx + 1 < st->hist_count) ? (zh ? "下条" : "Next>") : "";
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 5;
    } else if (st->popup == POPUP_VARS) {
        labels[0] = zh ? "插入" : "Ins";
        labels[3] = zh ? "删除" : "Del";
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 5;
    } else if (st->popup == POPUP_TMPL) {
        labels[4] = zh ? "插入" : "Ins";
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 5;
    } else if (st->popup == POPUP_CATALOG) {
        labels[0] = zh ? "<类" : "<Cat";
        labels[1] = zh ? "类>" : "Cat>";
        labels[2] = zh ? "清空" : "Clr";
        labels[3] = zh ? "翻页" : "Page";
        labels[4] = zh ? "插入" : "Ins";
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 5;
    } else if (st->popup == POPUP_SYSPLOT_TF) {
        labels[0] = zh ? "清空" : "Clr";
        labels[1] = (st->sys_plot && st->sys_plot->editing_tf) ? (zh ? "预设" : "Prst") : (zh ? "编辑" : "Edit");
        labels[4] = zh ? "绘图" : "Plot";
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 4;
    } else if (st->popup == POPUP_SYSPLOT_INFO) {
        labels[0] = zh ? "波特" : "Bode";
        labels[1] = zh ? "根轨" : "RLoc";
        labels[2] = zh ? "奈氏" : "Nyq";
        labels[3] = "G(s)";
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 5;
    } else if (st->popup == POPUP_EE) {
        const EeFormulaEntry *cur = (st->ee.match_count > 0 && st->popup_sel < st->ee.match_count)
                                        ? calcEeGet((int)st->ee.matches[st->popup_sel])
                                        : NULL;
        labels[0] = zh ? "<类" : "<Cat";
        labels[1] = zh ? "类>" : "Cat>";
        labels[2] = (st->ee.query_len > 0) ? (zh ? "清空" : "Clr") : (zh ? "翻页" : "Page");
        labels[3] = zh ? "插入" : "Ins";
        labels[4] = (cur != NULL && cur->kind == EE_KIND_CONST) ? (zh ? "插入" : "Ins") : (zh ? "打开" : "Open");
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 4;
    } else if (st->popup == POPUP_EE_SOLVE) {
        const EeFormulaEntry *cur = calcEeGet(st->ee.active_idx);
        labels[0] = zh ? "清空" : "Clr";
        labels[1] = zh ? "到计算" : "ToCalc";
        labels[2] = (cur != NULL && cur->plot_f1 != NULL) ? (zh ? "绘图" : "Plot") : (zh ? "默认" : "Def");
        labels[3] = st->ee.solve_ok ? "2D" : (zh ? "插入" : "Ins");
        labels[4] = st->ee.solve_pending ? "..." : (zh ? "求解" : "Solve");
        labels[5] = zh ? "返回" : "Back";
        active_idx = 4;
    } else if (st->popup != POPUP_NONE) {
        labels[0] = "CAS";
        labels[1] = zh ? "目录" : "Cat";
        labels[4] = st->plot_editing_fx ? (zh ? "插入" : "Ins") : (zh ? "菜单" : "Menu");
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 5;
        dim_others = true;
    } else if (st->mode == MODE_SYMB) {
        if (st->plot_editing_fx) {
            labels[0] = zh ? "清空" : "Clr";
            labels[1] = zh ? "函数" : "Func";
            labels[2] = "y";
            labels[3] = "=";
            labels[4] = zh ? "确定" : "OK";
            labels[5] = zh ? "返回" : "Back";
            active_idx = 4;
        } else {
            labels[0] = zh ? "编辑" : "Edit";
            labels[1] = zh ? "启用" : "Chk";
            labels[2] = zh ? "清空" : "Clr";
            labels[3] = zh ? "窗口" : "Win";
            labels[4] = zh ? "绘图" : "Plot";
            labels[5] = zh ? "计算" : "Calc";
            active_idx = 4;
        }
    } else if (st->mode == MODE_TABLE) {
        labels[0] = zh ? "上页" : "PgUp";
        labels[1] = zh ? "下页" : "PgDn";
        labels[2] = "x=0";
        labels[3] = zh ? "步长" : "dx<>";
        labels[4] = (activePlotCount(st) > 2)
                        ? (st->table_detail ? (zh ? "下个" : "Next") : (zh ? "换列" : "Cols"))
                        : (zh ? "绘图" : "Plot");
        labels[5] = st->table_detail ? (zh ? "数表" : "Grid") : (zh ? "返回" : "Back");
        active_idx = 4;
    } else if (st->mode == MODE_SYSPLOT) {
        labels[0] = zh ? "波特" : "Bode";
        labels[1] = zh ? "根轨" : "RLoc";
        labels[2] = zh ? "奈氏" : "Nyq";
        labels[3] = "G(s)";
        labels[4] = zh ? "参数" : "Info";
        labels[5] = zh ? "返回" : "Back";
        active_idx = (st->sys_plot != NULL) ? (int)st->sys_plot->kind : 0;
    } else if (st->mode == MODE_PLOT) {
        labels[0] = st->plot_trace_mode ? (zh ? "追踪" : "Trace") : (zh ? "平移" : "Pan");
        labels[1] = zh ? "放大" : "Z+";
        labels[2] = zh ? "缩小" : "Z-";
        labels[3] = st->plot_autofit_pending ? (zh ? "取消" : "Cancel")
                  : st->plot_y_fitted ? "1:1" : (zh ? "适配" : "Auto");
        labels[4] = zh ? "函数" : "Symb";
        labels[5] = zh ? "返回" : "Back";
        active_idx = 0;
    } else if (st->hist_focus >= 0) {
        labels[0] = zh ? "取式" : "CopyE";
        labels[1] = zh ? "取果" : "CopyR";
        labels[2] = st->hist[st->hist_focus].canFlip() ? "F<>D" : "";
        labels[3] = "2D";
        labels[4] = zh ? "删除" : "Del";
        labels[5] = zh ? "编辑" : "Edit";
    } else {
        labels[0] = "CAS";
        labels[1] = zh ? "函数" : "Func";
        labels[2] = "F<>D";
        labels[3] = st->deg_mode ? "DEG" : "RAD";
        labels[4] = zh ? "菜单" : "Menu";
        labels[5] = zh ? "绘图" : "Plot";
    }

    disp->setClip(0, UI_SOFTKEY_Y, LCD_PIX_W - 1, LCD_PIX_H - 1);
    disp->draw_hline(0, LCD_PIX_W - 1, UI_SOFTKEY_Y, UI_COL_BORDER);

    for (int i = 0; i < UI_SOFTKEY_COUNT; i++) {
        int x0 = (i * LCD_PIX_W) / UI_SOFTKEY_COUNT;
        int x1 = ((i + 1) * LCD_PIX_W) / UI_SOFTKEY_COUNT - 1;
        int w = x1 - x0 + 1;
        bool is_active = (i == active_idx);

        if (is_active) {
            disp->draw_box((uint32_t)x0, UI_SOFTKEY_Y, (uint32_t)x1, LCD_PIX_H - 1, -1, UI_COL_INK);
        } else {
            disp->draw_box((uint32_t)x0, UI_SOFTKEY_Y + 1, (uint32_t)x1, LCD_PIX_H - 1, -1, UI_COL_SURFACE);
            if (i + 1 < UI_SOFTKEY_COUNT && (i + 1) != active_idx) {
                disp->draw_vline(x1, UI_SOFTKEY_Y + 2, LCD_PIX_H - 2, UI_COL_BORDER);
            }
        }

        if (labels[i] != NULL && labels[i][0] != '\0') {
            uint8_t fg = is_active ? UI_COL_WHITE : (dim_others ? UI_COL_MUTED : UI_COL_TEXT);
            if constexpr (kCompact) {
                const bool z = UI_Display::hasNonAscii(labels[i]);
                disp->draw_text_centered(x0 + 1, UI_SOFTKEY_Y + 1, w - 2, z ? 12 : 8, fg, -1, labels[i]);
            } else {
                int ly = UI_SOFTKEY_Y + (UI_Display::hasNonAscii(labels[i]) ? 2 : 1);
                disp->draw_text_centered(x0 + 1, ly, w - 2, 12, fg, -1, labels[i]);
            }
        }
    }

    disp->resetClip();
}

// The normal scroll bar becomes a compact dark pointer on the side
// containing the off-screen partner. Both pixels stay inside the margin.
static inline int editorHints(const CalcEditor *ed,int width,EditorMarks m) {
    return (ed->scroll>0 ? 1 : 0) | (ed->len-ed->scroll>width ? 2 : 0) |
           (m.second==-3 ? 4 : m.second==-4 ? 8 : 0);
}
static void editorSide(UI_Display *d,int x,int y,int hints,int side) {
    const bool active=hints&(side<<2);
    d->draw_vline(x,y+2,y+9,active ? UI_COL_INK : hints&side ? UI_COL_MUTED : UI_COL_WHITE);
    const int q=x+(side==1 ? 1 : -1);
    d->draw_vline(q,y+2,y+9,active ? UI_COL_INK : UI_COL_WHITE);
    if (active) {
        d->draw_vline(x,y+2,y+3,UI_COL_WHITE);
        d->draw_vline(x,y+8,y+9,UI_COL_WHITE);
    }
}

// A clean editor keeps its border, margins and unmodified cells. Redraw
// conservatively on any change of focus or view. A caret one past the last
// visible column uses two pixels of padding, not a 41st glyph.
static CALC_DRAW_FAST bool paintEditorDelta(UI_Display *d, CalcEditor *ed,
                                          EditorInk &ink, int width, bool visible) {
    if (ink.width != width) return false;
    const bool symb = width == 36;
    const int x = symb ? 18 : CALC_ED_TEXT_X, y = symb ? 52 : CALC_ED_TEXT_Y;
    const int count = ed->len-ed->scroll < width ? ed->len-ed->scroll : width;
    const int caret = visible ? ed->cursor-ed->scroll : -1;
    const char *text = ed->buf+ed->scroll;
    const EditorMarks marks=editorMarks(ed,width);
    const bool highlights=marks!=ink.marks;
    const int hints=editorHints(ed,width,marks);
    if ((hints^ink.hints)&5) editorSide(d,symb ? 16 : CALC_ED_BOX_X+2,y,hints,1);
    if ((hints^ink.hints)&10) editorSide(d,symb ? 239 : CALC_ED_BOX_X+CALC_ED_BOX_W-3,y,hints,2);
    int n = count>ink.count ? count : ink.count;
    if (n<width) ++n;  // insertion caret on the blank cell after the text
    // Text edits damage a suffix; pure cursor moves usually change two
    // cells. A viewport shift can change the entire row. Preserve the
    // unchanged opening bracket when its other end advances.
    int first=ink.offset==ed->scroll ? ed->changed_from-ed->scroll : 0;
    if (first<0) first=0;
    int last=first<n ? n : 0;
    auto include=[&](int i) {
        if (i<0 || i>=n) return;
        if (i<first) first=i;
        if (i>=last) last=i+1;
    };
    if (ink.caret!=caret) { include(ink.caret); include(caret); }
    if (highlights) {
        const auto changed=[&](int i) {
            if (i>=0 && marks.style(i)!=ink.marks.style(i)) include(i);
        };
        changed(marks.first); changed(marks.second);
        changed(ink.marks.first); changed(ink.marks.second);
    }
    for (int i=first;i<last;++i) {
        const char ch = i<count ? text[i] : ' ';
        const char previous = i<ink.count ? ink.cells[i] : ' ';
        ink.cells[i] = ch;
        if (previous==ch && (i==ink.caret)==(i==caret) &&
            (!highlights || marks.style(i)==ink.marks.style(i))) continue;
        if (!d->drawEditorCell(x+6*i,y,ch,i==caret,marks.style(i))) return false;
    }
    if ((ink.caret==width) != (caret==width))
        d->draw_rect(x+width*6, y, 2, 12, -1, caret==width ? UI_COL_INK : UI_COL_WHITE);
    ink.marks = marks;
    ink.offset=ed->scroll;
    ed->changed_from=255;
    ink.count = count;
    ink.caret = caret;
    ink.hints = hints;
    return true;
}

static void drawEditorBox(UI_Display *disp, CalcEditor *ed, EditorInk &ink,
                          int box_x, int box_y, int box_w, int box_h,
                          int text_x, int text_y, int vis_chars,
                          bool focused, bool cursor_vis) {
    disp->draw_round_rect(box_x, box_y, box_w, box_h,
                          focused ? UI_COL_INK : UI_COL_BORDER, UI_COL_WHITE);

    disp->setClip(box_x + 2, box_y + 1, box_x + box_w - 3, box_y + box_h - 2);

    int x = text_x;
    int end_idx = ed->scroll + vis_chars;
    if (end_idx > ed->len) end_idx = ed->len;
    ink.marks=focused ? editorMarks(ed,vis_chars) : EditorMarks{-1,-1};
    ink.hints=editorHints(ed,vis_chars,ink.marks);
    if (ink.hints&1) editorSide(disp,box_x+2,text_y,ink.hints,1);
    if (ink.hints&2) editorSide(disp,box_x+box_w-3,text_y,ink.hints,2);
    for (int i=ed->scroll;i<end_idx;++i) {
        const int mark=ink.marks.style(i-ed->scroll);
        if (!mark || !disp->drawEditorCell(x,text_y,ed->buf[i],cursor_vis && i==ed->cursor,mark))
            disp->draw_char_ascii(x,text_y,ed->buf[i],12,UI_COL_INK,-1);
        x+=6;
    }

    if (focused && cursor_vis) {
        int col = ed->cursor - ed->scroll;
        if (col >= 0 && col <= vis_chars && !ink.marks.touches(col)) {
            int cx = text_x + col * 6;
            if (cx + 1 <= box_x + box_w - 3) {
                disp->draw_rect(cx, text_y, 2, 12, -1, UI_COL_INK);
            }
        }
    }

    disp->resetClip();
    ink.width = focused ? vis_chars : 0;
    ink.offset=ed->scroll;
    ed->changed_from=255;
    ink.caret = cursor_vis ? ed->cursor-ed->scroll : -1;
    ink.count = end_idx-ed->scroll;
    memcpy(ink.cells, ed->buf+ed->scroll, ink.count);
}

static CalcHistAnswer measureAnswer(const char *text) {
    if (calcPrettyHasRichMath(text)) {
        CalcPrettyBounds b;
        const bool small=!calcPrettyMeasure(text,false,&b) || !b.ok || b.height>38;
        if ((!small || (calcPrettyMeasure(text,true,&b) && b.ok)) && b.height>0) {
            return {(int16_t)b.width,(int16_t)b.height,(int16_t)b.baseline,small};
        }
    }
    return {};
}

static constexpr int HIST_INNER_H=CALC_HIST_Y1-CALC_HIST_Y0-1; // 15..91
static void measureHistCard(CalcState *st, CalcHistEntry *e, int inner_w, CalcHistCardLayout *out) {
    if (e->layout_valid && (int)e->layout_inner_w == inner_w) {
        *out = e->layout;
        return;
    }

    // Reserve the taller of the two measured answers, regardless of which
    // one is initially visible (DEC, rapid F3 or returning from Both/Res).
    // Only one live alternate; archived cards require no second parse.
    int max_h=0;
    if (e->canFlip()) {
        st->live_layout=measureAnswer(e->matrix==MatrixPreview::Ready ? st->live_matrix : e->alternate());
        max_h=st->live_layout.height;
    }
    out->primary=e->is_error ? CalcHistAnswer{} : measureAnswer(e->result);
    if (max_h<out->primary.height) max_h=out->primary.height;
    int need=max_h+2;
    if (need<13) need=13;

    // Fit the actual expression, not a fixed output-height threshold.
    // A one-line fallback is stable, scrollable and never costs result rows.
    out->top_base=-1;
    out->top_h=10;
    CalcPrettyBounds eb;
    if (need+10+4<=HIST_INNER_H && calcPrettyHasRichMath(e->expr) &&
        calcPrettyMeasure(e->expr,true,&eb) && eb.ok && eb.width<=inner_w-8 &&
        eb.height+2+need+4<=HIST_INNER_H) {
        out->top_base=(int8_t)eb.baseline;
        if (eb.height+2>10) out->top_h=(uint8_t)(eb.height+2);
    }
    const int room=HIST_INNER_H-out->top_h-4;
    out->res_h=(uint8_t)(need>room ? room : need);
    out->card_h=(uint8_t)(out->top_h+out->res_h+4);

    e->layout=*out;
    e->layout_inner_w=(int16_t)inner_w;
    e->layout_valid=true;
}

// Input and result keep their own endpoints. A short answer (or a
// narrower 2D result) must not make the tail of a long input unreachable.
static int histPan(CalcState *st, int end) {
    if (end > st->hist_end) st->hist_end = end;
    return st->hist_hscroll < end ? st->hist_hscroll : end;
}

static void drawHistInput(UI_Display *disp, CalcState *st, const char *expr,
                          bool focused, int x, int y, int w, bool pan_only, bool flip_only) {
    const int end = (int)strlen(expr) + 2 - w/6;
    const int pan = focused && end > 0 ? histPan(st, end) : 0;
    if (flip_only) return; // preserve the input limit even when not painting
    if (pan_only) {
        if (end <= 0) return;
        disp->fillBand(x,y,w,8,UI_COL_SURFACE);
    }
    disp->draw_char_ascii(x, y, pan ? '<' : '>', 8, UI_COL_MUTED, -1);
    disp->draw_text_clipped(x+12, y, w-12, 8, UI_COL_MUTED, -1, expr+pan);
}

static void drawHistPlainResult(UI_Display *disp, CalcState *st, const CalcHistEntry &entry,
                                bool focused, int card_x, int card_w, int y, bool pan_only) {
    const int inner_x = card_x + 6;
    const int inner_w = card_w - 11;
    const char *prefix = entry.displayError() ? "[!] " : (entry.visibleApprox() ? "~ " : "= ");
    const uint8_t fg = entry.displayError() ? UI_COL_MUTED : UI_COL_INK;
    // Keep the marker outside the 256-byte result buffer. A legal
    // 255-byte answer (or diagnostic) used to lose its final 2 (or 4)
    // bytes before measuring, making the missing digits unrecoverable.
    static_assert(sizeof(st->scratch) >= CALC_OUT_MAX, "history result");
    const char *body = entry.visibleResult(st->live_matrix);
    if (entry.displayError()) {
        body = localizeUiMsg(body);
    } else if (strchr(body, '[') || strchr(body, '(')) {
        calcFormatPlainDisplay(body, st->scratch, sizeof(st->scratch));
        body = st->scratch;
    }
    const int pfx = entry.displayError() ? 4 : 2;
    const int right = card_x + card_w - 5;
    if (UI_Display::hasNonAscii(body)) {
        const int pfx_w = pfx * 6;
        const int body_w = disp->measure_text_px(body, 12);
        const int total_w = pfx_w + body_w;
        if (pan_only) return;
        int x = (total_w <= inner_w) ? (right - total_w) : inner_x;
        disp->draw_text_raw(x, y, 12, fg, -1, prefix);
        disp->draw_text_clipped(x + pfx_w, y, right - (x + pfx_w), 12, fg, -1, body);
        return;
    }
    const int len = pfx + (int)strlen(body);
    const int cap = inner_w / 6;
    const int end = len > cap ? len - cap : 0;
    if (pan_only) {
        if (!end) return;
        // Erase both arrowheads too. The left one covers the second
        // column of the focus stripe: restore it before drawing the text.
        disp->fillBand(card_x+2,y,card_w-3,12,UI_COL_SURFACE);
        disp->draw_vline(card_x+2, y, y+11, UI_COL_INK);
    }
    const int scroll = focused ? histPan(st, end) : 0;
    int x = end ? inner_x : right - len*6;
    if (scroll < pfx) {
        disp->draw_text_raw(x, y, 12, fg, -1, prefix + scroll);
        x += 6*(pfx - scroll);
    } else body += scroll - pfx;
    disp->draw_text_clipped(x, y, right-x, 12, fg, -1, body);
    if (focused && scroll > 0) {
        disp->draw_char_ascii(card_x + 2, y + 3, '<', 8, UI_COL_MUTED, UI_COL_SURFACE);
    }
    if (focused && scroll < end) {
        disp->draw_char_ascii(card_x + card_w - 7, y + 3, '>', 8, UI_COL_MUTED, UI_COL_SURFACE);
    }
}

// Remove both old arrowheads and the old prefix. The left arrow is on the
// focus stripe; for 2D cards its final row stops one pixel above the border.
static void clearHistAnswer(UI_Display *disp, int x, int y, int w, int h, bool focused, int stripe_end) {
    disp->fillBand(x+2,y,w-3,h,focused ? UI_COL_SURFACE : UI_COL_WHITE);
    if (focused) disp->draw_vline(x+2,y,stripe_end,UI_COL_INK);
}

static void drawCalcHistory(UI_Display *disp, CalcState *st, bool pan_only=false, bool flip_only=false) {
    const bool partial=pan_only || flip_only;
    const int hist_y1 = calcHistBottomY(st);
    const int hist_inner_h = (hist_y1 > CALC_HIST_Y0 + 1) ? (hist_y1 - CALC_HIST_Y0 - 1) : 1;
    disp->setClip(0, CALC_HIST_Y0, LCD_PIX_W - 1, hist_y1);
    if (!partial) disp->fillBand(0,CALC_HIST_Y0,LCD_PIX_W,hist_y1-CALC_HIST_Y0+1,UI_COL_WHITE);
    st->hist_end = 0;
    if (st->hist_focus < 0) histEnsureVisible(st);

    if (st->hist_count == 0) {
        if constexpr (kCompact) {
            if (hist_inner_h >= 12) {
                disp->draw_text_centered(2, CALC_HIST_Y0 + (hist_inner_h - 8) / 2,
                                         LCD_PIX_W - 4, 8, UI_COL_MUTED, -1, "FlintOS CAS");
            }
        } else if (hist_inner_h >= 40) {
            int cy = (hist_inner_h >= 66) ? 22 : (CALC_HIST_Y0 + 2);
            int ch = (hist_inner_h >= 66) ? 62 : (hist_inner_h - 2);
            disp->draw_round_rect(8, cy, 240, ch, UI_COL_BORDER, UI_COL_SURFACE);
            disp->draw_text_centered(12, cy + 2, 232, 12, UI_COL_INK, -1, "FlintOS CAS");
            if (ch >= 46) {
                disp->draw_hline(24, 231, cy + 16, kLightDivCol);
                drawUiCentered(disp, 12, cy + 21, cy + 18, 232, UI_COL_MUTED, -1,
                               ui_tr("SH+F1: 2D Templates   /: Frac", "SH+F1: 2D模板   /: 分数"));
                disp->draw_text_centered(12, cy + 32, 232, 8, UI_COL_MUTED, -1,
                                         "diff / int / sum / limit / mat");
            }
            if (ch >= 58) {
                drawUiCentered(disp, 12, cy + 46, cy + 44, 232, UI_COL_TEXT, -1,
                               ui_tr("[F1] CAS  [F2] Func  [F6] Plot", "[F1] CAS  [F2] 函数  [F6] 绘图"));
            }
        }
    } else if (!st->pretty_mode) {
        bool has_sb = (st->hist_count > CALC_HIST_VISIBLE);
        int card_x = kCompact ? 2 : 3;
        int card_w = LCD_PIX_W - (has_sb ? (kCompact ? 7 : 11) : (kCompact ? 4 : 6));
        int max_vis = hist_inner_h / CALC_HIST_ITEM_STRIDE;
        if (max_vis < 1) max_vis = 1;
        if (max_vis > CALC_HIST_VISIBLE) max_vis = CALC_HIST_VISIBLE;
        int visible = (st->hist_count < max_vis) ? st->hist_count : max_vis;
        int start_idx = (st->hist_focus >= 0) ? st->hist_scroll : (st->hist_count - visible);
        if (start_idx < 0) start_idx = 0;
        int base_y = hist_y1 - visible * CALC_HIST_ITEM_STRIDE;
        if (base_y < 15) base_y = 15;

        for (int i = 0; i < visible; i++) {
            int idx = start_idx + i;
            if (idx < 0 || idx >= st->hist_count) continue;
            const CalcHistEntry *e = &st->hist[idx];
            bool focused = (idx == st->hist_focus);
            if (partial && (flip_only ? idx!=st->hist_count-1 : !focused)) continue;
            int card_y = base_y + i * CALC_HIST_ITEM_STRIDE;

            if (focused && !partial) {
                disp->draw_round_rect(card_x, card_y, card_w, CALC_HIST_ITEM_H,
                                      UI_COL_INK, UI_COL_SURFACE);
                disp->draw_rect(card_x + 1, card_y + 2, 2, CALC_HIST_ITEM_H - 4,
                                -1, UI_COL_INK);
            } else if (!partial && i + 1 < visible) {
                disp->draw_hline(card_x + 4, card_x + card_w - 5,
                                 card_y + CALC_HIST_ITEM_H, kLightDivCol);
            }

            /* Top sub-row: "> expr" left-aligned */
            int inner_x = card_x + 6;
            int inner_w = card_w - 11;
            drawHistInput(disp, st, e->expr, focused, inner_x, card_y+2, inner_w, pan_only, flip_only);
            if (flip_only) clearHistAnswer(disp,card_x,card_y+10,card_w,12,focused,card_y+21);
            drawHistPlainResult(disp, st, *e, focused, card_x, card_w, card_y + 10, pan_only);
        }

        if (has_sb && !partial && hist_inner_h >= 12) {
            disp->draw_scrollbar(LCD_PIX_W - (kCompact ? 4 : 5), CALC_HIST_Y0 + 2, hist_inner_h - 2,
                                 (uint32_t)st->hist_count,
                                 (uint32_t)visible,
                                 (uint32_t)start_idx);
        }
    } else {
        /* Inline Adaptive 2D Natural Display Mode */
        const int avail_h = hist_inner_h;
        bool has_sb = (st->hist_count > 1);
        int card_x = kCompact ? 2 : 3;
        int card_w = LCD_PIX_W - (has_sb ? (kCompact ? 7 : 11) : (kCompact ? 4 : 6));
        int inner_x = card_x + 6;
        int inner_w = card_w - 11;

        /* Pack visible cards (up to 3 fit in 77px) */
        int vis_idx[CALC_HIST_VISIBLE];
        CalcHistCardLayout vis_lay[CALC_HIST_VISIBLE];
        int vis_cnt = 0;
        int total_h = 0;

        if (st->hist_focus < 0 || st->hist_focus >= st->hist_count) {
            /* Editor focused: anchor newest entries at bottom */
            for (int idx = st->hist_count - 1; idx >= 0 && vis_cnt < CALC_HIST_VISIBLE; idx--) {
                CalcHistCardLayout lay;
                measureHistCard(st, &st->hist[idx], inner_w, &lay);
                int need = lay.card_h + ((vis_cnt > 0) ? 1 : 0);
                if (vis_cnt > 0 && total_h + need > avail_h) break;
                vis_idx[vis_cnt] = idx;
                vis_lay[vis_cnt] = lay;
                vis_cnt++;
                total_h += need;
            }
            /* Reverse so vis_idx[0..vis_cnt-1] is oldest -> newest */
            for (int i = 0; i < vis_cnt / 2; i++) {
                int ti = vis_idx[i];
                vis_idx[i] = vis_idx[vis_cnt - 1 - i];
                vis_idx[vis_cnt - 1 - i] = ti;
                CalcHistCardLayout tl = vis_lay[i];
                vis_lay[i] = vis_lay[vis_cnt - 1 - i];
                vis_lay[vis_cnt - 1 - i] = tl;
            }
        } else {
            /* Browsing history: guarantee hist_focus is visible */
            const int f = st->hist_focus;
            vis_idx[0] = f;
            measureHistCard(st, &st->hist[f], inner_w, &vis_lay[0]);
            vis_cnt = 1;
            total_h = vis_lay[0].card_h;

            /* Expand downward first, then upward */
            for (int idx = f + 1; idx < st->hist_count && vis_cnt < CALC_HIST_VISIBLE; idx++) {
                measureHistCard(st, &st->hist[idx], inner_w, &vis_lay[vis_cnt]);
                const int need = 1 + vis_lay[vis_cnt].card_h;
                if (total_h + need > avail_h) break;
                vis_idx[vis_cnt++] = idx;
                total_h += need;
            }
            for (int idx = f - 1; idx >= 0 && vis_cnt < CALC_HIST_VISIBLE; idx--) {
                CalcHistCardLayout play;
                measureHistCard(st, &st->hist[idx], inner_w, &play);
                if (total_h + 1 + play.card_h > avail_h) break;
                for (int i = vis_cnt; i > 0; i--) {
                    vis_idx[i] = vis_idx[i - 1];
                    vis_lay[i] = vis_lay[i - 1];
                }
                vis_idx[0] = idx;
                vis_lay[0] = play;
                vis_cnt++;
                total_h += 1 + play.card_h;
            }
        }

        if (vis_cnt > 0) {
            st->hist_scroll = vis_idx[0];
        }
        bool show_sb = (vis_cnt < st->hist_count);
        int cur_y = 15 + (avail_h - total_h);
        if (cur_y < 15) cur_y = 15;

        for (int i = 0; i < vis_cnt; i++) {
            int idx = vis_idx[i];
            const CalcHistEntry *e = &st->hist[idx];
            const CalcHistCardLayout &lay = vis_lay[i];
            bool focused = (idx == st->hist_focus);
            int card_y = cur_y;
            if (partial && (flip_only ? idx!=st->hist_count-1 : !focused)) {
                cur_y += lay.card_h + 1;
                continue;
            }
            const auto &rb=e->view==CalcHistoryText::View::Other ? st->live_layout : lay.primary;
            if (focused && !partial) {
                disp->draw_round_rect(card_x, card_y, card_w, lay.card_h,
                                      UI_COL_INK, UI_COL_SURFACE);
                disp->draw_rect(card_x + 1, card_y + 2, 2, lay.card_h - 4,
                                -1, UI_COL_INK);
            } else if (!partial && i + 1 < vis_cnt) {
                disp->draw_hline(card_x + 4, card_x + card_w - 5,
                                 card_y + lay.card_h, kLightDivCol);
            }

            /* Top sub-row: Input expression (compact 2D or 8px text) */
            int top_y = card_y + 2;
            if (lay.top_base>=0 && !partial) {
                int my = top_y + lay.top_base - 6;
                if (my < top_y) my = top_y;
                disp->draw_char_ascii(inner_x, my, '>', 8, UI_COL_MUTED, -1);
                calcPrettyRenderEx(disp, e->expr,
                                   inner_x + 8, top_y, inner_w - 8, lay.top_h,
                                   0, 0, PRETTY_ALIGN_LEFT, true, UI_COL_TEXT, NULL);
                disp->setClip(0, CALC_HIST_Y0, LCD_PIX_W - 1, hist_y1);
            } else if (lay.top_base<0) {
                drawHistInput(disp, st, e->expr, focused, inner_x, top_y, inner_w, pan_only, flip_only);
            }

            /* Bottom sub-row: Output result (2D right-aligned/pannable or 1D fallback) */
            int res_y = top_y + lay.top_h + 1;
            if (pan_only && rb.height && rb.width<=inner_w-12) {
                // Only a long plain input moved. No parse/paint for a fixed result.
                cur_y += lay.card_h + 1;
                continue;
            }
            if (flip_only || (pan_only && rb.height))
                clearHistAnswer(disp,card_x,res_y,card_w,lay.res_h,focused,card_y+lay.card_h-3);
            if (rb.height) {
                char pfx = e->visibleApprox() ? '~' : '=';
                int draw_top = (rb.height <= lay.res_h)
                                   ? (res_y + (lay.res_h - rb.height) / 2)
                                   : (res_y + 1);
                int pfx_y = draw_top + rb.baseline - 9;
                if (pfx_y < res_y) pfx_y = res_y;
                if (pfx_y + 12 > res_y + lay.res_h) pfx_y = res_y + lay.res_h - 12;

                if (rb.width <= inner_w - 12) {
                    int rx = card_x + card_w - 5 - rb.width;
                    disp->draw_char_ascii(rx - 10, pfx_y, pfx, 12, UI_COL_MUTED, -1);
                    calcPrettyRenderEx(disp, e->visibleResult(st->live_matrix),
                                       rx, res_y, rb.width, lay.res_h,
                                       0, 0, PRETTY_ALIGN_LEFT, rb.small, UI_COL_INK, NULL);
                    disp->setClip(0, CALC_HIST_Y0, LCD_PIX_W - 1, hist_y1);
                } else {
                    int vw = inner_w - 12;
                    int max_px = rb.width - vw + 4;
                    if (max_px < 0) max_px = 0;
                    int pan = 0;
                    if (focused) {
                        pan = histPan(st, (max_px + 9) / 10) * 10;
                        if (pan > max_px) pan = max_px;
                    }
                    disp->draw_char_ascii(inner_x, pfx_y, pfx, 12, UI_COL_MUTED, -1);
                    calcPrettyRenderEx(disp, e->visibleResult(st->live_matrix),
                                       inner_x + 10, res_y, vw, lay.res_h,
                                       pan, 0, PRETTY_ALIGN_LEFT, rb.small, UI_COL_INK, NULL);
                    disp->setClip(0, CALC_HIST_Y0, LCD_PIX_W - 1, hist_y1);
                    if (focused) {
                        if (pan > 0) {
                            disp->draw_char_ascii(card_x + 2, res_y + lay.res_h / 2 - 4, '<', 8, UI_COL_MUTED, UI_COL_SURFACE);
                        }
                        if (pan < max_px) {
                            disp->draw_char_ascii(card_x + card_w - 7, res_y + lay.res_h / 2 - 4, '>', 8, UI_COL_MUTED, UI_COL_SURFACE);
                        }
                    }
                }
                if (rb.height + 2 > lay.res_h) {
                    disp->draw_char_ascii(card_x + card_w - 7, res_y + lay.res_h - 8, 'v', 8, UI_COL_MUTED,
                                          focused ? UI_COL_SURFACE : UI_COL_WHITE);
                }
            } else {
                drawHistPlainResult(disp, st, *e, focused, card_x, card_w,
                                    res_y+(lay.res_h-13)/2, pan_only);
            }

            cur_y += lay.card_h + 1;
        }

        if (show_sb && !partial && hist_inner_h >= 12) {
            disp->draw_scrollbar(251, 16, hist_inner_h - 2,
                                 (uint32_t)st->hist_count,
                                 (uint32_t)(vis_cnt > 0 ? vis_cnt : 1),
                                 (uint32_t)st->hist_scroll);
        }
    }

    if (st->hist_hscroll > st->hist_end) st->hist_hscroll = st->hist_end;

    /* Floating busy strip or transient toast at bottom of history area */
    int toast_y = hist_y1 - 16;
    if (toast_y < CALC_HIST_Y0 + 2) toast_y = CALC_HIST_Y0 + 2;
    if (st->engine.isBusy()) {
        disp->draw_round_rect(25, toast_y - 1, 208, 16, -1, UI_COL_BORDER);
        disp->draw_round_rect(24, toast_y - 2, 208, 16, UI_COL_INK, UI_COL_WHITE);
        drawUiCentered(disp, 28, toast_y + 2, toast_y, 200, UI_COL_INK, -1,
                       ui_tr("Computing... [ON] Cancel", "计算中... 按 [ON] 取消"));
    } else if (st->toast_until_ms != 0U &&
               (int32_t)(flint::pal::os::ticks_ms() - st->toast_until_ms) < 0) {
        const bool zt = UI_Display::hasNonAscii(st->toast_msg);
        int tw = disp->measure_text_px(st->toast_msg, zt ? 12 : 8) + 14;
        if (tw < 92) tw = 92;
        if (tw > 236) tw = 236;
        int tx = (LCD_PIX_W - tw) / 2;
        disp->draw_round_rect(tx, toast_y, tw, 14, UI_COL_INK, UI_COL_INK);
        disp->draw_text_centered(tx + 4, toast_y + (zt ? 1 : 3), tw - 8, zt ? 12 : 8,
                                 UI_COL_WHITE, -1, st->toast_msg);
    }

    disp->resetClip();
}

static void drawPrettyBand(UI_Display *disp, CalcState *st, const CalcHistEntry &e, bool pan) {
    const int h = st->pretty_last_res_h;
    const int y = PRETTY_Y + PRETTY_H - h;
    if (pan) disp->fillBand(PRETTY_X,y,PRETTY_W,h,UI_COL_WHITE);
    if (st->pretty_view_mode != 2 && e.displayError()) {
        disp->draw_text_centered(PRETTY_X, y + (h > 12 ? (h - 12) / 2 : 0), PRETTY_W, 12,
                                 UI_COL_MUTED, -1, localizeUiMsg(e.visibleResult(st->live_matrix)));
        st->pretty_bounds = {PRETTY_W, 12, true};
        return;
    }
    calcPrettyRenderEx(disp, st->pretty_view_mode == 2 ? e.expr : e.visibleResult(st->live_matrix),
                       PRETTY_X, y, PRETTY_W, h, st->pretty_pan_x, st->pretty_pan_y,
                       PRETTY_ALIGN_CENTER, false, UI_COL_INK, &st->pretty_bounds);
    // A clipped last column can look like a complete 5x5 matrix. Show
    // the size and two small scroll thumbs without covering the formula.
    if (e.matrix!=MatrixPreview::Ready || !e.canFlip() || st->pretty_view_mode==2) return;
    const auto rail=[&](bool vertical,int size,int span,int pan_at) {
        if (size<=span) return;
        int thumb=span*span/(size+8);
        if (thumb<6) thumb=6;
        int off=pan_at*(span-thumb)/(size+8-span);
        if (off>span-thumb) off=span-thumb;
        if (vertical) {
            disp->draw_vline(PRETTY_X+PRETTY_W+1,y,y+h-1,UI_COL_BORDER);
            disp->draw_vline(PRETTY_X+PRETTY_W+1,y+off,y+off+thumb-1,UI_COL_INK);
        } else {
            disp->draw_hline(PRETTY_X,PRETTY_X+PRETTY_W-1,y+h+1,UI_COL_BORDER);
            disp->draw_hline(PRETTY_X+off,PRETTY_X+off+thumb-1,y+h+1,UI_COL_INK);
        }
    };
    rail(false,st->pretty_bounds.width,PRETTY_W,st->pretty_pan_x);
    rail(true,st->pretty_bounds.height,h,st->pretty_pan_y);
}

// Only these modal pickers share the immutable panel + cursor path.
static bool picker(const CalcState *st) {
    return st->popup==POPUP_CAS || st->popup==POPUP_FUNC || st->popup==POPUP_MENU ||
           st->popup==POPUP_CATALOG || st->popup==POPUP_MODES || st->popup==POPUP_TMPL;
}

static inline void calcPopupBox(int def_x, int def_y, int def_w, int def_h,
                                int &mx, int &my, int &mw, int &mh) {
    if constexpr (kCompact) {
        mx = 1;
        my = UI_CONTENT_Y + 1;
        mw = LCD_PIX_W - 2;
        mh = UI_CONTENT_H - 2;
    } else {
        mx = def_x;
        my = def_y;
        mw = def_w;
        mh = def_h;
    }
}

static int menuFirst(int index) {
    return index<MENU_ROWS ? 0 : index-MENU_ROWS+1;
}

static void drawCalcPopup(UI_Display *disp, CalcState *st, bool moving = false) {
    if (st->popup == POPUP_NONE) return;

    if (st->popup == POPUP_VIEWS) {
        static const char *const views_en[] = {
            "1  Calc", "2  SYMB", "3  Plot", "4  NUM", "5  Matrix", "6  List"
        };
        static const char *const views_zh[] = {
            "1  计算", "2  函数", "3  绘图", "4  数表", "5  矩阵", "6  列表"
        };
        const char *const *views = ui_is_zh() ? views_zh : views_en;
        int mx, my, mw, mh;
        calcPopupBox(9, 17, 238, 92, mx, my, mw, mh);
        if (!moving) {
            disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
            disp->draw_rect(mx + 1, my + 1, mw - 2, kCompact ? 10 : 13, -1, UI_COL_INK);
            drawUiRaw(disp, mx + (kCompact ? 4 : 7), kCompact ? (my + 2) : (my + 4), my + 1, UI_COL_WHITE, -1, ui_tr("VIEWS", "切换视图"));
            if constexpr (!kCompact) {
                drawUiRight(disp, mx + mw - 7, my + 4, my + 1, UI_COL_PILL_BG, -1, "1-6 / ENTER");
            }
        }
        const int cw = kCompact ? ((mw - 8) / 2) : 111;
        const int ch = kCompact ? 10 : 21;
        for (int i=0; i<6; ++i) {
            if (moving && i != st->old_focus && i != st->popup_sel) continue;
            const int x = kCompact ? (mx + 3 + (i % 2) * (cw + 2)) : (15 + i%2*115);
            const int y = kCompact ? (my + 12 + (i / 2) * 10) : (35 + i/2*24);
            const bool sel = i == st->popup_sel;
            disp->draw_round_rect(x, y, cw, ch, sel ? UI_COL_INK : UI_COL_BORDER,
                                  sel ? UI_COL_FOCUS_BG : UI_COL_ALT_ROW);
            disp->draw_text_clipped(x + (kCompact ? 3 : 8), y + (kCompact ? 1 : 4),
                                    cw - (kCompact ? 6 : 10), kCompact ? 8 : 12,
                                    sel ? UI_COL_WHITE : UI_COL_TEXT, -1, views[i]);
        }
    } else if (st->popup == POPUP_CONFIRM) {
        int mx, my, mw, mh;
        calcPopupBox(12, 37, 232, 50, mx, my, mw, mh);
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_text_centered(mx + 3, kCompact ? (my + 9) : 46, mw - 6, kCompact ? 8 : 12, UI_COL_INK, -1,
                                 st->popup_sel == 8
                                     ? ui_tr("Clear all history?", "清空全部历史记录?")
                                     : ui_tr("Erase all vars incl. M1-L9?", "清除全部变量(含M1-L9)?"));
        if constexpr (kCompact) {
            disp->draw_text_centered(mx + 3, my + 24, mw - 6, 8, UI_COL_MUTED, -1,
                                     ui_tr("OK/F5: Yes  F6: No", "确定/F5:是 F6:否"));
        } else {
            drawUiCentered(disp, mx + 3, 66, 65, mw - 6, UI_COL_MUTED, -1,
                           ui_tr("ENTER / F5: OK     F6: Cancel", "ENTER / F5: 确定   F6: 取消"));
        }
    } else if (st->popup == POPUP_CAS || st->popup == POPUP_FUNC) {
        const CalcTemplateItem *items =
            (st->popup == POPUP_CAS) ? kCasTemplates : kFuncTemplates;
        const int count =
            (st->popup == POPUP_CAS) ? CAS_TEMPLATE_COUNT : FUNC_TEMPLATE_COUNT;
        const char *title = (st->popup == POPUP_CAS)
                                ? ui_tr("CAS Templates", "CAS 常用模板")
                                : ui_tr("Math Functions", "常用数学函数");

        int mx, my, mw, mh;
        calcPopupBox(10, 17, 236, 92, mx, my, mw, mh);
        const int vis_rows = kCompact ? 3 : 5;
        const int sel_row = st->popup_sel / 2;
        const int scroll_row = (sel_row >= vis_rows) ? (sel_row - vis_rows + 1) : 0;
        const int old_row = st->old_focus / 2;
        const int old_scroll_row = (old_row >= vis_rows) ? (old_row - vis_rows + 1) : 0;
        const bool scrolled = kCompact && moving && (scroll_row != old_scroll_row);

        if (scrolled) {
            disp->draw_rect(mx + 2, my + 11, mw - 4, mh - 12, -1, UI_COL_WHITE);
        } else if (!moving) {
            if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
            disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
            disp->draw_rect(mx + 1, my + 1, mw - 2, kCompact ? 10 : 13, -1, UI_COL_INK);

            drawUiRaw(disp, mx + (kCompact ? 4 : 6), kCompact ? (my + 2) : (my + 4), my + 1, UI_COL_WHITE, -1, title);
            if constexpr (!kCompact) {
                drawUiRight(disp, mx + mw - 6, my + 4, my + 1, UI_COL_PILL_BG, -1, "1-0 / ENTER");
            }
        }

        const int cw = kCompact ? ((mw - 8) / 2) : 112;
        const int ch = kCompact ? 10 : 13;
        for (int i = 0; i < count; i++) {
            int row = i / 2;
            if (kCompact && (row < scroll_row || row >= scroll_row + vis_rows)) continue;
            int col = i % 2;
            int cx = kCompact ? (mx + 3 + col * (cw + 2)) : (mx + 4 + col * 116);
            int cy = kCompact ? (my + 12 + (row - scroll_row) * 10) : (my + 17 + row * 14);
            bool sel = (i == st->popup_sel);
            if (moving && !scrolled) {
                if (!sel && i!=st->old_focus) continue;
                disp->draw_rect(cx,cy,cw,ch,-1,UI_COL_WHITE);
            }
            if (sel) {
                disp->draw_round_rect(cx, cy, cw, ch, UI_COL_INK, UI_COL_FOCUS_BG);
            } else if ((row & 1) != 0) {
                disp->draw_round_rect(cx, cy, cw, ch, -1, UI_COL_ALT_ROW);
            }

            char digit = (i < 9) ? (char)('1' + i) : '0';
            st->scratch[0]=digit; st->scratch[1]=' ';
            copyStrSafe(st->scratch+2,sizeof(st->scratch)-2,items[i].label);
            disp->draw_text_clipped(cx + (kCompact ? 2 : 3), cy + (kCompact ? 1 : 3),
                                    cw - (kCompact ? 4 : 6), 8,
                                    sel ? UI_COL_WHITE : UI_COL_TEXT, -1, st->scratch);
        }
    } else if (st->popup == POPUP_MENU) {
        int mx, my, mw, mh;
        calcPopupBox(28, 15, 200, 96, mx, my, mw, mh);
        const int vis = MENU_ROWS;

        const int scroll=menuFirst(st->popup_sel);
        const bool scrolled=moving && scroll!=menuFirst(st->old_focus);
        if (scrolled) {
            disp->draw_rect(mx+4,my+16,mw-7,13*vis,-1,UI_COL_WHITE);
        } else if (!moving) {
            // The last shadow line otherwise overwrites Close (y=112)
            // whenever the history repaints without the softkey bar.
            disp->setClip(0,UI_CONTENT_Y,LCD_PIX_W-1,UI_SOFTKEY_Y-1);
            if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
            disp->resetClip();
            disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
            disp->draw_rect(mx + 1, my + 1, mw - 2, 13, -1, UI_COL_INK);

            drawUiRaw(disp, mx + 6, my + 4, my + 1, UI_COL_WHITE, -1, ui_tr("Menu", "主菜单"));
            drawUiRight(disp, mx + mw - 6, my + 4, my + 1, UI_COL_PILL_BG, -1, ui_tr("1-0 / OK", "1-0 / 确定"));
        }

        const bool zh_menu = ui_is_zh();
        for (int r = 0; r < vis; r++) {
            int i = scroll + r;
            if (i >= MENU_ITEM_COUNT) break;
            int ry = my + 16 + r * 13;
            bool sel = (i == st->popup_sel);
            if (moving && !scrolled) {
                if (!sel && i!=st->old_focus) continue;
                disp->draw_rect(mx+4,ry,mw-12,13,-1,UI_COL_WHITE);
            }
            if (sel) {
                disp->draw_round_rect(mx + 4, ry, mw - 12, 13, UI_COL_INK, UI_COL_FOCUS_BG);
            } else if ((r & 1) != 0) {
                disp->draw_rect(mx + 4, ry, mw - 12, 13, -1, UI_COL_ALT_ROW);
            }
            static_assert(MENU_ITEM_COUNT<=10,"single-digit menu shortcuts");
            st->scratch[0]=(i<9) ? char('1'+i) : '0'; st->scratch[1]='.'; st->scratch[2]=' ';
            formatMenuItem(i, zh_menu, st->scratch + 3, sizeof(st->scratch) - 3);
            disp->draw_text_clipped(mx + 8, ry, mw - 20, kCompact ? 8 : 12,
                                    sel ? UI_COL_WHITE : UI_COL_TEXT, -1, st->scratch);
        }
        if (!moving || scrolled) disp->draw_scrollbar(mx+mw-6,my+16,vis*13,MENU_ITEM_COUNT,vis,(uint32_t)scroll);
    } else if (st->popup == POPUP_CATALOG) {
        const bool zh = ui_is_zh();
        int mx, my, mw, mh;
        calcPopupBox(6, 14, 244, 97, mx, my, mw, mh);
        const int vis = CATALOG_ROWS;

        const bool scrolled=moving && st->cat_scroll!=st->old_scroll;
        if (scrolled) {
            // Include the old scrollbar thumb and restore alternating rows.
            disp->draw_rect(mx+4,my+15,mw-7,13*vis,-1,UI_COL_WHITE);
        } else if (!moving) {
            disp->setClip(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_SOFTKEY_Y - 1);
            disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
            disp->resetClip();
            disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
            disp->draw_rect(mx + 1, my + 1, mw - 2, 13, -1, UI_COL_INK);

            snprintf(st->scratch, sizeof(st->scratch), "CAS [%s] %s_",
                     calcCatalogCatName(st->cat_id, zh), st->cat_query);
            drawUiClipped(disp, mx + 5, my + 4, my + 1, mw - 38, UI_COL_WHITE, -1, st->scratch);
            char ccnt[12];
            snprintf(ccnt, sizeof(ccnt), "%d", st->cat_match_count);
            int cw = disp->measure_text_px(ccnt, 8);
            disp->draw_text_raw(mx + mw - 5 - cw, my + 4, 8, UI_COL_PILL_BG, -1, ccnt);
        }

        if (st->cat_match_count <= 0) {
            drawUiCentered(disp, mx + 6, my + 38, my + 36, mw - 12, UI_COL_MUTED, -1,
                           ui_tr("No matching commands", "无匹配命令"));
        } else {
            for (int r = 0; r < vis; r++) {
                int idx = st->cat_scroll + r;
                if (idx >= st->cat_match_count) break;
                const CalcCatalogEntry *e = calcCatalogGet((int)st->cat_matches[idx]);
                if (e == NULL) continue;
                int ry = my + 15 + r * 13;
                bool sel = (idx == st->popup_sel);
                if (moving && !scrolled) {
                    if (!sel && idx!=st->old_focus) continue;
                    disp->draw_rect(mx+4,ry,mw-12,12,-1,UI_COL_WHITE);
                }
                if (sel) {
                    disp->draw_round_rect(mx + 4, ry, mw - 12, 12, UI_COL_INK, UI_COL_FOCUS_BG);
                } else if ((r & 1) != 0) {
                    disp->draw_rect(mx + 4, ry, mw - 12, 12, -1, UI_COL_ALT_ROW);
                }
                disp->draw_text_clipped(mx + 8, ry + 2, kCompact ? (mw - 18) : 110, 8,
                                        sel ? UI_COL_WHITE : UI_COL_INK, -1, e->tmpl);
                if constexpr (!kCompact) {
                    const char *eh = (zh && e->hint_zh) ? e->hint_zh : e->hint;
                    drawUiClipped(disp, mx + 120, ry + 2, ry, mw - 130,
                                  sel ? UI_COL_PILL_BG : UI_COL_MUTED, -1, eh);
                }
            }
            if ((!moving || scrolled) && st->cat_match_count > vis) {
                disp->draw_scrollbar(mx + mw - 6, my + 15, vis * 13,
                                     (uint32_t)st->cat_match_count, (uint32_t)vis, (uint32_t)st->cat_scroll);
            }
            if constexpr (!kCompact) {
                const CalcCatalogEntry *cur = calcCatalogGet((int)st->cat_matches[st->popup_sel]);
                const int fy = my + mh - 14;
                if (moving) {
                    if (!scrolled) { disp->endFrame(); disp->beginFrame(); }
                    disp->draw_rect(mx + 5, fy, mw - 10, 12, -1, UI_COL_WHITE);
                } else {
                    disp->draw_hline(mx + 4, mx + mw - 5, my + mh - 16, UI_COL_BORDER);
                }
                if (cur != NULL) {
                    const char *ch = (zh && cur->hint_zh) ? cur->hint_zh : cur->hint;
                    drawUiClipped(disp, mx + 6, fy + 2, fy, mw - 12, UI_COL_MUTED, -1, ch);
                }
            }
        }
    } else if (st->popup == POPUP_EE) {
        int mx, my, mw, mh;
        calcPopupBox(4, 14, 248, 97, mx, my, mw, mh);
        const int vis = EE_VIS_ROWS;
        const bool zh = ui_is_zh();

        disp->setClip(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_SOFTKEY_Y - 1);
        disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->resetClip();
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, 13, -1, UI_COL_INK);

        snprintf(st->scratch, sizeof(st->scratch), "EE [%s] %s_",
                 calcEeCatName(st->ee.cat_id, zh), st->ee.query);
        disp->draw_text_clipped(mx + 5, my + 1, mw - 36, 12, UI_COL_WHITE, -1, st->scratch);
        char ccnt[12];
        snprintf(ccnt, sizeof(ccnt), "%d", st->ee.match_count);
        int cw = disp->measure_text_px(ccnt, 8);
        disp->draw_text_raw(mx + mw - 5 - cw, my + 4, 8, UI_COL_PILL_BG, -1, ccnt);

        if (st->ee.match_count <= 0) {
            disp->draw_text_centered(mx + 6, my + 34, mw - 12, zh ? 12 : 8, UI_COL_MUTED, -1,
                                     calcEeUiStr(EE_STR_NO_MATCH, zh));
        } else {
            for (int r = 0; r < vis; r++) {
                int idx = st->ee.scroll + r;
                if (idx >= st->ee.match_count) break;
                const EeFormulaEntry *e = calcEeGet((int)st->ee.matches[idx]);
                if (e == NULL) continue;
                int ry = my + 15 + r * 12;
                bool sel = (idx == st->popup_sel);
                if (sel) {
                    disp->draw_round_rect(mx + 3, ry, mw - 11, 12, UI_COL_INK, UI_COL_FOCUS_BG);
                } else if ((r & 1) != 0) {
                    disp->draw_rect(mx + 3, ry, mw - 11, 12, -1, UI_COL_ALT_ROW);
                }
                const char *title = (zh && e->name_zh != NULL) ? e->name_zh : e->name_en;
                const char *badge = (e->kind == EE_KIND_CONST) ? "[C]"
                                    : (e->kind == EE_KIND_TMPL) ? "[CAS]"
                                    : (e->plot_f1 != NULL) ? "[EQ+P]" : "[EQ]";
                int bw = disp->measure_text_px(badge, 8);
                disp->draw_text_clipped(mx + 6, ry, mw - 20 - bw, 12,
                                        sel ? UI_COL_WHITE : UI_COL_TEXT, -1, title);
                disp->draw_text_raw(mx + mw - 10 - bw, ry + 2, 8,
                                    sel ? UI_COL_PILL_BG : UI_COL_MUTED, -1, badge);
            }
            if (st->ee.match_count > vis) {
                disp->draw_scrollbar(mx + mw - 6, my + 15, vis * 12,
                                     (uint32_t)st->ee.match_count, (uint32_t)vis,
                                     (uint32_t)st->ee.scroll);
            }

            /* Live 2D natural math preview of currently selected formula */
            if constexpr (!kCompact) {
                int py = my + 65;
                disp->draw_hline(mx + 3, mx + mw - 4, py - 1, UI_COL_BORDER);
                disp->draw_rect(mx + 3, py, mw - 6, mh - 67, -1, UI_COL_SURFACE);
                const EeFormulaEntry *cur = calcEeGet((int)st->ee.matches[st->popup_sel]);
                if (cur != NULL && cur->pretty != NULL) {
                    calcPrettyRenderEx(disp, cur->pretty, mx + 5, py + 1, mw - 10, mh - 69,
                                       0, 0, PRETTY_ALIGN_CENTER, true, UI_COL_INK, NULL);
                }
            }
        }
    } else if (st->popup == POPUP_EE_SOLVE) {
        const EeFormulaEntry *e = calcEeGet(st->ee.active_idx);
        const bool zh = (config_get_language() == LANG_CHINESE);
        int mx, my, mw, mh;
        calcPopupBox(4, 14, 248, 97, mx, my, mw, mh);

        disp->setClip(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_SOFTKEY_Y - 1);
        if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->resetClip();
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, kCompact ? 10 : 13, -1, UI_COL_INK);

        if (e != NULL) {
            const char *title = (zh && e->name_zh != NULL) ? e->name_zh : e->name_en;
            const char *mode_hint = (e->kind == EE_KIND_EQ)
                                        ? calcEeUiStr(EE_STR_ONE_BLANK, zh)
                                        : "CAS";
            if constexpr (kCompact) {
                disp->draw_text_clipped(mx + 4, my + 2, mw - 8, 8, UI_COL_WHITE, -1, title);
            } else {
                int hw = disp->measure_text_px(mode_hint, zh ? 12 : 8);
                disp->draw_text_clipped(mx + 5, my + 1, mw - 14 - hw, 12, UI_COL_WHITE, -1, title);
                disp->draw_text_raw(mx + mw - 5 - hw, zh ? (my + 1) : (my + 4), zh ? 12 : 8,
                                    UI_COL_PILL_BG, -1, mode_hint);
                /* Compact 1-line equation reference */
                disp->draw_text_clipped(mx + 6, my + 16, mw - 12, 8, UI_COL_MUTED, -1, e->pretty);
            }

            /* Parameter rows with scrollbar */
            const int vis_rows = kCompact ? 1 : 3;
            int n = e->param_count;
            if (st->ee.field_scroll > 0 && st->ee.field_sel < st->ee.field_scroll) {
                st->ee.field_scroll = st->ee.field_sel;
            }
            if (st->ee.field_sel >= st->ee.field_scroll + vis_rows) {
                st->ee.field_scroll = (uint8_t)(st->ee.field_sel - vis_rows + 1);
            }
            for (int r = 0; r < vis_rows; r++) {
                int i = (int)st->ee.field_scroll + r;
                if (i >= n) break;
                int ry = kCompact ? (my + 13) : (my + 27 + r * 16);
                bool sel = (i == (int)st->ee.field_sel);
                int box_x = kCompact ? (mx + 26) : (mx + 40);
                int box_w = kCompact ? (mw - 50) : (mw - 88);
                int box_h = kCompact ? 13 : 14;

                disp->draw_text_clipped(mx + (kCompact ? 3 : 6), ry + 3, kCompact ? 21 : 32, 8,
                                        sel ? UI_COL_INK : UI_COL_TEXT, -1, e->params[i].sym);
                disp->draw_round_rect(box_x, ry, box_w, box_h,
                                      sel ? UI_COL_INK : UI_COL_BORDER,
                                      sel ? UI_COL_SURFACE : UI_COL_WHITE);
                snprintf(st->scratch, sizeof(st->scratch), "%s%s",
                         st->ee.fields[i], sel ? "_" : "");
                disp->draw_text_clipped(box_x + 3, ry + 3, box_w - 6, 8, UI_COL_INK, -1, st->scratch);

                if (e->params[i].unit != NULL && e->params[i].unit[0] != '\0') {
                    disp->draw_text_clipped(box_x + box_w + 3, ry + 3, kCompact ? 18 : 36, 8,
                                            UI_COL_MUTED, -1, e->params[i].unit);
                }
            }
            if (n > vis_rows) {
                disp->draw_scrollbar(mx + mw - 5, kCompact ? (my + 13) : (my + 27),
                                     vis_rows * (kCompact ? 13 : 16),
                                     (uint32_t)n, (uint32_t)vis_rows, (uint32_t)st->ee.field_scroll);
            }

            /* Bottom result banner */
            const char *res_text = st->ee.solve_pending
                                       ? calcEeUiStr(EE_STR_SOLVING, zh)
                                       : (st->ee.result_banner[0] != '\0')
                                             ? st->ee.result_banner
                                             : ((e->kind == EE_KIND_EQ)
                                                    ? ui_tr("10k/4.7u/100n/j ok  ENTER:Solve", "支持10k/4.7u/j  ENTER:求解")
                                                    : ui_tr("Edit slots & press ENTER/Solve", "填参数后按 ENTER 求解"));
            disp->draw_round_rect(mx + (kCompact ? 2 : 4), my + mh - (kCompact ? 12 : 18),
                                  mw - (kCompact ? 4 : 8), kCompact ? 11 : 15, -1, UI_COL_INK);
            if constexpr (kCompact) {
                disp->draw_text_centered(mx + 3, my + mh - 10, mw - 6, 8,
                                         UI_COL_WHITE, -1, res_text);
            } else {
                drawUiCentered(disp, mx + 6, my + mh - 15, my + mh - 17, mw - 12,
                               UI_COL_WHITE, -1, res_text);
            }
        }
    } else if (st->popup == POPUP_SYSPLOT_TF && st->sys_plot != NULL) {
        const SysPlotSession *sp = st->sys_plot;
        const bool zh = ui_is_zh();
        int mx, my, mw, mh;
        calcPopupBox(4, 14, 248, 97, mx, my, mw, mh);

        disp->setClip(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_SOFTKEY_Y - 1);
        if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->resetClip();
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, kCompact ? 10 : 13, -1, UI_COL_INK);
        drawUiRaw(disp, mx + (kCompact ? 4 : 5), kCompact ? (my + 2) : (my + 4), my + 1, UI_COL_WHITE, -1,
                  ui_tr("G(s) Transfer Function", "G(s) 传递函数"));
        if constexpr (!kCompact) {
            drawUiRight(disp, mx + mw - 5, my + 4, my + 1, UI_COL_PILL_BG, -1,
                        sp->editing_tf ? ui_tr("DN:Presets", "下键:预设") : ui_tr("UP:Edit G(s)", "上键:编辑"));
        }

        /* Editable G(s) input box */
        int by = my + (kCompact ? 12 : 17);
        disp->draw_text_raw(mx + (kCompact ? 3 : 5), by + (kCompact ? 2 : 3), 8, UI_COL_INK, -1, "G=");
        disp->draw_round_rect(mx + (kCompact ? 17 : 20), by, mw - (kCompact ? 20 : 25), kCompact ? 12 : 14,
                              sp->editing_tf ? UI_COL_INK : UI_COL_BORDER,
                              sp->editing_tf ? UI_COL_SURFACE : UI_COL_WHITE);
        snprintf(st->scratch, sizeof(st->scratch), "%s%s", sp->edit_buf, sp->editing_tf ? "_" : "");
        disp->draw_text_clipped(mx + (kCompact ? 20 : 24), by + (kCompact ? 2 : 3), mw - (kCompact ? 26 : 33), 8, UI_COL_INK, -1, st->scratch);

        /* Preset list */
        disp->draw_hline(mx + 4, mx + mw - 5, my + (kCompact ? 26 : 34), UI_COL_BORDER);
        const int n_pr = calcSysPresetCount();
        const int vis = kCompact ? 1 : 4;
        int sc = 0;
        if (sp->preset_sel >= vis) sc = sp->preset_sel - vis + 1;
        if (sc > n_pr - vis && n_pr > vis) sc = n_pr - vis;
        for (int r = 0; r < vis; r++) {
            int idx = sc + r;
            if (idx >= n_pr) break;
            const SysTfPreset *pr = calcSysPresetGet(idx);
            if (pr == NULL) continue;
            int ry = kCompact ? (my + 28) : (my + 36 + r * 14);
            bool sel = (!sp->editing_tf && idx == sp->preset_sel);
            if (sel) {
                disp->draw_round_rect(mx + 4, ry, mw - 12, kCompact ? 12 : 13, UI_COL_INK, UI_COL_FOCUS_BG);
            } else if ((r & 1) != 0) {
                disp->draw_rect(mx + 4, ry, mw - 12, kCompact ? 12 : 13, -1, UI_COL_ALT_ROW);
            }
            const char *lbl = (zh && pr->label_zh) ? pr->label_zh : pr->label_en;
            if constexpr (kCompact) {
                disp->draw_text_clipped(mx + 6, ry + 2, mw - 16, 8,
                                        sel ? UI_COL_WHITE : UI_COL_TEXT, -1, pr->expr);
            } else {
                disp->draw_text_clipped(mx + 7, ry, 108, 12,
                                        sel ? UI_COL_WHITE : UI_COL_TEXT, -1, lbl);
                disp->draw_text_clipped(mx + 118, ry + 2, mw - 128, 8,
                                        sel ? UI_COL_PILL_BG : UI_COL_MUTED, -1, pr->expr);
            }
        }
        if (n_pr > vis) {
            disp->draw_scrollbar(mx + mw - 6, my + (kCompact ? 28 : 36), vis * (kCompact ? 12 : 14),
                                 (uint32_t)n_pr, (uint32_t)vis, (uint32_t)sc);
        }
    } else if (st->popup == POPUP_SYSPLOT_INFO && st->sys_plot != NULL) {
        const SysPlotSession *sp = st->sys_plot;
        const bool zh = ui_is_zh();
        int mx, my, mw, mh;
        calcPopupBox(6, 15, 244, 95, mx, my, mw, mh);

        disp->setClip(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_SOFTKEY_Y - 1);
        if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->resetClip();
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, kCompact ? 10 : 13, -1, UI_COL_INK);
        drawUiRaw(disp, mx + (kCompact ? 4 : 6), kCompact ? (my + 2) : (my + 4), my + 1, UI_COL_WHITE, -1,
                  ui_tr("System Margins & Poles/Zeros", "系统裕度与零极点"));

        disp->setClip(mx + 1, my + (kCompact ? 11 : 15), mx + mw - 2, my + mh - 2);
        int y = my + (kCompact ? 12 : (zh ? 16 : 18));
        const int step = kCompact ? 8 : 12;
        snprintf(st->scratch, sizeof(st->scratch), "G(s)=%s", sp->expr);
        disp->draw_text_clipped(mx + (kCompact ? 3 : 6), y + ((zh && !kCompact) ? 2 : 0), mw - 12, 8, UI_COL_INK, -1, st->scratch);
        y += step;

        if (sp->info_has_pm) {
            snprintf(st->scratch, sizeof(st->scratch),
                     zh ? "PM: %.2f deg  w_gc=%.3g rad/s" : "PM: %.2f deg  at w_gc=%.3g rad/s",
                     sp->info_pm_deg, sp->info_w_gc);
        } else {
            snprintf(st->scratch, sizeof(st->scratch), "%s",
                     zh ? "PM: 无穷 (无 0dB 穿越)" : "PM: inf (no 0 dB crossover)");
        }
        drawUiClipped(disp, mx + 6, y, y, mw - 12, UI_COL_TEXT, -1, st->scratch);
        y += 12;

        if (sp->info_has_gm) {
            snprintf(st->scratch, sizeof(st->scratch),
                     zh ? "GM: %+.2f dB  w_pc=%.3g rad/s" : "GM: %+.2f dB  at w_pc=%.3g rad/s",
                     sp->info_gm_db, sp->info_w_pc);
        } else {
            snprintf(st->scratch, sizeof(st->scratch), "%s",
                     zh ? "GM: 无穷 (无 -180deg 穿越)" : "GM: inf (no -180 deg crossover)");
        }
        drawUiClipped(disp, mx + 6, y, y, mw - 12, UI_COL_TEXT, -1, st->scratch);
        y += 12;

        int pos = snprintf(st->scratch, sizeof(st->scratch),
                           zh ? "极点(%d): " : "Poles(%d): ", sp->info_n_poles);
        for (int i = 0; i < sp->info_n_poles && pos < (int)sizeof(st->scratch) - 18; i++) {
            if (i > 0) pos += snprintf(st->scratch + pos, sizeof(st->scratch) - (size_t)pos, ", ");
            if (fabs(sp->info_poles[i].im) > 1e-3) {
                pos += snprintf(st->scratch + pos, sizeof(st->scratch) - (size_t)pos, "%.2f%+.2fj",
                                sp->info_poles[i].re, sp->info_poles[i].im);
            } else {
                pos += snprintf(st->scratch + pos, sizeof(st->scratch) - (size_t)pos, "%.2f",
                                sp->info_poles[i].re);
            }
        }
        if (sp->info_n_poles == 0) snprintf(st->scratch, sizeof(st->scratch), "%s", zh ? "极点(0): 无" : "Poles(0): none");
        drawUiClipped(disp, mx + 6, y, y, mw - 12, UI_COL_TEXT, -1, st->scratch);
        y += 12;

        pos = snprintf(st->scratch, sizeof(st->scratch),
                       zh ? "零点(%d): " : "Zeros(%d): ", sp->info_n_zeros);
        for (int i = 0; i < sp->info_n_zeros && pos < (int)sizeof(st->scratch) - 18; i++) {
            if (i > 0) pos += snprintf(st->scratch + pos, sizeof(st->scratch) - (size_t)pos, ", ");
            if (fabs(sp->info_zeros[i].im) > 1e-3) {
                pos += snprintf(st->scratch + pos, sizeof(st->scratch) - (size_t)pos, "%.2f%+.2fj",
                                sp->info_zeros[i].re, sp->info_zeros[i].im);
            } else {
                pos += snprintf(st->scratch + pos, sizeof(st->scratch) - (size_t)pos, "%.2f",
                                sp->info_zeros[i].re);
            }
        }
        if (sp->info_n_zeros == 0) snprintf(st->scratch, sizeof(st->scratch), "%s", zh ? "零点(0): 无" : "Zeros(0): none");
        drawUiClipped(disp, mx + 6, y, y, mw - 12, UI_COL_MUTED, -1, st->scratch);
        y += 12;

        if (sp->kind == SYSPLOT_RLOCUS && sp->rlocus.has_kcrit) {
            snprintf(st->scratch, sizeof(st->scratch),
                     zh ? "临界稳定: K_cr=%.3g  w=%.3g" : "RLocus Crit: K_cr=%.3g  w=%.3g",
                     sp->rlocus.k_crit, sp->rlocus.w_crit);
        } else {
            snprintf(st->scratch, sizeof(st->scratch),
                     zh ? "阶次: 分子=%d 分母=%d  F1-F3:视图" : "Order: num=%d den=%d  F1-F3:View",
                     sp->tf.num.deg, sp->tf.den.deg);
        }
        drawUiClipped(disp, mx + 6, y, y, mw - 12, UI_COL_INK, -1, st->scratch);
        disp->resetClip();
    } else if (st->popup == POPUP_VARS) {
        int mx, my, mw, mh;
        calcPopupBox(10, 17, 236, 92, mx, my, mw, mh);
        const int vis = VARS_VIS_ROWS;

        if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, kCompact ? 10 : 13, -1, UI_COL_INK);
        drawUiRaw(disp, mx + (kCompact ? 4 : 6), kCompact ? (my + 2) : (my + 4), my + 1, UI_COL_WHITE, -1,
                  st->engine.varsReadFailed()
                      ? ui_tr("VARS: session only", "变量: 仅本次有效")
                      : ui_tr("Variables (VARS)", "用户变量 (VARS)"));
        if constexpr (!kCompact) {
            drawUiRight(disp, mx + mw - 6, my + 4, my + 1, UI_COL_PILL_BG, -1,
                        ui_tr("OK:Ins DEL:Rm", "确定:插 BS:删"));
        }

        if (st->vars_pending || st->purge_pending) {
            drawUiCentered(disp, mx + 6, my + (kCompact ? 20 : 40), my + (kCompact ? 18 : 38), mw - 12, UI_COL_MUTED, -1,
                           ui_tr("Loading...", "读取中..."));
        } else if (st->vars_list.count <= 0) {
            drawUiCentered(disp, mx + 6, my + (kCompact ? 18 : 38), my + (kCompact ? 16 : 34), mw - 12, UI_COL_MUTED, -1,
                           ui_tr("No user variables", "暂无用户变量"));
            if constexpr (!kCompact) {
                drawUiCentered(disp, mx + 6, my + 52, my + 50, mw - 12, UI_COL_MUTED, -1,
                               ui_tr("Use a:=5 or f(x):=x^2", "可用 a:=5 或 f(x):=x^2 定义"));
            }
        } else {
            for (int r = 0; r < vis; r++) {
                int idx = st->vars_scroll + r;
                if (idx >= st->vars_list.count) break;
                int ry = my + (kCompact ? 13 : 17) + r * (kCompact ? 13 : 14);
                bool sel = (idx == st->popup_sel);
                if (sel) {
                    disp->draw_round_rect(mx + 4, ry, mw - 12, 13, UI_COL_INK, UI_COL_FOCUS_BG);
                } else if ((r & 1) != 0) {
                    disp->draw_rect(mx + 4, ry, mw - 12, 13, -1, UI_COL_ALT_ROW);
                }
                char plain_prev[sizeof(st->vars_list.items[idx].preview)];
                calcFormatPlainDisplay(st->vars_list.items[idx].preview, plain_prev, sizeof(plain_prev));
                snprintf(st->scratch, sizeof(st->scratch), "%s = %s",
                         st->vars_list.items[idx].name, localizeUiMsg(plain_prev));
                drawUiClipped(disp, mx + 8, ry + 3, ry, mw - 20,
                              sel ? UI_COL_WHITE : UI_COL_TEXT, -1, st->scratch);
            }
            if (st->vars_list.count > vis) {
                disp->draw_scrollbar(mx + mw - 6, my + (kCompact ? 13 : 17), vis * (kCompact ? 13 : 14),
                                     (uint32_t)st->vars_list.count, (uint32_t)vis, (uint32_t)st->vars_scroll);
            }
        }
    } else if (st->popup == POPUP_PRETTY) {
        int mx, my, mw, mh;
        calcPopupBox(6, 16, 244, 93, mx, my, mw, mh);

        if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, kCompact ? 10 : 13, -1, UI_COL_INK);

        if (st->pretty_hist_idx >= 0 && st->pretty_hist_idx < st->hist_count) {
            const CalcHistEntry &e = st->hist[st->pretty_hist_idx];
            const bool zh = ui_is_zh();
            static const char *const kModeNamesEn[3] = { "Both", "Result", "Input" };
            static const char *const kModeNamesZh[3] = { "全部", "结果", "输入" };
            const char *const *kModeNames = zh ? kModeNamesZh : kModeNamesEn;
            snprintf(st->scratch, sizeof(st->scratch), "2D [%s] #%d/%d",
                     kModeNames[st->pretty_view_mode % 3],
                     st->pretty_hist_idx + 1, st->hist_count);
            if (e.matrix==MatrixPreview::Ready && e.canFlip() && st->live_shape && st->pretty_view_mode!=2) {
                if (st->live_shape>CALC_PREVIEW_FLAT)
                    snprintf(st->scratch,sizeof(st->scratch),"2D %s #%d/%d n=%u",
                             kModeNames[st->pretty_view_mode],st->pretty_hist_idx+1,st->hist_count,
                             unsigned(st->live_shape-CALC_PREVIEW_FLAT));
                else snprintf(st->scratch,sizeof(st->scratch),"2D %s #%d/%d %ux%u",
                              kModeNames[st->pretty_view_mode],st->pretty_hist_idx+1,st->hist_count,
                              unsigned(st->live_shape>>4),unsigned(st->live_shape&15));
            }
            if (e.view==CalcHistoryText::View::Other && e.matrix_digits && st->pretty_view_mode!=2) {
                const size_t n=strlen(st->scratch);
                snprintf(st->scratch+n,sizeof(st->scratch)-n,
                         zh ? " ~%u位" : " ~%u sig", unsigned(e.matrix_digits));
            }
            const char *rhint = zh ? "SH:边缘" : "SH: Edges";
            int rw = disp->measure_text_px(rhint, zh ? 12 : 8);
            drawUiClipped(disp, mx + 5, my + 4, my + 1, mw - 14 - rw, UI_COL_WHITE, -1, st->scratch);
            drawUiRight(disp, mx + mw - 5, my + 4, my + 1, UI_COL_PILL_BG, -1, rhint);
            st->pretty_last_res_h = PRETTY_H;
            if (st->pretty_view_mode == 0) {
                /* Both mode: input expr in top band (up to 28px), divider, result in bottom band */
                CalcPrettyBounds eb;
                bool small_in = false;
                int in_h = 26;
                if (calcPrettyMeasure(e.expr, false, &eb) && eb.ok && eb.height <= 26) {
                    in_h = (eb.height < 16) ? 18 : (eb.height + 4);
                } else {
                    small_in = true;
                    if (calcPrettyMeasure(e.expr, true, &eb) && eb.ok) {
                        in_h = eb.height + 4;
                        if (in_h < 14) in_h = 14;
                        if (in_h > 28) in_h = 28;
                    }
                }
                calcPrettyRenderEx(disp, e.expr, PRETTY_X, PRETTY_Y, PRETTY_W, in_h,
                                   0, 0, PRETTY_ALIGN_LEFT, small_in, UI_COL_TEXT, NULL);
                disp->draw_hline(PRETTY_X+2, PRETTY_X+PRETTY_W-3, PRETTY_Y+in_h+1, kLightDivCol);
                st->pretty_last_res_h = PRETTY_H-in_h-3;
            }
            drawPrettyBand(disp, st, e, false);
        }
    } else if (st->popup == POPUP_PLOT_CALC) {
        int mx, my, mw, mh;
        calcPopupBox(28, 15, 200, 96, mx, my, mw, mh);
        const int vis = PLOT_CALC_VIS_ROWS;

        if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, 13, -1, UI_COL_INK);
        int fk = plotSlotEnabled(st, st->plot_trace_fn) ? st->plot_trace_fn : firstActivePlotSlot(st);
        if (fk < 0) fk = 0;
        snprintf(st->scratch, sizeof(st->scratch), ui_tr("Plot Analysis (f%d)", "图像分析 (f%d)"), fk + 1);
        drawUiRaw(disp, mx + 6, my + 4, my + 1, UI_COL_WHITE, -1, st->scratch);
        drawUiRight(disp, mx + mw - 6, my + 4, my + 1, UI_COL_PILL_BG, -1, ui_tr("1-0 / OK", "1-0 / 确定"));

        int scroll = 0;
        if (st->popup_sel >= vis) scroll = st->popup_sel - vis + 1;
        if (scroll > PLOT_CALC_COUNT - vis) scroll = PLOT_CALC_COUNT - vis;

        const char *const *items = ui_is_zh() ? kPlotCalcZh : kPlotCalc;
        for (int r = 0; r < vis; r++) {
            int i = scroll + r;
            if (i >= PLOT_CALC_COUNT) break;
            int ry = my + 16 + r * 13;
            bool sel = (i == st->popup_sel);
            if (sel) {
                disp->draw_round_rect(mx + 4, ry, mw - 12, 13, UI_COL_INK, UI_COL_FOCUS_BG);
            } else if ((r & 1) != 0) {
                disp->draw_rect(mx + 4, ry, mw - 12, 13, -1, UI_COL_ALT_ROW);
            }
            snprintf(st->scratch, sizeof(st->scratch), "%d. %s", (i < 9) ? (i + 1) : 0, items[i]);
            disp->draw_text_clipped(mx + 8, ry, mw - 20, 12,
                                    sel ? UI_COL_WHITE : UI_COL_TEXT, -1, st->scratch);
        }
        disp->draw_scrollbar(mx + mw - 6, my + 16, vis * 13, PLOT_CALC_COUNT, vis, (uint32_t)scroll);
    } else if (st->popup == POPUP_LIST && st->grid.stats) {
        GridEditor &ed = st->grid;
        stats_view::draw(disp, ed.report, ed.stats, ed.point, ed.data.slot+1, ed.trace);
    } else if (gridPopup(st->popup) && !st->grid.editing) {
        const GridEditor &ed = st->grid;
        const CalcGrid &g = ed.data;
        int mx, my, mw, mh;
        calcPopupBox(6, 15, 244, 96, mx, my, mw, mh);
        if (!moving) {
            disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
            disp->draw_rect(mx + 1, my + 1, mw - 2, kCompact ? 10 : 13, -1, UI_COL_INK);
            drawUiRaw(disp, mx + (kCompact ? 4 : 7), kCompact ? (my + 2) : (my + 4), my + 1, UI_COL_WHITE, -1,
                      g.matrix ? ui_tr("Matrix    M1 - M9", "矩阵  M1 - M9")
                               : ui_tr("List    L1 - L9", "列表  L1 - L9"));
            if (ed.pending && g.cmd == GRID_INDEX) {
                drawUiCentered(disp, mx + 3, kCompact ? (my + 20) : 58, kCompact ? (my + 18) : 56, mw - 6, UI_COL_MUTED, -1,
                               ui_tr("Reading slots...", "读取槽位中..."));
                return;  // no empty placeholders while the catalog is unknown
            }
            if constexpr (!kCompact) {
                drawUiRight(disp, mx + mw - 6, my + 4, my + 1, UI_COL_WHITE, -1, ui_tr("1-9: Edit", "1-9: 编辑"));
            }
        }
        const int cw = kCompact ? ((mw - 8) / 3) : 76;
        const int ch = kCompact ? 10 : 19;
        for (int i=0; i<9; ++i) {
            if (moving && i != st->old_focus && i != g.slot) continue;
            const int x = kCompact ? (mx + 3 + (i % 3) * (cw + 1)) : (12 + i%3*78);
            const int y = kCompact ? (my + 12 + (i / 3) * 10) : (33 + i/3*21);
            const bool sel = i == g.slot;
            const int size = g.sizes[i];
            char info[16];
            if (size == 255 || !size) copyStrSafe(info, sizeof(info), size ? ui_tr("Other", "其他") : ui_tr("Empty", "空"));
            else if (g.matrix) snprintf(info, sizeof(info), "%dx%d", size/8, size%8);
            else snprintf(info, sizeof(info), "%d", size);
            snprintf(st->scratch, sizeof(st->scratch), kCompact ? "%c%d:%s" : "%c%d  %s", g.matrix ? 'M' : 'L', i+1, info);
            disp->draw_round_rect(x, y, cw, ch, sel ? UI_COL_INK : UI_COL_BORDER,
                                  sel ? UI_COL_FOCUS_BG : UI_COL_ALT_ROW);
            if constexpr (kCompact) {
                disp->draw_text_clipped(x + 2, y + 1, cw - 4, 8, sel ? UI_COL_WHITE : UI_COL_INK, -1, st->scratch);
            } else {
                drawUiCentered(disp, x+1, y+6, y+3, cw-2, sel ? UI_COL_WHITE : UI_COL_INK, -1, st->scratch);
            }
        }
        if (!moving && !kCompact)
            drawUiCentered(disp, mx + 3, 99, 97, mw - 6, UI_COL_MUTED, -1,
                           g.matrix ? ui_tr("F3: Op    F4: Insert    F5: Evaluate", "F3:运算  F4:插入  F5:求值")
                                    : ui_tr("NUM: Stats   F3: Op   F4/F5: Ins/Eval", "NUM:统计  F3:运算  F4/F5:插/算"));
    } else if (st->popup == POPUP_MATRIX) {
        const GridEditor *m = &st->grid;
        int mx, my, mw, mh;
        calcPopupBox(6, 15, 244, 96, mx, my, mw, mh);

        if (!moving) {
            if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
            disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
            disp->draw_rect(mx + 1, my + 1, mw - 2, kCompact ? 10 : 13, -1, UI_COL_INK);
            snprintf(st->scratch, sizeof(st->scratch), "M%d%s  %dx%d [%s]", m->data.slot+1, m->dirty ? "*" : "",
                     m->data.rows, m->data.cols, matOpLabel(m->op));
            drawUiRaw(disp, mx + (kCompact ? 4 : 6), kCompact ? (my + 2) : (my + 4), my + 1, UI_COL_WHITE, -1, st->scratch);
            if constexpr (!kCompact) {
                drawUiRight(disp, mx + mw - 6, my + 4, my + 1, UI_COL_PILL_BG, -1,
                            ui_tr("SH: F1/2 -  F5 Eval", "SH:F1/2减  F5求值"));
            }
        }
        int cell_w = (mw - 12) / m->data.cols;
        if (cell_w > 56) cell_w = 56;
        int cell_h = kCompact ? 6 : 12;
        int grid_w = cell_w * m->data.cols;
        int gx0 = mx + (mw - grid_w) / 2;
        int gy0 = my + (kCompact ? 11 : 17);

        if constexpr (kCompact) disp->setClip(mx + 1, my + 11, mx + mw - 2, my + mh - 11);
        for (int r = 0; r < m->data.rows; r++) {
            for (int c = 0; c < m->data.cols; c++) {
                int cx = gx0 + c * cell_w;
                int cy = gy0 + r * (cell_h + 1);
                bool sel = (r == m->r && c == m->c);
                if (moving && !sel && 5*r+c != st->old_focus) continue;
                disp->draw_rect(cx, cy, cell_w - 1, cell_h,
                                sel ? UI_COL_INK : UI_COL_BORDER,
                                sel ? UI_COL_FOCUS_BG : ((r & 1) ? UI_COL_ALT_ROW : UI_COL_WHITE));
                if constexpr (!kCompact) {
                    const char *val = m->data.cells[5*r+c][0] ? m->data.cells[5*r+c] : "0";
                    disp->draw_text_clipped(cx + 2, cy + 3, cell_w - 5, 8,
                                            sel ? UI_COL_WHITE : UI_COL_TEXT, -1, val);
                }
            }
        }
        if constexpr (kCompact) disp->resetClip();
        if (moving) {
            // Flush the two cells and the disjoint value strip separately.
            disp->endFrame();
            disp->beginFrame();
            disp->draw_rect(mx+6, my+mh-10, mw-12, 8, -1, UI_COL_WHITE);
        } else disp->draw_hline(mx + 4, mx + mw - 5, my + mh - 12, UI_COL_BORDER);
        snprintf(st->scratch, sizeof(st->scratch), "R%d C%d = %s_", m->r + 1, m->c + 1,
                 m->data.cells[5*m->r+m->c]);
        disp->draw_text_clipped(mx + 6, my + mh - 10, mw - 12, 8, UI_COL_MUTED, -1, st->scratch);
    } else if (st->popup == POPUP_LIST) {
        GridEditor *l = &st->grid;
        int mx, my, mw, mh;
        calcPopupBox(14, 14, 228, 97, mx, my, mw, mh);
        const int vis = LIST_VIS_ROWS;
        const int old_rows = l->painted_rows;
        const bool added = old_rows != l->data.rows;
        l->painted_rows = l->data.rows;
        if (!moving) {
            disp->setClip(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_SOFTKEY_Y - 1);
            if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
            disp->resetClip();
            disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        }
        if (!moving || added) {
            disp->draw_rect(mx + 1, my + 1, mw - 2, 13, -1, UI_COL_INK);
            snprintf(st->scratch, sizeof(st->scratch), "L%d%s  (%d) [%s]", l->data.slot+1, l->dirty ? "*" : "",
                     l->data.rows, listOpLabel(l->op));
            drawUiRaw(disp, mx + 6, my + 4, my + 1, UI_COL_WHITE, -1, st->scratch);
            drawUiRight(disp, mx + mw - 6, my + 4, my + 1, UI_COL_PILL_BG, -1,
                        ui_tr("SH+F5: Eval", "SH+F5:求值"));
        }
        for (int r = 0; r < vis; r++) {
            int idx = l->scroll + r;
            if (idx >= l->data.rows) break;
            int ry = my + 15 + r * 13;
            bool sel = (idx == l->r);
            if (moving && idx < old_rows && st->old_scroll == l->scroll && !sel && idx != st->old_focus) continue;
            if (moving) disp->draw_rect(mx+4, ry, mw-14, 12, -1, UI_COL_WHITE);
            if (sel) {
                disp->draw_round_rect(mx + 4, ry, mw - 14, 12, UI_COL_INK, UI_COL_FOCUS_BG);
            } else if ((r & 1) != 0) {
                disp->draw_rect(mx + 4, ry, mw - 14, 12, -1, UI_COL_ALT_ROW);
            }
            const char *val = l->data.cells[idx][0] ? l->data.cells[idx] : "_";
            snprintf(st->scratch, sizeof(st->scratch), "[%d]  %s", idx + 1, val);
            disp->draw_text_clipped(mx + 8, ry + 2, mw - 22, 8,
                                    sel ? UI_COL_WHITE : UI_COL_TEXT, -1, st->scratch);
        }
        if (l->data.rows > vis && (!moving || added || st->old_scroll != l->scroll)) {
            if (moving) disp->draw_rect(mx+mw-6, my+15, 3, vis*13, -1, UI_COL_WHITE);
            disp->draw_scrollbar(mx + mw - 6, my + 15, vis * 13,
                                 (uint32_t)l->data.rows, (uint32_t)vis, (uint32_t)l->scroll);
        }
        if (!moving && !kCompact) {
            disp->draw_hline(mx + 4, mx + mw - 5, my + mh - 16, UI_COL_BORDER);
            drawUiClipped(disp, mx + 6, my + mh - 12, my + mh - 14, mw - 12, UI_COL_MUTED, -1,
                          ui_tr("<> Pg  SH+Up/Dn Ends  SH+F1 Insert", "<>翻页  SH+上下首尾  SH+F1插入"));
        }
    } else if (st->popup == POPUP_CHARS) {
        int mx, my, mw, mh;
        calcPopupBox(10, 17, 236, 92, mx, my, mw, mh);
        const int cols = 6;

        if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, kCompact ? 10 : 13, -1, UI_COL_INK);
        snprintf(st->scratch, sizeof(st->scratch), ui_is_zh() ? "特殊符号 (%s)" : "Special Chars (%s)",
                 flint::pal::keymap::labels().chars_combo);
        drawUiRaw(disp, mx + (kCompact ? 4 : 6), kCompact ? (my + 2) : (my + 4), my + 1, UI_COL_WHITE, -1, st->scratch);
        if constexpr (!kCompact) {
            drawUiRight(disp, mx + mw - 6, my + 4, my + 1, UI_COL_PILL_BG, -1,
                        ui_tr("OK:Insert", "确定:插入"));
        }

        int cw = (mw - (kCompact ? 6 : 10)) / cols;
        int ch = kCompact ? 8 : 16;
        int gx0 = mx + (mw - cw * cols) / 2;
        for (int i = 0; i < CHARS_COUNT; i++) {
            int r = i / cols;
            int c = i % cols;
            int cx = gx0 + c * cw;
            int cy = kCompact ? (my + 11 + r * 8) : (my + 18 + r * (ch + 1));
            bool sel = (i == st->popup_sel);
            disp->draw_round_rect(cx, cy, cw - (kCompact ? 1 : 2), ch,
                                  sel ? UI_COL_INK : UI_COL_BORDER,
                                  sel ? UI_COL_FOCUS_BG : ((r & 1) ? UI_COL_ALT_ROW : UI_COL_WHITE));
            disp->draw_text_centered(cx + 1, cy + (kCompact ? 0 : 4), cw - (kCompact ? 2 : 4), 8,
                                     sel ? UI_COL_WHITE : UI_COL_TEXT, -1, kCharsItems[i].label);
        }
    } else if (st->popup == POPUP_PLOT_SETUP) {
        static const char *const kLabels[4] = { "Xmin:", "Xmax:", "Ymin:", "Ymax:" };
        int mx, my, mw, mh;
        calcPopupBox(10, 14, 236, 96, mx, my, mw, mh);

        disp->setClip(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_SOFTKEY_Y - 1);
        if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->resetClip();
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, kCompact ? 10 : 13, -1, UI_COL_INK);
        drawUiRaw(disp, mx + (kCompact ? 4 : 6), kCompact ? (my + 2) : (my + 4), my + 1, UI_COL_WHITE, -1,
                  ui_tr("Plot Window Setup", "绘图窗口设置"));
        if constexpr (!kCompact) {
            drawUiRight(disp, mx + mw - 6, my + 4, my + 1, UI_COL_PILL_BG, -1,
                        ui_tr("Expr ok (pi)", "支持表达式(pi)"));
        }

        for (int i = 0; i < 4; i++) {
            int ry = kCompact ? (my + 11 + i * 8) : (my + 17 + i * 15);
            int box_x = kCompact ? (mx + 34) : (mx + 46);
            int box_w = kCompact ? (mw - 38) : (mw - 54);
            int box_h = kCompact ? 8 : 13;
            bool sel = (i == st->form_sel);
            disp->draw_text_raw(mx + (kCompact ? 3 : 8), ry + (kCompact ? 0 : 3), 8, UI_COL_TEXT, -1, kLabels[i]);
            disp->draw_round_rect(box_x, ry, box_w, box_h,
                                  sel ? UI_COL_INK : UI_COL_BORDER,
                                  sel ? UI_COL_SURFACE : UI_COL_WHITE);
            snprintf(st->scratch, sizeof(st->scratch), "%s%s", st->form_buf[i], sel ? "_" : "");
            disp->draw_text_clipped(box_x + 3, ry + (kCompact ? 0 : 3), box_w - 6, 8, UI_COL_INK, -1, st->scratch);
        }
        if constexpr (!kCompact) {
            drawUiCentered(disp, mx + 6, my + mh - 12, my + mh - 14, mw - 12, UI_COL_MUTED, -1,
                           ui_tr("F1:Std  F2:Trig  F3:1:1  F5:OK", "F1:标准  F2:三角  F3:1:1  F5:确定"));
        }
    } else if (st->popup == POPUP_NUM_SETUP || st->popup == POPUP_INTEGRAL) {
        const bool area = st->popup == POPUP_INTEGRAL;
        const bool zh = ui_is_zh();
        static const char *const kLabelsEn[2] = { "Xstart:", "Xstep:" };
        static const char *const kLabelsZh[2] = { "起点:", "步长:" };
        static const char *const kBoundsEn[2] = { "From:", "To:" };
        static const char *const kBoundsZh[2] = { "下限:", "上限:" };
        int mx, my, mw, mh;
        calcPopupBox(10, 24, 236, area ? 76 : 70, mx, my, mw, mh);

        if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, kCompact ? 10 : 13, -1, UI_COL_INK);
        if (area) snprintf(st->scratch, sizeof(st->scratch),
                           zh ? "定积分 f%d(x)  [%s]" : "Signed integral of f%d(x)  [%s]",
                           st->plot_root_slot1+1, st->deg_mode ? "DEG" : "RAD");
        else snprintf(st->scratch, sizeof(st->scratch),
                      zh ? "数表设置 (%s+%s)" : "Table Setup (%s+%s)",
                      flint::pal::keymap::labels().shift, flint::pal::keymap::labels().num);
        drawUiRaw(disp, mx + (kCompact ? 4 : 6), kCompact ? (my + 2) : (my + 4), my + 1, UI_COL_WHITE, -1, st->scratch);

        for (int i = 0; i < 2; i++) {
            int ry = kCompact ? (my + 12 + i * 11) : (my + 19 + i * 17);
            int box_x = kCompact ? (mx + 38) : (mx + 56);
            int box_w = kCompact ? (mw - 42) : (mw - 64);
            int box_h = kCompact ? 10 : 14;
            bool sel = (i == st->form_sel);
            const char *flbl = area ? (zh ? kBoundsZh[i] : kBoundsEn[i])
                                    : (zh ? kLabelsZh[i] : kLabelsEn[i]);
            drawUiRaw(disp, mx + (kCompact ? 3 : 8), ry + (kCompact ? 1 : 3), ry + 1, UI_COL_TEXT, -1, flbl);
            disp->draw_round_rect(box_x, ry, box_w, box_h,
                                  sel ? UI_COL_INK : UI_COL_BORDER,
                                  sel ? UI_COL_SURFACE : UI_COL_WHITE);
            snprintf(st->scratch, sizeof(st->scratch), "%s%s", st->form_buf[i], sel ? "_" : "");
            disp->draw_text_clipped(box_x + 3, ry + (kCompact ? 1 : 3), box_w - 6, 8, UI_COL_INK, -1, st->scratch);
        }
        if (area) {
            const char *text = st->follow_root
                                   ? ui_tr("Integrating... ON:Cancel", "积分计算中... ON:取消")
                                   : st->form_buf[2][0] ? localizeUiMsg(st->form_buf[2])
                                                        : ui_tr("Set bounds, ENTER for estimate", "设置上下限后按 ENTER 计算");
            disp->draw_round_rect(mx + (kCompact ? 2 : 5), kCompact ? (my + mh - 11) : (my + 55),
                                  mw - (kCompact ? 4 : 10), kCompact ? 10 : 16, -1, UI_COL_INK);
            if constexpr (kCompact) {
                disp->draw_text_centered(mx + 3, my + mh - 10, mw - 6, 8, UI_COL_WHITE, -1, text);
            } else {
                drawUiCentered(disp, mx+7, my+59, my+57, mw-14, UI_COL_WHITE, -1, text);
            }
        } else if constexpr (!kCompact) {
            drawUiCentered(disp, mx + 6, my + mh - 12, my + mh - 14, mw - 12, UI_COL_MUTED, -1,
                           ui_tr("UP/DN:Field  ENTER/F5:Apply", "上下:切换栏  ENTER/F5:应用"));
        }
    } else if (st->popup == POPUP_JUMP_X) {
        int mx, my, mw, mh;
        calcPopupBox(30, 32, 196, 54, mx, my, mw, mh);

        if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, kCompact ? 10 : 13, -1, UI_COL_INK);
        drawUiRaw(disp, mx + (kCompact ? 4 : 6), kCompact ? (my + 2) : (my + 4), my + 1, UI_COL_WHITE, -1,
                  ui_tr("Jump Trace to x =", "跳转追踪至 x ="));

        disp->draw_round_rect(mx + (kCompact ? 4 : 8), kCompact ? (my + 13) : (my + 19),
                              mw - (kCompact ? 8 : 16), kCompact ? 12 : 15, UI_COL_INK, UI_COL_SURFACE);
        snprintf(st->scratch, sizeof(st->scratch), "%s_", st->form_buf[0]);
        disp->draw_text_clipped(mx + (kCompact ? 7 : 12), kCompact ? (my + 15) : (my + 23),
                                mw - (kCompact ? 14 : 24), 8, UI_COL_INK, -1, st->scratch);
        drawUiCentered(disp, mx + 4, kCompact ? (my + 28) : (my + 40), kCompact ? (my + 27) : (my + 39),
                       mw - 8, UI_COL_MUTED, -1,
                       ui_tr("Supports pi, e, /  [ENTER] Go", "支持 pi, e, /  [ENTER] 跳转"));
    } else if (st->popup == POPUP_TMPL) {
        const bool zh = ui_is_zh();
        int mx, my, mw, mh;
        calcPopupBox(8, 15, 240, 95, mx, my, mw, mh);
        if (!moving) {
            if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
            disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        }
        disp->draw_rect(mx + 1, my + 1, mw - 2, kCompact ? 10 : 13, -1, UI_COL_INK);
        drawUiRaw(disp, mx + (kCompact ? 4 : 6), kCompact ? (my + 2) : (my + 4), my + 1, UI_COL_WHITE, -1, ui_tr("2D Templates", "2D 数学模板"));
        if constexpr (!kCompact) {
            const char *tname = calcNatTemplateName((NatTemplateId)(st->popup_sel % NAT_TMPL_COUNT), zh);
            drawUiRight(disp, mx + mw - 6, my + 4, my + 1, UI_COL_PILL_BG, -1, tname);
        }

        const int cw = kCompact ? ((mw - 6) / 4) : 56;
        const int ch = kCompact ? 10 : 24;
        for (int i = 0; i < NAT_TMPL_COUNT; ++i) {
            bool sel = (i == st->popup_sel);
            if (moving && !sel && i != st->old_focus) continue;
            int col = i % 4;
            int row = i / 4;
            int cx = kCompact ? (mx + 3 + col * cw) : (mx + 5 + col * 58);
            int cy = kCompact ? (my + 12 + row * 10) : (my + 16 + row * 26);
            if (moving) disp->draw_rect(cx, cy, cw, ch, -1, UI_COL_WHITE);
            disp->draw_round_rect(cx, cy, cw, ch,
                                  sel ? UI_COL_INK : UI_COL_BORDER,
                                  sel ? UI_COL_FOCUS_BG : UI_COL_ALT_ROW);
            if constexpr (kCompact) {
                disp->draw_text_centered(cx + 1, cy + 1, cw - 2, 8,
                                         sel ? UI_COL_WHITE : UI_COL_INK, -1,
                                         calcNatTemplateName((NatTemplateId)i, false));
            } else {
                calcNatDrawTemplateIcon(disp, (NatTemplateId)i, cx, cy, cw, ch,
                                        sel ? UI_COL_WHITE : UI_COL_INK);
            }
        }
    } else if (st->popup == POPUP_MODES) {
        const bool zh = ui_is_zh();
        int mx, my, mw, mh;
        calcPopupBox(16, 15, 224, 96, mx, my, mw, mh);
        const int vis = MENU_ROWS; /* 6 visible rows x 13px with scrollbar on 256x127 */

        const int scroll = menuFirst(st->popup_sel);
        const bool scrolled = moving && scroll != menuFirst(st->old_focus);
        if (scrolled) {
            disp->draw_rect(mx + 4, my + 16, mw - 7, 13 * vis, -1, UI_COL_WHITE);
        } else if (!moving) {
            disp->setClip(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_SOFTKEY_Y - 1);
            if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
            disp->resetClip();
            disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
            disp->draw_rect(mx + 1, my + 1, mw - 2, 13, -1, UI_COL_INK);
            char modes_title[40];
            snprintf(modes_title, sizeof(modes_title), zh ? "模式设置 (%s)" : "Modes (%s)",
                     flint::pal::keymap::labels().modes_combo);
            drawUiRaw(disp, mx + 6, my + 4, my + 1, UI_COL_WHITE, -1, modes_title);
            drawUiRight(disp, mx + mw - 6, my + 4, my + 1, kIsMono1 ? UI_COL_WHITE : UI_COL_PILL_BG, -1,
                        ui_tr("OK:Toggle", "确定:切换"));
        }

        char contrast_row[40];
        if constexpr (flint::pal::caps().has_contrast) {
            snprintf(contrast_row, sizeof(contrast_row),
                     zh ? "屏幕对比度: %d (左右)" : "Contrast: %d (L/R)", config_get_contrast());
        } else {
            snprintf(contrast_row, sizeof(contrast_row),
                     zh ? "屏幕对比度: 无" : "Contrast: N/A");
        }
        char digits_row[40];
        const uint8_t digits = config_get_calc_digits();
        if (digits) snprintf(digits_row, sizeof(digits_row),
                             zh ? "有效位数: %u (左右)" : "Sig digits: %u (L/R)", (unsigned)digits);
        else copyStrSafe(digits_row, sizeof(digits_row),
                         zh ? "有效位数: CAS (默认12)" : "Sig digits: CAS (default 12)");
        const char *rows[MODE_ROWS] = {
            st->deg_mode ? (zh ? "角度制: 角度 (DEG)" : "Angle: Degrees (DEG)")
                         : (zh ? "角度制: 弧度 (RAD)" : "Angle: Radians (RAD)"),
            st->approx_mode ? (zh ? "输出格式: 小数 (DEC)" : "Format: Decimal (DEC)")
                            : (zh ? "输出格式: 精确 (EXACT)" : "Format: Exact (EXACT)"),
            st->pretty_mode ? (zh ? "2D 数学显示: 开" : "2D Math Display: ON")
                            : (zh ? "2D 数学显示: 关" : "2D Math Display: OFF"),
            st->natural_mode ? (zh ? "2D 自然输入: 开" : "2D Natural Input: ON")
                             : (zh ? "2D 自然输入: 关" : "2D Natural Input: OFF"),
            contrast_row,
            config_get_calc_scientific()
                ? (zh ? "小数记法: 科学 (SCI)" : "Decimal notation: SCI")
                : (zh ? "小数记法: 自动 (Auto)" : "Decimal notation: Auto"),
            digits_row
        };
        for (int r = 0; r < vis; r++) {
            int i = scroll + r;
            if (i >= MODE_ROWS) break;
            int ry = my + 16 + r * 13;
            bool sel = (i == st->popup_sel);
            if (moving && !scrolled) {
                if (!sel && i != st->old_focus) continue;
                disp->draw_rect(mx + 4, ry, mw - 12, 13, -1, UI_COL_WHITE);
            }
            if (sel) {
                disp->draw_round_rect(mx + 4, ry, mw - 12, 13, UI_COL_INK, UI_COL_FOCUS_BG);
            } else if ((r & 1) != 0) {
                disp->draw_rect(mx + 4, ry, mw - 12, 13, -1, UI_COL_ALT_ROW);
            }
            disp->draw_text_clipped(mx + 8, ry, mw - 20, 12,
                                    sel ? UI_COL_WHITE : UI_COL_TEXT, -1, rows[i]);
        }
        if (!moving || scrolled) {
            disp->draw_scrollbar(mx + mw - 6, my + 16, vis * 13, MODE_ROWS, vis, (uint32_t)scroll);
        }
    } else if (st->popup == POPUP_HELP) {
        const bool zh = ui_is_zh();
        int mx, my, mw, mh;
        calcPopupBox(6, 15, 244, 95, mx, my, mw, mh);

        if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, kCompact ? 10 : 13, -1, UI_COL_INK);
        snprintf(st->scratch, sizeof(st->scratch),
                 zh ? "按键帮助 (%d/2)" : "Keymap Help (%d/2)", (st->help_page & 1) + 1);
        drawUiRaw(disp, mx + 4, kCompact ? (my + 2) : (my + 4), my + 1, UI_COL_WHITE, -1, st->scratch);
        if constexpr (!kCompact) {
            drawUiRight(disp, mx + mw - 6, my + 4, my + 1, kIsMono1 ? UI_COL_WHITE : UI_COL_PILL_BG, -1,
                        zh ? "左右:翻页 F6:关" : "L/R:Page F6:X");
        }

        const auto &lines = flint::pal::keymap::calc_help(st->help_page, zh);
        if constexpr (kCompact) {
            for (int i = 0; i < 3; i++) {
                disp->draw_text_clipped(mx + 3, my + 13 + i * 9, mw - 6, 8,
                                        UI_COL_TEXT, -1, lines[static_cast<size_t>(i)]);
            }
        } else {
            for (int i = 0; i < 6; i++) {
                drawUiClipped(disp, mx + 6, my + 18 + i * 12, my + 16 + i * 12, mw - 12,
                              UI_COL_TEXT, -1, lines[static_cast<size_t>(i)]);
            }
        }
    }
    if (gridPopup(st->popup) && (st->grid.confirm || st->grid.pending)) {
        const GridEditor &ed = st->grid;
        const bool zh = ui_is_zh();
        char name[3];
        ed.data.name(name);
        if (ed.confirm == GRID_PROMPT_OMIT)
            snprintf(st->scratch, sizeof(st->scratch),
                     zh ? "%s[%d] 为空，跳过全部空位?" : "%s[%d] blank. Omit all gaps?", name, ed.r+1);
        else snprintf(st->scratch, sizeof(st->scratch), ed.confirm ?
                 (ed.editing ? (zh ? "放弃对 %s 的修改?" : "Discard changes to %s?")
                             : (zh ? "清空 %s?" : "Clear %s?")) :
                 (ed.data.cmd == GRID_STATS ? (zh ? "统计 %s...  ON:停止" : "Stats %s...  ON: Stop") :
                  ed.data.cmd == GRID_SAVE || ed.data.cmd == GRID_CLEAR
                      ? (zh ? "正在保存 %s..." : "Saving %s...")
                      : (zh ? "正在读取 %s..." : "Loading %s...")), name);
        int mx, my, mw, mh;
        calcPopupBox(20, 45, 216, 32, mx, my, mw, mh);
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_text_centered(mx + 3, my + (kCompact ? 16 : 10), mw - 6, kCompact ? 8 : 12, UI_COL_INK, -1, st->scratch);
        if (ed.confirm == GRID_PROMPT_OMIT) st->grid.omit_shown = true;
    }
}

// Even the widest x-axis label (120 px) leaves all four tags visible.
static void drawTraceLegend(UI_Display *disp, const CalcState *st, bool changed_only) {
    static_assert(kCompact || (PLOT_X1 - 120 - 4 - 3 >= 2 + CALC_PLOT_SLOTS*23), "curve legend");
    int lx = 2;
    for (int s = 0; s < CALC_PLOT_SLOTS; ++s) {
        if (!plotSlotEnabled(st, s)) continue;
        if (!changed_only) drawCurveSwatch(disp, lx + 1, PLOT_Y1 - 8, s, true);
        if (!changed_only || s == st->marker_slot || s == st->plot_trace_fn) {
            // Repaint exactly the same glyph mask in the new shade.
            const char tag[3] = {'f', char('1' + s), 0};
            disp->draw_text_raw(lx + 9, PLOT_Y1 - 9, 8,
                                s == st->plot_trace_fn ? UI_COL_INK : UI_COL_MUTED, -1, tag);
        }
        lx += 23;
    }
}

// Background of the marker's 37 opaque pixels only. The off-screen
// 3x2 indicator lies entirely within the central 5x5 square as well.
static void markerPixels(UI_Display *disp, CalcState *st, bool save) {
    int n = 0;
    for (int j=-5; j<=5; ++j) {
        const int half = j == 0 ? 5 : (j < -2 || j > 2) ? 0 : 2;
        for (int i=-half; i<=half; ++i) {
            const int x = st->marker_x+i, y = st->marker_y+j;
            if (save) st->marker_bg[n] = disp->pixelAt(x, y);
            else disp->draw_point(x, y, st->marker_bg[n]);
            ++n;
        }
    }
}

static void drawTraceMarker(UI_Display *disp, CalcState *st, double y, bool restore) {
    disp->setClip(PLOT_X0, PLOT_Y0, PLOT_X1, PLOT_Y1);
    if (restore && st->marker_x >= 0) markerPixels(disp, st, false);
    if (restore && st->marker_slot != st->plot_trace_fn && activePlotCount(st) > 1) {
        // The old marker can cover the old tag and the new marker can
        // overlap the new one. Restore first, then update tags, then cache.
        // Separate small LCD regions instead of spanning the whole graph.
        disp->endFrame();
        disp->beginFrame();
        drawTraceLegend(disp, st, true);
        disp->endFrame();
        disp->beginFrame();
    }
    st->marker_slot = st->plot_trace_fn;
    st->marker_x = -1;
    int py;
    if (st->plot_trace_mode && plotSlotEnabled(st, st->plot_trace_fn) &&
        plotSamplesMatchView(st, st->plot_trace_fn) &&
        plotMapY(y, st->plot_y_min, st->plot_y_max, &py)) {
        const int cx = st->trace_px;
        const bool visible = py >= PLOT_Y0 && py <= PLOT_Y1;
        if (!visible) py = py < PLOT_Y0 ? PLOT_Y0 + 1 : PLOT_Y1 - 2;
        st->marker_x = cx;
        st->marker_y = py;
        markerPixels(disp, st, true);
        if (visible) {
            disp->draw_hline(cx - 5, cx - 3, py, UI_COL_INK);
            disp->draw_hline(cx + 3, cx + 5, py, UI_COL_INK);
            disp->draw_vline(cx, py - 5, py - 3, UI_COL_INK);
            disp->draw_vline(cx, py + 3, py + 5, UI_COL_INK);
            disp->draw_rect(cx - 2, py - 2, 5, 5, UI_COL_INK, UI_COL_WHITE);
            disp->draw_point(cx, py, UI_COL_BLACK);
        } else {
            disp->draw_rect(cx - 1, py, 3, 2, -1, UI_COL_INK);
        }
    }
    disp->resetClip();
}

// Fast projection is only legal for a real one-sample-per-column view.
// Avoid assuming that property on windows near the double precision limit.
static inline bool plotHasUnitColumns(int n, double lo, double hi) {
    const double span = hi - lo;
    return n == PLOT_W && span > 0.0 && isfinite(span) &&
           span > 1e-10 * fmax(fabs(lo), fabs(hi));
}

static inline void drawColumnPair(UI_Display::RasterBatch &ink, int px,
                                  int prev, int cur, uint8_t col, int slot = 0) {
    if constexpr (kIsMono1) {
        if (slot == 2 && (px & 4)) return;
        if (slot == 3 && (px & 2)) return;
        ink.edge(px - 1, prev, px, cur, UI_COL_INK);
        if (slot == 0) {
            if (abs(cur - prev) <= 1) {
                const int oy = (prev == PLOT_Y1 || cur == PLOT_Y1) ? -1 : 1;
                ink.edge(px - 1, prev + oy, px, cur + oy, UI_COL_INK);
            } else {
                const int ox = px == PLOT_X1 ? -1 : 1;
                ink.edge(px - 1 + ox, prev, px + ox, cur, UI_COL_INK);
            }
        }
    } else {
        (void)slot;
        ink.edge(px - 1, prev, px, cur, col);
        if (abs(cur - prev) <= 1) {
            const int oy = (prev == PLOT_Y1 || cur == PLOT_Y1) ? -1 : 1;
            ink.edge(px - 1, prev + oy, px, cur + oy, col);
        } else {
            const int ox = px == PLOT_X1 ? -1 : 1;
            ink.edge(px - 1 + ox, prev, px + ox, cur, col);
        }
    }
}

static CALC_DRAW_FAST void
drawPlotCanvas(UI_Display *disp, CalcState *st, bool accelerate=true) {
    disp->setClip(PLOT_X0, PLOT_Y0, PLOT_X1, PLOT_Y1);
    disp->draw_box(PLOT_X0, PLOT_Y0, PLOT_X1, PLOT_Y1, -1, UI_COL_WHITE);

    double x_min = st->plot_x_min;
    double x_max = st->plot_x_max;
    double y_min = st->plot_y_min;
    double y_max = st->plot_y_max;
    double x_span = x_max - x_min;
    double y_span = y_max - y_min;

    if (x_span > 0.0 && y_span > 0.0 && isfinite(x_span) && isfinite(y_span)) {
        double x_scale = (double)(PLOT_W - 1) / x_span;
        double y_scale = (double)(PLOT_H - 1) / y_span;
        double x_step = niceGridStep(x_span, 6);
        double y_step = st->plot_y_fitted ? niceGridStep(y_span, 5) : x_step;
        double tick_step_x = (!st->plot_y_fitted) ? (0.5 * x_step) : x_step;
        double tick_step_y = (!st->plot_y_fitted) ? (0.5 * y_step) : y_step;

        /* Subtle dotted gridlines (Gray4bpp only; keeps 1bpp plot crisp) */
        if constexpr (!kIsMono1) {
            double gx0 = ceil(x_min / x_step) * x_step;
            for (int n = 0; n < 24; n++) {
                double gx = gx0 + (double)n * x_step;
                if (gx > x_max + 1e-9 * x_step) break;
                int px = fastPlotRound((gx - x_min) * x_scale);
                if (px >= PLOT_X0 && px <= PLOT_X1) {
                    for (int py = PLOT_Y0 + 1; py <= PLOT_Y1 - 1; py += 3) {
                        disp->draw_point((uint32_t)px, (uint32_t)py, UI_COL_SURFACE);
                    }
                }
            }

            double gy0 = ceil(y_min / y_step) * y_step;
            for (int n = 0; n < 24; n++) {
                double gy = gy0 + (double)n * y_step;
                if (gy > y_max + 1e-9 * y_step) break;
                int py = PLOT_Y0 + fastPlotRound((y_max - gy) * y_scale);
                if (py >= PLOT_Y0 && py <= PLOT_Y1) {
                    for (int px = PLOT_X0 + 1; px <= PLOT_X1 - 1; px += 3) {
                        disp->draw_point((uint32_t)px, (uint32_t)py, UI_COL_SURFACE);
                    }
                }
            }
        }

        /* Axes at x=0 and y=0 with crisp unit ticks (dotted on Mono1bpp) */
        int ax_x = -1;
        if (x_min <= 0.0 && x_max >= 0.0) {
            ax_x = fastPlotRound((0.0 - x_min) * x_scale);
            if (ax_x >= PLOT_X0 && ax_x <= PLOT_X1) {
                if constexpr (kIsMono1) {
                    for (int py = PLOT_Y0; py <= PLOT_Y1; py += 2) {
                        disp->draw_point((uint32_t)ax_x, (uint32_t)py, UI_COL_INK);
                    }
                } else {
                    disp->draw_vline(ax_x, PLOT_Y0, PLOT_Y1, UI_COL_PILL_BG);
                }
                double ty0 = ceil(y_min / tick_step_y) * tick_step_y;
                for (int n = 0; n < 32; n++) {
                    double gy = ty0 + (double)n * tick_step_y;
                    if (gy > y_max + 1e-9 * tick_step_y) break;
                    int py = PLOT_Y0 + fastPlotRound((y_max - gy) * y_scale);
                    if (py >= PLOT_Y0 && py <= PLOT_Y1) {
                        disp->draw_hline(ax_x - 1, ax_x + 1, py, UI_COL_BORDER);
                    }
                }
            }
        }

        int ax_y = -1;
        if (y_min <= 0.0 && y_max >= 0.0) {
            ax_y = PLOT_Y0 + fastPlotRound((y_max - 0.0) * y_scale);
            if (ax_y >= PLOT_Y0 && ax_y <= PLOT_Y1) {
                if constexpr (kIsMono1) {
                    for (int px = PLOT_X0; px <= PLOT_X1; px += 2) {
                        disp->draw_point((uint32_t)px, (uint32_t)ax_y, UI_COL_INK);
                    }
                } else {
                    disp->draw_hline(PLOT_X0, PLOT_X1, ax_y, UI_COL_PILL_BG);
                }
                double tx0 = ceil(x_min / tick_step_x) * tick_step_x;
                for (int n = 0; n < 32; n++) {
                    double gx = tx0 + (double)n * tick_step_x;
                    if (gx > x_max + 1e-9 * tick_step_x) break;
                    int px = fastPlotRound((gx - x_min) * x_scale);
                    if (px >= PLOT_X0 && px <= PLOT_X1) {
                        disp->draw_vline(px, ax_y - 1, ax_y + 1, UI_COL_BORDER);
                    }
                }
            }
        }

        using Projection = calc_projection::Projector<PLOT_H>;
        const Projection project(y_max,y_scale);
        /* Function curves: solid 2px grayscale shades f4 (lightest) down to f1 (black) */
        for (int pass = CALC_PLOT_SLOTS - 1; pass >= 0; pass--) {
            if (!plotSamplesMatchView(st, pass)) {
                continue;
            }
            const CalcPlotData &pdata = st->plot_data[pass];
            uint8_t col = kPlotCurveCol[pass];
            bool thick = true;

            if (pdata.is_implicit) {
                if (pdata.implicit_bits == NULL) continue;
                const int iw = pdata.impl_w;
                const int ih = pdata.impl_h;
                const int stride = static_cast<int>(pdata.implStrideBytes());
                for (int py = 0; py < ih; py++) {
                    const uint8_t *row = pdata.implicit_bits + py * stride;
                    for (int w = 0; w < (stride / 4); w++) {
                        uint32_t mask;
                        memcpy(&mask, row + w * sizeof(mask), sizeof(mask));
                        if (mask == 0U) continue;
                        int base_x = w * 32;
                        while (mask != 0U) {
                            int b = __builtin_ctz(mask);
                            mask &= (mask - 1U);
                            int px = base_x + b;
                            if (px >= iw) continue;
                            int scr_x = PLOT_X0 + px;
                            int scr_y = PLOT_Y0 + py;
                            disp->draw_point((uint32_t)scr_x, (uint32_t)scr_y, col);
                            if (thick && (!kIsMono1 || pass == 0)) {
                                if (calcPlotImplTestBit(pdata.implicit_bits, px + 1, py, iw, ih) ||
                                    calcPlotImplTestBit(pdata.implicit_bits, px - 1, py, iw, ih)) {
                                    int ny = (py + 1 < ih) ? (scr_y + 1) : (scr_y - 1);
                                    disp->draw_point((uint32_t)scr_x, (uint32_t)ny, col);
                                } else {
                                    int nx = (px + 1 < iw) ? (scr_x + 1) : (scr_x - 1);
                                    disp->draw_point((uint32_t)nx, (uint32_t)scr_y, col);
                                }
                            }
                        }
                    }
                }
                continue;
            }

            if (pdata.count <= 0) {
                continue;
            }
            int cnt = pdata.count;
            if (cnt > PLOT_W) cnt = PLOT_W;
            bool rpn_ok = plotRpnReady(st, pass);
            double dx_col = (cnt > 1) ? ((pdata.x_max - pdata.x_min) / (double)(cnt - 1)) : 0.0;

            UI_Display::RasterBatch ink(*disp);
            const bool unit = isfinite(y_scale) && plotHasUnitColumns(cnt, x_min, x_max);
            const bool fast = accelerate && unit && project.factor;
            bool has_prev = false;
            int prev_side = 2, prev_py = 0;
            for (int px = 0; px < cnt; px++) {
                // Both samples must be unambiguously on the same side or
                // in view. Never cross a hole, clip or final column here.
                if (fast && prev_side!=2 && px<PLOT_W-1) {
                    const uint32_t a = calc_projection::bits(pdata.samples.y[px-1]);
                    const uint32_t b = calc_projection::bits(pdata.samples.y[px]);
                    if (a==b) {
                        if (!prev_side) drawColumnPair(ink,px,prev_py,prev_py,col,pass);
                        continue;
                    }
                    const int row = project.row(b);
                    if (!prev_side && (unsigned)row < PLOT_H) {
                        const int cur_py = PLOT_Y0+row;
                        // Endpoints add at most one pixel of uncertainty.
                        // Strict inequality keeps the 30%-jump policy.
                        if ((abs(cur_py-prev_py)+1)*10 < 3*(PLOT_H-1) &&
                            calc_projection::reversible(a,b)) {
                            drawColumnPair(ink,px,prev_py,cur_py,col,pass);
                            prev_py=cur_py;
                            continue;
                        }
                    } else if ((prev_side==1 && row==Projection::above) ||
                               (prev_side==-1 && row==Projection::below)) continue;
                }
                const double prev_y = has_prev ? double(pdata.samples.y[px-1]) : 0.;
                double cur_y = (double)pdata.samples.y[px];
                bool cur_ok = isfinite(cur_y);
                int side = 2, py = 0;
                bool done = false;
                // On a dense graph most adjacent columns are both in view.
                // Only project the new ordinate; keep Liang-Barsky for the
                // final rounded x, clipped spans, jumps and domain boundaries.
                if (unit && cur_ok && px < PLOT_W - 1) {
                    side = cur_y < y_min ? -1 : cur_y > y_max ? 1 : 0;
                    if (!side) {
                        py = PLOT_Y0 + int((y_max - cur_y) * y_scale + 0.5);
                        if (!prev_side) {
                            const double dy = cur_y - prev_y;
                            // Match the original t=1 reconstruction even for
                            // cancellation between widely separated exponents.
                            if (fabs(dy) <= 0.30 * y_span && prev_y + dy == cur_y) {
                                drawColumnPair(ink, px, prev_py, py, col, pass);
                                done = true;
                            }
                        }
                    } else if (side == prev_side) done = true;
                }
                if (cur_ok && !done) {
                    const double cur_x = pdata.x_min + dx_col * (double)px;
                    if (has_prev) {
                        const double prev_x = pdata.x_min + dx_col * (double)(px - 1);
                        if (!((prev_y < y_min && cur_y < y_min) ||
                              (prev_y > y_max && cur_y > y_max))) {
                            double ady = fabs(cur_y - prev_y);
                            if (ady <= 0.30 * y_span) {
                                drawClippedMathSegment(disp, prev_x, prev_y, cur_x, cur_y,
                                                       x_min, x_max, y_min, y_max,
                                                       x_scale, y_scale, col, thick);
                            } else if (rpn_ok) {
                                double x_mid = 0.5 * (prev_x + cur_x);
                                double y_mid = 0.0;
                                double lo = (prev_y < cur_y) ? prev_y : cur_y;
                                double hi = (prev_y > cur_y) ? prev_y : cur_y;
                                bool mid_ok = st->engine.evalPlotPointFast(x_mid, st->deg_mode, &y_mid, pass) &&
                                              fabs(y_mid) < 1e30;
                                if (mid_ok && y_mid > lo && y_mid < hi) {
                                    /* Smooth monotonic steep curve (e.g. ln(x), exp(x), 1/x^2): connect via midpoint */
                                    drawClippedMathSegment(disp, prev_x, prev_y, x_mid, y_mid,
                                                           x_min, x_max, y_min, y_max,
                                                           x_scale, y_scale, col, thick);
                                    drawClippedMathSegment(disp, x_mid, y_mid, cur_x, cur_y,
                                                           x_min, x_max, y_min, y_max,
                                                           x_scale, y_scale, col, thick);
                                } else {
                                    /* Pole or jump discontinuity: never bridge across pole; extend visible branches */
                                    drawPoleBranch(disp, st->engine, pass, st->deg_mode,
                                                   prev_x, prev_y, cur_x, cur_y,
                                                   x_min, x_max, y_min, y_max,
                                                   x_scale, y_scale, col, thick);
                                    drawPoleBranch(disp, st->engine, pass, st->deg_mode,
                                                   cur_x, cur_y, prev_x, prev_y,
                                                   x_min, x_max, y_min, y_max,
                                                   x_scale, y_scale, col, thick);
                                }
                            } else {
                                bool opp_sides = ((prev_y > y_max && cur_y < y_min) ||
                                                  (prev_y < y_min && cur_y > y_max));
                                if (!opp_sides && ady < 3.0 * y_span) {
                                    drawClippedMathSegment(disp, prev_x, prev_y, cur_x, cur_y,
                                                           x_min, x_max, y_min, y_max,
                                                           x_scale, y_scale, col, thick);
                                }
                            }
                        }
                    } else {
                        drawClippedMathSegment(disp, cur_x, cur_y, cur_x, cur_y,
                                               x_min, x_max, y_min, y_max,
                                               x_scale, y_scale, col, thick);
                    }
                }

                has_prev = cur_ok;
                prev_side = side;
                prev_py = py;
            }

            /* Domain boundary / domain-asymptote refined endpoints */
            int ecnt = pdata.edge_count;
            if (ecnt > CALC_PLOT_MAX_EDGES) ecnt = CALC_PLOT_MAX_EDGES;
            for (int e = 0; e < ecnt; e++) {
                drawClippedMathSegment(disp,
                                       pdata.samples.edges[e].x0, pdata.samples.edges[e].y0,
                                       pdata.samples.edges[e].x1, pdata.samples.edges[e].y1,
                                       x_min, x_max, y_min, y_max,
                                       x_scale, y_scale, col, thick);
            }
        }

    }

    /* Corner labels on subtle white backing boxes for crisp legibility */
    if constexpr (!kCompact) {
        char sy0[16], sy1[16];
        formatCompactNum(y_min, sy0, sizeof(sy0));
        formatCompactNum(y_max, sy1, sizeof(sy1));
        char ylbl[44];
        snprintf(ylbl, sizeof(ylbl), "y:[%s,%s]", sy0, sy1);
        int yw = disp->measure_text_px(ylbl, 8);
        if (yw > 120) yw = 120;
        disp->draw_rect(1, PLOT_Y0 + 1, yw + 3, 10, -1, UI_COL_WHITE);
        disp->draw_text_clipped(3, PLOT_Y0 + 2, yw, 8, UI_COL_MUTED, -1, ylbl);

        char sx0[16], sx1[16];
        formatCompactNum(x_min, sx0, sizeof(sx0));
        formatCompactNum(x_max, sx1, sizeof(sx1));
        char xlbl[44];
        snprintf(xlbl, sizeof(xlbl), "x:[%s,%s]", sx0, sx1);
        int xw = disp->measure_text_px(xlbl, 8);
        if (xw > 120) xw = 120;
        int bx = PLOT_X1 - xw - 4;
        disp->draw_rect(bx, PLOT_Y1 - 10, xw + 3, 10, -1, UI_COL_WHITE);
        disp->draw_text_clipped(bx + 2, PLOT_Y1 - 9, xw, 8, UI_COL_MUTED, -1, xlbl);

        /* Bottom-left grayscale swatch legend for active curves */
        int max_lx = bx - 3;
        int active_n = activePlotCount(st);
        if (active_n > 0 && max_lx > 20) {
            if (active_n == 1) {
                int s = firstActivePlotSlot(st);
                snprintf(st->scratch, sizeof(st->scratch), "f%d=%s", s + 1, st->plot_expr[s]);
                int fw = disp->measure_text_px(st->scratch, 8);
                if (fw > max_lx - 12) fw = max_lx - 12;
                if (fw > 8) {
                    disp->draw_rect(1, PLOT_Y1 - 10, fw + 12, 10, -1, UI_COL_WHITE);
                    drawCurveSwatch(disp, 3, PLOT_Y1 - 8, s, true);
                    disp->draw_text_clipped(11, PLOT_Y1 - 9, fw, 8, UI_COL_MUTED, -1, st->scratch);
                }
            } else {
                disp->draw_rect(1, PLOT_Y1 - 10, active_n * 23 + 1, 10, -1, UI_COL_WHITE);
                drawTraceLegend(disp, st, false);
            }
        }
    }

    /* Error card if all enabled curves failed */
    {
        bool any_valid = false;
        bool any_pending = false;
        const char *first_err = NULL;
        for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
            if (!plotSlotEnabled(st, s)) continue;
            if (plotSlotPending(st, s)) any_pending = true;
            else if (st->plot_data[s].valid) any_valid = true;
            else if (first_err == NULL && st->plot_data[s].err_msg[0] != '\0') {
                first_err = st->plot_data[s].err_msg;
            }
        }
        if (!any_valid && !any_pending && first_err != NULL && st->popup == POPUP_NONE) {
            const int ew = kCompact ? (LCD_PIX_W - 8) : 212;
            const int eh = kCompact ? 26 : 42;
            const int ex = (LCD_PIX_W - ew) / 2;
            const int ey = PLOT_Y0 + (PLOT_H - eh) / 2;
            disp->draw_round_rect(ex, ey, ew, eh, UI_COL_INK, UI_COL_WHITE);
            disp->draw_text_centered(ex + 3, ey + (kCompact ? 4 : 7), ew - 6, kCompact ? 8 : 12, UI_COL_INK, -1, localizeUiMsg(first_err));
            char ehint[48];
            snprintf(ehint, sizeof(ehint), ui_tr("Press [%s] / [F5] to edit", "按 [%s] / [F5] 编辑"),
                     flint::pal::keymap::labels().symb);
            drawUiCentered(disp, ex + 3, ey + (kCompact ? 14 : 24), ey + (kCompact ? 14 : 23), ew - 6,
                           UI_COL_MUTED, -1, ehint);
        }
    }

    /* Transient toast on Plot (e.g. Root / Min / Max / Intersect / Slope result) */
    if (!st->plot_pending && st->popup == POPUP_NONE &&
        st->toast_until_ms != 0U && (int32_t)(flint::pal::os::ticks_ms() - st->toast_until_ms) < 0) {
        const bool zt = UI_Display::hasNonAscii(st->toast_msg);
        int tw = disp->measure_text_px(st->toast_msg, zt ? 12 : 8) + 14;
        if (tw < 92) tw = 92;
        if (tw > 240) tw = 240;
        int tx = (LCD_PIX_W - tw) / 2;
        disp->draw_round_rect(tx, 18, tw, 14, UI_COL_INK, UI_COL_INK);
        disp->draw_text_centered(tx + 4, zt ? 19 : 21, tw - 8, zt ? 12 : 8, UI_COL_WHITE, -1, st->toast_msg);
    }

    /* Busy badge during Giac fallback sampling */
    if (st->plot_pending || (st->engine.isBusy() && st->popup != POPUP_INTEGRAL)) {
        static const char *const kPlotBusyEn[3] = {
            "Plotting.   [ON] Cancel",
            "Plotting..  [ON] Cancel",
            "Plotting... [ON] Cancel"
        };
        static const char *const kPlotBusyZh[3] = {
            "绘图中.   按 [ON] 取消",
            "绘图中..  按 [ON] 取消",
            "绘图中... 按 [ON] 取消"
        };
        const char *pb = (ui_is_zh() ? kPlotBusyZh : kPlotBusyEn)[st->busy_anim % 3U];
        const int bw = kCompact ? (LCD_PIX_W - 8) : 186;
        const int bx = (LCD_PIX_W - bw) / 2;
        const int by = PLOT_Y0 + 4;
        if constexpr (!kCompact) disp->draw_round_rect(bx + 1, by + 1, bw, 16, -1, UI_COL_BORDER);
        disp->draw_round_rect(bx, by, bw, kCompact ? 12 : 16, UI_COL_INK, UI_COL_WHITE);
        drawUiCentered(disp, bx + 4, by + (kCompact ? 2 : 4), by + 2, bw - 8, UI_COL_INK, -1, pb);
    }

    disp->resetClip();
}

static void drawSysPixelSeg(UI_Display *disp, int x0, int y0, int x1, int y1, uint8_t col) {
    int dx = abs(x1 - x0), sx = (x0 < x1) ? 1 : -1;
    int dy = -abs(y1 - y0), sy = (y0 < y1) ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        disp->draw_point((uint32_t)x0, (uint32_t)y0, col);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

static void drawSysDashedHline(UI_Display *disp, int x0, int x1, int y, uint8_t col) {
    for (int x = x0; x <= x1; x += 4) {
        disp->draw_point((uint32_t)x, (uint32_t)y, col);
        if (x + 1 <= x1) disp->draw_point((uint32_t)(x + 1), (uint32_t)y, col);
    }
}

static void drawSysPlotCanvas(UI_Display *disp, CalcState *st) {
    if (st == NULL || st->sys_plot == NULL) return;
    const SysPlotSession *sp = st->sys_plot;

    disp->setClip(PLOT_X0, PLOT_Y0, PLOT_X1, PLOT_Y1);
    disp->draw_box(PLOT_X0, PLOT_Y0, PLOT_X1, PLOT_Y1, -1, UI_COL_WHITE);

    if (sp->kind == SYSPLOT_BODE) {
        const SysBodeData &bd = sp->bode;
        const int x0 = 2, x1 = LCD_PIX_W - 3;
        const int pw = x1 - x0;
        const int m_y0 = PLOT_Y0 + 1;
        const int m_y1 = PLOT_Y0 + (PLOT_H / 2) - 2; /* Magnitude pane */
        const int p_y0 = m_y1 + 4;
        const int p_y1 = PLOT_Y1 - 1;                /* Phase pane */
        const int div_y = m_y1 + 2;
        const double lspan = bd.log_w_max - bd.log_w_min;

        /* Logarithmic vertical decade grid lines across both panes */
        int dec_lo = (int)ceil(bd.log_w_min);
        int dec_hi = (int)floor(bd.log_w_max);
        for (int d = dec_lo; d <= dec_hi; d++) {
            double frac = ((double)d - bd.log_w_min) / lspan;
            int gx = x0 + fastPlotRound(frac * (double)pw);
            if (gx >= x0 && gx <= x1) {
                if constexpr (kIsMono1) {
                    for (int y = m_y0; y <= m_y1; y += 3) disp->draw_point((uint32_t)gx, (uint32_t)y, UI_COL_INK);
                    for (int y = p_y0; y <= p_y1; y += 3) disp->draw_point((uint32_t)gx, (uint32_t)y, UI_COL_INK);
                } else {
                    disp->draw_vline(gx, m_y0, m_y1, UI_COL_PILL_BG);
                    disp->draw_vline(gx, p_y0, p_y1, UI_COL_PILL_BG);
                }
                char dlbl[10];
                snprintf(dlbl, sizeof(dlbl), "1e%d", d);
                int tw = disp->measure_text_px(dlbl, 8);
                int lx = gx - tw / 2;
                if (lx < x0) lx = x0;
                if (lx + tw > x1) lx = x1 - tw;
                disp->draw_text_raw(lx, p_y1 - 8, 8, UI_COL_MUTED, -1, dlbl);
            }
        }

        /* Pane divider */
        disp->draw_hline(0, LCD_PIX_W - 1, div_y, UI_COL_BORDER);

        /* Magnitude 0 dB reference line */
        double mspan = (double)(bd.mag_max_db - bd.mag_min_db);
        if (mspan < 1.0) mspan = 1.0;
        if (0.0 >= bd.mag_min_db && 0.0 <= bd.mag_max_db) {
            int y0db = m_y0 + fastPlotRound(((double)bd.mag_max_db / mspan) * (double)(m_y1 - m_y0));
            drawSysDashedHline(disp, x0, x1, y0db, UI_COL_MUTED);
        }

        /* Phase -180 deg reference line */
        double pspan = (double)(bd.ph_max_deg - bd.ph_min_deg);
        if (pspan < 1.0) pspan = 1.0;
        if (-180.0 >= bd.ph_min_deg && -180.0 <= bd.ph_max_deg) {
            int y180 = p_y0 + fastPlotRound((((double)bd.ph_max_deg + 180.0) / pspan) * (double)(p_y1 - p_y0));
            drawSysDashedHline(disp, x0, x1, y180, UI_COL_MUTED);
        }

        /* Plot Magnitude & Phase curves */
        int prev_x = -1, prev_my = -1, prev_py = -1;
        for (int i = 0; i < SYS_BODE_N; i++) {
            int px = x0 + fastPlotRound(((double)i / (double)(SYS_BODE_N - 1)) * (double)pw);
            int my = m_y0 + fastPlotRound((((double)bd.mag_max_db - (double)bd.mag_db[i]) / mspan) * (double)(m_y1 - m_y0));
            int py = p_y0 + fastPlotRound((((double)bd.ph_max_deg - (double)bd.phase_deg[i]) / pspan) * (double)(p_y1 - p_y0));
            if (my < m_y0) my = m_y0;
            if (my > m_y1) my = m_y1;
            if (py < p_y0) py = p_y0;
            if (py > p_y1) py = p_y1;
            if (prev_x >= 0) {
                drawSysPixelSeg(disp, prev_x, prev_my, px, my, UI_COL_INK);
                drawSysPixelSeg(disp, prev_x, prev_py, px, py, UI_COL_INK);
            }
            prev_x = px;
            prev_my = my;
            prev_py = py;
        }

        /* Synchronized trace vertical line & curve markers */
        int ti = sp->trace_idx;
        if (ti < 0) ti = 0;
        if (ti >= SYS_BODE_N) ti = SYS_BODE_N - 1;
        int tx = x0 + fastPlotRound(((double)ti / (double)(SYS_BODE_N - 1)) * (double)pw);
        int tmy = m_y0 + fastPlotRound((((double)bd.mag_max_db - (double)bd.mag_db[ti]) / mspan) * (double)(m_y1 - m_y0));
        int tpy = p_y0 + fastPlotRound((((double)bd.ph_max_deg - (double)bd.phase_deg[ti]) / pspan) * (double)(p_y1 - p_y0));
        if (tmy < m_y0) tmy = m_y0;
        if (tmy > m_y1) tmy = m_y1;
        if (tpy < p_y0) tpy = p_y0;
        if (tpy > p_y1) tpy = p_y1;
        for (int y = m_y0; y <= m_y1; y += 2) disp->draw_point((uint32_t)tx, (uint32_t)y, UI_COL_MUTED);
        for (int y = p_y0; y <= p_y1; y += 2) disp->draw_point((uint32_t)tx, (uint32_t)y, UI_COL_MUTED);
        disp->draw_rect(tx - 2, tmy - 2, 5, 5, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(tx - 2, tpy - 2, 5, 5, UI_COL_INK, UI_COL_WHITE);

        /* Corner labels + PM/GM margin pill */
        snprintf(st->scratch, sizeof(st->scratch), "dB[%+.0f..%+.0f]", (double)bd.mag_min_db, (double)bd.mag_max_db);
        disp->draw_text_raw(x0 + 1, m_y0, 8, UI_COL_MUTED, -1, st->scratch);
        disp->draw_text_raw(x0 + 1, p_y0, 8, UI_COL_MUTED, -1, "Ph(deg)");
        if (bd.has_pm || bd.has_gm) {
            if (bd.has_pm && bd.has_gm) {
                snprintf(st->scratch, sizeof(st->scratch), "PM%.0f GM%.1f", bd.pm_deg, bd.gm_db);
            } else if (bd.has_pm) {
                snprintf(st->scratch, sizeof(st->scratch), "PM %.1fdeg", bd.pm_deg);
            } else {
                snprintf(st->scratch, sizeof(st->scratch), "GM %.1fdB", bd.gm_db);
            }
            int mw = disp->measure_text_px(st->scratch, 8) + 4;
            disp->draw_round_rect(x1 - mw, m_y0, mw, 10, UI_COL_BORDER, UI_COL_SURFACE);
            disp->draw_text_raw(x1 - mw + 2, m_y0 + 1, 8, UI_COL_INK, -1, st->scratch);
        }
        disp->resetClip();
        return;
    }

    /* Common 1:1 complex plane mapping for Root Locus & Nyquist */
    double xmin = sp->plane_xmin, xmax = sp->plane_xmax;
    double ymin = sp->plane_ymin, ymax = sp->plane_ymax;
    if (!(xmax > xmin) || !(ymax > ymin)) {
        xmin = -5.0; xmax = 5.0; ymin = -2.0; ymax = 2.0;
    }
    double x_scale = (double)(PLOT_W - 1) / (xmax - xmin);
    double y_scale = (double)(PLOT_H - 1) / (ymax - ymin);
    auto mapX = [&](double v) -> int { return PLOT_X0 + fastPlotRound((v - xmin) * x_scale); };
    auto mapY = [&](double v) -> int { return PLOT_Y0 + fastPlotRound((ymax - v) * y_scale); };

    if (0.0 >= ymin && 0.0 <= ymax) {
        int ay = mapY(0.0);
        disp->draw_hline(PLOT_X0, PLOT_X1, ay, UI_COL_BORDER);
    }
    if (0.0 >= xmin && 0.0 <= xmax) {
        int ax = mapX(0.0);
        disp->draw_vline(ax, PLOT_Y0, PLOT_Y1, UI_COL_BORDER);
    }

    if (sp->kind == SYSPLOT_RLOCUS) {
        const SysRlocusData &rl = sp->rlocus;
        static constexpr uint8_t kBranchCol[4] = {
            kIsMono1 ? UI_COL_INK : 0,
            kIsMono1 ? UI_COL_INK : 68,
            kIsMono1 ? UI_COL_INK : 102,
            kIsMono1 ? UI_COL_INK : 136,
        };

        for (int b = 0; b < rl.n_branches; b++) {
            uint8_t col = kBranchCol[b & 3];
            for (int s = 1; s < SYS_RL_STEPS; s++) {
                double x0 = (double)rl.re[s - 1][b], y0 = (double)rl.im[s - 1][b];
                double x1 = (double)rl.re[s][b],     y1 = (double)rl.im[s][b];
                if (!isfinite(x0) || !isfinite(y0) || !isfinite(x1) || !isfinite(y1)) continue;
                drawClippedMathSegment(disp, x0, y0, x1, y1, xmin, xmax, ymin, ymax,
                                       x_scale, y_scale, col, (b == sp->rl_branch));
            }
        }

        for (int i = 0; i < rl.n_poles; i++) {
            int px = mapX(rl.poles[i].re), py = mapY(rl.poles[i].im);
            if (px >= PLOT_X0 - 3 && px <= PLOT_X1 + 3 && py >= PLOT_Y0 - 3 && py <= PLOT_Y1 + 3) {
                for (int d = -2; d <= 2; d++) {
                    disp->draw_point((uint32_t)(px + d), (uint32_t)(py + d), UI_COL_INK);
                    disp->draw_point((uint32_t)(px + d), (uint32_t)(py - d), UI_COL_INK);
                }
            }
        }

        for (int i = 0; i < rl.n_zeros; i++) {
            int px = mapX(rl.zeros[i].re), py = mapY(rl.zeros[i].im);
            if (px >= PLOT_X0 - 3 && px <= PLOT_X1 + 3 && py >= PLOT_Y0 - 3 && py <= PLOT_Y1 + 3) {
                disp->draw_round_rect(px - 2, py - 2, 5, 5, UI_COL_INK, UI_COL_WHITE);
            }
        }

        int ti = sp->trace_idx;
        if (ti < 0) ti = 0;
        if (ti >= SYS_RL_STEPS) ti = SYS_RL_STEPS - 1;
        for (int b = 0; b < rl.n_branches; b++) {
            int px = mapX((double)rl.re[ti][b]);
            int py = mapY((double)rl.im[ti][b]);
            if (px >= PLOT_X0 && px <= PLOT_X1 && py >= PLOT_Y0 && py <= PLOT_Y1) {
                if (b == sp->rl_branch) {
                    disp->draw_rect(px - 3, py - 3, 7, 7, UI_COL_INK, UI_COL_WHITE);
                    disp->draw_rect(px - 1, py - 1, 3, 3, -1, UI_COL_INK);
                } else {
                    disp->draw_rect(px - 1, py - 1, 3, 3, -1, UI_COL_INK);
                }
            }
        }

        drawUiRaw(disp, 3, PLOT_Y0 + 1, PLOT_Y0, UI_COL_MUTED, -1,
                  ui_tr("RLocus (x:P o:Z)", "根轨迹 (x:极 o:零)"));
        if (rl.has_kcrit) {
            snprintf(st->scratch, sizeof(st->scratch), "Kcr=%.3g", rl.k_crit);
            int kw = disp->measure_text_px(st->scratch, 8) + 4;
            disp->draw_round_rect(PLOT_X1 - kw - 1, PLOT_Y1 - 11, kw, 10, UI_COL_BORDER, UI_COL_SURFACE);
            disp->draw_text_raw(PLOT_X1 - kw + 1, PLOT_Y1 - 10, 8, UI_COL_INK, -1, st->scratch);
        }
    } else {
        const SysNyquistData &nq = sp->nyq;

        const int segs = 48;
        for (int k = 0; k < segs; k++) {
            if constexpr (kIsMono1) {
                if (k & 1) continue;
            }
            double a0 = (2.0 * 3.14159265358979323846 * (double)k) / (double)segs;
            double a1 = (2.0 * 3.14159265358979323846 * (double)(k + 1)) / (double)segs;
            drawClippedMathSegment(disp, cos(a0), sin(a0), cos(a1), sin(a1),
                                   xmin, xmax, ymin, ymax, x_scale, y_scale,
                                   kIsMono1 ? UI_COL_INK : UI_COL_PILL_BG, false);
        }

        for (int i = 1; i < SYS_NYQ_N; i++) {
            if ((i & 1) != 0) continue;
            if (!nq.finite[i - 1] || !nq.finite[i]) continue;
            drawClippedMathSegment(disp, (double)nq.re[i - 1], -(double)nq.im[i - 1],
                                   (double)nq.re[i], -(double)nq.im[i],
                                   xmin, xmax, ymin, ymax, x_scale, y_scale,
                                   kIsMono1 ? UI_COL_INK : 136, false);
        }

        for (int i = 1; i < SYS_NYQ_N; i++) {
            if (!nq.finite[i - 1] || !nq.finite[i]) continue;
            drawClippedMathSegment(disp, (double)nq.re[i - 1], (double)nq.im[i - 1],
                                   (double)nq.re[i], (double)nq.im[i],
                                   xmin, xmax, ymin, ymax, x_scale, y_scale, UI_COL_INK, true);
        }

        int cx = mapX(-1.0), cy = mapY(0.0);
        if (cx >= PLOT_X0 && cx <= PLOT_X1 && cy >= PLOT_Y0 && cy <= PLOT_Y1) {
            disp->draw_hline(cx - 3, cx + 3, cy, UI_COL_INK);
            disp->draw_vline(cx, cy - 3, cy + 3, UI_COL_INK);
            disp->draw_text_raw(cx - 8, cy + 4, 8, UI_COL_INK, -1, "-1");
        }

        int ti = sp->trace_idx;
        if (ti < 0) ti = 0;
        if (ti >= SYS_NYQ_N) ti = SYS_NYQ_N - 1;
        if (nq.finite[ti]) {
            int tx = mapX((double)nq.re[ti]), ty = mapY((double)nq.im[ti]);
            if (tx >= PLOT_X0 && tx <= PLOT_X1 && ty >= PLOT_Y0 && ty <= PLOT_Y1) {
                disp->draw_rect(tx - 2, ty - 2, 5, 5, UI_COL_INK, UI_COL_WHITE);
            }
        }
        drawUiRaw(disp, 3, PLOT_Y0 + 1, PLOT_Y0, UI_COL_MUTED, -1,
                  ui_tr("Nyquist (+:(-1,0))", "奈氏图 (+:(-1,0))"));
    }

    disp->resetClip();
}

static void drawSymbView(UI_Display *disp, CalcState *st) {
    disp->setClip(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1);
    disp->draw_box(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1, -1, UI_COL_WHITE);

    for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
        int ry = UI_CONTENT_Y + (kCompact ? 1 : 3) + s * (kCompact ? 11 : 19);
        bool sel = (s == st->symb_sel);
        bool en = plotSlotEnabled(st, s);
        if (sel) {
            disp->draw_round_rect(kCompact ? 1 : 3, ry, LCD_PIX_W - (kCompact ? 2 : 6), kCompact ? 10 : 17, UI_COL_INK, UI_COL_SURFACE);
            disp->draw_rect(kCompact ? 2 : 4, ry + 2, 2, kCompact ? 6 : 13, -1, UI_COL_INK);
        } else {
            disp->draw_hline(kCompact ? 2 : 6, LCD_PIX_W - (kCompact ? 3 : 7), ry + (kCompact ? 10 : 18), kLightDivCol);
        }

        /* Checkbox [x] / [ ] */
        disp->draw_rect(kCompact ? 5 : 9, ry + (kCompact ? 2 : 4), kCompact ? 7 : 9, kCompact ? 7 : 9, UI_COL_INK, en ? UI_COL_INK : UI_COL_WHITE);
        if (en && !kCompact) {
            disp->draw_char_ascii(11, ry + 5, 'x', 8, UI_COL_WHITE, -1);
        }

        /* 6x6 swatch */
        if constexpr (!kCompact) drawCurveSwatch(disp, 22, ry + 6, s, en);

        /* f1..f4 label */
        char flbl[6];
        snprintf(flbl, sizeof(flbl), "f%d:", s + 1);
        disp->draw_text_raw(kCompact ? 14 : 31, ry + (kCompact ? 1 : 3), kCompact ? 8 : 12, UI_COL_INK, -1, flbl);

        /* Status badge on right */
        const char *badge = "";
        if (st->plot_expr[s][0] != '\0') {
            if (plotSlotPending(st, s)) badge = "...";
            else if (st->plot_data[s].err_msg[0] != '\0' && !st->plot_data[s].valid) badge = ui_tr("!Err", "!错");
            else if (st->plot_data[s].is_implicit || strchr(st->plot_expr[s], '=') != NULL) badge = "eq";
        }
        const bool zb = UI_Display::hasNonAscii(badge);
        int bw = badge[0] ? (disp->measure_text_px(badge, zb ? 12 : 8) + 4) : 0;
        if (bw > 0) {
            disp->draw_text_raw(LCD_PIX_W - 6 - bw, ry + (zb ? 3 : 5), zb ? 12 : 8, UI_COL_MUTED, -1, badge);
        }

        int expr_x = kCompact ? 34 : 50;
        int expr_w = LCD_PIX_W - expr_x - (kCompact ? 4 : 8) - bw;
        if (st->plot_expr[s][0] != '\0') {
            disp->draw_text_clipped(expr_x, ry + (kCompact ? 1 : 3), expr_w, kCompact ? 8 : 12,
                                    en ? UI_COL_INK : UI_COL_MUTED, -1, st->plot_expr[s]);
        } else {
            drawUiClipped(disp, expr_x, ry + (kCompact ? 1 : 5), ry + (kCompact ? 1 : 3), expr_w, UI_COL_BORDER, -1, ui_tr("(empty)", "(空)"));
        }
    }

    /* Bottom hint bar inside Symb content area (y=94..107) */
    if constexpr (!kCompact) {
        disp->draw_hline(4, LCD_PIX_W - 5, UI_CONTENT_Y + 80, UI_COL_BORDER);
        drawUiCentered(disp, 4, UI_CONTENT_Y + 83, UI_CONTENT_Y + 82, LCD_PIX_W - 8, UI_COL_MUTED, -1,
                       ui_tr("ENTER:Edit  F2:Chk  F4:Win  F5/PLOT:Draw",
                             "ENTER:编辑  F2:启用  F4:窗口  F5:绘图"));
    }

    /* Inline edit box overlay when editing selected slot */
    if (st->plot_editing_fx) {
        int mx, my, mw, mh;
        calcPopupBox(8, 32, 240, 54, mx, my, mw, mh);

        if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, kCompact ? 10 : 13, -1, UI_COL_INK);
        snprintf(st->scratch, sizeof(st->scratch),
                 ui_tr("Edit f%d(x) or F(x,y)=0", "编辑 f%d(x) 或隐式方程 F(x,y)=0"),
                 st->plot_edit_slot + 1);
        drawUiRaw(disp, mx + (kCompact ? 4 : 6), kCompact ? (my + 2) : (my + 4), my + 1, UI_COL_WHITE, -1, st->scratch);

        const int ed_y = my + (kCompact ? 12 : 18);
        const int ed_h = kCompact ? 13 : 16;
        const int vis_chars = kCompact ? ((mw - 16) / 6) : 36;
        drawEditorBox(disp, &st->plot_edit, st->ink,
                      mx + (kCompact ? 4 : 6), ed_y, mw - (kCompact ? 8 : 12), ed_h,
                      mx + (kCompact ? 7 : 10), ed_y + 2, vis_chars,
                      true, st->cursor_visible);

        disp->setClip(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1);
        drawUiCentered(disp, mx + 4, kCompact ? (my + mh - 10) : (my + 39),
                       kCompact ? (my + mh - 11) : (my + 38), mw - 8, UI_COL_MUTED, -1,
                       kCompact ? ui_tr("OK:Save F3:y F4:=", "确定:存 F3:y F4:=")
                                : ui_tr("[ENTER] Save   [F3] y   [F4] =", "[ENTER] 保存   [F3] y   [F4] ="));
    }

    disp->resetClip();
}

// A narrow table still has room for more than three or four digits.
// Never clip an exponent: reduce precision, not the right-hand end.
static void tableNumber(double v, char *buf, size_t cap, int digits = 9) {
    if (!isfinite(v)) { copyStrSafe(buf, cap, "undef"); return; }
    if (v == 0.0 && digits != 17) { copyStrSafe(buf, cap, "0"); return; }
    char value[32];
    calc_decimal::format(value, v, digits);
    if (strlen(value) >= cap) calc_decimal::format(value, v, 5);
    copyStrSafe(buf, cap, value);
}

static void formatTableValue(const CalcState *st, int slot, double x, char *buf, size_t cap,
                             int digits = 9) {
    if (plotSlotPending(st, slot)) {
        copyStrSafe(buf, cap, "...");
        return;
    }
    if (st->plot_data[slot].is_implicit || st->engine.isImplicitPlot(slot)) {
        copyStrSafe(buf, cap, "eq");
        return;
    }
    double y;
    if (plotEvalAtX(st, slot, x, &y)) {
        if (!plotRpnReady(st, slot) && !(slot == st->measured_slot && x == st->measured_x)) {
            *buf++ = '~';
            --cap;
        }
        tableNumber(y, buf, cap, digits);
    } else if (!plotRpnReady(st, slot) &&
               (!st->plot_data[slot].valid || x < st->plot_data[slot].x_min ||
                x > st->plot_data[slot].x_max)) {
        copyStrSafe(buf, cap, "--");
    } else {
        copyStrSafe(buf, cap, "undef");
    }
}

// One row at full binary64 display precision. Keep the interpolation
// marker: extra display digits never improve the underlying plot samples.
static void drawTableDetail(UI_Display *disp, CalcState *st, bool moved) {
    const double x = tableX(st);
    static const char *const names[] = {"x", "dx", "f1", "f2", "f3", "f4"};
    static_assert(CALC_PLOT_SLOTS == 4, "row labels");
    disp->setClip(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1);
    if (!moved) {
        disp->draw_rect(0, UI_CONTENT_Y, LCD_PIX_W, UI_CONTENT_H, -1, UI_COL_WHITE);
        if constexpr (!kCompact) {
            disp->draw_hline(4, LCD_PIX_W-5, UI_CONTENT_Y+81, UI_COL_BORDER);
            drawUiCentered(disp, 0, UI_CONTENT_Y+85, UI_CONTENT_Y+84, LCD_PIX_W, UI_COL_MUTED, -1,
                           ui_tr("~ interp.  eq implicit  -- out of view",
                                 "~ 插值   eq 隐函数   -- 视口外"));
        }
    }
    const int row_h = kCompact ? 8 : 13;
    const int val_x = kCompact ? 22 : 38;
    for (int i=0; i<CALC_PLOT_SLOTS+2; ++i) {
        const int slot = i-2, y = UI_CONTENT_Y + (kCompact ? 0 : 1) + i * row_h;
        const bool on = slot < 0 || plotSlotEnabled(st, slot);
        const bool selected = slot == st->table_fn && slot >= 0;
        if (moved && (i == 1 || !on)) continue;
        const int bg = selected ? UI_COL_INK : (i & 1) ? UI_COL_ALT_ROW : UI_COL_WHITE;
        const int fg = selected ? UI_COL_WHITE : on ? UI_COL_INK : UI_COL_MUTED;
        int left = moved ? (kCompact ? 20 : 36) : 0;
        disp->draw_rect(left, y, LCD_PIX_W-left, row_h, -1, bg);
        if (!moved) disp->draw_text_raw(kCompact ? 2 : 6, y + (kCompact ? 0 : 2), 8, fg, -1, names[i]);
        char value[32];
        if (slot < 0) tableNumber(i ? tableStep(st) : x, value, sizeof(value), 17);
        else if (on) formatTableValue(st, slot, x, value, sizeof(value), 17);
        else copyStrSafe(value, sizeof(value), "-");
        disp->draw_text_clipped(val_x, y + (kCompact ? 0 : 2), LCD_PIX_W - val_x - 2, 8, fg, -1, value);
    }
    disp->resetClip();
}

static void drawTableView(UI_Display *disp, CalcState *st, int delta = 0) {
    if (st->table_detail) {
        drawTableDetail(disp, st, delta != 0);
        return;
    }
    disp->setClip(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1);
    const int y0 = UI_CONTENT_Y + (kCompact ? 10 : 15), h = kCompact ? 11 : 13;
    if (delta && !disp->moveScanlines(y0 + (delta > 0 ? h : 0),
                                     y0 + (delta < 0 ? h : 0), (TABLE_VIS_ROWS - 1) * h))
        delta = 0;
    int active_slots[CALC_PLOT_SLOTS];
    int active_n = 0;
    for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
        if (plotSlotEnabled(st, s)) active_slots[active_n++] = s;
    }
    if (active_n == 0) {
        disp->draw_rect(0, UI_CONTENT_Y, LCD_PIX_W, UI_CONTENT_H, -1, UI_COL_WHITE);
        disp->resetClip();
        return;
    }
    int max_off = (active_n > 2) ? (active_n - 2) : 0;
    if (st->table_col_offset < 0) st->table_col_offset = 0;
    if (st->table_col_offset > max_off) st->table_col_offset = max_off;

    int slotA = active_slots[st->table_col_offset];
    bool has_B = (st->table_col_offset + 1 < active_n);
    int slotB = has_B ? active_slots[st->table_col_offset + 1] : -1;

    int col_x = kCompact ? 2 : 4;
    int col_f1 = kCompact ? (has_B ? 42 : 56) : (has_B ? 84 : 112);
    int col_f2 = kCompact ? 86 : 170;

    if (!delta) {
        // Header + visible rows cover the rest of the content.
        disp->draw_hline(0, LCD_PIX_W - 1, y0 - 1, UI_COL_WHITE);
        disp->draw_rect(0, y0 + TABLE_VIS_ROWS * h, LCD_PIX_W,
                        UI_CONTENT_Y + UI_CONTENT_H - y0 - TABLE_VIS_ROWS * h,
                        -1, UI_COL_WHITE);
        /* Column header row (y=14..26) */
        disp->draw_box(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + 12, -1, UI_COL_SURFACE);
        disp->draw_hline(0, LCD_PIX_W - 1, UI_CONTENT_Y + 13, UI_COL_BORDER);
        drawUiRaw(disp, col_x + 4, UI_CONTENT_Y + 3, UI_CONTENT_Y + 1, UI_COL_INK, -1,
                  st->table_digits ? "x" : ui_tr("x-Base", "x-基"));
        if (!st->table_digits)
            disp->draw_text_raw(col_x + 46, UI_CONTENT_Y + 3, 8, UI_COL_MUTED, -1, "[NUM]");

        char hdrA[12];
        snprintf(hdrA, sizeof(hdrA), "f%d(x)", slotA + 1);
        drawCurveSwatch(disp, col_f1 + 4, UI_CONTENT_Y + 4, slotA, true);
        disp->draw_text_clipped(col_f1 + 13, UI_CONTENT_Y + 3, has_B ? 70 : 126, 8, UI_COL_INK, -1, hdrA);
        if (has_B) {
            char hdrB[12];
            snprintf(hdrB, sizeof(hdrB), "f%d(x)", slotB + 1);
            drawCurveSwatch(disp, col_f2 + 4, UI_CONTENT_Y + 4, slotB, true);
            disp->draw_text_clipped(col_f2 + 13, UI_CONTENT_Y + 3, 70, 8, UI_COL_INK, -1, hdrB);
        }

        /* Vertical dividers */
        disp->draw_vline(col_f1, UI_CONTENT_Y, UI_CONTENT_Y + UI_CONTENT_H - 1, UI_COL_BORDER);
        if (has_B) {
            disp->draw_vline(col_f2, UI_CONTENT_Y, UI_CONTENT_Y + UI_CONTENT_H - 1, UI_COL_BORDER);
        }
    }

    // Row colour follows the anchored index, so moving a painted row
    // is pixel-identical to a full redraw, including negative offsets.
    const double step = tableStep(st);
    const double base = st->table_digits ? 0.0 : tableBase(st);
    int first = delta > 0 ? (TABLE_VIS_ROWS - 1) : 0, end = delta < 0 ? 1 : TABLE_VIS_ROWS;
    for (int r = first; r < end; ++r) {
        const int ry = y0 + r*h;
        const int index = st->table_row + r;
        disp->draw_rect(0, ry, LCD_PIX_W, h, -1, (index & 1) ? UI_COL_ALT_ROW : UI_COL_WHITE);
        disp->draw_vline(col_f1, ry, ry + h-1, UI_COL_BORDER);
        if (has_B) disp->draw_vline(col_f2, ry, ry + h-1, UI_COL_BORDER);

        const double xv = tableCoordinate(st->table_x0, step, index);
        char bx[13], b1[14], b2[14];
        if (st->table_digits) tableNumber(xv, bx, sizeof(bx), st->table_digits);
        else tableNumber(xv - base, bx, sizeof(bx));
        formatTableValue(st, slotA, xv, b1, sizeof(b1));
        disp->draw_text_clipped(col_x + 2, ry + 2, col_f1 - col_x - 4, 8, UI_COL_TEXT, -1, bx);
        disp->draw_text_clipped(col_f1 + 4, ry + 2, (has_B ? col_f2 : LCD_PIX_W) - col_f1 - 6, 8, UI_COL_INK, -1, b1);
        if (has_B) {
            formatTableValue(st, slotB, xv, b2, sizeof(b2));
            disp->draw_text_clipped(col_f2 + 4, ry + 2, LCD_PIX_W - col_f2 - 6, 8, UI_COL_TEXT, -1, b2);
        }
    }

    // The fixed pointer marks the row ENTER will send back to Trace.
    if (delta < 0)
        disp->draw_rect(0, y0+h, 4, h, -1, ((st->table_row+1)&1) ? UI_COL_ALT_ROW : UI_COL_WHITE);
    disp->draw_rect(0, y0+2, 4, h-4, -1, UI_COL_INK);
    disp->resetClip();
}

static bool plotForm(CalcPopup popup) {
    return popup == POPUP_PLOT_SETUP || popup == POPUP_NUM_SETUP ||
           popup == POPUP_JUMP_X || popup == POPUP_PLOT_CALC || popup == POPUP_INTEGRAL;
}

static void openPlotAnalysisPopup(CalcState *st) {
    // The menu hides the Trace marker, not the underlying graph. A queued
    // pan, toast, invalid plot or unsettled worker still needs a full redraw.
    const bool clean = canOverlayPlot(st);
    st->popup=POPUP_PLOT_CALC;
    st->popup_sel=0;
    st->dirty_mask=clean ? CALC_DIRTY_TOP|CALC_DIRTY_POPUP|CALC_DIRTY_SOFT : CALC_DIRTY_FULL;
}

static void invalidateModalBody(CalcState *st) {
    // Do not promote a stale, occluded graph if an earlier key in this FIFO
    // batch opened a new dialog, moved the view or showed a validation error.
    if (st->toast_until_ms || (st->dirty_mask & ~(CALC_DIRTY_TOP | CALC_DIRTY_POPUP)))
        st->dirty_mask = CALC_DIRTY_FULL;
    else st->dirty_mask |= CALC_DIRTY_POPUP;
}

static void renderScreen(UI_Display *disp, CalcState *st) {
    if (disp == NULL || !disp->hasBuffer() || st == NULL || st->dirty_mask == 0U) return;

    uint8_t mask = st->dirty_mask;
    st->dirty_mask = 0U;
    if (st->mode == MODE_TABLE && (mask & (CALC_DIRTY_TABLE | CALC_DIRTY_HIST))) {
        const uint8_t digits = tableDigits(st, mask == CALC_DIRTY_TABLE ? st->table_delta : 0);
        if (mask == CALC_DIRTY_TABLE && (digits != st->table_digits ||
            (!digits && tableBand(st->table_row) != tableBand(st->table_row - st->table_delta))))
            mask = CALC_DIRTY_FULL;
        st->table_digits = digits;
    }

    disp->beginFrame();
    if ((mask & CALC_DIRTY_ED) && !(mask & ~(CALC_DIRTY_ED | CALC_DIRTY_TOP)) &&
        st->popup==POPUP_NONE && ((st->mode==MODE_CALC && st->hist_focus<0) ||
                                  (st->mode==MODE_SYMB && st->plot_editing_fx))) {
        int width;
        CalcEditor *ed = activeEditor(st, &width);
        const bool visible = st->cursor_visible && (st->mode==MODE_SYMB || !st->engine.isBusy());
        if (paintEditorDelta(disp, ed, st->ink, width, visible)) {
            disp->endFrame();
            // Do not submit the entire screen between two small changed strips.
            if (mask & CALC_DIRTY_TOP) {
                disp->beginFrame();
                drawTopBar(disp, st);
                disp->endFrame();
            }
            return;
        }
    }
    // The latest dual-view card reserves a fixed result band. Do not
    // reuse surrounding pixels across a pan+flip burst, overlay or job.
    const bool flip=(mask & ~CALC_DIRTY_TOP)==CALC_DIRTY_RESULT;
    const bool pan=(mask & ~CALC_DIRTY_TOP)==CALC_DIRTY_PAN;
    if (st->mode==MODE_CALC && st->popup==POPUP_NONE && !st->toast_until_ms &&
        ((pan && st->hist_focus>=0 && st->hist_focus<st->hist_count) ||
         (flip && st->hist_count>0 && (st->hist_focus<0 || st->hist_focus==st->hist_count-1))) &&
        !st->engine.isBusy()) {
        drawCalcHistory(disp,st,pan,flip);
        disp->endFrame();
        if (mask & CALC_DIRTY_TOP) {
            disp->beginFrame();
            drawTopBar(disp, st);
            disp->endFrame();
        }
        return;
    }
    if ((mask & CALC_DIRTY_PAN) || (st->mode==MODE_CALC && (mask & CALC_DIRTY_RESULT)))
        mask |= CALC_DIRTY_HIST;
    // Leave the title and the input in Both mode untouched. Rendering
    // the input again may displace the panned result from the bounded arena.
    if ((mask & ~CALC_DIRTY_TOP) == CALC_DIRTY_POPUP && st->popup == POPUP_PRETTY &&
        st->pretty_hist_idx >= 0 && st->pretty_hist_idx < st->hist_count) {
        if (mask & CALC_DIRTY_TOP) drawTopBar(disp, st);
        drawPrettyBand(disp, st, st->hist[st->pretty_hist_idx], true);
        disp->endFrame();
        return;
    }
    // Only a single row event against an otherwise clean table is reusable.
    // Key bursts, overlays, unit changes and worker replies take the full path.
    if (mask == CALC_DIRTY_TABLE && st->mode == MODE_TABLE &&
        st->popup == POPUP_NONE && !st->toast_until_ms) {
        drawTableView(disp, st, st->table_delta);
        disp->endFrame();
        return;
    }
    if (mask == CALC_DIRTY_POPUP && st->popup == POPUP_LIST &&
        st->grid.stats == STAT_GRAPH && st->grid.trace.valid &&
        !st->grid.pending && !st->toast_until_ms) {
        stats_view::cursor(disp, st->grid.report, st->grid.point, st->grid.trace, true);
        disp->endFrame();
        return;
    }
    // Movement inside an unchanged opaque overlay cannot affect the hidden
    // graph or history. A completion, dismissal, resize or toast wins instead.
    if ((mask & CALC_DIRTY_POPUP) && !(mask & (CALC_DIRTY_HIST | CALC_DIRTY_ED | CALC_DIRTY_TRACE)) &&
        (st->popup == POPUP_VIEWS || gridPopup(st->popup) || plotForm(st->popup) || picker(st) ||
         st->popup == POPUP_EE || st->popup == POPUP_EE_SOLVE ||
         st->popup == POPUP_SYSPLOT_TF || st->popup == POPUP_SYSPLOT_INFO)) {
        if ((st->popup == POPUP_PLOT_CALC || st->popup == POPUP_INTEGRAL || st->popup == POPUP_JUMP_X) &&
            (mask & CALC_DIRTY_SOFT) && st->marker_x>=0) {
            disp->setClip(PLOT_X0, PLOT_Y0, PLOT_X1, PLOT_Y1);
            markerPixels(disp, st, false);
            disp->resetClip();
            st->marker_x=-1;
        }
        if (mask & CALC_DIRTY_TOP) drawTopBar(disp, st);
        // The Plot Analysis shadow reaches the first softkey scanline.
        if (plotForm(st->popup)) disp->setClip(0, UI_CONTENT_Y, LCD_PIX_W-1, UI_SOFTKEY_Y-1);
        drawCalcPopup(disp, st, true);
        if (plotForm(st->popup)) disp->resetClip();
        if (mask & CALC_DIRTY_SOFT) drawSoftkeyBar(disp, st);
        disp->endFrame();
        return;
    }
    if (st->mode == MODE_CALC) {
        int cur_box_h = calcEditorBoxH(st);
        if (cur_box_h != st->nat_box_h) {
            st->nat_box_h = cur_box_h;
            mask |= (CALC_DIRTY_HIST | CALC_DIRTY_ED);
        }
        if (mask & CALC_DIRTY_TOP) {
            drawTopBar(disp, st);
        }
        // A full-screen formula pan only changes the opaque popup. The
        // narrow history margins remain intact until the next full redraw.
        if ((mask & CALC_DIRTY_HIST) && !(mask == CALC_DIRTY_HIST && st->popup == POPUP_PRETTY)) {
            drawCalcHistory(disp, st);
        }
        if (mask & CALC_DIRTY_ED) {
            bool ed_focused = (st->hist_focus < 0 && st->popup == POPUP_NONE);
            if (st->natural_mode) {
                int box_y = 110 - cur_box_h;
                int ed_y0 = box_y - 1;
                disp->draw_box(0, ed_y0, LCD_PIX_W - 1, CALC_ED_Y1, -1, UI_COL_WHITE);
                st->nat.render(disp, CALC_ED_BOX_X, box_y, CALC_ED_BOX_W, cur_box_h,
                               ed_focused, st->cursor_visible && !st->engine.isBusy());
            } else {
                disp->draw_box(0, CALC_ED_Y0, LCD_PIX_W - 1, CALC_ED_Y1, -1, UI_COL_WHITE);
                drawEditorBox(disp, &st->editor, st->ink,
                              CALC_ED_BOX_X, CALC_ED_BOX_Y, CALC_ED_BOX_W, CALC_ED_BOX_H,
                              CALC_ED_TEXT_X, CALC_ED_TEXT_Y, CALC_ED_VIS_CHARS,
                              ed_focused, st->cursor_visible && !st->engine.isBusy());
            }
        }
        if (st->popup != POPUP_NONE && (mask & (CALC_DIRTY_HIST | CALC_DIRTY_ED))) {
            drawCalcPopup(disp, st);
        }
        if (mask & CALC_DIRTY_SOFT) {
            drawSoftkeyBar(disp, st);
        }
    } else if (mask == CALC_DIRTY_TOP) {
        drawTopBar(disp, st);
    } else {
        double trace_y = NAN;
        drawTopBar(disp, st, &trace_y);
        bool trace_only = st->mode == MODE_PLOT && st->popup == POPUP_NONE &&
                          (mask & ~CALC_DIRTY_TOP) == CALC_DIRTY_TRACE;
        if (trace_only) {
            // Flush the header separately, avoiding the rectangle spanning
            // the entire screen width from the header down to the cursor.
            disp->endFrame();
            disp->beginFrame();
        } else if (st->mode == MODE_SYMB) {
            drawSymbView(disp, st);
        } else if (st->mode == MODE_TABLE) {
            drawTableView(disp, st);
        } else if (st->mode == MODE_SYSPLOT) {
            drawSysPlotCanvas(disp, st);
        } else {
            drawPlotCanvas(disp, st);
        }
        if (st->popup != POPUP_NONE) drawCalcPopup(disp, st);
        else if (st->mode == MODE_PLOT) drawTraceMarker(disp, st, trace_y, trace_only);
        if (!trace_only) drawSoftkeyBar(disp, st);
    }
    if ((mask & CALC_DIRTY_HIST) && st->toast_until_ms &&
        (st->popup != POPUP_NONE || st->mode == MODE_SYMB || st->mode == MODE_TABLE)) {
        // Errors must stay visible above modal forms without closing them.
        const bool zt = UI_Display::hasNonAscii(st->toast_msg);
        disp->resetClip();
        disp->draw_round_rect(8, 16, LCD_PIX_W - 16, zt ? 14 : 13, UI_COL_WHITE, UI_COL_INK);
        disp->draw_text_centered(11, zt ? 17 : 19, LCD_PIX_W - 22, zt ? 12 : 8, UI_COL_WHITE, -1, st->toast_msg);
    }
    disp->endFrame();
}

/* ============================================================================
 * Keymap Translation for Editor Input (Calc Editor & Plot f(x) Editor)
 * ============================================================================ */

static bool handleSimpleCellInput(CalcState *st, char *buf, size_t cap, uint32_t key) {
    int alpha = st->alpha;
    if (buf == NULL || cap < 2U) return false;
    bool shifted = st->shift != 0;
    size_t len = strlen(buf);

    if (key == KEY_BACKSPACE) {
        if (shifted) {
            buf[0] = '\0';
            st->shift = 0;
        } else if (len > 0U) {
            buf[len - 1U] = '\0';
        }
        return true;
    }

    if (!shifted && alpha != 0) {
        char ch = flint::pal::keymap::alpha_char(key, (alpha == 1));
        if (ch != 0) {
            if (len + 1U >= cap) { setToast(st, "Field full"); return true; }
            buf[len] = ch;
            buf[len + 1U] = '\0';
            return true;
        }
    }

    using flint::pal::keymap::CalcAction;
    const CalcAction act = flint::pal::keymap::calc_action(key, shifted);
    const char *ins = NULL;
    if (shifted) {
        switch (act) {
        case CalcAction::ConstPi:    ins = "pi"; break;
        case CalcAction::ConstE:     ins = "e"; break;
        case CalcAction::Sqrt:       ins = "sqrt("; break;
        case CalcAction::ConstImagI: ins = "i"; break;
        default:                     break;
        }
        if (ins != NULL) {
            st->shift = 0;
        } else {
            return false;
        }
    } else {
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
        case CalcAction::Negate:   ins = "-"; break;
        case CalcAction::Sub:      ins = "-"; break;
        case CalcAction::Add:      ins = "+"; break;
        case CalcAction::Mul:      ins = "*"; break;
        case CalcAction::Div:      ins = "/"; break;
        case CalcAction::Fraction: ins = "/"; break;
        case CalcAction::Power:    ins = "^"; break;
        case CalcAction::LParen:   ins = "("; break;
        case CalcAction::RParen:   ins = ")"; break;
        case CalcAction::VarX:     ins = "x"; break;
        default:                   return false;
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

static bool handleEeCellInput(CalcState *st, char *buf, size_t cap, uint32_t key) {
    if (buf == NULL || cap < 2U) return false;
    bool shifted = (st->shift != 0);
    size_t len = strlen(buf);
    const char *extra = NULL;

    using flint::pal::keymap::CalcAction;
    const CalcAction act = flint::pal::keymap::calc_action(key, shifted);
    if (shifted) {
        switch (act) {
        case CalcAction::Equal:    extra = "="; break;
        case CalcAction::LBracket: extra = "["; break;
        case CalcAction::RBracket: extra = "]"; break;
        case CalcAction::Exp:      extra = "exp("; break;
        case CalcAction::LBrace:   extra = "'"; break;
        default:                   break;
        }
        if (extra != NULL) {
            st->shift = 0;
        }
    } else if (st->alpha == 0) {
        switch (act) {
        case CalcAction::Comma:  extra = ","; break;
        case CalcAction::Sin:    extra = "sin("; break;
        case CalcAction::Cos:    extra = "cos("; break;
        case CalcAction::Tan:    extra = "tan("; break;
        case CalcAction::Ln:     extra = "ln("; break;
        case CalcAction::Log10:  extra = "log10("; break;
        case CalcAction::Square: extra = "^2"; break;
        default:                 break;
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
    return handleSimpleCellInput(st, buf, cap, key);
}

/* Returns true if key was handled as text/editing input */
static bool handleEditorKey(CalcState *st, CalcEditor *ed, int vis_chars,
                            uint32_t key, bool allow_auto_ans) {
    bool shifted = (st->shift != 0);

    if (key == KEY_LEFT) {
        if (shifted) {
            ed->cursor = 0;
            editorUpdateScroll(ed, vis_chars);
            st->shift = 0;
        } else {
            editorMoveCursor(ed, -1, vis_chars);
        }
        return true;
    }
    if (key == KEY_RIGHT) {
        if (shifted) {
            ed->cursor = ed->len;
            editorUpdateScroll(ed, vis_chars);
            st->shift = 0;
        } else {
            editorMoveCursor(ed, 1, vis_chars);
        }
        return true;
    }
    if (key == KEY_BACKSPACE) {
        if (shifted) {
            editorClear(ed);
            st->shift = 0;
        } else {
            editorBackspace(ed, vis_chars);
        }
        return true;
    }

    /* Sticky ALPHA mode (when not overridden by one-shot SHIFT) */
    if (!shifted && st->alpha != 0) {
        char ch = flint::pal::keymap::alpha_char(key, (st->alpha == 1));
        if (ch != 0) {
            char tmp[2] = { ch, '\0' };
            if (!editorInsert(ed, tmp, 0, vis_chars)) setToast(st, "Editor full");
            return true;
        }
    }

    using flint::pal::keymap::CalcAction;
    const CalcAction act = flint::pal::keymap::calc_action(key, shifted);
    const char *ins = NULL;
    int back = 0;
    bool auto_ans = false;

    if (shifted) {
        if (act == CalcAction::OpenChars) {
            openCharsPopup(st);
            return true;
        }
        if (act == CalcAction::OpenCas) {
            st->shift = 0;
            st->popup = POPUP_CAS;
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
            st->shift = 0;
            if (ed->len > 0) {
                copyStrSafe(st->clipboard, sizeof(st->clipboard), ed->buf);
                setToast(st, "Copied editor");
            } else if (st->hist_count > 0 && !st->hist[st->hist_count - 1].displayError()) {
                const char *res = st->hist[st->hist_count - 1].visibleResult(st->live_matrix);
                if (strlen(res) >= sizeof(st->clipboard)) {
                    setToast(st, "Result too long - use ans");
                } else {
                    copyStrSafe(st->clipboard, sizeof(st->clipboard), res);
                    setToast(st, "Copied last result");
                }
            } else {
                setToast(st, "Nothing to copy");
            }
            st->dirty_mask |= CALC_DIRTY_TOP;
            return true;
        }
        if (act == CalcAction::Paste) { /* Paste */
            st->shift = 0;
            if (st->clipboard[0] != '\0') {
                if (!editorInsert(ed, st->clipboard, 0, vis_chars)) setToast(st, "Editor full");
            } else {
                setToast(st, "Clipboard empty");
            }
            st->dirty_mask |= CALC_DIRTY_TOP;
            return true;
        }
        if (act == CalcAction::ShowMem) { /* Mem */
            st->shift = 0;
            flint::pal::sysinfo::MemStats ms{};
            flint::pal::sysinfo::get_mem_stats(ms);
            uint32_t used_kb = ms.heap_used_bytes / 1024U;
            uint32_t tot_kb = ms.heap_total_bytes / 1024U;
            uint32_t free_kb = (tot_kb > used_kb) ? (tot_kb - used_kb) : 0U;
            snprintf(st->scratch, sizeof(st->scratch),
                     ui_tr("RAM free: %lu/%lu KB", "剩余内存: %lu/%lu KB"),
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
        case CalcAction::Ans:        ins = "ans";         break;
        default:                     break;
        }
        if (ins != NULL) {
            st->shift = 0;
            if (!editorType(ed, ins, back, vis_chars)) setToast(st, "Editor full");
            return true;
        }
        return false;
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
    case CalcAction::LParen:   ins = "("; break;
    case CalcAction::RParen:   ins = ")"; break;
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
static bool handleNaturalKey(CalcState *st, uint32_t key, bool allow_auto_ans) {
    bool shifted = (st->shift != 0);
    CalcNaturalEditor &nat = st->nat;

    if (key == KEY_LEFT) {
        if (shifted) {
            nat.moveHome();
            st->shift = 0;
        } else {
            nat.moveLeft();
        }
        return true;
    }
    if (key == KEY_RIGHT) {
        if (shifted) {
            nat.moveEnd();
            st->shift = 0;
        } else {
            nat.moveRight();
        }
        return true;
    }
    if (key == KEY_BACKSPACE) {
        if (shifted) {
            clearMainEditor(st);
            st->shift = 0;
        } else {
            nat.backspace();
            syncNatToLinear(st);
        }
        return true;
    }

    if (!shifted && st->alpha != 0) {
        char ch = flint::pal::keymap::alpha_char(key, (st->alpha == 1));
        if (ch != 0) {
            if (!nat.insertChar(ch)) setToast(st, "Editor full");
            else syncNatToLinear(st);
            return true;
        }
    }

    using flint::pal::keymap::CalcAction;
    const CalcAction act = flint::pal::keymap::calc_action(key, shifted);

    if (shifted) {
        if (act == CalcAction::OpenChars) { openCharsPopup(st); return true; }
        if (act == CalcAction::OpenCas) {
            st->shift = 0;
            st->popup = POPUP_CAS;
            st->popup_sel = 0;
            st->dirty_mask = CALC_DIRTY_FULL;
            return true;
        }
        if (act == CalcAction::OpenMatrixGrid) { openGrid(st, true); return true; }
        if (act == CalcAction::OpenListGrid) { openGrid(st, false); return true; }
        if (act == CalcAction::OpenHelp) { openHelpPopup(st); return true; }
        if (act == CalcAction::Copy) { /* Copy */
            st->shift = 0;
            syncNatToLinear(st);
            if (st->editor.len > 0) {
                copyStrSafe(st->clipboard, sizeof(st->clipboard), st->editor.buf);
                setToast(st, "Copied editor");
            } else if (st->hist_count > 0 && !st->hist[st->hist_count - 1].displayError()) {
                const char *res = st->hist[st->hist_count - 1].visibleResult(st->live_matrix);
                if (strlen(res) >= sizeof(st->clipboard)) {
                    setToast(st, "Result too long - use ans");
                } else {
                    copyStrSafe(st->clipboard, sizeof(st->clipboard), res);
                    setToast(st, "Copied last result");
                }
            } else {
                setToast(st, "Nothing to copy");
            }
            st->dirty_mask |= CALC_DIRTY_TOP;
            return true;
        }
        if (act == CalcAction::Paste) { /* Paste */
            st->shift = 0;
            if (st->clipboard[0] != '\0') {
                if (!insertMainEditorParsed(st, st->clipboard)) setToast(st, "Editor full");
            } else {
                setToast(st, "Clipboard empty");
            }
            st->dirty_mask |= CALC_DIRTY_TOP;
            return true;
        }
        if (act == CalcAction::ShowMem) {
            st->shift = 0;
            flint::pal::sysinfo::MemStats ms{};
            flint::pal::sysinfo::get_mem_stats(ms);
            uint32_t used_kb = ms.heap_used_bytes / 1024U;
            uint32_t tot_kb = ms.heap_total_bytes / 1024U;
            uint32_t free_kb = (tot_kb > used_kb) ? (tot_kb - used_kb) : 0U;
            snprintf(st->scratch, sizeof(st->scratch),
                     ui_tr("RAM free: %lu/%lu KB", "剩余内存: %lu/%lu KB"),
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
        case CalcAction::Ans:        ok = nat.insertText("ans"); break;
        default:                     handled = false; break;
        }
        if (handled) {
            st->shift = 0;
            if (!ok) setToast(st, "Editor full");
            else syncNatToLinear(st);
            return true;
        }
        return false;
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
    case CalcAction::LParen:   ok = nat.insertParen(0); break;
    case CalcAction::RParen:   nat.closeParen(0); break;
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
    if (useNaturalEditor(st)) {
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
        int vis_chars = CALC_ED_VIS_CHARS;
        CalcEditor *ed = activeEditor(st, &vis_chars);
        if (!editorInsert(ed, kFallbackText[idx], kFallbackBack[idx], vis_chars))
            setToast(st, "Editor full");
    }
    resetCursorBlink(st);
    st->dirty_mask = CALC_DIRTY_FULL;
}

/* ============================================================================
 * Popup Action & Key Handling
 * ============================================================================ */

static void applyTemplatePopup(CalcState *st, int idx) {
    bool is_cas = (st->popup == POPUP_CAS);
    const CalcTemplateItem *items =
        is_cas ? kCasTemplates : kFuncTemplates;
    int count = is_cas ? CAS_TEMPLATE_COUNT : FUNC_TEMPLATE_COUNT;
    if (idx < 0 || idx >= count) return;

    int vis_chars = CALC_ED_VIS_CHARS;
    CalcEditor *ed = activeEditor(st, &vis_chars);
    closePopup(st);
    st->hist_focus = -1;
    if (useNaturalEditor(st) && ed == &st->editor) {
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

static int keyToDigitIndex(uint32_t key) {
    switch (key) {
    case KEY_1: return 0;
    case KEY_2: return 1;
    case KEY_3: return 2;
    case KEY_4: return 3;
    case KEY_5: return 4;
    case KEY_6: return 5;
    case KEY_7: return 6;
    case KEY_8: return 7;
    case KEY_9: return 8;
    case KEY_0: return 9;
    default:    return -1;
    }
}

static void useGrid(CalcState *st, uint32_t key) {
    GridEditor &ed = st->grid;
    const CalcGrid &g = ed.data;
    const char *op = g.matrix ? kMatOpPrefix[ed.op] : kListOpPrefix[ed.op];
    char name[3], expr[24];
    g.name(name);
    snprintf(expr, sizeof(expr), "%s%s%s", op, name, *op ? ")" : "");
    if (key == KEY_F4 && st->editor.len + strlen(expr) >= sizeof(st->editor.buf)) {
        setToast(st, "Editor full");
        return;
    }
    if (ed.editing && (ed.dirty || !g.sizes[g.slot])) {
        ed.after_save = key;
        requestGrid(st, GRID_SAVE);
        return;
    }
    if (!g.sizes[g.slot]) { setToast(st, "Empty slot"); return; }
    if (key == KEY_F4) {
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
    refreshIndicators(st, false);
    if (g.cmd == GRID_STATS && g.error != GRID_RESTORE_FAILED && g.error != GRID_CANCELLED) {
        if (g.error == GRID_OK) {
            memcpy(&ed.report, g.cells, sizeof(ed.report)); // unaligned mailbox
            ed.point = 0;
            ed.stats = ed.report.ySlot ? STAT_FIT : STAT_X;
            st->toast_until_ms = 0;
        } else {
            const bool zh = ui_is_zh();
            if (g.error == GRID_LENGTH)
                snprintf(st->scratch, sizeof(st->scratch),
                         zh ? "L%d: 须与 L%d 等长" : "L%d: need same length as L%d", g.cols, g.slot+1);
            else if (g.error == GRID_BAD_SHAPE)
                snprintf(st->scratch, sizeof(st->scratch),
                         zh ? "L%d: 需 1-24 个数值" : "L%d: need 1-24 numbers", g.cols);
            else
                snprintf(st->scratch, sizeof(st->scratch), "L%d[%d]: %s", g.cols, g.rows,
                         g.error == GRID_PRECISION
                             ? ui_tr("outside precision", "超出精度")
                             : ui_tr("need a finite real", "须为有限实数"));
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
        const uint32_t key = ed.after_save;
        ed.after_save = 0;
        useGrid(st, key);
    } else {
        snprintf(st->scratch, sizeof(st->scratch), "%c%d %s", g.matrix ? 'M' : 'L', g.slot+1,
                 g.cmd == GRID_SAVE ? ui_tr("saved", "已保存") : ui_tr("cleared", "已清空"));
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

// NUM from the catalog never consumes a mutable editor draft. 1..9 select Y
// directly; cycling visits compatible partners without silently dropping rows.
static void statsKey(CalcState *st, uint32_t key) {
    GridEditor &ed = st->grid;
    if (ed.stats == STAT_GRAPH && stats_view::move(key,ed.report.n,ed.point)) {
        // Repeated arrows before a paint still refer to the first saved
        // outline. A pending page change, background or toast wins.
        if (!st->toast_until_ms && ed.trace.valid)
            st->dirty_mask |= CALC_DIRTY_POPUP;
        else {
            st->toast_until_ms = 0;
            st->dirty_mask = CALC_DIRTY_FULL;
        }
        return;
    }
    const int digit = keyToDigitIndex(key);
    int y = -1;
    st->dirty_mask = CALC_DIRTY_FULL;
    st->toast_until_ms = 0;
    if (key == KEY_F6) ed.stats = STAT_OFF;
    else if (!ed.stats) y = 0;
    else if (digit >= 0 && digit < 9) y = digit+1;
    else if (key == KEY_F5) {
        const int from = ed.report.ySlot ? ed.report.ySlot-1 : ed.data.slot;
        for (int i=1; i<=9; ++i) {
            const int slot = (from+i)%9;
            if (slot != ed.data.slot && ed.data.sizes[slot] == ed.report.n) {
                y = slot + 1;
                break;
            }
        }
        if (y < 0) setToast(st, "Need another list of same length");
    } else ed.stats = stats_view::select(key,ed.stats,ed.report.ySlot);
    if (y >= 0) {
        ed.data.cols = y;
        requestGrid(st, GRID_STATS);
    }
}

static void gridKey(CalcState *st, uint32_t key) {
    GridEditor &ed = st->grid;
    CalcGrid &g = ed.data;
    if (ed.pending) return;
    if (!g.matrix && !ed.editing && !ed.confirm && (ed.stats || key == KEY_NUM)) {
        statsKey(st, key);
        return;
    }
    const bool advance = ed.editing && key == KEY_ENTER && (g.matrix || ed.r + 1 < g.rows);
    const bool move = advance || key == KEY_LEFT || key == KEY_RIGHT || key == KEY_UP || key == KEY_DOWN;
    // Once the unsaved marker is visible, typing affects only one cell.
    // A queued move may have changed a different cell in the same frame.
    const bool cell_edit = ed.editing && ed.dirty && !(st->dirty_mask & CALC_DIRTY_POPUP) &&
        key != KEY_F1 && key != KEY_F2 && key != KEY_F3 && key != KEY_F4 &&
        key != KEY_F5 && key != KEY_F6 && key != KEY_ENTER;
    // A single empty tail changes the length label, scrolling window
    // and selection. Existing cell contents and the plot below are intact.
    const bool append = ed.editing && !g.matrix && !st->shift && !st->dirty_mask &&
        (key == KEY_F1 || (key == KEY_ENTER && ed.r == g.rows-1));
    if ((move || cell_edit || append) && !ed.confirm && !st->toast_until_ms)
        markPopupMove(st, !ed.editing ? g.slot : g.matrix ? 5*ed.r + ed.c : ed.r, ed.scroll);
    else st->dirty_mask = CALC_DIRTY_FULL;
    st->toast_until_ms = 0;
    if (ed.confirm == GRID_PROMPT_OMIT) {
        // ENTER normally advances. Never accept a second queued F5 until
        // the prompt has been presented between the two keypresses.
        if (key == KEY_F5 && ed.omit_shown) {
            ed.confirm = GRID_PROMPT_NONE;
            requestGrid(st, GRID_SAVE, true);
        } else if (key == KEY_F6 || key == KEY_ENTER) {
            ed.confirm = GRID_PROMPT_NONE;
            ed.after_save = 0;
        }
        return;
    }
    if (ed.confirm) {
        if (key == KEY_F6) ed.confirm = GRID_PROMPT_NONE;
        if (key == KEY_F5 || key == KEY_ENTER) {
            ed.confirm = GRID_PROMPT_NONE;
            if (ed.editing) ed.dirty = ed.editing = false;
            else requestGrid(st, GRID_CLEAR);
        }
        return;
    }
    if (key == KEY_F6) {
        if (!ed.editing) closePopup(st);
        else if (ed.dirty) ed.confirm = GRID_PROMPT_DELETE;
        else ed.editing = false;
        return;
    }
    if (key == KEY_F3) {
        ed.op = (ed.op + 1) % (g.matrix ? MAT_OP_COUNT : LIST_OP_COUNT);
        return;
    }
    if (key == KEY_F4 || (key == KEY_F5 && (!ed.editing || st->shift))) {
        useGrid(st, key);
        return;
    }
    if (!ed.editing) {
        int digit = keyToDigitIndex(key);
        bool direct = digit >= 0 && digit < 9;
        if (direct) g.slot = digit;
        if (key == KEY_LEFT) g.slot = (g.slot+8)%9;
        if (key == KEY_RIGHT) g.slot = (g.slot+1)%9;
        if (key == KEY_UP) g.slot = (g.slot+6)%9;
        if (key == KEY_DOWN) g.slot = (g.slot+3)%9;
        st->last_slot[g.matrix] = g.slot;
        if (key == KEY_F2 || key == KEY_BACKSPACE) {
            if (g.sizes[g.slot]) ed.confirm = GRID_PROMPT_DELETE;
            else setToast(st, "Empty slot");
        } else if (direct || key == KEY_ENTER || key == KEY_F1) {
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
    if (key == KEY_F5) {
        ed.after_save = 0;
        if (ed.dirty || !g.sizes[g.slot]) requestGrid(st, GRID_SAVE);
        else ed.editing = false;
        return;
    }
    if (g.matrix && (key == KEY_F1 || key == KEY_F2)) {
        uint8_t &n = key == KEY_F1 ? g.rows : g.cols;
        if (st->shift ? n == 1 : n == 5) {
            setToast(st, st->shift ? "Minimum 1" : "Max 5 - SHIFT to shrink");
            return;
        }
        n += st->shift ? -1 : 1;
        if (ed.r >= g.rows) ed.r = g.rows - 1;
        if (ed.c >= g.cols) ed.c = g.cols - 1;
        ed.dirty = true;
    } else if (!g.matrix && (key == KEY_F1 || (key == KEY_ENTER && ed.r == g.rows-1))) {
        if (g.rows == 24) { setToast(st, "Max 24 items"); return; }
        if (key == KEY_F1 && st->shift) {
            memmove(g.cells[ed.r+1], g.cells[ed.r], (g.rows-ed.r)*sizeof(g.cells[0]));
            ++g.rows;
            g.cells[ed.r][0] = 0;
            ed.dirty = true;
        } else {
            g.cells[g.rows][0] = 0;
            ed.r = g.rows++;
        }
    } else if (!g.matrix && key == KEY_F2) {
        if (g.rows > 1) {
            --g.rows;
            memmove(g.cells[ed.r], g.cells[ed.r+1], (g.rows-ed.r)*sizeof(g.cells[0]));
            if (ed.r == g.rows) --ed.r;
            if (ed.scroll && ed.scroll + LIST_VIS_ROWS > g.rows) --ed.scroll;
        } else g.cells[0][0] = 0;
        ed.dirty = true;
    } else if (key == KEY_ENTER) {
        if (++ed.c >= g.cols) { ed.c = 0; ed.r = (ed.r+1)%g.rows; }
    } else if (st->shift && key == KEY_UP) ed.r = 0;
    else if (st->shift && key == KEY_DOWN) ed.r = g.rows-1;
    else if (!g.matrix && (key == KEY_LEFT || key == KEY_RIGHT)) {
        const int step = key == KEY_RIGHT ? 5 : -5;
        ed.r += step;
        if (ed.r < 0) ed.r = 0;
        if (ed.r >= g.rows) ed.r = g.rows-1;
        ed.scroll += step;
        if (ed.scroll > g.rows - LIST_VIS_ROWS) ed.scroll = g.rows - LIST_VIS_ROWS;
        if (ed.scroll < 0) ed.scroll = 0;
    } else if (key == KEY_RIGHT) ed.c = (ed.c+1)%g.cols;
    else if (key == KEY_LEFT) ed.c = (ed.c+g.cols-1)%g.cols;
    else if (key == KEY_UP) ed.r = (ed.r+g.rows-1)%g.rows;
    else if (key == KEY_DOWN) ed.r = (ed.r+1)%g.rows;
    else {
        char *cell = g.cell(ed.r, ed.c);
        size_t before = strlen(cell);
        if (handleSimpleCellInput(st, cell, sizeof(g.cells[0]), key) && strlen(cell) != before)
            ed.dirty = true;
    }
    revealGridRow(ed);
}

static void switchSymbToPlot(CalcState *st);

static void selectView(CalcState *st, uint32_t key) {
    const int direct = keyToDigitIndex(key);
    if (key == KEY_LEFT || key == KEY_RIGHT || key == KEY_UP || key == KEY_DOWN) {
        const int delta = key == KEY_LEFT ? 5 : key == KEY_RIGHT ? 1 : key == KEY_UP ? 4 : 2;
        markPopupMove(st, st->popup_sel);
        st->popup_sel = (st->popup_sel + delta) % 6;
        return;
    }
    if (key != KEY_F5 && key != KEY_ENTER && (direct < 0 || direct >= 6)) return;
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

// A key batch may contain more than one focus move. Retain the FIRST
// painted row/scroll origin, and defer to a full draw on unrelated damage.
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
    if (!isfinite(x) || (outside && !usableAxis(x-half, x+half))) {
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

static void handlePopupKey(CalcState *st, uint32_t key) {
    if (gridPopup(st->popup)) {
        gridKey(st, key);
        return;
    }
    if (key == KEY_F6) {
        if (st->popup == POPUP_EE_SOLVE) {
            if (st->ee.solve_pending && st->engine.isBusy()) {
                st->engine.abortCurrent();
            }
            st->ee_eval_active = false;
            st->ee.solve_pending = false;
            st->alpha = 0;
            st->popup = POPUP_EE;
            st->dirty_mask = CALC_DIRTY_FULL;
            return;
        }
        closePopup(st);
        return;
    }

    if (st->popup == POPUP_SYSPLOT_TF && st->sys_plot != NULL) {
        SysPlotSession *sp = st->sys_plot;
        const int n_pr = calcSysPresetCount();
        if (key == KEY_F1) {
            sp->edit_buf[0] = '\0';
            sp->editing_tf = true;
            invalidateModalBody(st);
            st->dirty_mask |= CALC_DIRTY_SOFT;
            return;
        }
        if (key == KEY_F2) {
            sp->editing_tf = !sp->editing_tf;
            invalidateModalBody(st);
            st->dirty_mask |= CALC_DIRTY_SOFT;
            return;
        }
        if (key == KEY_UP) {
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
        if (key == KEY_DOWN) {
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
        if (key == KEY_ENTER || key == KEY_F5) {
            const char *chosen = sp->editing_tf
                                     ? sp->edit_buf
                                     : calcSysPresetGet(sp->preset_sel)->expr;
            char err[64];
            if (!calcSysParseTf(chosen, &sp->tmp_tf, err, sizeof(err), ui_is_zh())) {
                setToast(st, err[0] ? err : "Invalid G(s)");
                st->dirty_mask = CALC_DIRTY_FULL;
                return;
            }
            copyStrSafe(sp->expr, sizeof(sp->expr), chosen);
            sp->tf = sp->tmp_tf;
            closePopup(st);
            st->alpha = 0;
            recomputeSysPlot(st, true);
            st->dirty_mask = CALC_DIRTY_FULL;
            return;
        }
        if (sp->editing_tf) {
            if (flint::pal::keymap::calc_action(key, false) == flint::pal::keymap::CalcAction::VarX &&
                st->shift == 0 && st->alpha == 0) {
                size_t len = strlen(sp->edit_buf);
                if (len + 1U < sizeof(sp->edit_buf)) {
                    sp->edit_buf[len] = 's';
                    sp->edit_buf[len + 1U] = '\0';
                    invalidateModalBody(st);
                }
            } else if (handleEeCellInput(st, sp->edit_buf, sizeof(sp->edit_buf), key)) {
                invalidateModalBody(st);
            }
        }
        return;
    }

    if (st->popup == POPUP_SYSPLOT_INFO && st->sys_plot != NULL) {
        if (key == KEY_F1 || key == KEY_F2 || key == KEY_F3) {
            st->sys_plot->kind = (key == KEY_F1) ? SYSPLOT_BODE
                                 : (key == KEY_F2) ? SYSPLOT_RLOCUS : SYSPLOT_NYQUIST;
            closePopup(st);
            recomputeSysPlot(st, true);
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (key == KEY_F4) {
            openSysPlotTfPopup(st);
        } else if (key == KEY_ENTER) {
            closePopup(st);
        }
        return;
    }

    if (st->popup == POPUP_EE) {
        const int vis = EE_VIS_ROWS;
        if (key == KEY_LEFT || key == KEY_F1) {
            st->ee.cat_id = (uint8_t)((st->ee.cat_id + EE_CAT_COUNT - 1) % EE_CAT_COUNT);
            refreshEeFilter(st);
            invalidateModalBody(st);
            st->dirty_mask |= CALC_DIRTY_SOFT;
            return;
        }
        if (key == KEY_RIGHT || key == KEY_F2) {
            st->ee.cat_id = (uint8_t)((st->ee.cat_id + 1) % EE_CAT_COUNT);
            refreshEeFilter(st);
            invalidateModalBody(st);
            st->dirty_mask |= CALC_DIRTY_SOFT;
            return;
        }
        if (key == KEY_F3) {
            if (st->ee.query_len > 0) {
                st->ee.query[0] = '\0';
                st->ee.query_len = 0;
                refreshEeFilter(st);
            } else if (st->ee.match_count > 0) {
                const int n = st->ee.match_count;
                const int step = st->shift ? -vis : vis;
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
        if (key == KEY_UP || key == KEY_DOWN) {
            const int n = st->ee.match_count;
            if (n <= 0) return;
            int next = st->popup_sel;
            if (st->shift) next = (key == KEY_UP) ? 0 : (n - 1);
            else next = (key == KEY_UP) ? ((next + n - 1) % n) : ((next + 1) % n);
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
        if (key == KEY_F4 && st->ee.match_count > 0 && st->popup_sel < st->ee.match_count) {
            insertEeFormulaIntoCalc(st, calcEeGet((int)st->ee.matches[st->popup_sel]));
            return;
        }
        if ((key == KEY_ENTER || key == KEY_F5) &&
            st->ee.match_count > 0 && st->popup_sel < st->ee.match_count) {
            openEeSolvePopup(st, (int)st->ee.matches[st->popup_sel]);
            return;
        }
        if (key == KEY_BACKSPACE) {
            if (st->ee.query_len > 0) {
                st->ee.query[--st->ee.query_len] = '\0';
                refreshEeFilter(st);
                invalidateModalBody(st);
                st->dirty_mask |= CALC_DIRTY_SOFT;
            }
            return;
        }
        char ch = flint::pal::keymap::alpha_char(key, false);
        if (ch >= 'a' && ch <= 'z' && st->ee.query_len + 1 < (int)sizeof(st->ee.query)) {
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
        if (key == KEY_UP && n > 0) {
            st->ee.field_sel = (uint8_t)((st->ee.field_sel + n - 1) % n);
            invalidateModalBody(st);
            return;
        }
        if (key == KEY_DOWN && n > 0) {
            st->ee.field_sel = (uint8_t)((st->ee.field_sel + 1) % n);
            invalidateModalBody(st);
            return;
        }
        if (key == KEY_F1) {
            if (st->shift) {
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
        if (key == KEY_F2) { /* ToCalc: copy solved value or active formula to Calc editor */
            const char *txt = (st->ee.solve_ok && st->ee.result_raw[0] != '\0')
                                  ? st->ee.result_raw
                                  : (st->ee.last_expr[0] != '\0' ? st->ee.last_expr : e->pretty);
            int vis_chars = CALC_ED_VIS_CHARS;
            CalcEditor *ed = activeEditor(st, &vis_chars);
            closePopup(st);
            st->alpha = 0;
            st->hist_focus = -1;
            if (useNaturalEditor(st) && ed == &st->editor) {
                if (!insertMainEditorParsed(st, txt)) setToast(st, "Editor full");
            } else if (!editorInsert(ed, txt, 0, vis_chars)) {
                setToast(st, "Editor full");
            }
            resetCursorBlink(st);
            return;
        }
        if (key == KEY_F3) {
            if (e->plot_f1 != NULL) {
                triggerEePlot(st);
            } else {
                loadEeDefaults(st, e);
                invalidateModalBody(st);
                st->dirty_mask |= CALC_DIRTY_SOFT;
            }
            return;
        }
        if (key == KEY_F4) {
            if (st->ee.solve_ok && st->ee.result_raw[0] != '\0') {
                histAppend(st, st->ee.last_expr, st->ee.result_raw, "", false, false);
                st->history_dirty = true;
                closePopup(st);
                st->alpha = 0;
                openPrettyPopup(st, st->hist_count - 1);
            } else {
                insertEeFormulaIntoCalc(st, e);
            }
            return;
        }
        if (key == KEY_ENTER || key == KEY_F5) {
            triggerEeSolve(st);
            return;
        }
        if (st->ee.field_sel < EE_MAX_PARAMS &&
            handleEeCellInput(st, st->ee.fields[st->ee.field_sel],
                              sizeof(st->ee.fields[0]), key)) {
            st->ee.result_banner[0] = '\0';
            st->ee.solve_ok = false;
            invalidateModalBody(st);
            st->dirty_mask |= CALC_DIRTY_SOFT;
        }
        return;
    }

    if (st->popup == POPUP_VIEWS) {
        selectView(st, key);
        return;
    }
    if (st->popup == POPUP_CONFIRM) {
        if (key == KEY_ENTER || key == KEY_F5) applyMenuAction(st, st->popup_sel);
        return;
    }

    if (st->popup == POPUP_TMPL) {
        const int cols = 4;
        if (key == KEY_LEFT) {
            movePicker(st, (st->popup_sel + NAT_TMPL_COUNT - 1) % NAT_TMPL_COUNT);
        } else if (key == KEY_RIGHT) {
            movePicker(st, (st->popup_sel + 1) % NAT_TMPL_COUNT);
        } else if (key == KEY_UP) {
            movePicker(st, (st->popup_sel + NAT_TMPL_COUNT - cols) % NAT_TMPL_COUNT);
        } else if (key == KEY_DOWN) {
            movePicker(st, (st->popup_sel + cols) % NAT_TMPL_COUNT);
        } else if (key == KEY_ENTER || key == KEY_F5) {
            applyNatTemplatePopup(st, st->popup_sel);
        }
        return;
    }

    if (st->popup == POPUP_CHARS) {
        const int cols = 6;
        if (key == KEY_LEFT) {
            st->popup_sel = (st->popup_sel + CHARS_COUNT - 1) % CHARS_COUNT;
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (key == KEY_RIGHT) {
            st->popup_sel = (st->popup_sel + 1) % CHARS_COUNT;
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (key == KEY_UP) {
            st->popup_sel = (st->popup_sel + CHARS_COUNT - cols) % CHARS_COUNT;
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (key == KEY_DOWN) {
            st->popup_sel = (st->popup_sel + cols) % CHARS_COUNT;
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (key == KEY_ENTER || key == KEY_F5) {
            const char *tok = kCharsItems[st->popup_sel % CHARS_COUNT].token;
            int vis_chars = CALC_ED_VIS_CHARS;
            CalcEditor *ed = activeEditor(st, &vis_chars);
            closePopup(st);
            st->hist_focus = -1;
            if (useNaturalEditor(st) && ed == &st->editor) {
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
        if (key == KEY_UP) {
            st->form_sel = (st->form_sel + 3) % 4;
            invalidateModalBody(st);
        } else if (key == KEY_DOWN) {
            st->form_sel = (st->form_sel + 1) % 4;
            invalidateModalBody(st);
        } else if (key == KEY_F1) { /* Std [-10,10] */
            copyStrSafe(st->form_buf[0], sizeof(st->form_buf[0]), "-10");
            copyStrSafe(st->form_buf[1], sizeof(st->form_buf[1]), "10");
            copyStrSafe(st->form_buf[2], sizeof(st->form_buf[2]), "-10");
            copyStrSafe(st->form_buf[3], sizeof(st->form_buf[3]), "10");
            invalidateModalBody(st);
        } else if (key == KEY_F2) { /* Trig [-2*pi, 2*pi] */
            copyStrSafe(st->form_buf[0], sizeof(st->form_buf[0]), "-2*pi");
            copyStrSafe(st->form_buf[1], sizeof(st->form_buf[1]), "2*pi");
            copyStrSafe(st->form_buf[2], sizeof(st->form_buf[2]), "-2");
            copyStrSafe(st->form_buf[3], sizeof(st->form_buf[3]), "2");
            invalidateModalBody(st);
        } else if (key == KEY_F3) { /* 1:1 from Xmin..Xmax */
            double x0 = PLOT_DEFAULT_XMIN, x1 = PLOT_DEFAULT_XMAX;
            if (calcEvalSimpleNumeric(st->form_buf[0], st->deg_mode, &x0) &&
                calcEvalSimpleNumeric(st->form_buf[1], st->deg_mode, &x1) && x1 > x0) {
                double hy = 0.5 * (x1 - x0) * PLOT_PIXEL_ASPECT;
                formatSetupValue(-hy, st->form_buf[2], sizeof(st->form_buf[2]));
                formatSetupValue(hy, st->form_buf[3], sizeof(st->form_buf[3]));
            }
            invalidateModalBody(st);
        } else if (key == KEY_F4) {
            st->form_buf[st->form_sel][0] = '\0';
            invalidateModalBody(st);
        } else if (key == KEY_ENTER || key == KEY_F5) {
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
            if (!usableAxis(v[0], v[1])) { setToast(st, "X too narrow: widen range"); return; }
            if (!usableAxis(v[2], v[3], PLOT_H)) {
                setToast(st, "Y too narrow: widen range");
                return;
            }
            st->plot_x_min = v[0];
            st->plot_x_max = v[1];
            st->plot_y_min = v[2];
            st->plot_y_max = v[3];
            st->plot_y_fitted = true;
            st->plot_autofit_pending = st->plot_autocenter_pending = false;
            st->trace_px = PLOT_W / 2;
            st->trace_exact_x = NAN;
            closePopup(st);
            if (!requirePlotSlot(st)) return;
            st->mode = MODE_PLOT;
            resamplePlot(st);
        } else if (handleSimpleCellInput(st, st->form_buf[st->form_sel], sizeof(st->form_buf[0]),
                                         key)) {
            invalidateModalBody(st);
        }
        return;
    }

    if (st->popup == POPUP_INTEGRAL) {
        char *cell = st->form_buf[st->form_sel];
        char *answer = st->form_buf[2];
        const size_t size = sizeof(st->form_buf[0]);
        if (key == KEY_UP || key == KEY_DOWN) {
            st->form_sel = 1 - st->form_sel;
            invalidateModalBody(st);
            return;
        }
        if (key == KEY_F1) cell[0] = 0;
        else if (key == KEY_F2) formatSetupValue(traceX(st), cell, size);
        else if (key == KEY_F3) {
            copyStrSafe(st->form_buf[0], size, "0");
            copyStrSafe(st->form_buf[1], size, "1");
        } else if (key == KEY_F4) {
            for (size_t i=0; i<size; ++i) std::swap(st->form_buf[0][i],st->form_buf[1][i]);
        } else if (key == KEY_ENTER || key == KEY_F5) {
            double a, b;
            const int slot = st->plot_root_slot1;
            if (!calcEvalSimpleNumeric(st->form_buf[0], st->deg_mode, &a) ||
                !calcEvalSimpleNumeric(st->form_buf[1], st->deg_mode, &b) || !isfinite(b-a))
                copyStrSafe(answer, size, "Invalid bounds");
            else if (!plotSlotEnabled(st,slot) || !plotSamplesMatchView(st,slot) ||
                     !plotRpnReady(st,slot) ||
                     !st->engine.beginPlotMeasure(PLOT_INTEGRAL, slot, st->deg_mode, a, b, traceX(st)))
                copyStrSafe(answer, size, "Curve unavailable");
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
        } else if (!handleSimpleCellInput(st,cell,size,key)) return;
        answer[0] = 0;
        invalidateModalBody(st);
        return;
    }

    if (st->popup == POPUP_NUM_SETUP) {
        if (key == KEY_UP || key == KEY_DOWN) {
            st->form_sel = 1 - st->form_sel;
            invalidateModalBody(st);
        } else if (key == KEY_F1) {
            st->form_buf[st->form_sel][0] = '\0';
            invalidateModalBody(st);
        } else if (key == KEY_ENTER || key == KEY_F5) {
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
        } else if (handleSimpleCellInput(st, st->form_buf[st->form_sel], sizeof(st->form_buf[0]),
                                         key)) {
            invalidateModalBody(st);
        }
        return;
    }

    if (st->popup == POPUP_JUMP_X) {
        if (key == KEY_F1) {
            st->form_buf[0][0] = '\0';
            invalidateModalBody(st);
        } else if (key == KEY_ENTER || key == KEY_F5) {
            double tx = 0.0;
            if (!calcEvalSimpleNumeric(st->form_buf[0], st->deg_mode, &tx)) {
                setToast(st, "Invalid x value");
                return;
            }
            jumpPlotX(st,tx);
        } else if (handleSimpleCellInput(st, st->form_buf[0], sizeof(st->form_buf[0]),
                                         key)) {
            invalidateModalBody(st);
        }
        return;
    }

    if (st->popup == POPUP_MODES) {
        if (key == KEY_UP) {
            movePicker(st,(st->popup_sel + MODE_ROWS - 1) % MODE_ROWS);
        } else if (key == KEY_DOWN) {
            movePicker(st,(st->popup_sel + 1) % MODE_ROWS);
        } else if (key == KEY_ENTER || key == KEY_F5 || key == KEY_LEFT || key == KEY_RIGHT) {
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
                    if (key == KEY_LEFT) c -= kContrast.step;
                    else if (key == KEY_RIGHT) c += kContrast.step;
                    else c = (c >= kContrast.max - kContrast.step) ? kContrast.def : (c + kContrast.step * 2);
                    c = kContrast.clamp(c);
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
                i = (i + (key == KEY_LEFT ? count-1 : 1)) % count;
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
        if (key == KEY_LEFT || key == KEY_RIGHT || key == KEY_F1) {
            st->help_page ^= 1;
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (key == KEY_ENTER) {
            closePopup(st);
        }
        return;
    }

    if (st->popup == POPUP_PLOT_CALC) {
        int d = keyToDigitIndex(key);
        if (d >= 0 && d < PLOT_CALC_COUNT) {
            closePopup(st);
            runPlotAnalysis(st, d);
            return;
        }
        if (key == KEY_UP) {
            st->popup_sel = (st->popup_sel + PLOT_CALC_COUNT - 1) % PLOT_CALC_COUNT;
            invalidateModalBody(st);
        } else if (key == KEY_DOWN) {
            st->popup_sel = (st->popup_sel + 1) % PLOT_CALC_COUNT;
            invalidateModalBody(st);
        } else if (key == KEY_ENTER || key == KEY_F5) {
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
        const bool horizontal = key == KEY_LEFT || key == KEY_RIGHT;
        if (horizontal || key == KEY_UP || key == KEY_DOWN) {
            const int size = horizontal ? st->pretty_bounds.width : st->pretty_bounds.height;
            const int span = horizontal ? PRETTY_W : st->pretty_last_res_h;
            const int limit = size > span ? size - span + 8 : 0;
            const bool forward = key == KEY_RIGHT || key == KEY_DOWN;
            const int step = horizontal ? 16 : 12;
            int &pos = horizontal ? st->pretty_pan_x : st->pretty_pan_y;
            int next = st->shift ? (forward ? limit : 0) : pos + (forward ? step : -step);
            if (next < 0) next = 0;
            if (next > limit) next = limit;
            if (pos != next) {
                pos = next;
                invalidateModalBody(st);
            }
        } else if (key == KEY_F2) {
            st->pretty_view_mode = (st->pretty_view_mode + 1) % 3;
            resetPrettyView(st);
        } else if (key == KEY_F4 || key == KEY_F5) {
            const int next = idx + (key == KEY_F4 ? -1 : 1);
            if (next >= 0 && next < st->hist_count) {
                st->pretty_hist_idx = next;
                // Restore the viewed card on Back, but do not turn a
                // SHIFT+F4 preview from the editor into a history selection.
                if (st->hist_focus >= 0) {
                    st->hist_focus = next;
                    st->hist_hscroll = 0;
                    histEnsureVisible(st);
                }
                resetPrettyView(st);
            }
        } else if (key == KEY_F1 || key == KEY_ENTER) {
            // A syntax error leaves its editable draft in place. Recalling
            // that same input must not concatenate "1+" twice.
            const bool sameDraft = entry.displayError() && !strcmp(st->editor.buf,entry.expr);
            if (!sameDraft && !insertEditorResult(st, input ? entry.expr : entry.visibleResult(st->live_matrix))) return;
            closePopup(st);
            st->hist_focus = -1;
            st->hist_hscroll = 0;
            resetCursorBlink(st);
        } else if (key == KEY_F3 && st->pretty_view_mode!=2 && entry.canFlip()) {
            if (toggleResultView(st, idx)) resetPrettyView(st);
        }
        return;
    }

    if (st->popup == POPUP_VARS) {
        if (st->vars_pending || st->purge_pending) return;
        const int vis = VARS_VIS_ROWS;
        if ((key == KEY_ENTER || key == KEY_F1 || key == KEY_BACKSPACE || key == KEY_F4) &&
            st->popup_sel >= 0 && st->popup_sel < st->vars_list.count &&
            st->vars_list.items[st->popup_sel].truncated_name) {
            // A displayed prefix can name a different, shorter CAS variable.
            closePopup(st);
            setToast(st, "Name too long for VARS");
            return;
        }
        if (key == KEY_UP && st->vars_list.count > 0) {
            if (st->popup_sel > 0) st->popup_sel--;
            if (st->popup_sel < st->vars_scroll) st->vars_scroll = st->popup_sel;
            st->dirty_mask |= CALC_DIRTY_HIST;
        } else if (key == KEY_DOWN && st->vars_list.count > 0) {
            if (st->popup_sel + 1 < st->vars_list.count) st->popup_sel++;
            if (st->popup_sel >= st->vars_scroll + vis) st->vars_scroll = st->popup_sel - vis + 1;
            st->dirty_mask |= CALC_DIRTY_HIST;
        } else if ((key == KEY_ENTER || key == KEY_F1) &&
                   st->vars_list.count > 0 && st->popup_sel < st->vars_list.count) {
            int vis_chars = CALC_ED_VIS_CHARS;
            CalcEditor *ed = activeEditor(st, &vis_chars);
            const char *vname = st->vars_list.items[st->popup_sel].name;
            if (useNaturalEditor(st) && ed == &st->editor) {
                if (!st->nat.insertText(vname)) setToast(st, "Editor full");
                else syncNatToLinear(st);
            } else if (!editorInsert(ed, vname, 0, vis_chars)) {
                setToast(st, "Editor full");
            }
            closePopup(st);
            st->hist_focus = -1;
            resetCursorBlink(st);
        } else if ((key == KEY_BACKSPACE || key == KEY_F4) &&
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
        const int vis = CATALOG_ROWS;
        if (key == KEY_LEFT || key == KEY_F1) {
            st->cat_id = (uint8_t)((st->cat_id + CAT_COUNT - 1) % CAT_COUNT);
            refreshCatalogFilter(st);
            st->dirty_mask |= CALC_DIRTY_HIST;
            return;
        }
        if (key == KEY_RIGHT || key == KEY_F2) {
            st->cat_id = (uint8_t)((st->cat_id + 1) % CAT_COUNT);
            refreshCatalogFilter(st);
            st->dirty_mask |= CALC_DIRTY_HIST;
            return;
        }
        if (key == KEY_F3) {
            st->cat_query[0] = '\0';
            st->cat_query_len = 0;
            refreshCatalogFilter(st);
            st->dirty_mask |= CALC_DIRTY_HIST;
            return;
        }
        if (key==KEY_UP || key==KEY_DOWN || key==KEY_F4) {
            const int n=st->cat_match_count;
            if (!n) return;
            int next=st->popup_sel, scroll=st->cat_scroll;
            if (key==KEY_F4) {
                const int step=st->shift ? -vis : vis;
                next+=step;
                scroll+=step;
            } else if (st->shift) {
                next=key==KEY_UP ? 0 : n-1;
            } else next+=key==KEY_UP ? -1 : 1;
            if (next<0) next=0;
            if (next>=n) next=n-1;
            if (scroll>n-vis) scroll=n-vis;
            if (scroll<0) scroll=0;
            if (next<scroll) scroll=next;
            if (next>=scroll+vis) scroll=next-vis+1;
            movePicker(st,next,scroll);
            return;
        }
        if ((key == KEY_ENTER || key == KEY_F5) &&
            st->cat_match_count > 0 && st->popup_sel < st->cat_match_count) {
            const CalcCatalogEntry *e = calcCatalogGet((int)st->cat_matches[st->popup_sel]);
            int vis_chars = CALC_ED_VIS_CHARS;
            CalcEditor *ed = activeEditor(st, &vis_chars);
            closePopup(st);
            st->hist_focus = -1;
            if (e != NULL) {
                if (useNaturalEditor(st) && ed == &st->editor) {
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
        if (key == KEY_BACKSPACE) {
            if (st->cat_query_len > 0) {
                st->cat_query[--st->cat_query_len] = '\0';
                refreshCatalogFilter(st);
                st->dirty_mask |= CALC_DIRTY_HIST;
            }
            return;
        }
        /* Direct letter typing filters catalog without needing ALPHA toggle */
        char ch = flint::pal::keymap::alpha_char(key, false);
        if (ch >= 'a' && ch <= 'z' && st->cat_query_len + 1 < (int)sizeof(st->cat_query)) {
            st->cat_query[st->cat_query_len++] = ch;
            st->cat_query[st->cat_query_len] = '\0';
            refreshCatalogFilter(st);
            st->dirty_mask |= CALC_DIRTY_HIST;
        }
        return;
    }

    if (key == KEY_F1) {
        st->popup = (st->popup == POPUP_CAS) ? POPUP_NONE : POPUP_CAS;
        st->popup_sel = 0;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (key == KEY_F2) {
        openCatalogPopup(st);
        return;
    }
    if (key == KEY_F5 && st->plot_editing_fx) {
        applyTemplatePopup(st, st->popup_sel);
        return;
    }
    if (key == KEY_F5) {
        st->popup = (st->popup == POPUP_MENU) ? POPUP_NONE : POPUP_MENU;
        st->popup_sel = 0;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }

    if (st->popup == POPUP_MENU) {
        int d = keyToDigitIndex(key);
        if (d >= 0 && d < MENU_ITEM_COUNT) {
            applyMenuAction(st, d);
            return;
        }
        if (key == KEY_UP) {
            movePicker(st,(st->popup_sel + MENU_ITEM_COUNT - 1) % MENU_ITEM_COUNT);
        } else if (key == KEY_DOWN) {
            movePicker(st,(st->popup_sel + 1) % MENU_ITEM_COUNT);
        } else if (key == KEY_ENTER) {
            applyMenuAction(st, st->popup_sel);
        }
        return;
    }

    /* 2-column grid (POPUP_CAS / POPUP_FUNC) */
    int count = (st->popup == POPUP_CAS) ? CAS_TEMPLATE_COUNT : FUNC_TEMPLATE_COUNT;
    int d = keyToDigitIndex(key);
    if (d >= 0 && d < count) {
        applyTemplatePopup(st, d);
        return;
    }
    if (key == KEY_LEFT) {
        movePicker(st,(st->popup_sel + count - 1) % count);
    } else if (key == KEY_RIGHT) {
        movePicker(st,(st->popup_sel + 1) % count);
    } else if (key == KEY_UP) {
        movePicker(st,(st->popup_sel + count - 2) % count);
    } else if (key == KEY_DOWN) {
        movePicker(st,(st->popup_sel + 2) % count);
    } else if (key == KEY_ENTER) {
        applyTemplatePopup(st, st->popup_sel);
    }
}

/* ============================================================================
 * Plot Mode Key Handling
 * ============================================================================ */

static void switchSymbToPlot(CalcState *st) {
    int first = firstActivePlotSlot(st);
    if (first >= 0 && calcSysExprUsesS(st->plot_expr[first])) {
        enterSysPlotMode(st, st->plot_expr[first]);
        return;
    }
    closePopup(st);
    st->shift = 0;
    st->alpha = 0;
    st->plot_editing_fx = false;
    st->mode = MODE_PLOT;
    st->plot_trace_mode = true;
    st->trace_exact_x = NAN;
    st->plot_trace_branch = 0;
    if (requirePlotSlot(st)) resamplePlot(st);
}

static void handleSymbKey(CalcState *st, uint32_t key) {
    if (st->popup != POPUP_NONE) {
        handlePopupKey(st, key);
        return;
    }

    if (st->plot_editing_fx) {
        if (key == KEY_F6) {
            st->plot_editing_fx = false;
            st->dirty_mask = CALC_DIRTY_FULL;
            return;
        }
        if (key == KEY_F1) {
            editorClear(&st->plot_edit);
            resetCursorBlink(st);
            st->dirty_mask |= CALC_DIRTY_ED;
            return;
        }
        if (key == KEY_F2) {
            st->shift = 0;
            st->popup = POPUP_FUNC;
            st->popup_sel = 0;
            st->dirty_mask = CALC_DIRTY_FULL;
            return;
        }
        if (key == KEY_F3) {
            if (!editorInsert(&st->plot_edit, "y", 0, 36)) setToast(st, "Editor full");
            resetCursorBlink(st);
            st->dirty_mask |= CALC_DIRTY_ED;
            return;
        }
        if (key == KEY_F4) {
            if (!editorInsert(&st->plot_edit, "=", 0, 36)) setToast(st, "Editor full");
            resetCursorBlink(st);
            st->dirty_mask |= CALC_DIRTY_ED;
            return;
        }
        if (st->alpha == 0 && st->shift == 0) {
            if (key == KEY_MATH) {
                openCatalogPopup(st);
                return;
            }
            if (key == KEY_VARS) {
                openVarsPopup(st);
                return;
            }
        }
        if ((key == KEY_ENTER && st->shift == 0) || key == KEY_F5) {
            int slot = st->plot_edit_slot;
            const char *s = st->plot_edit.buf;
            while (*s == ' ') s++;
            st->plot_editing_fx = false;
            if (strcmp(st->plot_expr[slot], s) != 0 || (*s != '\0' && !st->plot_enabled[slot])) {
                copyStrSafe(st->plot_expr[slot], sizeof(st->plot_expr[slot]), s);
                bool non_empty = (*s != '\0');
                st->plot_enabled[slot] = non_empty;
                invalidatePlotSlot(st, slot);
                if (non_empty) {
                    st->plot_trace_fn = slot;
                    queuePlotCompile(st, slot);
                    startQueuedPlotCompile(st);
                } else {
                    st->plot_compile_queue &= (uint8_t)~(1U << slot);
                    if (!plotSlotEnabled(st, st->plot_trace_fn)) {
                        st->plot_trace_fn = firstActivePlotSlot(st);
                    }
                }
            }
            st->dirty_mask = CALC_DIRTY_FULL;
            return;
        }
        if (handleEditorKey(st, &st->plot_edit, 36, key, false)) {
            resetCursorBlink(st);
            st->dirty_mask |= CALC_DIRTY_ED;
        } else if (st->shift != 0) {
            st->shift = 0;
            st->dirty_mask |= CALC_DIRTY_TOP;
        }
        return;
    }

    bool shifted = (st->shift != 0);
    if (shifted) st->shift = 0;

    if (shifted) {
        if (key == KEY_PLOT) { openPlotSetupPopup(st); return; }
        if (key == KEY_NUM)  { openNumSetupPopup(st); return; }
        if (key == KEY_SYMB) { openModesPopup(st); return; }
    }

    switch (key) {
    case KEY_UP:
        st->symb_sel = (st->symb_sel + CALC_PLOT_SLOTS - 1) % CALC_PLOT_SLOTS;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    case KEY_DOWN:
        st->symb_sel = (st->symb_sel + 1) % CALC_PLOT_SLOTS;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    case KEY_F1:
    case KEY_ENTER:
        st->plot_edit_slot = st->symb_sel;
        editorSetText(&st->plot_edit, st->plot_expr[st->symb_sel], 36);
        st->plot_editing_fx = true;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    case KEY_F2: {
        int s = st->symb_sel;
        if (st->plot_expr[s][0] != '\0') {
            st->plot_enabled[s] = !st->plot_enabled[s];
            if (st->plot_enabled[s] && !plotSamplesMatchView(st, s)) {
                queuePlotCompile(st, s);
                startQueuedPlotCompile(st);
            } else if (!st->plot_enabled[s]) {
                st->plot_compile_queue &= (uint8_t)~(1U << s);
                if (st->plot_trace_fn == s) st->plot_trace_fn = firstActivePlotSlot(st);
            }
            st->dirty_mask = CALC_DIRTY_FULL;
        }
        return;
    }
    case KEY_F3:
    case KEY_BACKSPACE: {
        int s = st->symb_sel;
        st->plot_expr[s][0] = '\0';
        st->plot_enabled[s] = false;
        st->plot_compile_queue &= (uint8_t)~(1U << s);
        invalidatePlotSlot(st, s);
        if (st->plot_trace_fn == s) st->plot_trace_fn = firstActivePlotSlot(st);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    case KEY_F4:
        openPlotSetupPopup(st);
        return;
    case KEY_F5:
    case KEY_PLOT:
        switchSymbToPlot(st);
        return;
    case KEY_NUM:
        enterTableMode(st);
        return;
    case KEY_F6:
        st->mode = MODE_CALC;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    default:
        /* Direct typing starts inline editing of the selected slot */
        st->plot_edit_slot = st->symb_sel;
        editorClear(&st->plot_edit);
        if (shifted) st->shift = 1;
        if (handleEditorKey(st, &st->plot_edit, 36, key, false)) {
            st->plot_editing_fx = true;
            resetCursorBlink(st);
            st->dirty_mask = CALC_DIRTY_FULL;
        } else {
            st->shift = 0;
            st->dirty_mask |= CALC_DIRTY_TOP;
        }
        return;
    }
}

static void handleTableKey(CalcState *st, uint32_t key) {
    if (st->popup != POPUP_NONE) {
        handlePopupKey(st, key);
        return;
    }

    bool shifted = (st->shift != 0);
    if (shifted) {
        st->shift = 0;
        if (key == KEY_NUM)  { openNumSetupPopup(st); return; }
        if (key == KEY_PLOT) { openPlotSetupPopup(st); return; }
        if (key == KEY_SYMB) { openModesPopup(st); return; }
        st->dirty_mask |= CALC_DIRTY_TOP;
    }

    const double step = tableStep(st);
    if (!shifted && (key == KEY_1 || key == KEY_2 || key == KEY_3 || key == KEY_4)) {
        const int slot = keyToDigitIndex(key);
        if (plotSlotEnabled(st, slot)) tableChoose(st, slot);
        else setToast(st, "Curve empty/off (SYMB)");
        return;
    }
    switch (key) {
    case KEY_UP:
    case KEY_DOWN:
    case KEY_F1:
    case KEY_F2: {
        const int delta = key == KEY_UP ? -1 : key == KEY_DOWN ? 1 : key == KEY_F1 ? -6 : 6;
        const int64_t next = (int64_t)st->table_row + delta;
        if (next < INT32_MIN || next > INT32_MAX-6 ||
            !usableTable(st->table_x0, step, (int)next)) {
            setToast(st, "Table limit");
            break;
        }
        st->table_row = (int)next;
        if ((delta == 1 || delta == -1) && st->dirty_mask == 0 && !st->toast_until_ms &&
            !st->plot_pending && !st->plot_compile_queue && !st->engine.isBusy()) {
            st->table_delta = delta;
            st->dirty_mask = CALC_DIRTY_TABLE;
        } else st->dirty_mask = CALC_DIRTY_FULL;
        break;
    }
    case KEY_F3:
        st->table_x0 = 0.0;
        st->table_row = 0;
        st->dirty_mask = CALC_DIRTY_FULL;
        break;
    case KEY_LEFT:
    case KEY_RIGHT:
    case KEY_F4: {
        const int delta = key == KEY_LEFT ? TABLE_STEP_COUNT - 1 : 1;
        const int next = (st->table_step_idx + delta) % TABLE_STEP_COUNT;
        const double x = tableX(st);
        if (!usableTable(x, kTableSteps[next])) {
            setToast(st, "Table limit");
            break;
        }
        st->table_x0 = x;
        st->table_row = 0;
        st->table_custom_step = 0.0;
        st->table_step_idx = next;
        st->dirty_mask = CALC_DIRTY_FULL;
        break;
    }
    case KEY_F5: {
        int n = activePlotCount(st);
        if (n > 2 && st->table_detail) {
            tableChoose(st, nextActivePlotSlot(st, st->table_fn, 1));
        } else if (n > 2) {
            st->table_col_offset = (st->table_col_offset + 1) % (n - 1);
            int slot = firstActivePlotSlot(st);
            for (int i = 0; i < st->table_col_offset; ++i)
                slot = nextActivePlotSlot(st, slot, 1);
            tableChoose(st, slot);
        } else tableToPlot(st);
        break;
    }
    case KEY_SYMB:
        enterSymbMode(st);
        break;
    case KEY_PLOT:
    case KEY_ENTER:
        tableToPlot(st);
        break;
    case KEY_NUM:
        st->table_detail = !st->table_detail;
        st->dirty_mask = CALC_DIRTY_FULL;
        break;
    case KEY_F6:
        if (st->table_detail) {
            st->table_detail = false;
            st->dirty_mask = CALC_DIRTY_FULL;
            break;
        }
        // Back cancels table navigation, including off-screen jumps.
        st->mode = MODE_PLOT;
        if (requirePlotSlot(st)) resamplePlot(st);
        break;
    default:
        break;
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

static void handlePlotKey(CalcState *st, uint32_t key, bool is_repeat) {
    if (st->popup != POPUP_NONE) {
        handlePopupKey(st, key);
        return;
    }

    /* Normal Plot navigation / controls */
    bool shifted = (st->shift != 0) || (is_repeat && flint::pal::input::is_key_down(KEY_SHIFT));
    if (st->shift != 0) {
        st->shift = 0;
    }

    if (shifted) {
        if (key == KEY_PLOT) { openPlotSetupPopup(st); return; }
        if (key == KEY_NUM)  { openNumSetupPopup(st); return; }
        if (key == KEY_SYMB) { openModesPopup(st); return; }
    }

    if (!shifted && !is_repeat && key == KEY_0) {
        jumpPlotX(st,0.0);
        return;
    }
    if (!shifted && !is_repeat && key == KEY_6) {
        openJumpXPopup(st);
        return;
    }
    if (!shifted && !is_repeat && key == KEY_9) {
        runPlotAnalysis(st, 8);
        return;
    }
    // Numeric 5 is distinct from F5, Shift keys, and MATH -> 5.
    if (!shifted && !is_repeat && key == KEY_5) {
        st->plot_trace_slope = !st->plot_trace_slope;
        if (!st->plot_trace_mode || st->toast_until_ms) {
            st->plot_trace_mode = true;
            st->toast_until_ms = 0;
            st->dirty_mask = CALC_DIRTY_FULL;
        } else st->dirty_mask |= CALC_DIRTY_TOP;
        return;
    }

    /* Quick jump Trace to f1..f4 via keys 1..4 */
    if (!shifted && (key == KEY_1 || key == KEY_2 || key == KEY_3 || key == KEY_4)) {
        int s = (key == KEY_1) ? 0 : ((key == KEY_2) ? 1 : ((key == KEY_3) ? 2 : 3));
        if (plotSlotEnabled(st, s)) {
            selectTrace(st, s, 0);
        } else {
            snprintf(st->scratch, sizeof(st->scratch),
                     ui_tr("f%d empty/off (SYMB)", "f%d 为空或未启用"), s + 1);
            setToast(st, st->scratch);
            st->dirty_mask = CALC_DIRTY_FULL;
        }
        return;
    }

    switch (key) {
    case KEY_F1:
        st->plot_trace_mode = !st->plot_trace_mode;
        st->plot_trace_slope = false;
        st->dirty_mask = CALC_DIRTY_FULL;
        break;

    case KEY_F2:
    case KEY_PLUS:
        zoomPlot(st, 0.65);
        break;

    case KEY_F3:
    case KEY_SUBTRACTION:
        zoomPlot(st, 1.54);
        break;

    case KEY_F4:
        if (shifted) {
            openPlotAnalysisPopup(st);
        } else if (st->plot_autofit_pending) {
            // F4 again cancels an in-flight fit without moving the window.
            st->plot_autofit_pending = false;
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (st->plot_y_fitted) {
            double cy = (st->plot_y_min <= 0.0 && st->plot_y_max >= 0.0)
                            ? 0.0
                            : 0.5 * (st->plot_y_min + st->plot_y_max);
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
        break;

    case KEY_BACKSPACE:
        st->plot_x_min = PLOT_DEFAULT_XMIN;
        st->plot_x_max = PLOT_DEFAULT_XMAX;
        st->plot_y_fitted = false;
        applySquareYRange(st, 0.0);
        st->trace_px = PLOT_W / 2;
        st->trace_exact_x = NAN;
        st->plot_autocenter_pending = true;
        resamplePlot(st);
        break;

    case KEY_MATH:
        openPlotAnalysisPopup(st);
        break;

    case KEY_NUM:
        enterTableMode(st);
        break;

    case KEY_F5:
    case KEY_SYMB:
        enterSymbMode(st);
        break;

    case KEY_F6:
        if (shifted) {
            enterSysPlotMode(st);
            break;
        }
        st->mode = MODE_CALC;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
        break;

    case KEY_LEFT:
        if (st->plot_trace_mode) {
            int step = shifted ? 10 : 1;
            st->trace_px -= step;
            if (st->trace_px < 0) st->trace_px = 0;
            st->dirty_mask |= CALC_DIRTY_TRACE;
        } else if (panAxis(st, st->plot_x_min, st->plot_x_max, -1)) {
            st->trace_exact_x = NAN;
            resamplePlot(st);
        }
        break;

    case KEY_RIGHT:
        if (st->plot_trace_mode) {
            int step = shifted ? 10 : 1;
            st->trace_px += step;
            if (st->trace_px >= PLOT_W) st->trace_px = PLOT_W - 1;
            st->dirty_mask |= CALC_DIRTY_TRACE;
        } else if (panAxis(st, st->plot_x_min, st->plot_x_max, 1)) {
            st->trace_exact_x = NAN;
            resamplePlot(st);
        }
        break;

    case KEY_UP:
    case KEY_DOWN: {
        int dir = (key == KEY_UP) ? -1 : 1;
        int cur = plotSlotEnabled(st, st->plot_trace_fn) ? st->plot_trace_fn : firstActivePlotSlot(st);
        if (!shifted && st->plot_trace_mode && cur >= 0) {
            const int branches = st->plot_data[cur].is_implicit
                                 ? plotGetImplicitBranchCount(st, cur, st->trace_px) : 0;
            if (branches > 1) {
                int b = (st->plot_trace_branch % branches + branches) % branches;
                if (b + dir >= 0 && b + dir < branches) {
                    selectTrace(st, cur, b + dir);
                    break;
                }
            }
            if (branches > 1 || activePlotCount(st) > 1) {
                // The order is f1 top→bottom, f2 top→bottom, ... . In
                // reverse, enter the previous curve at its LAST branch;
                // otherwise Up then Down does not recover the same point.
                int next = nextActivePlotSlot(st, cur, dir);
                if (next >= 0) {
                    int count = dir < 0 && st->plot_data[next].is_implicit
                              ? (next == cur ? branches : plotGetImplicitBranchCount(st, next, st->trace_px))
                              : 0;
                    selectTrace(st, next, count > 1 ? count - 1 : 0);
                    break;
                }
            }
        }
        if (!panAxis(st, st->plot_y_min, st->plot_y_max, key == KEY_UP ? 1 : -1, PLOT_H)) break;
        if (anyPlotImplicit(st)) {
            resamplePlot(st);
            break;
        }
        st->dirty_mask = CALC_DIRTY_FULL;
        break;
    }

    default:
        if (shifted) {
            st->dirty_mask |= CALC_DIRTY_TOP;
        }
        break;
    }
}

static void handleSysPlotKey(CalcState *st, uint32_t key, bool is_repeat) {
    if (st->popup != POPUP_NONE) {
        handlePopupKey(st, key);
        return;
    }
    if (!ensureSysPlot(st)) return;
    SysPlotSession *sp = st->sys_plot;
    const bool shifted = (st->shift != 0);

    if (key == KEY_F1) {
        sp->kind = SYSPLOT_BODE;
        recomputeSysPlot(st, true);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (key == KEY_F2) {
        sp->kind = SYSPLOT_RLOCUS;
        recomputeSysPlot(st, true);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (key == KEY_F3) {
        sp->kind = SYSPLOT_NYQUIST;
        recomputeSysPlot(st, true);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (key == KEY_F4 || (!is_repeat && key == KEY_ENTER)) {
        openSysPlotTfPopup(st);
        return;
    }
    if (key == KEY_F5) {
        if (shifted && sp->kind == SYSPLOT_BODE) {
            sp->use_hz = !sp->use_hz;
            st->dirty_mask = CALC_DIRTY_FULL;
        } else {
            openSysPlotInfoPopup(st);
        }
        return;
    }
    if (key == KEY_F6) {
        st->mode = MODE_CALC;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (key == KEY_SYMB) {
        enterSymbMode(st);
        return;
    }
    if (key == KEY_PLOT) {
        if (shifted) openSysPlotTfPopup(st);
        else {
            st->mode = MODE_PLOT;
            st->dirty_mask = CALC_DIRTY_FULL;
            resamplePlot(st);
        }
        return;
    }
    if (key == KEY_LEFT || key == KEY_RIGHT) {
        int dir = (key == KEY_RIGHT) ? 1 : -1;
        int step = shifted ? 8 : 1;
        int max_n = (sp->kind == SYSPLOT_BODE) ? SYS_BODE_N
                    : (sp->kind == SYSPLOT_RLOCUS) ? SYS_RL_STEPS : SYS_NYQ_N;
        sp->trace_idx += dir * step;
        if (sp->trace_idx < 0) sp->trace_idx = 0;
        if (sp->trace_idx >= max_n) sp->trace_idx = max_n - 1;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (key == KEY_UP || key == KEY_DOWN) {
        if (sp->kind == SYSPLOT_RLOCUS && sp->rlocus.n_branches > 1) {
            int nb = sp->rlocus.n_branches;
            sp->rl_branch = (sp->rl_branch + ((key == KEY_DOWN) ? 1 : (nb - 1))) % nb;
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (sp->kind == SYSPLOT_BODE) {
            sp->use_hz = !sp->use_hz;
            st->dirty_mask = CALC_DIRTY_FULL;
        }
        return;
    }
    if (key == KEY_PLUS || key == KEY_SUBTRACTION) {
        bool zoom_in = (key == KEY_PLUS);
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
    if (key == KEY_0 || key == KEY_BACKSPACE) {
        recomputeSysPlot(st, true);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
}

/* ============================================================================
 * Calc Mode Key Handling
 * ============================================================================ */

static void handleHistoryBrowseKey(CalcState *st, uint32_t key) {
    bool shifted = (st->shift != 0);

    switch (key) {
    case KEY_UP:
        if (shifted) { st->shift = 0; st->dirty_mask |= CALC_DIRTY_TOP; }
        if (st->hist_focus > 0) {
            if (st->hist[st->hist_focus].canFlip()) st->dirty_mask|=CALC_DIRTY_SOFT;
            st->hist_focus = shifted ? 0 : st->hist_focus-1;
            st->hist_hscroll = 0;
            histEnsureVisible(st);
            st->dirty_mask |= CALC_DIRTY_HIST;
        }
        return;

    case KEY_DOWN:
        if (shifted) { st->shift = 0; st->dirty_mask |= CALC_DIRTY_TOP; }
        if (st->hist_focus + 1 < st->hist_count || shifted) {
            st->hist_focus = shifted ? st->hist_count-1 : st->hist_focus+1;
            if (st->hist[st->hist_focus].canFlip()) st->dirty_mask|=CALC_DIRTY_SOFT;
            st->hist_hscroll = 0;
            histEnsureVisible(st);
            st->dirty_mask |= CALC_DIRTY_HIST;
        } else {
            st->hist_focus = -1;
            st->hist_hscroll = 0;
            resetCursorBlink(st);
            st->dirty_mask = CALC_DIRTY_FULL;
        }
        return;

    case KEY_LEFT:
    case KEY_RIGHT: {
        const int step = shifted ? 10 : 3;
        if (shifted) { st->shift = 0; st->dirty_mask |= CALC_DIRTY_TOP; }
        const bool stable = !(st->dirty_mask & ~(CALC_DIRTY_TOP | CALC_DIRTY_PAN));
        // A newly selected card can receive RIGHT in the same FIFO batch,
        // before layout has established its bounds. Clamp it during paint.
        const int end = stable ? st->hist_end : UINT16_MAX;
        int next = st->hist_hscroll + (key == KEY_RIGHT ? step : -step);
        if (next < 0) next = 0;
        if (next > end) next = end;
        if (next != st->hist_hscroll) {
            st->hist_hscroll = next;
            st->dirty_mask |= stable ? CALC_DIRTY_PAN : CALC_DIRTY_HIST;
        }
        return;
    }

    case KEY_F1: /* CopyE */
        st->shift = 0;
        setMainEditorText(st, st->hist[st->hist_focus].expr);
        st->hist_focus = -1;
        st->hist_hscroll = 0;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;

    case KEY_F2: /* CopyR */
        st->shift = 0;
        if (!st->hist[st->hist_focus].displayError()) {
            if (!insertEditorResult(st, st->hist[st->hist_focus].visibleResult(st->live_matrix))) return;
        }
        st->hist_focus = -1;
        st->hist_hscroll = 0;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;

    case KEY_F3:
        st->shift = 0;
        handleResultView(st);
        return;

    case KEY_F4: /* 2D Pretty-Print View */
        st->shift = 0;
        openPrettyPopup(st, st->hist_focus);
        return;

    case KEY_F5:
    case KEY_BACKSPACE: {
        st->shift = 0;
        int idx = st->hist_focus;
        if (idx >= 0 && idx < st->hist_count) {
            st->dirty_mask|=CALC_DIRTY_SOFT;
            st->hist.erase(idx, st->hist_count);
            st->hist_count--;
            st->history_dirty = true;
            st->hist_hscroll = 0;
            if (st->hist_count == 0) {
                st->hist_focus = -1;
                st->dirty_mask = CALC_DIRTY_FULL;
            } else {
                if (st->hist_focus >= st->hist_count) {
                    st->hist_focus = st->hist_count - 1;
                }
                st->dirty_mask |= CALC_DIRTY_HIST;
            }
            histEnsureVisible(st);
        }
        return;
    }

    case KEY_F6: /* Edit */
        st->shift = 0;
        st->hist_focus = -1;
        st->hist_hscroll = 0;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;

    case KEY_ENTER:
        if (shifted) {
            st->shift = 0;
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

    case KEY_SYMB:
        st->shift = 0;
        enterSymbMode(st);
        return;

    case KEY_PLOT:
        st->shift = 0;
        enterPlotMode(st);
        return;

    case KEY_NUM:
        st->shift = 0;
        st->hist_focus = -1;
        enterTableMode(st);
        return;

    default:
        break;
    }

    /* Seamless return to editor if user starts typing while browsing history */
    st->hist_focus = -1;
    st->hist_hscroll = 0;
    if (useNaturalEditor(st) ? handleNaturalKey(st, key, true)
                             : handleEditorKey(st, &st->editor, CALC_ED_VIS_CHARS, key, true)) {
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
    } else if (shifted) {
        st->shift = 0;
        st->dirty_mask = CALC_DIRTY_FULL;
    }
}

// Match ordinary unclosed groups on ENTER. Use the UI scratch area for
// the complete input depth, then append all or none. Never interpret string
// contents as delimiters, or try to "fix" an already mismatched expression.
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
    editorUpdateScroll(&ed, CALC_ED_VIS_CHARS);
    return true;
}

static void handleCalcKey(CalcState *st, uint32_t key) {
    if (st->popup != POPUP_NONE) {
        handlePopupKey(st, key);
        return;
    }

    if (st->hist_focus >= 0 && st->hist_focus < st->hist_count) {
        handleHistoryBrowseKey(st, key);
        return;
    }

    /* Softkeys in Calc editor mode */
    if (key == KEY_F1) {
        bool shifted_f1 = (st->shift != 0);
        st->shift = 0;
        st->popup = shifted_f1 ? POPUP_TMPL : POPUP_CAS;
        st->popup_sel = 0;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (key == KEY_F2) {
        st->shift = 0;
        st->popup = POPUP_FUNC;
        st->popup_sel = 0;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (key == KEY_F3) {
        if (st->shift != 0 && useNaturalEditor(st)) {
            st->shift = 0;
            if (st->nat.insertMatrixCol()) {
                syncNatToLinear(st);
                setToast(st, "Matrix: +Col");
                st->dirty_mask = CALC_DIRTY_FULL;
                return;
            }
        }
        st->shift = 0;
        handleResultView(st);
        return;
    }
    if (key == KEY_F4) {
        if (st->shift != 0) {
            st->shift = 0;
            openPrettyPopup(st, st->hist_count - 1);
            return;
        }
        st->deg_mode = !st->deg_mode;
        config_set_calc_deg(st->deg_mode);
        st->dirty_mask |= (CALC_DIRTY_TOP | CALC_DIRTY_SOFT);
        return;
    }
    if (key == KEY_F5) {
        bool shifted_f5 = (st->shift != 0);
        st->shift = 0;
        if (shifted_f5) {
            openEePopup(st);
            return;
        }
        st->popup = POPUP_MENU;
        st->popup_sel = 0;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (key == KEY_F6) {
        bool shifted_f6 = (st->shift != 0);
        st->shift = 0;
        if (shifted_f6) {
            enterSysPlotMode(st);
            return;
        }
        enterPlotMode(st);
        return;
    }

    /* HP 39gII View Trinity (SYMB/PLOT/NUM) works even if ALPHA is active */
    if (key == KEY_SYMB) {
        if (st->shift != 0) {
            openModesPopup(st);
        } else {
            enterSymbMode(st);
        }
        return;
    }
    if (key == KEY_PLOT) {
        if (st->shift != 0) {
            openPlotSetupPopup(st);
        } else {
            enterPlotMode(st);
        }
        return;
    }
    if (key == KEY_NUM) {
        if (st->shift != 0) {
            openNumSetupPopup(st);
        } else {
            enterTableMode(st);
        }
        return;
    }

    /* Hardware shortcut keys (when not in ALPHA letter entry) */
    if (st->alpha == 0 && st->shift == 0) {
        if (key == KEY_MATH) {
            openCatalogPopup(st);
            return;
        }
        if (key == KEY_VARS) {
            openVarsPopup(st);
            return;
        }
    }

    if (key == KEY_UP) {
        if (useNaturalEditor(st) && st->nat.moveUp()) {
            resetCursorBlink(st);
            st->dirty_mask |= CALC_DIRTY_ED;
            return;
        }
        if (st->hist_count > 0) {
            st->hist_focus = st->hist_count - 1;
            st->hist_hscroll = 0;
            histEnsureVisible(st);
            st->dirty_mask = CALC_DIRTY_FULL;
        }
        return;
    }
    if (key == KEY_DOWN) {
        if (useNaturalEditor(st)) {
            if (!st->nat.moveDown()) st->nat.moveEnd();
        } else {
            st->editor.cursor = st->editor.len;
            editorUpdateScroll(&st->editor, CALC_ED_VIS_CHARS);
        }
        resetCursorBlink(st);
        st->dirty_mask |= CALC_DIRTY_ED;
        return;
    }

    if (key == KEY_ENTER && st->shift == 0) {
        if (useNaturalEditor(st)) {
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

    int prev_shift = st->shift;
    bool handled = useNaturalEditor(st)
                       ? handleNaturalKey(st, key, true)
                       : handleEditorKey(st, &st->editor, CALC_ED_VIS_CHARS, key, true);
    if (handled) {
        resetCursorBlink(st);
        /* Partial editor redraw (renderScreen auto-flags HIST if height changed) */
        st->dirty_mask |= CALC_DIRTY_ED;
        if (st->shift != prev_shift) {
            st->dirty_mask |= CALC_DIRTY_TOP;
        }
    } else if (st->shift != 0) {
        st->shift = 0;
        st->dirty_mask |= CALC_DIRTY_TOP;
    }
}

/* ============================================================================
 * Global Key Dispatch
 * ============================================================================ */

static void dispatchKey(CalcState *st, uint32_t key, bool is_repeat) {
    if (st == NULL) return;
    SystemNotifyUserActivity();
    if (st->mode != MODE_PLOT) st->plot_trace_slope = false;

    // HOME can show the actual launcher without terminating a pending
    // expression. The current UI loop still owns the FIFO and CalcState.
    // Until completion only navigation, resume and cancel are enabled.
    if (st->home_wait) {
        if (key == KEY_APPS) {
            st->home_wait = false;
            refreshIndicators(st, true);
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (key == KEY_ON && !st->home_cancel && st->engine.isBusy()) {
            st->engine.abortCurrent();
            st->home_cancel = true;
            SystemDrawCalcHome(key, true);
        } else if (key == KEY_HOME || key == KEY_UP || key == KEY_DOWN ||
                   key == KEY_LEFT || key == KEY_RIGHT) {
            SystemDrawCalcHome(key, st->home_cancel);
        }
        return;
    }

    // The displayed interval owns this bounded request until its reply.
    if (st->popup == POPUP_INTEGRAL && st->follow_root) {
        if (!is_repeat && (key == KEY_ON || key == KEY_F6) && st->engine.isBusy())
            st->engine.abortCurrent();
        return;
    }

    // Pending I/O owns the mailbox. A key must not replace the active
    // editor or cause a second save before the first reply is consumed.
    if (gridPopup(st->popup) && st->grid.pending) {
        if (key == KEY_ON && !st->shift &&
            (st->grid.data.cmd == GRID_SAVE || st->grid.data.cmd == GRID_STATS))
            st->engine.abortCurrent();
        st->shift = 0;
        return;
    }
    if (gridPopup(st->popup) && st->grid.editing && st->grid.dirty &&
        (key == KEY_APPS || key == KEY_HOME || (key == KEY_ON && st->shift))) {
        st->shift = 0;
        // Never display "F5: Save" while F5 still means discard.
        st->grid.confirm = GRID_PROMPT_NONE;
        st->grid.after_save = 0;
        setToast(st, "F5: Save    F6: Back");
        refreshIndicators(st, false);
        st->dirty_mask |= CALC_DIRTY_TOP | CALC_DIRTY_SOFT;
        return;
    }
    if (gridPopup(st->popup) && !st->shift && (key == KEY_ON || key == KEY_VIEWS)) {
        gridKey(st, KEY_F6);
        return;
    }

    /* Global SHIFT + ON -> Shutdown */
    if (!is_repeat && key == KEY_ON && st->shift != 0) {
        st->shift = 0;
        st->exit_code = CALC_EXIT_SHUTDOWN;
        st->running = false;
        return;
    }

    /* Modifiers */
    if (!is_repeat && key == KEY_SHIFT) {
        st->shift = (st->shift == 0) ? 1 : 0;
        if (gridPopup(st->popup)) st->dirty_mask |= CALC_DIRTY_SOFT;
        refreshIndicators(st, false);
        st->dirty_mask |= CALC_DIRTY_TOP;
        return;
    }
    if (!is_repeat && key == KEY_ALPHA) {
        if (st->shift != 0) {
            /* SHIFT+ALPHA = lowercase alpha toggle */
            st->shift = 0;
            st->alpha = (st->alpha == 2) ? 0 : 2;
        } else {
            /* ALPHA cycles off -> a..z -> A..Z -> off */
            if (st->alpha == 0) st->alpha = 2;
            else if (st->alpha == 2) st->alpha = 1;
            else st->alpha = 0;
        }
        refreshIndicators(st, false);
        st->dirty_mask |= CALC_DIRTY_TOP;
        return;
    }

    // A late solver result must not move the cursor after navigation.
    if (key != KEY_ON) st->follow_root = false;

    // Never let an auxiliary shortcut free a draft behind the user's back.
    if (st->shift && (key == KEY_HOME || key == KEY_VIEWS) &&
        (st->popup == POPUP_MATRIX || st->popup == POPUP_LIST ||
         st->popup == POPUP_PLOT_SETUP || st->popup == POPUP_NUM_SETUP ||
         st->popup == POPUP_JUMP_X || st->popup == POPUP_INTEGRAL)) {
        st->shift = 0;
        if (gridPopup(st->popup)) st->dirty_mask |= CALC_DIRTY_SOFT;
        setToast(st, "Finish editing or press F6");
        refreshIndicators(st, false);
        st->dirty_mask |= CALC_DIRTY_TOP;
        return;
    }

    /* Unshifted HOME returns to the launcher. Keep SHIFT+HOME for Modes. */
    if (!is_repeat && key == KEY_HOME) {
        if (st->shift != 0) {
            openModesPopup(st);
            refreshIndicators(st, false);
            return;
        }
        st->exit_code = CALC_EXIT_HOME;
        if (st->eval_pending && st->engine.isBusy()) {
            st->home_wait = true;
            st->home_cancel = false;
            SystemDrawCalcHome(KEY_HOME, false);
        } else {
            st->running = false;
        }
        return;
    }

    /* APPS selects the editor without reinitializing the CAS session. */
    if (!is_repeat && key == KEY_APPS) {
        if (st->shift != 0) {
            st->shift = 0;
            snprintf(st->scratch, sizeof(st->scratch), "FlintOS %s | Giac CAS",
                     flint::pal::caps().platform_name);
            setToast(st, st->scratch);
            refreshIndicators(st, false);
            st->dirty_mask |= CALC_DIRTY_TOP;
            return;
        }
        returnToCalc(st);
        return;
    }

    /* Global ON (unshifted) -> Cancel / Close / Clear / Back to Calc */
    if (!is_repeat && key == KEY_ON) {
        if (st->engine.isBusy()) {
            st->plot_compile_queue = 0U;
            st->plot_autocenter_pending = st->plot_autofit_pending = false;
            st->engine.abortCurrent();
            setToast(st, "Cancelling...");
        } else if (st->popup != POPUP_NONE) {
            closePopup(st);
        } else if (st->plot_editing_fx) {
            st->plot_editing_fx = false;
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (st->mode == MODE_CALC && st->hist_focus >= 0) {
            st->hist_focus = -1;
            st->hist_hscroll = 0;
            resetCursorBlink(st);
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (st->mode == MODE_CALC && (st->editor.len > 0 || !st->nat.isEmpty())) {
            clearMainEditor(st);
            resetCursorBlink(st);
            st->dirty_mask |= CALC_DIRTY_ED;
        } else if (st->mode != MODE_CALC) {
            st->mode = MODE_CALC;
            resetCursorBlink(st);
            st->dirty_mask = CALC_DIRTY_FULL;
        }
        return;
    }

    /* VIEWS chooses a view; modal Back and SHIFT+VIEWS help remain local. */
    if (!is_repeat && key == KEY_VIEWS) {
        if (st->shift != 0) {
            openHelpPopup(st);
            refreshIndicators(st, false);
        } else if (st->popup != POPUP_NONE) {
            closePopup(st);
        } else if (st->plot_editing_fx) {
            setToast(st, "ENTER: Save    F6: Cancel");
        } else {
            st->popup = POPUP_VIEWS;
            st->popup_sel = st->mode == MODE_CALC ? 0 : st->mode == MODE_SYMB ? 1 :
                            st->mode == MODE_PLOT ? 2 : 3;
            st->toast_until_ms = 0;
            st->dirty_mask = CALC_DIRTY_FULL;
        }
        return;
    }

    if (is_repeat && key == KEY_BACKSPACE &&
        (st->hist_focus >= 0 || st->popup == POPUP_VARS ||
         (st->mode == MODE_SYMB && !st->plot_editing_fx))) return;

    const bool consume_shift = st->shift != 0;
    if (consume_shift && key==KEY_F2 && st->popup==POPUP_NONE &&
        ((st->mode==MODE_CALC && st->hist_focus<0) || (st->mode==MODE_SYMB && st->plot_editing_fx))) {
        if (useNaturalEditor(st)) {
            if (st->nat.insertMatrixRow()) {
                syncNatToLinear(st);
                setToast(st, "Matrix: +Row");
                st->dirty_mask = CALC_DIRTY_FULL;
            } else if (st->nat.jumpToFirstEmptySlot()) {
                resetCursorBlink(st);
                st->dirty_mask |= CALC_DIRTY_ED;
            } else {
                setToast(st, "SH+F1: 2D Templates");
                st->dirty_mask |= CALC_DIRTY_HIST;
            }
        } else {
            int width;
            CalcEditor *ed=activeEditor(st,&width);
            if (!editorJumpPair(ed,width)) setToast(st,"Pair: no matching bracket");
            else {
                if (st->toast_kind == CalcState::TOAST_PAIR && st->toast_until_ms) {
                    st->toast_until_ms=0;
                    st->toast_kind = CalcState::TOAST_NONE;
                    st->dirty_mask|=CALC_DIRTY_HIST;
                }
                resetCursorBlink(st);
                st->dirty_mask|=CALC_DIRTY_ED;
            }
        }
    } else if (st->mode == MODE_SYMB) {
        handleSymbKey(st, key);
    } else if (st->mode == MODE_TABLE) {
        handleTableKey(st, key);
    } else if (st->mode == MODE_SYSPLOT) {
        handleSysPlotKey(st, key, is_repeat);
    } else if (st->mode == MODE_PLOT) {
        handlePlotKey(st, key, is_repeat);
    } else {
        handleCalcKey(st, key);
    }
    if (consume_shift && gridPopup(st->popup)) st->dirty_mask |= CALC_DIRTY_SOFT;
    // SHIFT is one-shot even if the popup ignores this key. Otherwise
    // pressing ON to dismiss the popup can unexpectedly power off.
    if (consume_shift) {
        st->shift = 0;
        st->dirty_mask |= CALC_DIRTY_TOP;
    }

    refreshIndicators(st, false);
}

/* ============================================================================
 * Engine Result Polling
 * ============================================================================ */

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
                copyStrSafe(st->ee.result_banner, sizeof(st->ee.result_banner), localizeUiMsg("Cancelled"));
                st->ee.solve_ok = false;
            } else if (st->tmp_eval.status != CALC_OK) {
                const char *err_s = st->tmp_eval.output[0] ? st->tmp_eval.output : "Solve error";
                copyStrSafe(st->ee.result_banner, sizeof(st->ee.result_banner), localizeUiMsg(err_s));
                st->ee.solve_ok = false;
            } else if (e != NULL) {
                const char *raw = st->tmp_eval.output[0] ? st->tmp_eval.output : "0";
                copyStrSafe(st->ee.result_raw, sizeof(st->ee.result_raw), raw);
                char refill[36];
                calcEeFormatResult(e, (int)st->ee.solve_target, raw,
                                   st->ee.result_banner, sizeof(st->ee.result_banner),
                                   refill, sizeof(refill), ui_is_zh());
                if (st->ee.solve_target >= 0 && st->ee.solve_target < e->param_count &&
                    refill[0] != '\0') {
                    copyStrSafe(st->ee.fields[st->ee.solve_target],
                                sizeof(st->ee.fields[0]), refill);
                    st->ee.field_sel = (uint8_t)st->ee.solve_target;
                }
                st->ee.solve_ok = true;
            }
            refreshIndicators(st, false);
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
        resetCursorBlink(st);
        refreshIndicators(st, false);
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
        refreshIndicators(st, false);
        if (st->popup == POPUP_VARS && st->popup_sel >= st->vars_list.count) {
            st->popup_sel = (st->vars_list.count > 0) ? (st->vars_list.count - 1) : 0;
            if (st->vars_scroll > st->popup_sel) st->vars_scroll = st->popup_sel;
        }
        st->dirty_mask |= CALC_DIRTY_HIST;
    }

    if (st->engine.takePurgeDone()) {
        context_changed = true;
        st->purge_pending = false;
        refreshIndicators(st, false);
        st->vars_list.count = 0;
        if (st->popup == POPUP_VARS && st->engine.beginListVars()) {
            st->vars_pending = true;
        }
        st->dirty_mask |= CALC_DIRTY_HIST;
    }

    if (CalcPlotData *result = st->engine.takePlotResult()) {
        st->plot_pending = false;
        int slot = (result->slot >= 0 && result->slot < CALC_PLOT_SLOTS) ? result->slot : 0;
        if (plotSlotEnabled(st, slot) && !plotSlotPending(st, slot) &&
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
                    activePlotCount(st) > 1) {
                    snprintf(st->scratch, sizeof(st->scratch), "f%d: %s",
                             slot + 1, localizeUiMsg(st->plot_data[slot].err_msg));
                    setToast(st, st->scratch);
                }
            } else if (st->plot_pending_deg == st->deg_mode) {
                /* Viewport changed while compiling (e.g. vertical pan on implicit plot) */
                queuePlotCompile(st, slot);
            }
        }
        settlePlotView(st);
        refreshIndicators(st, false);
        st->dirty_mask = CALC_DIRTY_FULL;
    }

    CalcRootResult root;
    const bool got_root = st->engine.takePlotRoot(&root);
    if (got_root) {
        refreshIndicators(st, false);
        if (root.action == PLOT_INTEGRAL && st->popup == POPUP_INTEGRAL && st->follow_root) {
            invalidateModalBody(st);
            st->dirty_mask |= CALC_DIRTY_SOFT;
            if (st->plot_trace_slope) st->dirty_mask |= CALC_DIRTY_TOP;
        } else st->dirty_mask = CALC_DIRTY_FULL;
    }
    if (got_root && st->follow_root && st->mode == MODE_PLOT &&
        !st->plot_pending && st->plot_compile_queue == 0U &&
        plotSlotEnabled(st, st->plot_root_slot1) &&
        (root.action != PLOT_INTERSECTION || plotSlotEnabled(st, st->plot_root_slot2))) {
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
        refreshIndicators(st, false);
        st->dirty_mask |= (CALC_DIRTY_TOP | CALC_DIRTY_HIST);
    }

    if (context_changed && (st->mode == MODE_PLOT || st->mode == MODE_TABLE))
        resamplePlot(st);
    else
        startQueuedPlotCompile(st);
}

} /* namespace */

/* ============================================================================
 * Public Entry Point
 * ============================================================================ */

extern "C" int RunNativeCalc(UI_Display *disp) {
    if (disp == NULL || !disp->hasBuffer()) {
        return CALC_EXIT_HOME;
    }

    /* Non-fatal malloc: avoids triggering fatal vApplicationMallocFailedHook if heap is tight */
    void *raw = malloc(sizeof(CalcState));
    if (raw == NULL) {
        UI_Modal::drawCard(disp, UI_APP_CALC, ui_tr("Out of memory", "内存不足"),
                           ui_tr("Returning...", "正在返回..."));
        flint::pal::os::sleep_ms(1000);
        return CALC_EXIT_HOME;
    }

    CalcState *st = new (raw) CalcState();
    st->deg_mode = config_get_calc_deg();
    st->approx_mode = config_get_calc_approx();
    st->pretty_mode = config_get_calc_pretty();
    st->natural_mode = config_get_calc_natural();
    st->nat_box_h = calcEditorBoxH(st);
    st->engine.setPlotDims(PLOT_W, PLOT_H);

    if (!st->engine.start()) {
        UI_Modal::drawCard(disp, UI_APP_CALC,
                           ui_tr("CAS worker failed to start", "CAS 工作线程启动失败"),
                           ui_tr("Returning...", "正在返回..."));
        flint::pal::os::sleep_ms(1200);
        st->~CalcState();
        free(st);
        return CALC_EXIT_HOME;
    }

    loadHistory(st);
    drainKeyFifo();

    st->last_sec = flint::pal::power::rtc_get_sec();
    st->last_hm = (st->last_sec / 60U) % 1440U;
    if constexpr (flint::pal::caps().has_battery) {
        const auto batt = flint::pal::power::battery_status();
        st->last_batt_dv = batt.external_power ? 0U : (batt.mv / 100U);
    } else {
        st->last_batt_dv = 0U;
    }
    st->last_blink_ms = flint::pal::os::ticks_ms();
    st->last_busy_ms = st->last_blink_ms;

    refreshIndicators(st, true);
    renderScreen(disp, st);

    uint32_t held_key = 0xFFFFU;
    uint32_t next_repeat_ms = 0U;

    while (st->running) {
        flint::pal::sysinfo::poll_events();
        if (flint::pal::power::should_quit()) {
            st->exit_code = CALC_EXIT_SHUTDOWN;
            st->running = false;
            break;
        }
        flint::pal::os::check_ui_suspend_point();
        if (!st->engine.isRunning()) {
            UI_Modal::drawCard(disp, UI_APP_CALC, ui_tr("CAS unavailable", "CAS 不可用"),
                               ui_tr("Returning...", "正在返回..."));
            flint::pal::os::sleep_ms(1200);
            break;
        }

        flint::pal::KeyEvent kev{};
        while (st->running && flint::pal::input::pop_event(kev)) {
            uint32_t key = static_cast<uint32_t>(kev.key);
            if (kev.pressed) {
                if (((gridPopup(st->popup) && st->grid.pending) ||
                     (st->popup == POPUP_INTEGRAL && st->follow_root)) && !st->engine.isBusy())
                    pollEngineResults(st);
                CalcMode prev_mode = st->mode;
                CalcPopup prev_popup = st->popup;
                bool prev_plot_ed = st->plot_editing_fx;

                dispatchKey(st, key, false);

                if (st->running && isRepeatableKey(key) &&
                    st->mode == prev_mode &&
                    st->popup == prev_popup &&
                    st->plot_editing_fx == prev_plot_ed) {
                    held_key = key;
                    next_repeat_ms = flint::pal::os::ticks_ms() + KEY_REPEAT_DELAY_MS;
                } else {
                    held_key = 0xFFFFU;
                }
            } else {
                if (key == held_key) {
                    held_key = 0xFFFFU;
                }
            }
        }

        if (!st->running) break;

        if (held_key != 0xFFFFU) {
            if (flint::pal::input::is_key_down(held_key)) {
                uint32_t now = flint::pal::os::ticks_ms();
                if ((int32_t)(now - next_repeat_ms) >= 0) {
                    next_repeat_ms = now + KEY_REPEAT_RATE_MS;
                    dispatchKey(st, held_key, true);
                }
            } else {
                held_key = 0xFFFFU;
            }
        }

        if (!st->running) break;

        pollEngineResults(st);
        if (st->home_wait) {
            if (!st->eval_pending) break;
            flint::pal::os::sleep_ms(10);
            continue;
        }

        uint32_t now_ms = flint::pal::os::ticks_ms();

        if (st->toast_until_ms != 0U && (int32_t)(now_ms - st->toast_until_ms) >= 0) {
            st->toast_until_ms = 0U;
            st->dirty_mask |= CALC_DIRTY_HIST;
        }

        if (st->engine.isBusy()) {
            if ((uint32_t)(now_ms - st->last_busy_ms) >= BUSY_ANIM_MS) {
                st->last_busy_ms = now_ms;
                st->busy_anim = (uint8_t)((st->busy_anim + 1U) % 3U);
                st->dirty_mask |= CALC_DIRTY_TOP;
            }
        }

        bool has_cursor =
            ((st->mode == MODE_CALC && st->hist_focus < 0 && st->popup == POPUP_NONE &&
              !st->engine.isBusy()) ||
             (st->mode == MODE_SYMB && st->plot_editing_fx && st->popup == POPUP_NONE));
        if (has_cursor && (uint32_t)(now_ms - st->last_blink_ms) >= CURSOR_BLINK_MS) {
            st->last_blink_ms = now_ms;
            st->cursor_visible = !st->cursor_visible;
            st->dirty_mask |= CALC_DIRTY_ED;
        }

        uint32_t cur_sec = flint::pal::power::rtc_get_sec();
        if (cur_sec != st->last_sec) {
            st->last_sec = cur_sec;
            if (!st->engine.isBusy() && SystemCheckAutoPowerOff()) {
                st->exit_code = CALC_EXIT_SHUTDOWN;
                st->running = false;
                break;
            }
            if (st->mode == MODE_CALC) {
                uint32_t cur_hm = (cur_sec / 60U) % 1440U;
                uint32_t cur_dv = 0U;
                if constexpr (flint::pal::caps().has_battery) {
                    const auto batt = flint::pal::power::battery_status();
                    cur_dv = batt.external_power ? 0U : (batt.mv / 100U);
                }
                if (cur_hm != st->last_hm || cur_dv != st->last_batt_dv) {
                    st->last_hm = cur_hm;
                    st->last_batt_dv = cur_dv;
                    st->dirty_mask |= CALC_DIRTY_TOP;
                }
            }
        }

        if (st->dirty_mask != 0U) {
            renderScreen(disp, st);
        }

        flint::pal::os::sleep_ms(10);
    }

    if (st->eval_pending && !st->engine.isBusy()) pollEngineResults(st);

    st->engine.stop();
    if (st->engine.varsUnsavedAfterStop()) {
        UI_Modal::drawCard(disp, UI_APP_CALC,
                           ui_tr("Variables not saved", "变量未能保存"),
                           st->engine.varsReadFailed()
                               ? ui_tr("Read failed - check storage", "读取失败，请检查存储")
                               : ui_tr("Check M/L size and storage", "请检查矩阵/列表大小与存储"));
        flint::pal::os::sleep_ms(1500);
    }
    saveHistory(st);
    if (st->history_dirty) {
        UI_Modal::drawCard(disp, UI_APP_CALC,
                           ui_tr("History not saved", "历史未能保存"),
                           ui_tr("Check storage", "请检查存储"));
        flint::pal::os::sleep_ms(1200);
    }
    config_flush_if_dirty();
    if constexpr (flint::pal::caps().has_indicators) {
        flint::pal::display::set_indicators({});
    }
    drainKeyFifo();

    int ret = st->exit_code;
    st->~CalcState();
    free(st);
    calcPrettyReleaseCache();
    return ret;
}
