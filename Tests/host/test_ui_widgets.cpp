#include <cassert>
#include <cstring>

#include "services/AppHandoff.hpp"
#include "ui/FormState.hpp"
#include "ui/GridMenu.hpp"

namespace {

void test_handoff() {
    using namespace flint::services::handoff;
    clear();
    assert(peek_target() == AppId::None);

    send_calc_expr("1/(s^2+2*s+1)");
    assert(peek_target() == AppId::Calc);
    Handoff out{};
    assert(!take(AppId::Ee, out));
    assert(peek_target() == AppId::Calc);
    assert(take(AppId::Calc, out));
    assert(out.kind == PayloadKind::InsertCalcExpr);
    assert(strcmp(out.text, "1/(s^2+2*s+1)") == 0);
    assert(peek_target() == AppId::None);

    send_ee_sysplot("10/(s*(s+5))");
    assert(take(AppId::Ee, out));
    assert(out.kind == PayloadKind::OpenEeSysPlot);
    assert(strcmp(out.text, "10/(s*(s+5))") == 0);
}

void test_grid_menu() {
    flint::ui::GridMenuState m;
    m.configure(5U, 2U, 13U);
    assert(m.page_size() == 10U && m.page_count() == 2U && m.page() == 0U);
    assert(m.digit_to_index(1) == 0);
    assert(m.digit_to_index(9) == 8);
    assert(m.digit_to_index(0) == 9);
    assert(m.slot_digit_char(0U) == '1');
    assert(m.slot_digit_char(9U) == '0');

    // Navigation within page 0
    assert(!m.move_left());
    assert(!m.move_up());
    assert(m.move_down() && m.sel == 5U);
    assert(!m.move_down());
    assert(m.move_right() && m.sel == 6U);
    assert(m.move_up() && m.sel == 1U);

    // Cross page boundary via move_right at col 4
    m.set_sel(4U);
    assert(m.move_right() && m.sel == 10U && m.page() == 1U);
    assert(m.digit_to_index(1) == 10);
    assert(m.digit_to_index(3) == 12);
    assert(m.digit_to_index(4) == -1);
    assert(m.digit_to_index(0) == -1);

    // Back across page boundary via move_left at col 0
    assert(m.move_left() && m.sel == 4U && m.page() == 0U);

    // Direct page switching
    assert(m.next_page() && m.page() == 1U && m.sel == 10U);
    assert(!m.next_page());
    assert(m.prev_page() && m.page() == 0U && m.sel == 0U);
    assert(!m.prev_page());
}

void test_form_state() {
    flint::ui::FormState<6, 16> f;
    f.reset(5U);
    f.set_field(0U, "10k");
    f.set_field(1U, "4.7u");
    assert(strcmp(f.field(0U), "10k") == 0);
    assert(f.cursor == 3U);

    assert(f.cursor_left() && f.cursor == 2U);
    assert(f.insert("0") && strcmp(f.field(0U), "100k") == 0 && f.cursor == 3U);
    assert(f.backspace() && strcmp(f.field(0U), "10k") == 0 && f.cursor == 2U);
    assert(f.cursor_home() && f.cursor == 0U);
    assert(f.cursor_end() && f.cursor == 3U);

    // Overflow protection
    assert(!f.insert("1234567890123456"));
    assert(strcmp(f.field(0U), "10k") == 0);

    // Scrolling across 3 visible rows
    assert(f.focus_down(3U) && f.focus == 1U && f.scroll == 0U);
    assert(f.focus_down(3U) && f.focus == 2U && f.scroll == 0U);
    assert(f.focus_down(3U) && f.focus == 3U && f.scroll == 1U);
    assert(f.focus_down(3U) && f.focus == 4U && f.scroll == 2U);
    assert(!f.focus_down(3U));
    assert(f.focus_up(3U) && f.focus == 3U && f.scroll == 2U);
    assert(f.clear_active() == false);  // field 3 was empty
    f.set_focus(1U, 3U);
    assert(f.focus == 1U && f.scroll == 1U);
    assert(f.clear_active() && strcmp(f.field(1U), "") == 0);
}

}  // namespace

int main() {
    test_handoff();
    test_grid_menu();
    test_form_state();
    return 0;
}
