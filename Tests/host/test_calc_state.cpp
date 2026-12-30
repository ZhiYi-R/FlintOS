#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "CalcDms.hpp"
#include "CalcState.hpp"
#include "SystemConfig.h"
#include "gfx/Canvas.hpp"
#include "input/CalcInput.hpp"
#include "pal/caps.hpp"
#include "pal/display.hpp"
#include "pal/fs.hpp"
#include "pal/os.hpp"
#include "pal/power.hpp"
#include "pal/sysinfo.hpp"
#include "services/AppHandoff.hpp"
#include "services/RemoteCalc.hpp"

// Lightweight fake PAL & CalcEngine stubs (no Frontends/, no Giac .cc files).
namespace fake {

uint32_t g_ticks_ms = 1000U;
uint32_t g_rtc_sec = 3600U;
bool g_fs_mounted = false;
uint32_t g_contrast = 62U;
uint8_t g_cas_scratch[2048]{};

bool g_has_eval_result = false;
CalcEvalResult g_next_eval{};
int g_eval_calls = 0;
std::string g_last_eval_expr;
bool g_last_eval_approx = false;

void reset() {
    g_ticks_ms = 1000U;
    g_rtc_sec = 3600U;
    g_fs_mounted = false;
    g_contrast = 62U;
    g_has_eval_result = false;
    g_next_eval = {};
    g_eval_calls = 0;
    g_last_eval_expr.clear();
    g_last_eval_approx = false;
}

}  // namespace fake

namespace flint::pal {
namespace fs {
bool is_mounted() { return fake::g_fs_mounted; }
Status mount() { return Status::Ok; }
Status format() { return Status::Ok; }
Status sync_storage() { return Status::Ok; }
Status open(File &f, const char *, OpenMode) { f.handle = nullptr; return Status::NoFilesystem; }
Status read(File &, void *, uint32_t, uint32_t *out_read) { if (out_read) *out_read = 0U; return Status::NoFile; }
Status write(File &, const void *, uint32_t, uint32_t *out_written) { if (out_written) *out_written = 0U; return Status::Denied; }
Status seek(File &, uint32_t) { return Status::Invalid; }
uint32_t size(const File &) { return 0U; }
Status sync(File &) { return Status::Ok; }
Status close(File &f) { f.handle = nullptr; return Status::Ok; }
bool exists(const char *) { return false; }
Status remove(const char *) { return Status::NoFile; }
Status remove_recursive(const char *) { return Status::NoFile; }
Status mkdir(const char *) { return Status::Denied; }
Status opendir(Dir &d, const char *) { d.handle = nullptr; return Status::NoFilesystem; }
Status readdir(Dir &, Entry &, bool *has_entry) { if (has_entry) *has_entry = false; return Status::Invalid; }
Status closedir(Dir &d) { d.handle = nullptr; return Status::Ok; }
Status get_space(SpaceInfo &out) { out = {0U, 0U}; return Status::NoFilesystem; }
}  // namespace fs

namespace os {
uint32_t ticks_ms() { return fake::g_ticks_ms; }
void sleep_ms(uint32_t ms) { fake::g_ticks_ms += ms; }
void yield_tick() {}
void enter_critical() {}
void exit_critical() {}
bool sem_init(BinarySem &sem, SemSlot) {
    static int tok = 1;
    sem.handle = &tok;
    return true;
}
void sem_destroy(BinarySem &sem) { sem.handle = nullptr; }
void sem_give(BinarySem &) {}
bool sem_take(BinarySem &) { return true; }
bool start_cas_worker(void (*)(void *), void *) { return false; }
void join_cas_worker() {}
void cas_worker_finish() {}
void *try_borrow_cas_scratch(size_t n) { return (n <= sizeof(fake::g_cas_scratch)) ? fake::g_cas_scratch : nullptr; }
void release_cas_scratch() {}
uint32_t task_count() { return 2U; }
void print_task_stats() {}
void check_ui_suspend_point() {}
}  // namespace os

namespace power {
BatteryStatus battery_status() { return {4000U, false, false}; }
uint32_t cpu_freq_mhz() { return 262U; }
int32_t core_temp_c() { return 37; }
uint32_t rtc_get_sec() { return fake::g_rtc_sec; }
void rtc_set_sec(uint32_t sec) { fake::g_rtc_sec = sec; }
void set_power_policy(PowerPolicy) {}
void set_usb_charge(bool) {}
void perf_hint_acquire(PerfHint) {}
void perf_hint_release(PerfHint) {}
void perf_pulse_interactive() {}
PerfStatus perf_status() { return {2U, 3U, 45U}; }
size_t format_perf_detail(char *buf, size_t sz) {
    if (buf && sz) { buf[0] = '\0'; }
    return 0U;
}
void reboot() { std::abort(); }
bool power_off() { std::abort(); }
bool standby() { return true; }
bool should_quit() { return false; }
}  // namespace power

namespace display {
uint8_t *framebuffer() { return nullptr; }
void flush_rect(const uint8_t *, uint32_t, uint32_t, uint32_t, uint32_t) {}
void set_contrast(uint32_t c) { fake::g_contrast = c; }
void set_grayscale(bool) {}
void set_indicators(IndicatorState) {}
}  // namespace display

namespace sysinfo {
void get_mem_stats(MemStats &out) {
    out = {64U * 1024U, 256U * 1024U, 16U * 1024U, 128U * 1024U, 1.0f, false, false};
}
void set_swap_enabled(bool) {}
size_t format_heap_detail(char *buf, size_t sz) {
    if (buf && sz) { buf[0] = '\0'; }
    return 0U;
}
CasSlabRegion get_cas_slab() { return {nullptr, nullptr, nullptr, nullptr}; }
void poll_events() {}
}  // namespace sysinfo
}  // namespace flint::pal

