/**
 * @file Core/apps/calc/CalcState.hpp
 * @brief Hardware- and UI-independent calculator state machine and shared types.
 */
#pragma once

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <span>

#include "CalcCatalog.h"
#include "CalcDecimal.h"
#include "CalcEE.h"
#include "CalcEngine.h"
#include "CalcHistory.h"
#include "CalcNaturalEdit.h"
#include "CalcPairs.h"
#include "CalcPlotProjection.h"
#include "CalcPretty.h"
#include "CalcStats.h"
#include "CalcStorage.h"
#include "CalcSysPlot.h"
#include "input/CalcInput.hpp"
#include "pal/compiler.hpp"

/* Return codes from calculator exit / RunNativeCalc() */
#ifndef CALC_EXIT_HOME
#define CALC_EXIT_HOME     0
#endif
#ifndef CALC_EXIT_SHUTDOWN
#define CALC_EXIT_SHUTDOWN 2
#endif

/* Shared history & storage sizing */
static constexpr int CALC_HIST_MAX         = 20;
static constexpr size_t CALC_HIST_EXPR_MAX = CALC_EXPR_MAX;
static constexpr size_t CALC_HIST_RES_MAX  = CALC_OUT_MAX;
static constexpr size_t CALC_HIST_LINE_MAX = CALC_HIST_EXPR_MAX + CALC_HIST_RES_MAX + 2U;
static constexpr size_t CALC_HIST_FILE_MAX = CALC_HIST_MAX * CALC_HIST_LINE_MAX + 1U;
extern const CalcStoragePaths CALC_HIST_FILES;

/* Partial-redraw dirty bitmask */
static constexpr uint8_t CALC_DIRTY_TOP    = 0x01U;
static constexpr uint8_t CALC_DIRTY_HIST   = 0x02U;
static constexpr uint8_t CALC_DIRTY_ED     = 0x04U;
static constexpr uint8_t CALC_DIRTY_SOFT   = 0x08U;
static constexpr uint8_t CALC_DIRTY_TRACE  = 0x10U;
static constexpr uint8_t CALC_DIRTY_POPUP  = 0x20U;
static constexpr uint8_t CALC_DIRTY_TABLE  = 0x40U;
static constexpr uint8_t CALC_DIRTY_RESULT = CALC_DIRTY_TABLE;
static constexpr uint8_t CALC_DIRTY_PAN    = 0x80U;
static constexpr uint8_t CALC_DIRTY_FULL   = 0x0FU;

/* Plot default x domain */
static constexpr double PLOT_DEFAULT_XMIN  = -6.5;
static constexpr double PLOT_DEFAULT_XMAX  = 6.5;

/* Animation & repeat timings */
static constexpr uint32_t CALC_KEY_REPEAT_DELAY_MS = 260U;
static constexpr uint32_t CALC_KEY_REPEAT_RATE_MS  = 45U;
static constexpr uint32_t CALC_CURSOR_BLINK_MS     = 500U;
static constexpr uint32_t CALC_BUSY_ANIM_MS        = 250U;
static constexpr uint32_t CALC_TOAST_DURATION_MS   = 1100U;

struct CalcViewport {
    int plot_w             = 256;
    int plot_h             = 98;
    int ed_vis_chars       = 40;
    int symb_vis_chars     = 36;
    int hist_visible       = 3;
    int menu_rows          = 6;
    int catalog_rows       = 5;
    int ee_vis_rows        = 4;
    int vars_vis_rows      = 5;
    int list_vis_rows      = 5;
    int plot_calc_vis_rows = 6;
    int table_vis_rows     = 6;
    int nat_min_h          = 18;
    int nat_max_h          = 56;
    int linear_ed_h        = 16;
    int softkey_y          = 111;
    int pretty_w           = 236;
    int pretty_h           = 73;

    double pixel_aspect() const noexcept {
        return (plot_w > 1) ? static_cast<double>(plot_h - 1) / static_cast<double>(plot_w - 1) : 1.0;
    }
    double default_ymin() const noexcept { return PLOT_DEFAULT_XMIN * pixel_aspect(); }
    double default_ymax() const noexcept { return PLOT_DEFAULT_XMAX * pixel_aspect(); }
};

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

enum ModeRow {
    MODE_ANGLE, MODE_FORMAT, MODE_PRETTY, MODE_NATURAL, MODE_CONTRAST,
    MODE_NOTATION, MODE_DIGITS, MODE_ROWS
};

enum class CalcInputContext : uint8_t {
    HomeWait = 0,
    IntegralBusy,
    GridPending,
    FilterSearch,
    TextEditor,
    NavOrQuick,
};

enum CalcSideEffect : uint16_t {
    CALC_FX_NONE              = 0x0000U,
    CALC_FX_REFRESH_IND       = 0x0001U,
    CALC_FX_FORCE_IND         = 0x0002U,
    CALC_FX_NOTIFY_ACTIVITY   = 0x0004U,
    CALC_FX_DRAW_HOME_OVERLAY = 0x0008U,
};

