#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "gfx/Canvas.hpp"

/*
 * 2D natural math pretty-printer for FlintOS Calc.
 * Parses a Giac expression/result string into a bounded 192-node AST
 * (one on-demand arena, up to four small cached layouts) and renders stacked
 * fractions, superscripts, subscripts, square & n-th roots, integrals,
 * summations, products, limits, derivatives, binomials, sets, vectors,
 * matrices, and Greek/math symbols onto flint::gfx::Canvas with pan & alignment.
 */
struct CalcPrettyBounds {
    int width;
    int height;
    int baseline;
    bool ok;
};

enum CalcPrettyAlign : uint8_t {
    PRETTY_ALIGN_LEFT = 0,
    PRETTY_ALIGN_CENTER = 1,
    PRETTY_ALIGN_RIGHT = 2
};

/* Returns true if `expr` contains mathematical constructs that benefit from
 * 2D natural typesetting (fractions, powers, roots, calculus, symbols, matrices). */
bool calcPrettyHasRichMath(const char *expr);

/* Measures 2D bounding box of `expr` without drawing. Returns true on AST parse success. */
bool calcPrettyMeasure(const char *expr, bool small_root, CalcPrettyBounds *out_bounds);

/* Renders `expr` inside clip box (vx, vy, vw, vh) with scroll offset (pan_x, pan_y),
 * horizontal alignment, root size (small_root), and foreground grayscale color (fg).
 * Note: resets disp clip rect before returning. */
void calcPrettyRenderEx(flint::gfx::Canvas *disp, const char *expr,
                        int vx, int vy, int vw, int vh,
                        int pan_x, int pan_y,
                        CalcPrettyAlign align, bool small_root, flint::gfx::Color fg,
                        CalcPrettyBounds *out_bounds);

/* Convenience wrapper: centered, normal size, Color::Ink. */
void calcPrettyRender(flint::gfx::Canvas *disp, const char *expr,
                      int vx, int vy, int vw, int vh,
                      int pan_x, int pan_y,
                      CalcPrettyBounds *out_bounds);

/* UI task only. The arena owns all cached text, with no borrowed CAS pointers.
 * Large expressions can still use the full node budget. Release on exit. */
void calcPrettyReleaseCache(void);

/* Formats a Giac result string for clean 1D/fallback/VARS display (strips
 * list[/matrix[ prefixes, converts set[...] -> {...} and simple polar_complex(r,t)
 * -> r|_t) without altering the stored round-trip-safe CAS expression. */
void calcFormatPlainDisplay(const char *src, char *dst, size_t cap);