// Lightweight CalcEngine stub
CalcEngine::CalcEngine() = default;
CalcEngine::~CalcEngine() = default;
bool CalcEngine::start() {
    m_running = true;
    m_ready = true;
    return true;
}
void CalcEngine::stop() {
    m_running = false;
    m_ready = false;
    m_busy = false;
}
void CalcEngine::abortCurrent() { m_busy = false; }
bool CalcEngine::beginEval(const char *expr, bool approx, bool) {
    if (!expr || !*expr || m_busy) return false;
    fake::g_eval_calls++;
    fake::g_last_eval_expr = expr;
    fake::g_last_eval_approx = approx;
    m_busy = true;
    return true;
}
bool CalcEngine::takeEvalResult(CalcEvalResult *out) {
    if (!fake::g_has_eval_result || !out) return false;
    *out = fake::g_next_eval;
    fake::g_has_eval_result = false;
    m_busy = false;
    m_has_answer = true;
    return true;
}
bool CalcEngine::beginReset() { return false; }
bool CalcEngine::takeResetDone() { return false; }
bool CalcEngine::beginListVars() { return false; }
bool CalcEngine::takeVarsList(CalcVarList *) { return false; }
bool CalcEngine::beginPurgeVar(const char *) { return false; }
bool CalcEngine::takePurgeDone() { return false; }
bool CalcEngine::beginGrid(const CalcGrid &, bool) { return false; }
bool CalcEngine::takeGrid(CalcGrid *) { return false; }
bool CalcEngine::beginPlotCompile(const char *, bool, double, double, double, double,
                                  int, int, bool) { return false; }
CalcPlotData *CalcEngine::takePlotResult() { return nullptr; }
bool CalcEngine::beginPlotMeasure(CalcPlotAction, int, bool, double, double, double) { return false; }
bool CalcEngine::beginPlotRootForSlots(bool, int, int, bool, double, double, double) { return false; }
bool CalcEngine::takePlotRoot(CalcRootResult *) { return false; }
bool CalcEngine::tryDirectRoot(bool, int, int, bool, double, double, double, CalcRootResult &) const { return false; }
CalcRootResult CalcEngine::measureFastPlot(CalcPlotAction, const CalcPlotData &, bool, double) const {
    return CalcRootResult{};
}
bool CalcEngine::evalPlotFast(double x0, double x1, int n, bool, CalcPlotData *out,
                              int slot, float *) const {
    if (!out || n < 2 || n > CALC_PLOT_MAX_SAMPLES) return false;
    out->slot = slot;
    out->valid = true;
    out->is_implicit = false;
    out->count = n;
    out->x_min = x0;
    out->x_max = x1;
    out->y_min_auto = -1.0f;
    out->y_max_auto = 1.0f;
    for (int i = 0; i < n; ++i) {
        const double x = x0 + (x1 - x0) * static_cast<double>(i) / static_cast<double>(n - 1);
        out->samples.y[i] = static_cast<float>(std::sin(x));
    }
    return true;
}
bool CalcEngine::evalPlotPointFast(double x, bool, double *y_out, int) const {
    if (!y_out) return false;
    *y_out = std::sin(x);
    return true;
}
bool CalcEngine::evalImplicitPointFast(double, double, bool, double *, int) const { return false; }

bool calcEvalSimpleNumeric(const char *expr, bool, double *out) {
    if (!expr || !out) return false;
    char *end = nullptr;
    const double v = std::strtod(expr, &end);
    if (end == expr || *end != '\0' || !std::isfinite(v)) return false;
    *out = v;
    return true;
}

void calcNormalizeMathUtf8(const char *in, char *out, size_t cap, bool *changed, bool) {
    if (changed) *changed = false;
    if (!out || cap == 0U) return;
    if (!in) { out[0] = '\0'; return; }
    std::strncpy(out, in, cap - 1U);
    out[cap - 1U] = '\0';
}

// Headless Canvas spy to confirm CalcPretty and CalcNaturalEdit render without UI_Display.
struct CanvasSpy {
    int draws = 0;
    int chars = 0;
    int lines = 0;
    int rects = 0;
    int glyphs = 0;
};