enum CalcHomeOverlayKey : uint8_t {
    CALC_HOME_KEY_HOME  = 0,
    CALC_HOME_KEY_UP    = 1,
    CALC_HOME_KEY_DOWN  = 2,
    CALC_HOME_KEY_LEFT  = 3,
    CALC_HOME_KEY_RIGHT = 4,
    CALC_HOME_KEY_ON    = 5,
};

struct CalcStepResult {
    bool clear_shift = false;
    bool clear_alpha = false;
    bool check_auto_off = false;
    uint8_t home_overlay_key = CALC_HOME_KEY_HOME;
    uint16_t effects = CALC_FX_NONE;
};

struct CalcCharItem {
    const char *label;
    const char *token;
};

enum class CalcCharPalette : uint8_t { Standard, Relations, Symbols };

struct CalcTemplateItem {
    const char *label;
    const char *text;
    int cursor_back;
};

static constexpr int CHARS_COUNT          = 24;
static constexpr int MAT_OP_COUNT         = 6;
static constexpr int LIST_OP_COUNT        = 7;
static constexpr int CAS_TEMPLATE_COUNT   = 10;
static constexpr int FUNC_TEMPLATE_COUNT  = 10;
static constexpr int MENU_ITEM_COUNT      = 10;
static constexpr int PLOT_CALC_COUNT      = 10;
static constexpr int TABLE_STEP_COUNT     = 6;
static constexpr int DISPLAY_DIGITS_COUNT = 5;

extern const CalcCharItem kCharsItems[CHARS_COUNT];
std::span<const CalcCharItem> calcCharItems(CalcCharPalette palette);
extern const char *const kMatOpNames[MAT_OP_COUNT];
extern const char *const kMatOpPrefix[MAT_OP_COUNT];
extern const char *const kListOpNames[LIST_OP_COUNT];
extern const char *const kListOpPrefix[LIST_OP_COUNT];
extern const CalcTemplateItem kCasTemplates[CAS_TEMPLATE_COUNT];
extern const CalcTemplateItem kFuncTemplates[FUNC_TEMPLATE_COUNT];
extern const char *const kMenuItems[MENU_ITEM_COUNT];
extern const char *const kPlotCalc[PLOT_CALC_COUNT];
extern const double kTableSteps[TABLE_STEP_COUNT];
extern const char *const kTableStepLabels[TABLE_STEP_COUNT];
extern const uint8_t kDisplayDigits[DISPLAY_DIGITS_COUNT];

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
};
static_assert(sizeof(GridEditor) <= 1024 + CALC_HIST_LINE_MAX,
              "statistics must share the existing history scratch");

inline bool gridPopup(CalcPopup p) { return p == POPUP_MATRIX || p == POPUP_LIST; }

struct CalcHistAnswer {
    int16_t width, height, baseline;
    bool small;
};

