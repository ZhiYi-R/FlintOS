/**
 * @file Frontends/prime/PrimeCalcPlots.cpp
 * @brief 320x190 RGB565 Paper & Ink scientific plot renderers (2D functions, Bode, Root Locus, Nyquist).
 */
#include "PrimeCalcInternal.hpp"

#include "CalcPlotIntegral.h"
#include "CalcPlotProjection.h"
#include "CalcPlotRpn.h"
#include "CalcSysPlot.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace flint::prime::calc_ui {

namespace {

void drawDashedHLine(PrimeDisplay *disp, int x0, int x1, int y, uint16_t col) {
    if (x0 > x1) { const int t = x0; x0 = x1; x1 = t; }
    for (int x = x0; x <= x1; x += 5) {
        disp->drawHLine(x, (x + 2 <= x1) ? (x + 2) : x1, y, col);
    }
}

void drawDashedVLine(PrimeDisplay *disp, int x, int y0, int y1, uint16_t col) {
    if (y0 > y1) { const int t = y0; y0 = y1; y1 = t; }
    for (int y = y0; y <= y1; y += 5) {
        disp->drawVLine(x, y, (y + 2 <= y1) ? (y + 2) : y1, col);
    }
}

void drawClippedMathSegment(PrimeDisplay *disp,
                            double x0, double y0, double x1, double y1,
                            double xmin, double xmax, double ymin, double ymax,
                            double x_scale, double y_scale,
                            uint16_t col, bool thick) {
    double t0 = 0.0, t1 = 1.0;
    const double dx = x1 - x0;
    const double dy = y1 - y0;
    auto clip = [&](double p, double q) -> bool {
        if (p == 0.0) return q >= 0.0;
        const double r = q / p;
        if (p < 0.0) {
            if (r > t1) return false;
            if (r > t0) t0 = r;
        } else {
            if (r < t0) return false;
            if (r < t1) t1 = r;
        }
        return true;
    };
    if (!clip(-dx, x0 - xmin) || !clip(dx, xmax - x0) ||
        !clip(-dy, y0 - ymin) || !clip(dy, ymax - y0)) {
        return;
    }
    const int px0 = kPlotX0 + static_cast<int>(lround((x0 + t0 * dx - xmin) * x_scale));
    const int py0 = kPlotY0 + static_cast<int>(lround((ymax - (y0 + t0 * dy)) * y_scale));
    const int px1 = kPlotX0 + static_cast<int>(lround((x0 + t1 * dx - xmin) * x_scale));
    const int py1 = kPlotY0 + static_cast<int>(lround((ymax - (y0 + t1 * dy)) * y_scale));
    if (thick) disp->drawLineThick(px0, py0, px1, py1, col);
    else disp->drawLine(px0, py0, px1, py1, col);
}

void drawTraceCrosshair(PrimeDisplay *disp, int px, int sy, uint16_t col) {
    // Crisp white halo behind a 2px colored cross so it pops over curves and axes.
    disp->fillRect(px - 7, sy - 2, 15, 5, kColWhite);
    disp->fillRect(px - 2, sy - 7, 5, 15, kColWhite);
    disp->drawHLine(px - 6, px + 6, sy, col);
    disp->drawHLine(px - 6, px + 6, sy + 1, col);
    disp->drawVLine(px, sy - 6, sy + 6, col);
    disp->drawVLine(px + 1, sy - 6, sy + 6, col);
    disp->fillRect(px - 1, sy - 1, 3, 3, kColWhite);
    disp->drawPoint(px, sy, col);
}

void drawSquareTraceMarker(PrimeDisplay *disp, int px, int py, uint16_t col) {
    disp->drawRoundRectR(px - 4, py - 4, 9, 9, 2, kColWhite, kColWhite);
    disp->drawRoundRectR(px - 3, py - 3, 7, 7, 2, col, kColWhite);
    disp->fillRect(px - 1, py - 1, 3, 3, col);
}

void formatTickLabel(double val, double step, char *buf, size_t cap) {
    const double clean = (fabs(val) < step * 1e-6) ? 0.0 : val;
    calcFormatCompactNum(clean, buf, cap);
}

bool computeTraceSlope(CalcState *st, int slot, double tx, double dx, double *slope_out) {
    if (!slope_out || !(dx > 0.0)) return false;
    const double h = dx * 1e-4;
    if (!(h > 0.0)) return false;
    double y0 = 0.0, y1 = 0.0;
    if (!calcPlotEvalAtX(st, slot, tx - h, &y0) ||
        !calcPlotEvalAtX(st, slot, tx + h, &y1)) {
        return false;
    }
    const double s = (y1 - y0) / (2.0 * h);
    if (!isfinite(s)) return false;
    *slope_out = s;
    return true;
}

void drawLegendOverlay(PrimeDisplay *disp, const CalcState *st) {
    int enabled[CALC_PLOT_SLOTS];
    int count = 0;
    for (int s = 0; s < CALC_PLOT_SLOTS; ++s) {
        if (calcPlotSlotEnabled(st, s)) {
            enabled[count++] = s;
        }
    }
    if (count == 0) return;

    const bool two_col = (count >= 3);
    for (int i = 0; i < count; ++i) {
        const int s = enabled[i];
        const int col_idx = two_col ? (i & 1) : 0;
        const int row_idx = two_col ? (i >> 1) : i;
        const int lx = two_col ? (28 + col_idx * 88) : 26;
        const int ly = kPlotY0 + 4 + row_idx * 12;
        const int max_w = two_col ? 84 : 168;

        char expr[40];
        const char *src = st->plot_expr[s];
        if (!src || !src[0]) src = "?";
        snprintf(expr, sizeof(expr), two_col ? "f%d:%s" : "f%d(x)=%s", s + 1, src);

        // Trim text to fit within max_w minus swatch & padding.
        const int text_max_w = max_w - 14;
        int tw = disp->measureTextPx(expr, 8);
        if (tw > text_max_w) {
            size_t len = strlen(expr);
            while (len > 3 && disp->measureTextPx(expr, 8) > text_max_w - 6) {
                expr[--len] = '\0';
            }
            if (len + 1 < sizeof(expr)) {
                expr[len] = '~';
                expr[len + 1] = '\0';
            }
            tw = disp->measureTextPx(expr, 8);
        }

        const int bw = tw + 15;
        disp->drawRoundRectR(lx, ly, bw, 12, 3, kColBorder, kColWhite);
        disp->drawRoundRectR(lx + 3, ly + 3, 6, 6, 1, -1, kColCurve[s]);
        disp->drawTextRaw(lx + 12, ly + 2, 8, kColInk, -1, expr);
    }
}

void drawCalloutPointer(PrimeDisplay *disp, int tip_x, int base_y, bool point_down) {
    // 3px triangular pointer connecting callout card edge toward the trace crosshair.
    const int x = (tip_x < 10) ? 10 : ((tip_x > kW - 11) ? (kW - 11) : tip_x);
    if (point_down) {
        disp->drawHLine(x - 3, x + 3, base_y, kColWhite);
        disp->drawHLine(x - 2, x + 2, base_y + 1, kColWhite);
        disp->drawHLine(x - 1, x + 1, base_y + 2, kColWhite);
        disp->drawPoint(x - 3, base_y + 1, kColBorderStrong);
        disp->drawPoint(x + 3, base_y + 1, kColBorderStrong);
        disp->drawPoint(x - 2, base_y + 2, kColBorderStrong);
        disp->drawPoint(x + 2, base_y + 2, kColBorderStrong);
        disp->drawPoint(x - 1, base_y + 3, kColBorderStrong);
        disp->drawPoint(x + 1, base_y + 3, kColBorderStrong);
        disp->drawPoint(x, base_y + 4, kColBorderStrong);
    } else {
        disp->drawHLine(x - 3, x + 3, base_y, kColWhite);
        disp->drawHLine(x - 2, x + 2, base_y - 1, kColWhite);
        disp->drawHLine(x - 1, x + 1, base_y - 2, kColWhite);
        disp->drawPoint(x - 3, base_y - 1, kColBorderStrong);
        disp->drawPoint(x + 3, base_y - 1, kColBorderStrong);
        disp->drawPoint(x - 2, base_y - 2, kColBorderStrong);
        disp->drawPoint(x + 2, base_y - 2, kColBorderStrong);
        disp->drawPoint(x - 1, base_y - 3, kColBorderStrong);
        disp->drawPoint(x + 1, base_y - 3, kColBorderStrong);
        disp->drawPoint(x, base_y - 4, kColBorderStrong);
    }
}

}  // namespace