flint::gfx::Canvas make_spy_canvas(CanvasSpy *spy) {
    using flint::gfx::Canvas;
    using flint::gfx::Color;
    return Canvas{
        .ctx = spy,
        .has_buffer = [](void *) { return true; },
        .set_clip = [](void *, int, int, int, int) {},
        .reset_clip = [](void *) {},
        .draw_point = [](void *c, int, int, Color) { static_cast<CanvasSpy *>(c)->draws++; },
        .draw_hline = [](void *c, int, int, int, Color) {
            auto *s = static_cast<CanvasSpy *>(c);
            s->draws++;
            s->lines++;
        },
        .draw_vline = [](void *c, int, int, int, Color) {
            auto *s = static_cast<CanvasSpy *>(c);
            s->draws++;
            s->lines++;
        },
        .draw_line = [](void *c, int, int, int, int, Color) {
            auto *s = static_cast<CanvasSpy *>(c);
            s->draws++;
            s->lines++;
        },
        .draw_rect = [](void *c, int, int, int, int, Color, Color) {
            auto *s = static_cast<CanvasSpy *>(c);
            s->draws++;
            s->rects++;
        },
        .draw_round_rect = [](void *c, int, int, int, int, Color, Color) {
            auto *s = static_cast<CanvasSpy *>(c);
            s->draws++;
            s->rects++;
        },
        .draw_char_ascii = [](void *c, int, int, char, uint8_t, Color, Color) {
            auto *s = static_cast<CanvasSpy *>(c);
            s->draws++;
            s->chars++;
        },
        .draw_math_glyph = [](void *c, int, int, const uint8_t *, int, int, Color) {
            auto *s = static_cast<CanvasSpy *>(c);
            s->draws++;
            s->glyphs++;
        },
        .draw_text_raw = [](void *c, int, int, uint8_t, Color, Color, const char *str) {
            auto *s = static_cast<CanvasSpy *>(c);
            s->draws++;
            if (str) s->chars += static_cast<int>(std::strlen(str));
        },
        .measure_text_px_fn = [](void *, const char *str, uint8_t fs) {
            const int cw = (fs >= 12U) ? 6 : 5;
            return str ? static_cast<int>(std::strlen(str)) * cw : 0;
        },
    };
}

static void test_editor_eval_and_history() {
    using flint::input::CalcEvent;
    using flint::input::CalcEventKind;
    using flint::input::CalcMathAction;

    fake::reset();
    config_init();
    config_set_language(LANG_ENGLISH);
    config_set_calc_natural(false);

    CalcState st;
    CalcViewport vp{};
    st.init(vp);
    assert(st.start_engine());
    assert(!st.natural_mode);

    // Linear editor: type 1+2 and press ENTER
    st.dispatch(CalcEvent::action(CalcMathAction::Digit1));
    st.dispatch(CalcEvent::action(CalcMathAction::Add));
    st.dispatch(CalcEvent::action(CalcMathAction::Digit2));
    assert(std::strcmp(st.editor.buf, "1+2") == 0);

    // Copy & backspace & paste
    st.dispatch(CalcEvent::action(CalcMathAction::Copy, true));
    assert(std::strcmp(st.clipboard, "1+2") == 0);
    st.dispatch(CalcEvent::simple(CalcEventKind::Backspace));
    assert(std::strcmp(st.editor.buf, "1+") == 0);
    st.dispatch(CalcEvent::simple(CalcEventKind::Backspace, true));
    assert(st.editor.len == 0);
    st.dispatch(CalcEvent::action(CalcMathAction::Paste, true));
    assert(std::strcmp(st.editor.buf, "1+2") == 0);

    // Submit eval
    st.dispatch(CalcEvent::simple(CalcEventKind::Confirm));
    assert(st.eval_pending);
    assert(fake::g_eval_calls == 1);
    assert(fake::g_last_eval_expr == "1+2");

    // Ingest stubbed result with alternate form (tests F<>D toggle)
    fake::g_next_eval = {};
    fake::g_next_eval.status = CALC_OK;
    fake::g_next_eval.is_approx = false;
    std::strcpy(fake::g_next_eval.output, "3/2");
    std::strcpy(fake::g_next_eval.alternate, "1.5");
    fake::g_has_eval_result = true;
    st.poll_engine();
    assert(!st.eval_pending);
    assert(st.hist_count == 1);
    assert(std::strcmp(st.hist[0].shown(CalcHistoryText::View::Original), "3/2") == 0);
    assert(st.hist[0].canFlip());

    // Toggle F<>D via SoftAction(2)
    st.dispatch(CalcEvent::soft(2U));
    assert(st.hist[0].view == CalcHistoryText::View::Other);
    assert(std::strcmp(st.hist[0].shown(st.hist[0].view), "1.5") == 0);

    // Browse history & delete
    st.dispatch(CalcEvent::simple(CalcEventKind::NavUp));
    assert(st.hist_focus == 0);
    st.dispatch(CalcEvent::simple(CalcEventKind::Backspace));
    assert(st.hist_count == 0);
    assert(st.hist_focus == -1);

    // Natural editor input check
    config_set_calc_natural(true);
    st.natural_mode = true;
    st.dispatch(CalcEvent::action(CalcMathAction::Digit5));
    st.dispatch(CalcEvent::action(CalcMathAction::Add));
    st.dispatch(CalcEvent::action(CalcMathAction::Digit7));
    char giac_buf[CALC_EXPR_MAX]{};
    st.nat.toGiacString(giac_buf, sizeof(giac_buf));
    assert(std::strcmp(giac_buf, "5+7") == 0);

    st.stop_engine();
}

