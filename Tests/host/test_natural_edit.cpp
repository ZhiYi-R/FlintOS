#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "pal/display.hpp"
#include "CanvasAdapter.hpp"
#include "SystemUI.h"
#include "CalcNaturalEdit.h"

static void stub_draw(const uint8_t *, uint32_t, uint32_t, uint32_t, uint32_t) {}

static uint8_t pixel_nib(int x, int y) {
    const uint8_t *fb = flint::pal::display::framebuffer();
    uint8_t byte = fb[(x >> 1) + y * 128];
    return (x & 1) ? static_cast<uint8_t>(byte & 0x0FU) : static_cast<uint8_t>(byte >> 4);
}

static void assert_giac(const CalcNaturalEditor &ed, const char *expected) {
    char buf[256];
    bool ok = ed.toGiacString(buf, sizeof(buf));
    if (!ok || std::strcmp(buf, expected) != 0) {
        std::fprintf(stderr, "Mismatch: got '%s' (ok=%d), expected '%s'\n",
                     buf, ok ? 1 : 0, expected);
        assert(false);
    }
}

static void test_fraction_grab_and_precedence() {
    CalcNaturalEditor ed;
    ed.init();

    // 1 / x -> 1/x
    assert(ed.insertChar('1'));
    assert(ed.insertFraction(true));
    assert(ed.insertChar('x'));
    assert_giac(ed, "1/x");

    // Exit fraction, raise to power 2 -> (1/x)^2
    assert(ed.moveRight());
    assert(ed.insertSuperscript("2"));
    assert_giac(ed, "(1/x)^2");

    // (a+b) / (c-d) -> outer parens unwrapped in numerator
    ed.clear();
    assert(ed.insertParen(0));
    assert(ed.insertText("a+b"));
    assert(ed.closeParen(0));
    assert(ed.insertFraction(true));
    assert(ed.insertText("c-d"));
    assert_giac(ed, "(a+b)/(c-d)");

    // sin(x) / x -> sin(x)/x
    ed.clear();
    assert(ed.insertFunction("sin"));
    assert(ed.insertChar('x'));
    assert(ed.closeParen(0));
    assert(ed.insertFraction(true));
    assert(ed.insertChar('x'));
    assert_giac(ed, "sin(x)/x");

    // 1/2 followed by x -> implicit '*' => 1/2*x
    ed.clear();
    assert(ed.insertChar('1'));
    assert(ed.insertFraction(true));
    assert(ed.insertChar('2'));
    assert(ed.moveRight());
    assert(ed.insertChar('x'));
    assert_giac(ed, "1/2*x");

    // 2 * pi * x -> token boundary safe
    ed.clear();
    assert(ed.insertChar('2'));
    assert(ed.insertSym(NAT_SYM_PI));
    assert(ed.insertChar('x'));
    assert_giac(ed, "2*pi*x");
}

static void test_definite_integral_and_navigation() {
    CalcNaturalEditor ed;
    ed.init();

    assert(ed.insertTemplate(NAT_TMPL_DEFINT));
    assert(ed.has2DStructure());
    // Cursor starts in lower bound
    assert(ed.insertText("-1"));
    // UP jumps to upper bound
    assert(ed.moveUp());
    assert(ed.insertChar('1'));
    // DOWN jumps back to lower bound, UP returns to upper bound
    assert(ed.moveDown());
    assert(ed.moveUp());
    // RIGHT enters body
    assert(ed.moveRight());
    assert(ed.insertChar('1'));
    assert(ed.insertFraction(true));
    assert(ed.insertChar('x'));
    // UP from denominator goes to numerator
    assert(ed.moveUp());
    // UP from numerator inside integral body leaves 2D editor (history browse)
    assert(!ed.moveUp());

    assert_giac(ed, "int(1/x,x,-1,1)");

    // Walk all the way right to end, then all the way left to start
    int right_steps = 0;
    while (ed.moveRight()) {
        ++right_steps;
        assert(right_steps < 64);
    }
    int left_steps = 0;
    while (ed.moveLeft()) {
        ++left_steps;
        assert(left_steps < 64);
    }
    assert(ed.cur_row == ed.root_row && ed.cur_after == -1);
}

