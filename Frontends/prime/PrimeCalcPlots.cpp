/**
 * @file Frontends/prime/PrimeCalcPlots.cpp
 * @brief 320x198 RGB565 scientific plot renderers (2D functions, Bode, Root Locus, Nyquist).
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
    for (int x = x0; x <= x1; x += 4) {
        disp->drawHLine(x, (x + 1 <= x1) ? (x + 1) : x1, y, col);
    }
}

void drawDashedVLine(PrimeDisplay *disp, int x, int y0, int y1, uint16_t col) {
    if (y0 > y1) { const int t = y0; y0 = y1; y1 = t; }
    for (int y = y0; y <= y1; y += 4) {
        disp->drawVLine(x, y, (y + 1 <= y1) ? (y + 1) : y1, col);
    }
}

void drawThickSeg(PrimeDisplay *disp, int x0, int y0, int x1, int y1, uint16_t col, bool thick) {
    disp->drawLine(x0, y0, x1, y1, col);
    if (thick) {
        if (abs(x1 - x0) >= abs(y1 - y0)) disp->drawLine(x0, y0 + 1, x1, y1 + 1, col);
        else disp->drawLine(x0 + 1, y0, x1 + 1, y1, col);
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
    drawThickSeg(disp, px0, py0, px1, py1, col, thick);
}

void drawTraceMarker(PrimeDisplay *disp, int px, int sy, uint16_t col) {
    disp->drawHLine(px - 6, px + 6, sy, col);
    disp->drawVLine(px, sy - 6, sy + 6, col);
    disp->drawRect(px - 2, sy - 2, 5, 5, kColWhite, col);
}

}  // namespace

void drawPlotMode(PrimeDisplay *disp, CalcState *st) {
    disp->fillRect(kPlotX0, kPlotY0, kPlotW, kPlotH, kColWhite);
    disp->setClip(kPlotX0, kPlotY0, kPlotX1, kPlotY1);

    const double dx = st->plot_x_max - st->plot_x_min;
    const double dy = st->plot_y_max - st->plot_y_min;
    if (!(dx > 0.0 && dy > 0.0)) {
        disp->resetClip();
        return;
    }

    // Subtle neutral gridlines matching 39GII graph paper.
    const double gx_step = calcNiceGridStep(dx, 8);
    const double gy_step = calcNiceGridStep(dy, 6);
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

    // Principal X/Y axes with crisp ticks.
    int axis_x = -1, axis_y = -1;
    if (st->plot_x_min <= 0.0 && st->plot_x_max >= 0.0) {
        axis_x = kPlotX0 + static_cast<int>(lround((-st->plot_x_min) / dx * (kPlotW - 1)));
        disp->drawVLine(axis_x, kPlotY0, kPlotY1, kColMuted);
    }
    if (st->plot_y_min <= 0.0 && st->plot_y_max >= 0.0) {
        int py = 0;
        if (calcPlotMapY(st, 0.0, st->plot_y_min, st->plot_y_max, &py)) {
            axis_y = kPlotY0 + py;
            disp->drawHLine(kPlotX0, kPlotX1, axis_y, kColMuted);
        }
    }
    if (axis_y >= 0 && gx_step > 0.0) {
        for (double x = ceil(st->plot_x_min / gx_step) * gx_step; x <= st->plot_x_max; x += gx_step) {
            const int px = kPlotX0 + static_cast<int>(lround((x - st->plot_x_min) / dx * (kPlotW - 1)));
            disp->drawVLine(px, axis_y - 2, axis_y + 2, kColMuted);
        }
    }
    if (axis_x >= 0 && gy_step > 0.0) {
        for (double y = ceil(st->plot_y_min / gy_step) * gy_step; y <= st->plot_y_max; y += gy_step) {
            int py = 0;
            if (calcPlotMapY(st, y, st->plot_y_min, st->plot_y_max, &py)) {
                disp->drawHLine(axis_x - 2, axis_x + 2, kPlotY0 + py, kColMuted);
            }
        }
    }

    // Curves (distinct scientific RGB565 colors for f1..f4).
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
                        disp->drawLine(prev_x, prev_y, kPlotX0 + px, sy, col);
                    } else {
                        disp->drawPoint(kPlotX0 + px, sy, col);
                    }
                    prev_x = kPlotX0 + px;
                    prev_y = sy;
                } else {
                    prev_x = -1;
                }
            }
        }
    }

    // Trace crosshair + crisp white-bordered legend strip.
    if (st->plot_trace_mode) {
        double tx = 0.0, ty = 0.0;
        const bool ok = calcPlotGetTracePoint(st, &tx, &ty);
        const int slot = (st->plot_trace_fn >= 0 && st->plot_trace_fn < CALC_PLOT_SLOTS)
                             ? st->plot_trace_fn : 0;
        const uint16_t cc = kColCurve[slot];
        drawDashedVLine(disp, st->trace_px, kPlotY0, kPlotY1, kColBorder);
        if (ok) {
            int py = 0;
            if (calcPlotMapY(st, ty, st->plot_y_min, st->plot_y_max, &py)) {
                drawTraceMarker(disp, st->trace_px, kPlotY0 + py, cc);
            }
        }
        char xb[24], yb[24], leg[64];
        calcFormatCompactNum(tx, xb, sizeof(xb));
        if (ok) calcFormatCompactNum(ty, yb, sizeof(yb));
        else strcpy(yb, "undef");
        snprintf(leg, sizeof(leg), "f%d: x=%s  y=%s", slot + 1, xb, yb);
        const int lw = disp->measureTextPx(leg, 8) + 12;
        disp->drawRect(4, kPlotY1 - 15, lw, 13, kColBorder, kColWhite);
        disp->fillRect(7, kPlotY1 - 11, 5, 5, cc);
        disp->drawTextRaw(15, kPlotY1 - 12, 8, kColInk, -1, leg);
    }

    // Compact window range tag in top-right when not tracing.
    if (!st->plot_trace_mode) {
        char xb0[16], xb1[16], win[40];
        calcFormatCompactNum(st->plot_x_min, xb0, sizeof(xb0));
        calcFormatCompactNum(st->plot_x_max, xb1, sizeof(xb1));
        snprintf(win, sizeof(win), "x:[%s, %s]", xb0, xb1);
        const int ww = disp->measureTextPx(win, 8) + 6;
        disp->drawRect(kPlotX1 - ww - 2, kPlotY0 + 2, ww, 11, kColBorder, kColWhite);
        disp->drawTextRaw(kPlotX1 - ww + 1, kPlotY0 + 4, 8, kColMuted, -1, win);
    }

    disp->resetClip();
}

void drawSysPlotMode(PrimeDisplay *disp, CalcState *st) {
    if (!st || !st->sys_plot) {
        disp->fillRect(kPlotX0, kPlotY0, kPlotW, kPlotH, kColWhite);
        disp->drawTextCentered(0, kPlotY0 + kPlotH / 2 - 6, kW, 12, kColMuted, -1,
                               ui_tr("No transfer function", "未设置传递函数"));
        return;
    }
    const SysPlotSession *sp = st->sys_plot;
    disp->setClip(kPlotX0, kPlotY0, kPlotX1, kPlotY1);
    disp->fillRect(kPlotX0, kPlotY0, kPlotW, kPlotH, kColWhite);

    if (sp->kind == SYSPLOT_BODE) {
        const SysBodeData &bd = sp->bode;
        const int x0 = 4, x1 = kW - 5;
        const int pw = x1 - x0;
        const int m_y0 = kPlotY0 + 2;
        const int m_y1 = kPlotY0 + (kPlotH / 2) - 4;
        const int p_y0 = m_y1 + 6;
        const int p_y1 = kPlotY1 - 2;
        const int div_y = m_y1 + 3;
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
                disp->drawTextRaw(lx, p_y1 - 9, 8, kColMuted, -1, dlbl);
            }
        }
        disp->drawHLine(0, kW - 1, div_y, kColBorder);

        double mspan = static_cast<double>(bd.mag_max_db - bd.mag_min_db);
        if (mspan < 1.0) mspan = 1.0;
        if (0.0 >= bd.mag_min_db && 0.0 <= bd.mag_max_db) {
            const int y0db = m_y0 + static_cast<int>(lround((bd.mag_max_db / mspan) * (m_y1 - m_y0)));
            drawDashedHLine(disp, x0, x1, y0db, kColMuted);
        }

        double pspan = static_cast<double>(bd.ph_max_deg - bd.ph_min_deg);
        if (pspan < 1.0) pspan = 1.0;
        if (-180.0 >= bd.ph_min_deg && -180.0 <= bd.ph_max_deg) {
            const int y180 = p_y0 + static_cast<int>(lround(((bd.ph_max_deg + 180.0) / pspan) * (p_y1 - p_y0)));
            drawDashedHLine(disp, x0, x1, y180, kColMuted);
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
                disp->drawLine(prev_x, prev_my, px, my, kColCurve[0]);
                disp->drawLine(prev_x, prev_py, px, py, kColCurve[1]);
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
        disp->drawRect(tx - 2, tmy - 2, 5, 5, kColCurve[0], kColWhite);
        disp->drawRect(tx - 2, tpy - 2, 5, 5, kColCurve[1], kColWhite);

        snprintf(st->scratch, sizeof(st->scratch), "Mag dB [%+.0f..%+.0f]",
                 static_cast<double>(bd.mag_min_db), static_cast<double>(bd.mag_max_db));
        disp->drawTextRaw(x0 + 2, m_y0 + 1, 8, kColCurve[0], -1, st->scratch);
        disp->drawTextRaw(x0 + 2, p_y0 + 1, 8, kColCurve[1], -1, "Phase (deg)");
        if (bd.has_pm || bd.has_gm) {
            if (bd.has_pm && bd.has_gm) {
                snprintf(st->scratch, sizeof(st->scratch), "PM %.1f  GM %.1fdB", bd.pm_deg, bd.gm_db);
            } else if (bd.has_pm) {
                snprintf(st->scratch, sizeof(st->scratch), "PM %.1f deg", bd.pm_deg);
            } else {
                snprintf(st->scratch, sizeof(st->scratch), "GM %.1f dB", bd.gm_db);
            }
            const int mw = disp->measureTextPx(st->scratch, 8) + 8;
            disp->drawRect(x1 - mw, m_y0, mw, 12, kColBorder, kColSurface);
            disp->drawTextRaw(x1 - mw + 4, m_y0 + 2, 8, kColInk, -1, st->scratch);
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

    if (0.0 >= ymin && 0.0 <= ymax) disp->drawHLine(kPlotX0, kPlotX1, mapY(0.0), kColBorder);
    if (0.0 >= xmin && 0.0 <= xmax) disp->drawVLine(mapX(0.0), kPlotY0, kPlotY1, kColBorder);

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
                disp->drawLine(px - 3, py - 3, px + 3, py + 3, kColCurve[1]);
                disp->drawLine(px - 3, py + 3, px + 3, py - 3, kColCurve[1]);
            }
        }
        for (int i = 0; i < rl.n_zeros; ++i) {
            const int px = mapX(rl.zeros[i].re), py = mapY(rl.zeros[i].im);
            if (px >= kPlotX0 - 4 && px <= kPlotX1 + 4 && py >= kPlotY0 - 4 && py <= kPlotY1 + 4) {
                disp->drawRoundRect(px - 3, py - 3, 7, 7, kColCurve[0], kColWhite);
            }
        }
        int ti = sp->trace_idx;
        if (ti < 0) ti = 0;
        if (ti >= SYS_RL_STEPS) ti = SYS_RL_STEPS - 1;
        for (int b = 0; b < rl.n_branches; ++b) {
            const int px = mapX(rl.re[ti][b]), py = mapY(rl.im[ti][b]);
            if (px >= kPlotX0 && px <= kPlotX1 && py >= kPlotY0 && py <= kPlotY1) {
                if (b == sp->rl_branch) {
                    disp->drawRect(px - 3, py - 3, 7, 7, kColInk, kColWhite);
                    disp->fillRect(px - 1, py - 1, 3, 3, kColCurve[b & 3]);
                } else {
                    disp->fillRect(px - 1, py - 1, 3, 3, kColInk);
                }
            }
        }
        disp->drawTextRaw(6, kPlotY0 + 4, 8, kColMuted, -1, ui_tr("RLocus (x:Pole o:Zero)", "根轨迹 (x:极点 o:零点)"));
        if (rl.has_kcrit) {
            snprintf(st->scratch, sizeof(st->scratch), "Kcr=%.3g", rl.k_crit);
            const int kw = disp->measureTextPx(st->scratch, 8) + 8;
            disp->drawRect(kPlotX1 - kw - 2, kPlotY1 - 14, kw, 12, kColBorder, kColSurface);
            disp->drawTextRaw(kPlotX1 - kw + 2, kPlotY1 - 12, 8, kColInk, -1, st->scratch);
        }
    } else {
        const SysNyquistData &nq = sp->nyq;
        constexpr int segs = 64;
        for (int k = 0; k < segs; ++k) {
            const double a0 = (2.0 * 3.14159265358979323846 * k) / segs;
            const double a1 = (2.0 * 3.14159265358979323846 * (k + 1)) / segs;
            drawClippedMathSegment(disp, cos(a0), sin(a0), cos(a1), sin(a1),
                                   xmin, xmax, ymin, ymax, x_scale, y_scale, kColGrid, false);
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
            disp->drawHLine(cx - 4, cx + 4, cy, kColDanger);
            disp->drawVLine(cx, cy - 4, cy + 4, kColDanger);
            disp->drawTextRaw(cx - 8, cy + 5, 8, kColDanger, -1, "-1");
        }
        int ti = sp->trace_idx;
        if (ti < 0) ti = 0;
        if (ti >= SYS_NYQ_N) ti = SYS_NYQ_N - 1;
        if (nq.finite[ti]) {
            const int tx = mapX(nq.re[ti]), ty = mapY(nq.im[ti]);
            if (tx >= kPlotX0 && tx <= kPlotX1 && ty >= kPlotY0 && ty <= kPlotY1) {
                disp->drawRect(tx - 3, ty - 3, 7, 7, kColInk, kColWhite);
                disp->fillRect(tx - 1, ty - 1, 3, 3, kColCurve[0]);
            }
        }
        disp->drawTextRaw(6, kPlotY0 + 4, 8, kColMuted, -1, ui_tr("Nyquist (+:(-1,0))", "奈氏图 (+:(-1,0))"));
    }

    disp->resetClip();
}

}  // namespace flint::prime::calc_ui