struct CalcHistCardLayout {
    CalcHistAnswer primary;
    uint8_t card_h, top_h, res_h;
    int8_t top_base; // -1: one linear input row
};
static_assert(sizeof(CalcHistCardLayout) <= 12, "bounded history geometry");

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
    const char *savedAlternate() const { return matrix == MatrixPreview::Ready ? "" : alternate(); }
    const char *visibleResult(const char *live) const {
        return matrix == MatrixPreview::Ready && view == View::Other ? live : shown(view);
    }
    bool visibleApprox() const { return view == View::Other ? is_error || !is_approx : is_approx; }
    bool displayError() const { return is_error && view != View::Other; }
    bool canFlip() const {
        return view != View::Archived && (matrix == MatrixPreview::Ready || (!is_error && *alternate()));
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
        if (at < changed_from) changed_from = static_cast<uint8_t>(at);
        right_match = 0;
    }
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
    CalcViewport vp;

    CalcMode mode;
    CalcPopup popup;
    int popup_sel;
    CalcCharPalette char_palette;

    bool deg_mode;
    bool approx_mode;
    bool pretty_mode;
    bool natural_mode;
    int nat_box_h;

    CalcHistory<CalcHistEntry, CALC_HIST_MAX> hist;
    int hist_count;
    int hist_focus;   /* -1 = editor focused, 0..hist_count-1 = browsing */
    int hist_scroll;  /* first visible history index */
    uint16_t hist_hscroll; /* shared position; each line clamps independently */
    uint16_t hist_end = 0;
    bool history_dirty;
    const char *live_matrix = "";
    CalcHistAnswer live_layout{};
    uint8_t live_shape = 0;
    bool history_read_failed = false;

    CalcEditor editor;
    CalcNaturalEditor nat;
    CalcEditor plot_edit;

    /* Async job state */
    bool eval_pending;
    bool eval_from_editor = false;
    bool ee_eval_active = false;
    bool remote_eval_active = false;
    bool remote_has_saved_deg = false;
    bool remote_saved_deg = false;
    char pending_expr[CALC_EXPR_MAX];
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
    union {
        CalcVarList vars_list;
        GridEditor grid;
        EePopupState ee;
        char history_io[1024 + CALC_HIST_LINE_MAX];
    };
    uint8_t last_slot[2] = {};
    uint8_t old_focus = 0, old_scroll = 0;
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
    bool plot_autofit_pending;
    uint8_t plot_compile_queue;
    bool plot_trace_mode;
    int plot_trace_fn;     /* 0..3 = f1..f4 */
    int plot_trace_branch;
    bool follow_root = false;
    bool plot_trace_slope = false;
    int8_t measured_slot = -1;
    uint16_t anchor_px = 0;
    int plot_root_slot1;
    int plot_root_slot2;
    bool plot_editing_fx;
    int plot_edit_slot;
    int symb_sel;
    bool plot_y_fitted;
    bool plot_autocenter_pending;
    double plot_x_min;
    double plot_x_max;
    double plot_y_min;
    double plot_y_max;
    int trace_px;
    double trace_exact_x = NAN;
    double measured_x, measured_y;
    CalcPlotData plot_data[CALC_PLOT_SLOTS];

    /* NUM Value Table state */
    double table_x0;
    int table_step_idx;
    double table_custom_step;
    int table_col_offset;
    int32_t table_row = 0;
    int8_t table_delta = 0;
    int8_t table_fn = 0;
    uint8_t table_digits = 9;
    bool table_detail = false;

    /* On-demand Control/RF System Plotter */
    SysPlotSession *sys_plot = nullptr;

    /* Clipboard, setup form & on-demand Matrix/List editors */
    char clipboard[CALC_EXPR_MAX];
    int form_sel;
    char form_buf[4][48];
    int help_page;

    /* UI timers & feedback */
    bool cursor_visible;
    uint32_t last_blink_ms;
    uint32_t last_sec;
    uint32_t last_hm;
    uint32_t last_batt_dv;
    uint32_t last_service_ms;
    bool last_clock_session;
    uint32_t last_busy_ms;
    uint8_t busy_anim;

    enum ToastKind : uint8_t { TOAST_NONE = 0, TOAST_GENERAL, TOAST_PAIR, TOAST_F2D };
    char toast_msg[72];
    uint32_t toast_until_ms;
    uint8_t toast_kind = TOAST_NONE;

    char scratch[256];

    int exit_code;
    bool running;
    bool home_wait = false;
    bool home_cancel = false;
    uint8_t dirty_mask;

    CalcState();
    ~CalcState();

    void init(const CalcViewport &viewport);
    bool start_engine();
    void stop_engine();
    CalcInputContext input_context() const noexcept;
    CalcStepResult dispatch(const flint::input::CalcEvent &ev);
    uint16_t poll_engine();
    CalcStepResult tick(uint32_t now_ms, uint32_t rtc_sec, bool *woke_from_standby = nullptr,
                        bool session_clock = false);
    void save_and_cleanup(bool *vars_unsaved_out = nullptr, bool *vars_read_failed_out = nullptr,
                          bool *hist_unsaved_out = nullptr);
};

/* Pure utility & math helpers shared with frontends */
void calcCopyStrSafe(char *dst, size_t dst_sz, const char *src);
void calcFormatCompactNum(double v, char *out, size_t out_sz);
bool calcUseNaturalEditor(const CalcState *st);
CalcEditor *calcActiveEditor(CalcState *st, int *vis_chars_out);
void calcHistEnsureVisible(CalcState *st);
int calcEditorAdjacent(const CalcEditor *ed);
int calcEditorPartner(CalcEditor *ed, int at);
EditorMarks calcEditorMarks(CalcEditor *ed, int width);
int calcEditorBoxH(CalcState *st);
int calcHistBottomY(CalcState *st);
bool calcPlotSlotEnabled(const CalcState *st, int slot);
bool calcPlotSlotPending(const CalcState *st, int slot);
int calcFirstActivePlotSlot(const CalcState *st);
int calcActivePlotCount(const CalcState *st);
bool calcPlotSamplesMatchView(const CalcState *st, int slot);
bool calcPlotRpnReady(const CalcState *st, int slot);
double calcPlotPixelToX(const CalcState *st, int px);
bool calcPlotEvalAtX(const CalcState *st, int slot, double x, double *y_out);
double calcTraceX(const CalcState *st);
bool calcPlotGetTracePoint(const CalcState *st, double *x_out, double *y_out);
double calcTableStep(const CalcState *st);
double calcTableCoordinate(double anchor, double step, int row);
double calcTableX(const CalcState *st);
uint8_t calcTableDigits(const CalcState *st, int delta = 0);
int calcTableBand(int row);
double calcTableBase(const CalcState *st);
double calcNiceGridStep(double span, int target_lines);
bool calcPlotMapY(const CalcState *st, double y, double y_min, double y_max, int *py_out);
static inline int calcFastPlotRound(double v) {
    if (!(v > -32768.0)) return -32768;
    if (v > 32768.0) return 32768;
    return (v >= 0.0) ? static_cast<int>(v + 0.5) : static_cast<int>(v - 0.5);
}
void calcLoadHistory(CalcState *st);
void calcSaveHistory(CalcState *st);
bool calcCanOverlayPlot(const CalcState *st);
bool calcIsBusy(const CalcState *st);