void drawPlotMode(PrimeDisplay *disp, CalcState *st) {
    disp->fillRect(kPlotX0, kPlotY0, kPlotW, kPlotH, kColPaper);
    disp->setClip(kPlotX0, kPlotY0, kPlotX1, kPlotY1);

    const double dx = st->plot_x_max - st->plot_x_min;
    const double dy = st->plot_y_max - st->plot_y_min;
    if (!(dx > 0.0 && dy > 0.0)) {
        disp->resetClip();
        return;
    }

    const double gx_step = calcNiceGridStep(dx, 6);
    const double gy_step = calcNiceGridStep(dy, 7);

    // Subtle graph paper gridlines.
    if (gx_step > 0.0) {
        for (double x = ceil(st->plot_x_min / gx_step) * gx_step; x <= st->plot_x_max; x += gx_step) {
            const int px = kPlotX0 + static_cast<int>(lround((x - st->plot_x_min) / dx * (kPlotW - 1)));
            disp->drawVLine(px, kPlotY0, kPlotY1, kColGrid);
        }
    }
    if (gy_step > 0.0) {
        for (double y = ceil(st->plot_y_min / gy_step) * gy_step; y <= st->plot_y_max; y += gy_step) {
            int py = 0;
            if (calcPlotMapY(st, y, st->plot_y_min, st->plot_y_max, &py)) {
                disp->drawHLine(kPlotX0, kPlotX1, kPlotY0 + py, kColGrid);
            }
        }
    }

    // Principal X/Y axes in crisp 1px ink with 3px ticks.
    int axis_x = -1, axis_y = -1;
    if (st->plot_x_min <= 0.0 && st->plot_x_max >= 0.0) {
        axis_x = kPlotX0 + static_cast<int>(lround((-st->plot_x_min) / dx * (kPlotW - 1)));
        disp->drawVLine(axis_x, kPlotY0, kPlotY1, kColInk);
    }
    if (st->plot_y_min <= 0.0 && st->plot_y_max >= 0.0) {
        int py = 0;
        if (calcPlotMapY(st, 0.0, st->plot_y_min, st->plot_y_max, &py)) {
            axis_y = kPlotY0 + py;
            disp->drawHLine(kPlotX0, kPlotX1, axis_y, kColInk);
        }
    }
    if (axis_y >= 0 && gx_step > 0.0) {
        for (double x = ceil(st->plot_x_min / gx_step) * gx_step; x <= st->plot_x_max; x += gx_step) {
            const int px = kPlotX0 + static_cast<int>(lround((x - st->plot_x_min) / dx * (kPlotW - 1)));
            disp->drawVLine(px, axis_y - 3, axis_y + 3, kColInk);
        }
    }
    if (axis_x >= 0 && gy_step > 0.0) {
        for (double y = ceil(st->plot_y_min / gy_step) * gy_step; y <= st->plot_y_max; y += gy_step) {
            int py = 0;
            if (calcPlotMapY(st, y, st->plot_y_min, st->plot_y_max, &py)) {
                disp->drawHLine(axis_x - 3, axis_x + 3, kPlotY0 + py, kColInk);
            }
        }
    }

    // Scientific curves (2px thick explicit curves + implicit bitmasks).
    for (int s = 0; s < CALC_PLOT_SLOTS; ++s) {
        if (!calcPlotSlotEnabled(st, s)) continue;
        const CalcPlotData &pd = st->plot_data[s];
        const uint16_t col = kColCurve[s];
        if (pd.valid && pd.is_implicit && pd.implicit_bits) {
            for (int y = 0; y < pd.impl_h && y < kPlotH; ++y) {
                for (int x = 0; x < pd.impl_w && x < kPlotW; ++x) {
                    if (calcPlotImplTestBit(pd.implicit_bits, x, y, pd.impl_w, pd.impl_h)) {
                        disp->drawPoint(kPlotX0 + x, kPlotY0 + y, col);
                    }
                }
            }
        } else if (calcPlotRpnReady(st, s)) {
            int prev_x = -1, prev_y = -1;
            for (int px = 0; px < kPlotW; ++px) {
                const double x = calcPlotPixelToX(st, px);
                double y = 0.0;
                int py = 0;
                if (calcPlotEvalAtX(st, s, x, &y) &&
                    calcPlotMapY(st, y, st->plot_y_min, st->plot_y_max, &py) &&
                    py >= -10 && py < kPlotH + 10) {
                    const int sy = kPlotY0 + py;
                    if (prev_x >= 0 && abs(sy - prev_y) < kPlotH) {
                        disp->drawLineThick(prev_x, prev_y, kPlotX0 + px, sy, col);
                    } else {
                        disp->drawPoint(kPlotX0 + px, sy, col);
                        disp->drawPoint(kPlotX0 + px, sy + 1, col);
                    }
                    prev_x = kPlotX0 + px;
                    prev_y = sy;
                } else {
                    prev_x = -1;
                }
            }
        }
    }

    // Numeric axis tick labels drawn AFTER curves so paper backing keeps every glyph legible.
    const bool both_axes = (axis_x >= 0 && axis_y >= 0);
    if (gx_step > 0.0) {
        int lx_base = (axis_y >= 0) ? (axis_y + 5) : (kPlotY1 - 10);
        if (lx_base < kPlotY0 + 18) lx_base = kPlotY0 + 18;
        if (lx_base > kPlotY1 - 10) lx_base = kPlotY1 - 10;
        int last_end_x = -100;
        for (double x = ceil(st->plot_x_min / gx_step) * gx_step; x <= st->plot_x_max; x += gx_step) {
            if (both_axes && fabs(x) < gx_step * 1e-6) continue;
            const int px = kPlotX0 + static_cast<int>(lround((x - st->plot_x_min) / dx * (kPlotW - 1)));
            char lbl[16];
            formatTickLabel(x, gx_step, lbl, sizeof(lbl));
            const int tw = disp->measureTextPx(lbl, 8);
            int lx = px - tw / 2;
            if (lx < 4) lx = 4;
            if (lx + tw > kPlotX1 - 3) lx = kPlotX1 - 3 - tw;
            if (lx < last_end_x + 6) continue;
            if (axis_x >= 0 && lx <= axis_x + 2 && lx + tw >= axis_x - 2) continue;
            disp->fillRect(lx - 1, lx_base - 1, tw + 2, 10, kColPaper);
            disp->drawTextRaw(lx, lx_base, 8, kColInk, -1, lbl);
            last_end_x = lx + tw;
        }
    }
    if (gy_step > 0.0) {
        int enabled_cnt = 0;
        for (int s = 0; s < CALC_PLOT_SLOTS; ++s) {
            if (calcPlotSlotEnabled(st, s)) ++enabled_cnt;
        }
        const int legend_rows = (enabled_cnt >= 3) ? 2 : enabled_cnt;
        const int min_ly = kPlotY0 + 6 + legend_rows * 12;
        int last_ly = -100;
        for (double y = ceil(st->plot_y_min / gy_step) * gy_step; y <= st->plot_y_max; y += gy_step) {
            if (both_axes && fabs(y) < gy_step * 1e-6) continue;
            int py = 0;
            if (!calcPlotMapY(st, y, st->plot_y_min, st->plot_y_max, &py)) continue;
            int ly = kPlotY0 + py - 4;
            if (ly < min_ly || ly > kPlotY1 - 14) continue;
            if (last_ly >= 0 && abs(ly - last_ly) < 12) continue;
            char lbl[16];
            formatTickLabel(y, gy_step, lbl, sizeof(lbl));
            const int tw = disp->measureTextPx(lbl, 8);
            disp->fillRect(3, ly - 1, tw + 2, 10, kColPaper);
            disp->drawTextRaw(4, ly, 8, kColInk, -1, lbl);
            last_ly = ly;
        }
    }

    // Top-left compact legend with rounded color swatches.
    drawLegendOverlay(disp, st);

    // Trace crosshair + floating rounded white callout card with pointer triangle.
    if (st->plot_trace_mode) {
        double tx = 0.0, ty = 0.0;
        const bool ok = calcPlotGetTracePoint(st, &tx, &ty);
        const int slot = (st->plot_trace_fn >= 0 && st->plot_trace_fn < CALC_PLOT_SLOTS)
                             ? st->plot_trace_fn : 0;
        const uint16_t cc = kColCurve[slot];
        if (!(axis_x >= 0 && abs(st->trace_px - axis_x) <= 1)) {
            drawDashedVLine(disp, st->trace_px, kPlotY0, kPlotY1, kColBorder);
        }

        int sy = kPlotY0 + kPlotH / 2;
        bool on_screen = false;
        if (ok) {
            int py = 0;
            if (calcPlotMapY(st, ty, st->plot_y_min, st->plot_y_max, &py)) {
                sy = kPlotY0 + py;
                on_screen = (sy >= kPlotY0 && sy <= kPlotY1);
                drawTraceCrosshair(disp, st->trace_px, sy, cc);
            }
        }

        char xb[20], yb[20], line1[64], line2[40];
        calcFormatCompactNum(tx, xb, sizeof(xb));
        if (ok) calcFormatCompactNum(ty, yb, sizeof(yb));
        else strcpy(yb, "undef");
        snprintf(line1, sizeof(line1), "f%d  x=%s  y=%s", slot + 1, xb, yb);

        bool show_slope = false;
        if (st->plot_trace_slope) {
            double slope = 0.0;
            if (ok && computeTraceSlope(st, slot, tx, dx, &slope)) {
                char sb[20];
                calcFormatCompactNum(slope, sb, sizeof(sb));
                snprintf(line2, sizeof(line2), "dy/dx = %s", sb);
            } else {
                strcpy(line2, "dy/dx = undef");
            }
            show_slope = true;
        }

        int w1 = disp->measureTextPx(line1, 12);
        int w2 = show_slope ? disp->measureTextPx(line2, 8) : 0;
        int card_w = ((w1 > w2) ? w1 : w2) + 22;
        if (card_w > kW - 12) card_w = kW - 12;
        const int card_h = show_slope ? 32 : 21;

        int card_x = st->trace_px - card_w / 2;
        if (card_x < 6) card_x = 6;
        if (card_x + card_w > kW - 6) card_x = kW - 6 - card_w;

        bool above = true;
        int card_y = sy - card_h - 14;
        if (on_screen && card_y < kPlotY0 + 20) {
            above = false;
            card_y = sy + 14;
        }
        if (card_y < kPlotY0 + 4) card_y = kPlotY0 + 4;
        if (card_y + card_h > kPlotY1 - 4) card_y = kPlotY1 - 4 - card_h;

        disp->drawRoundRectR(card_x, card_y, card_w, card_h, 4, kColBorderStrong, kColWhite);
        if (on_screen) {
            if (above && card_y + card_h <= sy - 6) {
                drawCalloutPointer(disp, st->trace_px, card_y + card_h - 1, true);
            } else if (!above && card_y >= sy + 6) {
                drawCalloutPointer(disp, st->trace_px, card_y, false);
            }
        }
        disp->drawRoundRectR(card_x + 7, card_y + 7, 6, 6, 1, -1, cc);
        disp->drawTextClipped(card_x + 17, card_y + 5, card_w - 22, 12, kColInk, -1, line1);
        if (show_slope) {
            disp->drawTextClipped(card_x + 17, card_y + 20, card_w - 22, 8, kColMuted, -1, line2);
        }
    } else {
        // Top-right rounded white window range chip.
        char xb0[14], xb1[14], yb0[14], yb1[14], xline[36], yline[36];
        calcFormatCompactNum(st->plot_x_min, xb0, sizeof(xb0));
        calcFormatCompactNum(st->plot_x_max, xb1, sizeof(xb1));
        calcFormatCompactNum(st->plot_y_min, yb0, sizeof(yb0));
        calcFormatCompactNum(st->plot_y_max, yb1, sizeof(yb1));
        snprintf(xline, sizeof(xline), "x:[%s, %s]", xb0, xb1);
        snprintf(yline, sizeof(yline), "y:[%s, %s]", yb0, yb1);
        const int wx = disp->measureTextPx(xline, 8);
        const int wy = disp->measureTextPx(yline, 8);
        const int cw = ((wx > wy) ? wx : wy) + 10;
        const int cx = kPlotX1 - cw - 4;
        disp->drawRoundRectR(cx, kPlotY0 + 4, cw, 22, 4, kColBorder, kColWhite);
        disp->drawTextRaw(cx + 5, kPlotY0 + 7, 8, kColMuted, -1, xline);
        disp->drawTextRaw(cx + 5, kPlotY0 + 16, 8, kColMuted, -1, yline);
    }

    disp->resetClip();
}