static void test_popups_and_modes() {
    using flint::input::CalcEvent;
    using flint::input::CalcEventKind;

    fake::reset();
    config_init();
    config_set_language(LANG_ENGLISH);

    CalcState st;
    CalcViewport vp{};
    st.init(vp);
    assert(st.start_engine());

    // Catalog filter search
    st.dispatch(CalcEvent::simple(CalcEventKind::OpenCatalog));
    assert(st.popup == POPUP_CATALOG);
    assert(st.input_context() == CalcInputContext::FilterSearch);
    const int all_matches = st.cat_match_count;
    st.dispatch(CalcEvent::text('s'));
    st.dispatch(CalcEvent::text('i'));
    st.dispatch(CalcEvent::text('n'));
    assert(st.cat_match_count > 0 && st.cat_match_count < all_matches);
    st.dispatch(CalcEvent::simple(CalcEventKind::CancelOrBack));
    assert(st.popup == POPUP_NONE);

    // EE handoff shortcut (SH+F5 exits Calc and targets standalone EE App)
    flint::services::handoff::clear();
    st.dispatch(CalcEvent::soft(4U, true));
    assert(!st.running);
    assert(flint::services::handoff::peek_target() == flint::services::handoff::AppId::Ee);
    flint::services::handoff::clear();
    st.running = true;

    // Incoming Calc expression handoff pre-fills editor
    flint::services::handoff::send_calc_expr("10/(s+1)");
    {
        CalcState st2;
        CalcViewport vp2{};
        config_set_calc_natural(false);
        st2.init(vp2);
        assert(std::strcmp(st2.editor.buf, "10/(s+1)") == 0);
    }

    // Templates, Modes, Views popups
    st.dispatch(CalcEvent::soft(0U, true));
    assert(st.popup == POPUP_TMPL);
    st.dispatch(CalcEvent::simple(CalcEventKind::CancelOrBack));
    st.dispatch(CalcEvent::simple(CalcEventKind::OpenModes));
    assert(st.popup == POPUP_MODES);
    st.dispatch(CalcEvent::simple(CalcEventKind::CancelOrBack));
    st.dispatch(CalcEvent::simple(CalcEventKind::OpenViews));
    assert(st.popup == POPUP_VIEWS);
    st.dispatch(CalcEvent::simple(CalcEventKind::CancelOrBack));

    // Mode switching: SYMB -> PLOT -> TABLE -> CALC
    st.dispatch(CalcEvent::simple(CalcEventKind::OpenSymb));
    assert(st.mode == MODE_SYMB);
    st.dispatch(CalcEvent::simple(CalcEventKind::OpenPlot));
    assert(st.mode == MODE_PLOT);
    st.dispatch(CalcEvent::simple(CalcEventKind::OpenTable));
    assert(st.mode == MODE_TABLE);
    st.dispatch(CalcEvent::simple(CalcEventKind::ReturnToCalc));
    assert(st.mode == MODE_CALC);

    // Pretty popup on an existing history card
    std::strcpy(st.hist[0].expr, "1/2");
    assert(st.hist[0].setResult("1/2", ""));
    st.hist[0].is_error = false;
    st.hist[0].is_approx = false;
    st.hist[0].matrix = MatrixPreview::None;
    st.hist[0].view = CalcHistoryText::View::Original;
    st.hist_count = 1;
    st.dispatch(CalcEvent::soft(3U, true));
    assert(st.popup == POPUP_PRETTY);
    st.dispatch(CalcEvent::simple(CalcEventKind::CancelOrBack));
    assert(st.popup == POPUP_NONE);

    st.stop_engine();
}

static void test_plot_viewports_256_and_320() {
    using flint::input::CalcEvent;
    using flint::input::CalcEventKind;

    // HP 39GII 256x98
    {
        CalcState st;
        CalcViewport vp{};
        vp.plot_w = 256;
        vp.plot_h = 98;
        st.init(vp);
        assert(st.start_engine());
        st.dispatch(CalcEvent::simple(CalcEventKind::OpenPlot));
        assert(st.mode == MODE_PLOT);
        assert(st.trace_px == 128);
        st.dispatch(CalcEvent::simple(CalcEventKind::NavRight, true));
        assert(st.trace_px == 138);
        const double span_before = st.plot_x_max - st.plot_x_min;
        st.dispatch(CalcEvent::simple(CalcEventKind::ZoomIn));
        assert((st.plot_x_max - st.plot_x_min) < span_before);
        st.dispatch(CalcEvent::simple(CalcEventKind::ZoomOut));
        assert(st.plot_trace_mode);
        st.stop_engine();
    }

    // HP Prime 320x210 (trace_px >= 256 and anchor_px > 255)
    {
        CalcState st;
        CalcViewport vp{};
        vp.plot_w = 320;
        vp.plot_h = 210;
        st.init(vp);
        assert(st.start_engine());
        st.dispatch(CalcEvent::simple(CalcEventKind::OpenPlot));
        assert(st.mode == MODE_PLOT);
        assert(st.trace_px == 160);

        CalcEvent set_col{};
        set_col.kind = CalcEventKind::TraceSetCol;
        set_col.dx = 300;
        st.dispatch(set_col);
        assert(st.trace_px == 300);
        st.dispatch(CalcEvent::simple(CalcEventKind::NavRight, true));
        assert(st.trace_px == 310);

        st.dispatch(CalcEvent::quick(5U));  // open Jump X popup
        assert(st.popup == POPUP_JUMP_X);
        st.dispatch(CalcEvent::action(flint::input::CalcMathAction::Digit6));
        st.dispatch(CalcEvent::simple(CalcEventKind::Confirm));
        assert(st.popup == POPUP_NONE);
        assert(st.trace_px > 255);
        assert(st.anchor_px > 255);

        st.stop_engine();
    }
}