static void test_all_templates_and_matrix() {
    CalcNaturalEditor ed;
    ed.init();

    // Indefinite integral via optional empty bounds on NAT_TMPL_DEFINT (HP Prime style)
    ed.clear();
    assert(ed.insertTemplate(NAT_TMPL_DEFINT));
    assert(ed.moveRight()); // skip empty lo -> hi
    assert(ed.moveRight()); // skip empty hi -> body
    assert(ed.insertChar('x'));
    assert(ed.insertSuperscript("2"));
    assert(!ed.jumpToFirstEmptySlot()); // both bounds empty is valid indefinite integral
    assert_giac(ed, "int(x^2,x)");

    // Half-filled bounds: filling only lo flags missing hi
    ed.moveHome();
    assert(ed.moveRight()); // enter lo
    assert(ed.insertChar('0'));
    assert(ed.jumpToFirstEmptySlot()); // jumps to missing hi
    assert(ed.insertChar('1'));
    assert(!ed.jumpToFirstEmptySlot());
    assert_giac(ed, "int(x^2,x,0,1)");

    // Dedicated indefinite integral template
    ed.clear();
    assert(ed.insertTemplate(NAT_TMPL_INDINT));
    assert(ed.insertChar('x'));
    assert(ed.insertSuperscript("2"));
    assert_giac(ed, "int(x^2,x)");

    // Derivative
    ed.clear();
    assert(ed.insertTemplate(NAT_TMPL_DIFF));
    assert(ed.insertFunction("sin"));
    assert(ed.insertChar('x'));
    assert_giac(ed, "diff(sin(x),x)");

    // Summation: sum(1/k^2, k, 1, infinity)
    ed.clear();
    assert(ed.insertTemplate(NAT_TMPL_SUM));
    assert(ed.insertChar('1'));        // lo
    assert(ed.moveUp());               // hi
    assert(ed.insertSym(NAT_SYM_INF));
    assert(ed.moveRight());            // body
    assert(ed.insertChar('1'));
    assert(ed.insertFraction(true));
    assert(ed.insertChar('k'));
    assert(ed.insertSuperscript("2"));
    assert_giac(ed, "sum(1/(k^2),k,1,infinity)");

    // Product
    ed.clear();
    assert(ed.insertTemplate(NAT_TMPL_PROD));
    assert(ed.insertChar('1'));
    assert(ed.moveUp());
    assert(ed.insertChar('5'));
    assert(ed.moveRight());
    assert(ed.insertChar('k'));
    assert_giac(ed, "product(k,k,1,5)");

    // Limit
    ed.clear();
    assert(ed.insertTemplate(NAT_TMPL_LIMIT));
    assert(ed.insertChar('0'));
    assert(ed.moveRight());
    assert(ed.insertFunction("sin"));
    assert(ed.insertChar('x'));
    assert(ed.closeParen(0));
    assert(ed.insertFraction(true));
    assert(ed.insertChar('x'));
    assert_giac(ed, "limit(sin(x)/x,x,0)");

    // Log base
    ed.clear();
    assert(ed.insertTemplate(NAT_TMPL_LOGB));
    assert(ed.insertChar('2'));
    assert(ed.moveRight());
    assert(ed.insertChar('8'));
    assert_giac(ed, "logb(8,2)");

    // N-th root with left-operand grab: 3 [nroot] 8 -> surd(8,3)
    ed.clear();
    assert(ed.insertChar('3'));
    assert(ed.insertNthRoot(true));
    assert(ed.insertChar('8'));
    assert_giac(ed, "surd(8,3)");

    // Sqrt and Abs
    ed.clear();
    assert(ed.insertSqrt());
    assert(ed.insertAbs());
    assert(ed.insertText("x-1"));
    assert_giac(ed, "sqrt(abs(x-1))");

    // 2x2 Matrix + vertical movement + dynamic row/col expansion
    ed.clear();
    assert(ed.insertMatrix(2, 2));
    assert(ed.insertChar('1'));
    assert(ed.moveRight());
    assert(ed.insertChar('2'));
    assert(ed.moveDown()); // (0,1) -> (1,1)
    assert(ed.insertChar('4'));
    assert(ed.moveLeft()); // before '4'
    assert(ed.moveLeft()); // (1,0)
    assert(ed.insertChar('3'));
    assert_giac(ed, "[[1,2],[3,4]]");

    assert(ed.insertMatrixRow());
    assert(ed.insertChar('5'));
    assert(ed.moveRight());
    assert(ed.insertChar('6'));
    assert_giac(ed, "[[1,2],[3,4],[5,6]]");

    assert(ed.insertMatrixCol());
    assert(ed.insertChar('7'));
    assert(ed.moveDown());
    assert(ed.insertChar('8'));
    assert(ed.moveDown());
    assert(ed.insertChar('9'));
    assert_giac(ed, "[[1,2,7],[3,4,8],[5,6,9]]");
}