void drawSysPlotMode(PrimeDisplay *disp, CalcState *st) {
    if (!st || !st->sys_plot) {
        disp->fillRect(kPlotX0, kPlotY0, kPlotW, kPlotH, kColPaper);
        disp->drawTextCentered(0, kPlotY0 + kPlotH / 2 - 6, kW, 12, kColMuted, -1,
                               ui_tr("No transfer function", "未设置传递函数"));
        return;
    }
    const SysPlotSession *sp = st->sys_plot;
    disp->setClip(kPlotX0, kPlotY0, kPlotX1, kPlotY1);
    disp->fillRect(kPlotX0, kPlotY0, kPlotW, kPlotH, kColPaper);

    if (sp->kind == SYSPLOT_BODE) {
        const SysBodeData &bd = sp->bode;
        const int x0 = 6, x1 = kW - 7;
        const int pw = x1 - x0;
        const int m_y0 = kPlotY0 + 4;
        const int m_y1 = kPlotY0 + (kPlotH / 2) - 5;
        const int p_y0 = m_y1 + 8;
        const int p_y1 = kPlotY1 - 4;
        const int div_y = m_y1 + 4;
        const double lspan = (bd.log_w_max - bd.log_w_min > 1e-6) ? (bd.log_w_max - bd.log_w_min) : 1.0;

        const int dec_lo = static_cast<int>(ceil(bd.log_w_min));
        const int dec_hi = static_cast<int>(floor(bd.log_w_max));
        for (int d = dec_lo; d <= dec_hi; ++d) {
            const double frac = (static_cast<double>(d) - bd.log_w_min) / lspan;
            const int gx = x0 + static_cast<int>(lround(frac * pw));
            if (gx >= x0 && gx <= x1) {
                disp->drawVLine(gx, m_y0, m_y1, kColGrid);
                disp->drawVLine(gx, p_y0, p_y1, kColGrid);
                char dlbl[12];
                snprintf(dlbl, sizeof(dlbl), "1e%d", d);
                const int tw = disp->measureTextPx(dlbl, 8);
                int lx = gx - tw / 2;
                if (lx < x0) lx = x0;
                if (lx + tw > x1) lx = x1 - tw;
                disp->fillRect(lx - 1, p_y1 - 10, tw + 2, 10, kColPaper);
                disp->drawTextRaw(lx, p_y1 - 9, 8, kColInk, -1, dlbl);
            }
        }
        disp->drawHLine(0, kW - 1, div_y, kColBorder);

        double mspan = static_cast<double>(bd.mag_max_db - bd.mag_min_db);
        if (mspan < 1.0) mspan = 1.0;
        if (0.0 >= bd.mag_min_db && 0.0 <= bd.mag_max_db) {
            const int y0db = m_y0 + static_cast<int>(lround((bd.mag_max_db / mspan) * (m_y1 - m_y0)));
            drawDashedHLine(disp, x0, x1, y0db, kColInk);
        }

        double pspan = static_cast<double>(bd.ph_max_deg - bd.ph_min_deg);
        if (pspan < 1.0) pspan = 1.0;
        if (-180.0 >= bd.ph_min_deg && -180.0 <= bd.ph_max_deg) {
            const int y180 = p_y0 + static_cast<int>(lround(((bd.ph_max_deg + 180.0) / pspan) * (p_y1 - p_y0)));
            drawDashedHLine(disp, x0, x1, y180, kColInk);
        }

        int prev_x = -1, prev_my = -1, prev_py = -1;
        for (int i = 0; i < SYS_BODE_N; ++i) {
            const int px = x0 + static_cast<int>(lround((static_cast<double>(i) / (SYS_BODE_N - 1)) * pw));
            int my = m_y0 + static_cast<int>(lround(((bd.mag_max_db - bd.mag_db[i]) / mspan) * (m_y1 - m_y0)));
            int py = p_y0 + static_cast<int>(lround(((bd.ph_max_deg - bd.phase_deg[i]) / pspan) * (p_y1 - p_y0)));
            if (my < m_y0) my = m_y0;
            if (my > m_y1) my = m_y1;
            if (py < p_y0) py = p_y0;
            if (py > p_y1) py = p_y1;
            if (prev_x >= 0) {
                disp->drawLineThick(prev_x, prev_my, px, my, kColCurve[0]);
                disp->drawLineThick(prev_x, prev_py, px, py, kColCurve[1]);
            }
            prev_x = px; prev_my = my; prev_py = py;
        }

        int ti = sp->trace_idx;
        if (ti < 0) ti = 0;
        if (ti >= SYS_BODE_N) ti = SYS_BODE_N - 1;
        const int tx = x0 + static_cast<int>(lround((static_cast<double>(ti) / (SYS_BODE_N - 1)) * pw));
        int tmy = m_y0 + static_cast<int>(lround(((bd.mag_max_db - bd.mag_db[ti]) / mspan) * (m_y1 - m_y0)));
        int tpy = p_y0 + static_cast<int>(lround(((bd.ph_max_deg - bd.phase_deg[ti]) / pspan) * (p_y1 - p_y0)));
        if (tmy < m_y0) tmy = m_y0;
        if (tmy > m_y1) tmy = m_y1;
        if (tpy < p_y0) tpy = p_y0;
        if (tpy > p_y1) tpy = p_y1;
        drawDashedVLine(disp, tx, m_y0, m_y1, kColBorder);
        drawDashedVLine(disp, tx, p_y0, p_y1, kColBorder);
        drawSquareTraceMarker(disp, tx, tmy, kColCurve[0]);
        drawSquareTraceMarker(disp, tx, tpy, kColCurve[1]);

        snprintf(st->scratch, sizeof(st->scratch), "Mag dB [%+.0f..%+.0f]",
                 static_cast<double>(bd.mag_min_db), static_cast<double>(bd.mag_max_db));
        const int mag_w = disp->measureTextPx(st->scratch, 8) + 6;
        disp->fillRect(x0 + 1, m_y0 + 1, mag_w, 10, kColPaper);
        disp->drawTextRaw(x0 + 4, m_y0 + 2, 8, kColCurve[0], -1, st->scratch);
        const int ph_w = disp->measureTextPx("Phase (deg)", 8) + 6;
        disp->fillRect(x0 + 1, p_y0 + 1, ph_w, 10, kColPaper);
        disp->drawTextRaw(x0 + 4, p_y0 + 2, 8, kColCurve[1], -1, "Phase (deg)");

        if (bd.has_pm || bd.has_gm) {
            if (bd.has_pm && bd.has_gm) {
                snprintf(st->scratch, sizeof(st->scratch), "PM %.1f  GM %.1fdB", bd.pm_deg, bd.gm_db);
            } else if (bd.has_pm) {
                snprintf(st->scratch, sizeof(st->scratch), "PM %.1f deg", bd.pm_deg);
            } else {
                snprintf(st->scratch, sizeof(st->scratch), "GM %.1f dB", bd.gm_db);
            }
            const int mw = disp->measureTextPx(st->scratch, 8) + 10;
            disp->drawRoundRectR(x1 - mw, m_y0, mw, 13, 4, kColBorder, kColWhite);
            disp->drawTextRaw(x1 - mw + 5, m_y0 + 3, 8, kColInk, -1, st->scratch);
        }
        disp->resetClip();
        return;
    }

    // Shared complex-plane projection for Root Locus & Nyquist.
    double xmin = sp->plane_xmin, xmax = sp->plane_xmax;
    double ymin = sp->plane_ymin, ymax = sp->plane_ymax;
    if (!(xmax > xmin) || !(ymax > ymin)) {
        xmin = -5.0; xmax = 5.0; ymin = -2.5; ymax = 2.5;
    }
    const double x_scale = static_cast<double>(kPlotW - 1) / (xmax - xmin);
    const double y_scale = static_cast<double>(kPlotH - 1) / (ymax - ymin);
    auto mapX = [&](double v) { return kPlotX0 + static_cast<int>(lround((v - xmin) * x_scale)); };
    auto mapY = [&](double v) { return kPlotY0 + static_cast<int>(lround((ymax - v) * y_scale)); };

    // Light complex-plane grid.
    const double gx_step = calcNiceGridStep(xmax - xmin, 6);
    const double gy_step = calcNiceGridStep(ymax - ymin, 5);
    if (gx_step > 0.0) {
        for (double x = ceil(xmin / gx_step) * gx_step; x <= xmax; x += gx_step) {
            disp->drawVLine(mapX(x), kPlotY0, kPlotY1, kColGrid);
        }
    }
    if (gy_step > 0.0) {
        for (double y = ceil(ymin / gy_step) * gy_step; y <= ymax; y += gy_step) {
            disp->drawHLine(kPlotX0, kPlotX1, mapY(y), kColGrid);
        }
    }
    if (0.0 >= ymin && 0.0 <= ymax) disp->drawHLine(kPlotX0, kPlotX1, mapY(0.0), kColInk);
    if (0.0 >= xmin && 0.0 <= xmax) disp->drawVLine(mapX(0.0), kPlotY0, kPlotY1, kColInk);

    if (sp->kind == SYSPLOT_RLOCUS) {
        const SysRlocusData &rl = sp->rlocus;
        for (int b = 0; b < rl.n_branches; ++b) {
            const uint16_t col = kColCurve[b & 3];
            for (int s = 1; s < SYS_RL_STEPS; ++s) {
                const double x0 = rl.re[s - 1][b], y0 = rl.im[s - 1][b];
                const double x1 = rl.re[s][b],     y1 = rl.im[s][b];
                if (!isfinite(x0) || !isfinite(y0) || !isfinite(x1) || !isfinite(y1)) continue;
                drawClippedMathSegment(disp, x0, y0, x1, y1, xmin, xmax, ymin, ymax,
                                       x_scale, y_scale, col, b == sp->rl_branch);
            }
        }
        for (int i = 0; i < rl.n_poles; ++i) {
            const int px = mapX(rl.poles[i].re), py = mapY(rl.poles[i].im);
            if (px >= kPlotX0 - 4 && px <= kPlotX1 + 4 && py >= kPlotY0 - 4 && py <= kPlotY1 + 4) {
                disp->drawLineThick(px - 3, py - 3, px + 3, py + 3, kColCurve[1]);
                disp->drawLineThick(px - 3, py + 3, px + 3, py - 3, kColCurve[1]);
            }
        }
        for (int i = 0; i < rl.n_zeros; ++i) {
            const int px = mapX(rl.zeros[i].re), py = mapY(rl.zeros[i].im);
            if (px >= kPlotX0 - 4 && px <= kPlotX1 + 4 && py >= kPlotY0 - 4 && py <= kPlotY1 + 4) {
                disp->drawRoundRectR(px - 3, py - 3, 7, 7, 2, kColCurve[0], kColWhite);
            }
        }
        int ti = sp->trace_idx;
        if (ti < 0) ti = 0;
        if (ti >= SYS_RL_STEPS) ti = SYS_RL_STEPS - 1;
        for (int b = 0; b < rl.n_branches; ++b) {
            const int px = mapX(rl.re[ti][b]), py = mapY(rl.im[ti][b]);
            if (px >= kPlotX0 && px <= kPlotX1 && py >= kPlotY0 && py <= kPlotY1) {
                if (b == sp->rl_branch) {
                    drawSquareTraceMarker(disp, px, py, kColCurve[b & 3]);
                } else {
                    disp->fillRect(px - 1, py - 1, 3, 3, kColInk);
                }
            }
        }
        const char *hdr = ui_tr("RLocus (x:Pole o:Zero)", "根轨迹 (x:极点 o:零点)");
        const int hw = disp->measureTextPx(hdr, hasNonAscii(hdr) ? 12 : 8) + 10;
        disp->drawRoundRectR(4, kPlotY0 + 4, hw, hasNonAscii(hdr) ? 16 : 13, 4, kColBorder, kColWhite);
        disp->drawTextRaw(9, kPlotY0 + (hasNonAscii(hdr) ? 6 : 7), hasNonAscii(hdr) ? 12 : 8, kColInk, -1, hdr);
        if (rl.has_kcrit) {
            snprintf(st->scratch, sizeof(st->scratch), "Kcr=%.3g", rl.k_crit);
            const int kw = disp->measureTextPx(st->scratch, 8) + 10;
            disp->drawRoundRectR(kPlotX1 - kw - 4, kPlotY1 - 17, kw, 13, 4, kColBorder, kColWhite);
            disp->drawTextRaw(kPlotX1 - kw + 1, kPlotY1 - 14, 8, kColInk, -1, st->scratch);
        }
    } else {
        const SysNyquistData &nq = sp->nyq;
        constexpr int segs = 64;
        for (int k = 0; k < segs; ++k) {
            const double a0 = (2.0 * 3.14159265358979323846 * k) / segs;
            const double a1 = (2.0 * 3.14159265358979323846 * (k + 1)) / segs;
            drawClippedMathSegment(disp, cos(a0), sin(a0), cos(a1), sin(a1),
                                   xmin, xmax, ymin, ymax, x_scale, y_scale, kColBorder, false);
        }
        for (int i = 1; i < SYS_NYQ_N; ++i) {
            if ((i & 1) != 0 || !nq.finite[i - 1] || !nq.finite[i]) continue;
            drawClippedMathSegment(disp, nq.re[i - 1], -nq.im[i - 1], nq.re[i], -nq.im[i],
                                   xmin, xmax, ymin, ymax, x_scale, y_scale, kColMuted, false);
        }
        for (int i = 1; i < SYS_NYQ_N; ++i) {
            if (!nq.finite[i - 1] || !nq.finite[i]) continue;
            drawClippedMathSegment(disp, nq.re[i - 1], nq.im[i - 1], nq.re[i], nq.im[i],
                                   xmin, xmax, ymin, ymax, x_scale, y_scale, kColCurve[0], true);
        }
        const int cx = mapX(-1.0), cy = mapY(0.0);
        if (cx >= kPlotX0 && cx <= kPlotX1 && cy >= kPlotY0 && cy <= kPlotY1) {
            disp->drawLineThick(cx - 4, cy, cx + 4, cy, kColDanger);
            disp->drawLineThick(cx, cy - 4, cx, cy + 4, kColDanger);
            disp->fillRect(cx - 10, cy + 6, 14, 9, kColPaper);
            disp->drawTextRaw(cx - 9, cy + 7, 8, kColDanger, -1, "-1");
        }
        int ti = sp->trace_idx;
        if (ti < 0) ti = 0;
        if (ti >= SYS_NYQ_N) ti = SYS_NYQ_N - 1;
        if (nq.finite[ti]) {
            const int tx = mapX(nq.re[ti]), ty = mapY(nq.im[ti]);
            if (tx >= kPlotX0 && tx <= kPlotX1 && ty >= kPlotY0 && ty <= kPlotY1) {
                drawSquareTraceMarker(disp, tx, ty, kColCurve[0]);
            }
        }
        const char *hdr = ui_tr("Nyquist (+:(-1,0))", "奈氏图 (+:(-1,0))");
        const int hw = disp->measureTextPx(hdr, hasNonAscii(hdr) ? 12 : 8) + 10;
        disp->drawRoundRectR(4, kPlotY0 + 4, hw, hasNonAscii(hdr) ? 16 : 13, 4, kColBorder, kColWhite);
        disp->drawTextRaw(9, kPlotY0 + (hasNonAscii(hdr) ? 6 : 7), hasNonAscii(hdr) ? 12 : 8, kColInk, -1, hdr);
    }

    disp->resetClip();
}

}  // namespace flint::prime::calc_ui