static void test_headless_canvas_spy() {
    CanvasSpy spy{};
    flint::gfx::Canvas cv = make_spy_canvas(&spy);

    CalcPrettyBounds bounds{};
    calcPrettyRenderEx(&cv, "sin(x)/sqrt(x^2+1)", 0, 0, 220, 60, 0, 0,
                       PRETTY_ALIGN_CENTER, false, flint::gfx::Color::Ink, &bounds);
    assert(bounds.ok);
    assert(spy.draws > 0);
    assert(spy.chars > 0);
    assert(spy.lines > 0);

    CanvasSpy nat_spy{};
    flint::gfx::Canvas nat_cv = make_spy_canvas(&nat_spy);
    CalcNaturalEditor nat;
    nat.init();
    assert(nat.insertFraction(false));
    assert(nat.insertChar('1'));
    assert(nat.moveRight());
    assert(nat.insertChar('2'));
    nat.render(&nat_cv, 0, 0, 240, 40, true, true);
    assert(nat_spy.draws > 0);
    assert(nat_spy.lines > 0);
    assert(nat_spy.chars >= 2);

    static const char *const kNaturalInputs[] = {
        "int(x^2,x,0,1)",
        "int(sin(x),x)",
        "diff(sin(x),x)",
        "sum(k^2,k,1,10)",
        "product(k,k,1,5)",
        "limit(sin(x)/x,x,0)",
        "surd(8,3)",
        "logb(8,2)",
        "abs(x-1)",
        "sqrt(2)/2",
        "[[1,2],[3,4]]",
        "2*x+pi/4",
    };
    for (const char *expr : kNaturalInputs) {
        CalcPrettyBounds mb{};
        assert(calcPrettyMeasure(expr, false, &mb));
        assert(mb.ok);
        assert(mb.width > 0);
        assert(mb.height > 0);

        CanvasSpy expr_spy{};
        flint::gfx::Canvas expr_cv = make_spy_canvas(&expr_spy);
        CalcPrettyBounds rb{};
        calcPrettyRenderEx(&expr_cv, expr, 0, 0, 300, 60, 0, 0,
                           PRETTY_ALIGN_LEFT, false, flint::gfx::Color::Text, &rb);
        assert(rb.ok);
        assert(rb.width > 0);
        assert(rb.height > 0);
        assert(expr_spy.draws > 0);
    }
}