static void test_smart_backspace_and_empty_slots() {
    CalcNaturalEditor ed;
    ed.init();

    // Unwrap empty denominator -> keeps numerator
    assert(ed.insertChar('1'));
    assert(ed.insertFraction(true));
    assert(ed.jumpToFirstEmptySlot());
    assert(ed.backspace());
    assert_giac(ed, "1");

    // Unwrap fraction with both sides populated
    assert(ed.insertFraction(true));
    assert(ed.insertChar('2'));
    assert(ed.moveLeft()); // start of den
    assert(ed.backspace());
    assert_giac(ed, "12");

    // Unwrap empty superscript
    ed.clear();
    assert(ed.insertChar('x'));
    assert(ed.insertSuperscript(NULL));
    assert(ed.backspace());
    assert_giac(ed, "x");

    // Unwrap sqrt preserves inner expression
    ed.clear();
    assert(ed.insertSqrt());
    assert(ed.insertText("x+1"));
    assert(ed.moveLeft());
    assert(ed.moveLeft());
    assert(ed.moveLeft()); // start of radicand
    assert(ed.backspace());
    assert_giac(ed, "x+1");

    // Deleting trivially empty definite integral (with default x) removes entire template
    ed.clear();
    assert(ed.insertTemplate(NAT_TMPL_DEFINT));
    assert(ed.backspace());
    assert(ed.isEmpty());

    // Down arrow drops out of superscript back onto baseline
    ed.clear();
    assert(ed.insertChar('x'));
    assert(ed.insertSuperscript(NULL));
    assert(ed.insertChar('2'));
    assert(ed.moveDown());
    assert(ed.insertText("+1"));
    assert_giac(ed, "x^2+1");

    // Matrix: backspace trims an accidentally added empty trailing row or column
    ed.clear();
    assert(ed.insertMatrix(2, 2));
    assert(ed.insertChar('1'));
    assert(ed.moveRight());
    assert(ed.insertChar('2'));
    assert(ed.moveRight());
    assert(ed.insertChar('3'));
    assert(ed.moveRight());
    assert(ed.insertChar('4'));
    assert(ed.insertMatrixRow());
    assert(ed.backspace()); // trims empty 3rd row
    assert_giac(ed, "[[1,2],[3,4]]");
    assert(ed.insertMatrixCol());
    assert(ed.backspace()); // trims empty 3rd col
    assert_giac(ed, "[[1,2],[3,4]]");

    // Lists and function calls allow unrestricted inner editing & unwrapping
    ed.clear();
    assert(ed.insertParen(1)); // [...]
    assert(ed.insertText("1,2,3"));
    assert(ed.closeParen(1));
    assert(ed.backspace()); // enters list at end
    assert(ed.backspace()); // deletes '3'
    assert(ed.backspace()); // deletes ','
    assert_giac(ed, "[1,2]");

    // Structural protection: backspacing at start of non-empty fraction numerator preserves denominator
    ed.clear();
    assert(ed.insertChar('1'));
    assert(ed.insertFraction(true));
    assert(ed.insertChar('2'));
    assert(ed.moveUp());   // into numerator
    assert(ed.moveLeft()); // start of numerator
    assert(ed.backspace()); // jumps before fraction without destroying '2'
    assert_giac(ed, "1/2");
}