static void test_prime_semantic_keys() {
    using K = flint::input::CalcEventKind;
    using A = flint::input::CalcMathAction;
    using flint::input::CalcEvent;

    // Toggle open/close for all Prime semantic popup hotkeys
    {
        fake::reset();
        config_init();
        config_set_language(LANG_ENGLISH);
        config_set_calc_natural(false);
        CalcState st;
        CalcViewport vp{};
        st.init(vp);
        assert(st.start_engine());

        st.dispatch(CalcEvent::simple(K::OpenTemplates));
        assert(st.popup == POPUP_TMPL);
        st.dispatch(CalcEvent::simple(K::OpenTemplates));
        assert(st.popup == POPUP_NONE);

        st.dispatch(CalcEvent::simple(K::OpenCas));
        assert(st.popup == POPUP_CAS);
        st.dispatch(CalcEvent::simple(K::OpenCas));
        assert(st.popup == POPUP_NONE);

        st.dispatch(CalcEvent::simple(K::OpenFunc));
        assert(st.popup == POPUP_FUNC);
        st.dispatch(CalcEvent::simple(K::OpenFunc));
        assert(st.popup == POPUP_NONE);

        st.dispatch(CalcEvent::simple(K::OpenMenu));
        assert(st.popup == POPUP_MENU);
        st.dispatch(CalcEvent::simple(K::OpenMenu));
        assert(st.popup == POPUP_NONE);

        flint::services::handoff::clear();
        st.dispatch(CalcEvent::simple(K::OpenEe, true));
        assert(!st.running);
        assert(flint::services::handoff::peek_target() == flint::services::handoff::AppId::Ee);
        flint::services::handoff::clear();
        st.running = true;

        st.dispatch(CalcEvent::simple(K::OpenHelp));
        assert(st.popup == POPUP_HELP);
        st.dispatch(CalcEvent::simple(K::OpenHelp));
        assert(st.popup == POPUP_NONE);

        // ConfirmAlt forces approx=true
        st.approx_mode = false;
        st.dispatch(CalcEvent::action(A::Digit1));
        st.dispatch(CalcEvent::action(A::Div));
        st.dispatch(CalcEvent::action(A::Digit2));
        st.dispatch(CalcEvent::simple(K::ConfirmAlt, true));
        assert(fake::g_eval_calls == 1);
        assert(fake::g_last_eval_approx == true);
        st.engine.abortCurrent();
        st.eval_pending = false;

        // ClearInput clears editor
        st.dispatch(CalcEvent::action(A::Digit9));
        assert(st.editor.len > 0 || !st.nat.isEmpty());
        st.dispatch(CalcEvent::simple(K::ClearInput, true));
        assert(st.editor.len == 0 && st.nat.isEmpty());

        // Natural editor: ParenPair, SciExp, BracketPair, BracePair, Underscore
        config_set_calc_natural(true);
        st.natural_mode = true;
        assert(st.dispatch(CalcEvent::action(A::RParen, true)).clear_shift);
        assert(std::string(st.editor.buf) == ")");
        st.dispatch(CalcEvent::simple(K::ClearInput, true));
        st.dispatch(CalcEvent::action(A::ParenPair));
        st.dispatch(CalcEvent::action(A::Digit1));
        assert(st.dispatch(CalcEvent::action(A::RParen, true)).clear_shift);
        st.dispatch(CalcEvent::action(A::Add));
        st.dispatch(CalcEvent::action(A::Digit2));
        assert(std::string(st.editor.buf) == "(1)+2");

        st.dispatch(CalcEvent::simple(K::ClearInput, true));
        st.dispatch(CalcEvent::action(A::Digit1));
        st.dispatch(CalcEvent::action(A::Dot));
        st.dispatch(CalcEvent::action(A::Digit5));
        st.dispatch(CalcEvent::action(A::SciExp));
        st.dispatch(CalcEvent::action(A::Digit3));
        assert(std::string(st.editor.buf) == "1.5E3");

        st.dispatch(CalcEvent::simple(K::ClearInput, true));
        st.dispatch(CalcEvent::action(A::BracketPair, true));
        st.dispatch(CalcEvent::action(A::Digit2));
        assert(std::string(st.editor.buf) == "[2]");

        st.dispatch(CalcEvent::simple(K::ClearInput, true));
        st.dispatch(CalcEvent::action(A::BracePair, true));
        st.dispatch(CalcEvent::action(A::Digit3));
        assert(std::string(st.editor.buf) == "{3}");

        st.dispatch(CalcEvent::simple(K::ClearInput, true));
        st.dispatch(CalcEvent::action(A::VarX));
        st.dispatch(CalcEvent::action(A::Underscore, true));
        st.dispatch(CalcEvent::action(A::Digit1));
        assert(std::string(st.editor.buf) == "x_1");

        st.dispatch(CalcEvent::simple(K::ClearInput, true));
        st.dispatch(CalcEvent::action(A::Digit3));
        st.dispatch(CalcEvent::action(A::Digit6));
        assert(st.dispatch(CalcEvent::action(A::DmsMark, true)).clear_shift);
        st.dispatch(CalcEvent::action(A::Digit4));
        st.dispatch(CalcEvent::action(A::Digit0));
        assert(st.dispatch(CalcEvent::action(A::DmsMark, true)).clear_shift);
        st.dispatch(CalcEvent::action(A::Digit2));
        st.dispatch(CalcEvent::action(A::Digit0));
        assert(st.dispatch(CalcEvent::action(A::DmsMark, true)).clear_shift);
        assert(std::string(st.editor.buf) == "36\xC2\xB0" "40\xE2\x80\xB2" "20\xE2\x80\xB3");
        st.dispatch(CalcEvent::simple(K::Backspace));
        assert(std::string(st.editor.buf) == "36\xC2\xB0" "40\xE2\x80\xB2" "20");
        assert(st.dispatch(CalcEvent::action(A::DmsMark, true)).clear_shift);
        st.dispatch(CalcEvent::action(A::Add));
        st.dispatch(CalcEvent::action(A::Digit1));
        assert(st.dispatch(CalcEvent::action(A::DmsMark, true)).clear_shift);
        assert(std::string(st.editor.buf) == "36\xC2\xB0" "40\xE2\x80\xB2" "20\xE2\x80\xB3" "+1\xC2\xB0");

        // Linear editor: ParenPair, SciExp, BracketPair, BracePair, Underscore
        config_set_calc_natural(false);
        st.natural_mode = false;
        st.dispatch(CalcEvent::simple(K::ClearInput, true));
        assert(st.dispatch(CalcEvent::action(A::RParen, true)).clear_shift);
        assert(std::string(st.editor.buf) == ")");
        st.dispatch(CalcEvent::simple(K::ClearInput, true));
        st.dispatch(CalcEvent::action(A::ParenPair));
        st.dispatch(CalcEvent::action(A::Digit4));
        assert(st.dispatch(CalcEvent::action(A::RParen, true)).clear_shift);
        st.dispatch(CalcEvent::action(A::Add));
        st.dispatch(CalcEvent::action(A::Digit5));
        assert(std::string(st.editor.buf) == "(4)+5");

        st.dispatch(CalcEvent::simple(K::ClearInput, true));
        st.dispatch(CalcEvent::action(A::Digit1));
        st.dispatch(CalcEvent::action(A::Dot));
        st.dispatch(CalcEvent::action(A::Digit5));
        st.dispatch(CalcEvent::action(A::SciExp));
        st.dispatch(CalcEvent::action(A::Digit3));
        assert(std::string(st.editor.buf) == "1.5E3");

        st.dispatch(CalcEvent::simple(K::ClearInput, true));
        st.dispatch(CalcEvent::action(A::BracketPair, true));
        st.dispatch(CalcEvent::action(A::Digit6));
        assert(std::string(st.editor.buf) == "[6]");

        st.dispatch(CalcEvent::simple(K::ClearInput, true));
        st.dispatch(CalcEvent::action(A::BracePair, true));
        st.dispatch(CalcEvent::action(A::Digit7));
        assert(std::string(st.editor.buf) == "{7}");

        st.dispatch(CalcEvent::simple(K::ClearInput, true));
        st.dispatch(CalcEvent::action(A::VarX));
        st.dispatch(CalcEvent::action(A::Underscore, true));
        st.dispatch(CalcEvent::action(A::Digit2));
        assert(std::string(st.editor.buf) == "x_2");

        st.dispatch(CalcEvent::simple(K::ClearInput, true));
        st.dispatch(CalcEvent::action(A::Digit3));
        st.dispatch(CalcEvent::action(A::Digit6));
        assert(st.dispatch(CalcEvent::action(A::DmsMark, true)).clear_shift);
        st.dispatch(CalcEvent::action(A::Digit4));
        st.dispatch(CalcEvent::action(A::Digit0));
        assert(st.dispatch(CalcEvent::action(A::DmsMark, true)).clear_shift);
        st.dispatch(CalcEvent::action(A::Digit2));
        st.dispatch(CalcEvent::action(A::Digit0));
        assert(st.dispatch(CalcEvent::action(A::DmsMark, true)).clear_shift);
        assert(std::string(st.editor.buf) == "36\xC2\xB0" "40\xE2\x80\xB2" "20\xE2\x80\xB3");
        st.dispatch(CalcEvent::simple(K::Backspace));
        assert(std::string(st.editor.buf) == "36\xC2\xB0" "40\xE2\x80\xB2" "20");
        assert(st.dispatch(CalcEvent::action(A::DmsMark, true)).clear_shift);
        st.dispatch(CalcEvent::action(A::Add));
        st.dispatch(CalcEvent::action(A::Digit1));
        assert(st.dispatch(CalcEvent::action(A::DmsMark, true)).clear_shift);
        assert(std::string(st.editor.buf) == "36\xC2\xB0" "40\xE2\x80\xB2" "20\xE2\x80\xB3" "+1\xC2\xB0");
        st.dispatch(CalcEvent::simple(K::NavLeft));
        assert(st.editor.cursor == st.editor.len - 2);
        assert(static_cast<unsigned char>(st.editor.buf[st.editor.cursor]) == 0xC2);
        assert(static_cast<unsigned char>(st.editor.buf[st.editor.cursor + 1]) == 0xB0);
        st.dispatch(CalcEvent::simple(K::NavRight));
        assert(st.editor.cursor == st.editor.len);
        st.dispatch(CalcEvent::simple(K::Backspace));
        assert(std::string(st.editor.buf) == "36\xC2\xB0" "40\xE2\x80\xB2" "20\xE2\x80\xB3" "+1");

        st.dispatch(CalcEvent::simple(K::ClearInput, true));
        assert(st.dispatch(CalcEvent::action(A::OpenRelations, true)).clear_shift);
        assert(st.popup == POPUP_CHARS);
        assert(st.char_palette == CalcCharPalette::Relations);
        st.dispatch(CalcEvent::simple(K::NavRight));
        st.dispatch(CalcEvent::simple(K::Confirm));
        assert(std::string(st.editor.buf) == "<=");

        st.dispatch(CalcEvent::simple(K::ClearInput, true));
        assert(st.dispatch(CalcEvent::action(A::OpenSymbols, true)).clear_shift);
        assert(st.popup == POPUP_CHARS);
        assert(st.char_palette == CalcCharPalette::Symbols);
        for (int i = 0; i < 4; ++i) st.dispatch(CalcEvent::simple(K::NavRight));
        st.dispatch(CalcEvent::simple(K::Confirm));
        assert(std::string(st.editor.buf) == "\xE2\x80\xB2");

        st.stop_engine();
    }
}

static void test_dms_literal_rewrite() {
    namespace dms = flint::calc::dms;
    std::string out;

    const char *minus = "-";
    const char *p = minus;
    assert(dms::append_literal(p, out) == dms::Literal::NoMatch);
    assert(p == minus && out.empty());

    p = "36\xC2\xB0" "40\xE2\x80\xB2" "20\xE2\x80\xB3" "^2";
    assert(dms::append_literal(p, out) == dms::Literal::Converted);
    assert(out == "(36+40/60+20/3600)");
    assert(std::string(p) == "^2");

    out.clear();
    p = "1\xC2\xB0" "08\xE2\x80\xB2";
    assert(dms::append_literal(p, out) == dms::Literal::Converted);
    assert(out == "(1+8/60)");
    assert(*p == '\0');

    p = "1\xC2\xB0" "2";
    assert(dms::append_literal(p, out) == dms::Literal::Invalid);
    p = "1\xC2\xB0" "2\xE2\x80\xB3";
    assert(dms::append_literal(p, out) == dms::Literal::Invalid);
    p = "123";
    assert(dms::append_literal(p, out) == dms::Literal::NoMatch);
}

static void test_remote_calc_foreground() {
    namespace rc = flint::services::remote_calc;
    fake::reset();
    rc::reset();
    config_init();
    config_set_language(LANG_ENGLISH);
    config_set_calc_natural(false);

    CalcState st;
    CalcViewport vp{};
    st.init(vp);
    assert(st.start_engine());
    assert(rc::is_calc_active());

    // Open a popup and switch away from MODE_CALC; remote calc should bring Calc foreground.
    st.popup = POPUP_HELP;
    st.mode = MODE_PLOT;
    st.deg_mode = false;

    rc::Request req{};
    std::strcpy(req.expr, "sin(30)");
    req.approx = true;
    req.has_deg_override = true;
    req.deg_override = true;
    assert(rc::submit(req));
    assert(rc::has_pending());

    st.poll_engine();
    assert(!rc::has_pending());
    assert(st.popup == POPUP_NONE);
    assert(st.mode == MODE_CALC);
    assert(st.deg_mode == true);
    assert(st.remote_eval_active);
    assert(fake::g_last_eval_expr == "sin(30)");
    assert(fake::g_last_eval_approx == true);

    fake::g_next_eval = {};
    fake::g_next_eval.status = CALC_OK;
    fake::g_next_eval.is_approx = true;
    fake::g_next_eval.elapsed_ms = 12U;
    std::strcpy(fake::g_next_eval.output, "0.5");
    std::strcpy(fake::g_next_eval.alternate, "1/2");
    fake::g_has_eval_result = true;

    st.poll_engine();
    assert(!st.remote_eval_active);
    assert(st.deg_mode == false);  // restored after remote eval override
    assert(st.hist_count == 1);
    assert(std::strcmp(st.hist[0].expr, "sin(30)") == 0);
    assert(std::strcmp(st.hist[0].shown(CalcHistoryText::View::Original), "0.5") == 0);

    rc::Response resp{};
    assert(rc::take_done(resp));
    assert(resp.calc_status == CALC_OK && resp.is_approx && resp.elapsed_ms == 12U);
    assert(std::strcmp(resp.output, "0.5") == 0);
    assert(std::strcmp(resp.alternate, "1/2") == 0);

    st.stop_engine();
    assert(!rc::is_calc_active());
}