static void test_reverse_parser_roundtrips() {
    CalcNaturalEditor ed;
    ed.init();

    const char *cases[] = {
        "1/x",
        "(a+b)/(c+d)",
        "int(1/x,x,-1,1)",
        "int(x^2,x)",
        "diff(sin(x^2),x)",
        "sum(1/(k^2),k,1,infinity)",
        "product(k,k,1,10)",
        "limit(sin(x)/x,x,0)",
        "logb(8,2)",
        "surd(x+1,3)",
        "sqrt(x^2+1)",
        "abs(x-1)",
        "[[1,2],[3,4]]",
        "2*pi*theta+1"
    };
    for (const char *expr : cases) {
        assert(ed.fromString(expr));
        assert(ed.has2DStructure() || std::strcmp(expr, "2*pi*theta+1") == 0);
        assert_giac(ed, expr);
    }

    // exp(-x^2) -> e^(-x^2)
    assert(ed.fromString("exp(-x^2)"));
    assert_giac(ed, "e^(-x^2)");
}

static void test_4bpp_layout_and_render() {
    UI_Display disp(256, 127, stub_draw);
    disp.clear(UI_COL_WHITE);

    CalcNaturalEditor ed;
    ed.init();
    assert(ed.desiredBoxHeight() == 20);
    assert(ed.insertText("2+3"));
    assert(ed.desiredBoxHeight() == 20);

    assert(ed.fromString("int(1/x,x,-1,1)"));
    int h = ed.desiredBoxHeight(20, 58);
    assert(h > 24 && h <= 58);

    const int bx = 4, by = 112 - h, bw = 248;
    flint::gfx::Canvas canvas = flint::classic::make_canvas(&disp);
    ed.render(&canvas, bx, by, bw, h, true, true);

    // Verify ink pixels written inside editor box and none leaked outside
    int ink = 0;
    for (int y = by + 1; y < by + h - 1; ++y) {
        for (int x = bx + 1; x < bx + bw - 1; ++x) {
            if (pixel_nib(x, y) < 0x0F) ++ink;
        }
    }
    assert(ink > 60);
    for (int x = 0; x < 256; ++x) {
        assert(pixel_nib(x, by - 1) == 0x0F);
        assert(pixel_nib(x, by + h) == 0x0F);
    }

    // Verify all 12 visual template picker icons & bilingual names render
    disp.clear(UI_COL_WHITE);
    for (int i = 0; i < NAT_TMPL_COUNT; ++i) {
        int gx = (i % 4) * 60 + 8;
        int gy = (i / 4) * 28 + 16;
        calcNatDrawTemplateIcon(&canvas, (NatTemplateId)i, gx, gy, 54, 24, flint::gfx::Color::Ink);
        assert(calcNatTemplateName((NatTemplateId)i)[0] != '\0');
        const char *zh_name = calcNatTemplateName((NatTemplateId)i, true);
        assert(zh_name[0] != '\0' && UI_Display::hasNonAscii(zh_name));
        for (const char *p = zh_name; *p != '\0'; ) {
            if (static_cast<unsigned char>(*p) < 0x80U) { ++p; continue; }
            uint32_t cp = cjkfont::utf8_next(p);
            assert(cjkfont::glyph_index(cp) >= 0);
        }
    }
}

int main() {
    test_fraction_grab_and_precedence();
    test_definite_integral_and_navigation();
    test_all_templates_and_matrix();
    test_smart_backspace_and_empty_slots();
    test_reverse_parser_roundtrips();
    test_4bpp_layout_and_render();
}