static void test_tick_service_and_session_clock() {
    fake::reset();
    config_init();
    config_set_language(LANG_ENGLISH);
    config_set_calc_natural(false);

    CalcState st;
    CalcViewport vp{};
    st.init(vp);
    assert(st.start_engine());

    const uint32_t t0 = fake::g_ticks_ms;
    // Frozen RTC + sub-second ticks -> auto-off service not due yet.
    auto r = st.tick(t0 + 100U, 3600U);
    assert(!r.check_auto_off);
    r = st.tick(t0 + 999U, 3600U);
    assert(!r.check_auto_off);
    // 1 s of OS time elapsed -> service fires even though rtc_sec froze;
    // engine idle -> caller may run the auto-off check.
    r = st.tick(t0 + 1000U, 3600U);
    assert(r.check_auto_off);

    // Session-clock flag transition dirties the top bar exactly once.
    st.dirty_mask = 0U;
    r = st.tick(t0 + 2000U, 3600U, nullptr, true);
    assert((st.dirty_mask & CALC_DIRTY_TOP) != 0U);
    st.dirty_mask = 0U;
    r = st.tick(t0 + 3000U, 3600U, nullptr, true);
    assert((st.dirty_mask & CALC_DIRTY_TOP) == 0U);

    st.stop_engine();
}

int main() {
    test_editor_eval_and_history();
    test_popups_and_modes();
    test_plot_viewports_256_and_320();
    test_headless_canvas_spy();
    test_prime_semantic_keys();
    test_dms_literal_rewrite();
    test_remote_calc_foreground();
    test_tick_service_and_session_clock();
    std::printf("test_calc_state: all assertions passed\n");
    return 0;
}
