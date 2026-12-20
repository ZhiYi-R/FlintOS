#pragma once

#include "CalcStats.h"
#include "CalcDecimal.h"
#include "UICore.h"
#include "UI_Language.h"
#include "pal/input.hpp"
#include <cstdio>
#include <initializer_list>
#include <cstring>

enum StatsPage : uint8_t { STAT_OFF, STAT_X, STAT_Y, STAT_FIT, STAT_GRAPH,
                           STAT_BOX_X, STAT_BOX_Y };

// Read-only, independent of the CAS worker and of the source of the values.
// A move restores exactly the 24 pixels beneath the previous 7x7 outline,
// even when points coincide or the regression line passes under the marker.
namespace stats_view {
struct Trace {
    uint8_t x, y, rim[24];
    bool valid;
};

// Shared key semantics and soft-key labels for the List and Python views.
// The caller owns F5 (another dataset / run again) and F6 (return).
inline StatsPage select(unsigned key,StatsPage p,bool paired) {
    if (key==KEY_F1)
        return paired && (p==STAT_X || p==STAT_BOX_Y) ? STAT_BOX_X : STAT_X;
    if (key==KEY_F2)
        return !paired ? STAT_BOX_X : p==STAT_Y || p==STAT_BOX_X ? STAT_BOX_Y : STAT_Y;
    if (key==KEY_NUM)
        return p==STAT_BOX_X ? STAT_X : p==STAT_BOX_Y ? STAT_Y :
               p==STAT_Y ? STAT_BOX_Y : STAT_BOX_X;
    if (key==KEY_F3 && paired) return STAT_FIT;
    if (key==KEY_F4 && paired) return STAT_GRAPH;
    return p;
}

inline const char *axisKey(int i,StatsPage p,bool paired) {
    if (!paired) return i ? ui_tr("Box", "箱线") : ui_tr("Stats", "统计");
    return select(i ? KEY_F2 : KEY_F1,p,true)==(i ? STAT_BOX_Y : STAT_BOX_X)
        ? (i ? ui_tr("Box Y", "箱线Y") : ui_tr("Box X", "箱线X")) : (i ? "Y" : "X");
}

static constexpr bool kStatsCompact = flint::pal::display::kCompact;
static constexpr bool kStatsMono1 = (flint::pal::display::kFormat == flint::pal::PixelFormat::Mono1bpp);
inline int px(unsigned t) {
    const int left = kStatsCompact ? 6 : 15;
    const int span = kStatsCompact ? (LCD_PIX_W - 12) : 225;
    return left + (t * span + 127) / 255;
}
inline int py(unsigned t) {
    const int base = kStatsCompact ? (UI_SOFTKEY_Y - 12) : 85;
    const int span = kStatsCompact ? (UI_CONTENT_H - 22) : 48;
    return base - (t * span + 127) / 255;
}

inline void rim(UI_Display *d,Trace &t,bool save) {
    int j=0;
    auto pixel=[&](int x,int y) {
        if (save) t.rim[j]=d->pixelAt(x,y);
        else d->draw_point(x,y,t.rim[j]);
        ++j;
    };
    for (int i=0; i<6; ++i) {
        pixel(t.x+i,t.y);
        pixel(t.x+6,t.y+i);
        pixel(t.x+6-i,t.y+6);
        pixel(t.x,t.y+6-i);
    }
}

inline bool move(unsigned key,unsigned n,uint8_t &point) {
    if (key==KEY_LEFT) point=point ? point-1 : n-1;
    else if (key==KEY_RIGHT) point=point+1u==n ? 0 : point+1;
    else if (key==KEY_UP) point=0;
    else if (key==KEY_DOWN) point=n-1;
    else return false;
    return true;
}

inline void cursor(UI_Display *d,const CalcStats &s,unsigned k,Trace &t,bool moving) {
    const int x=px(s.point[k][0])-3, y=py(s.point[k][1])-3;
    if (!moving || t.x!=x || t.y!=y) {
        if (moving) rim(d,t,false);
        t.x=x; t.y=y; t.valid=true;
        rim(d,t,true);
        d->draw_rect(x,y,7,7,UI_COL_INK,-1);
        if (moving) {
            // Don't include the entire empty strip down to the text.
            d->endFrame();
            d->beginFrame();
        }
    }
    const int mx = kStatsCompact ? 1 : 6;
    const int my = kStatsCompact ? (UI_CONTENT_Y + 1) : 15;
    const int mw = kStatsCompact ? (LCD_PIX_W - 2) : 244;
    const int mh = kStatsCompact ? (UI_CONTENT_H - 2) : 96;
    const int rx = mx + 3;
    const int rw = mw - 6;
    const int ry_text = kStatsCompact ? (my + mh - 9) : 99;
    if (moving) d->draw_rect(rx,ry_text,rw,8,-1,UI_COL_WHITE);
    char buf[56];
    const double a=s.pair[k][0], b=s.pair[k][1];
    const bool whole=std::fabs(a)<=9007199254740992.0 && std::fabs(b)<=9007199254740992.0 &&
                     std::floor(a)==a && std::floor(b)==b;
    if (whole && (std::fabs(a)>=1e9 || std::fabs(b)>=1e9)) {
        // Preserve adjacent integers up to 2^53; two signed words fit 39 cells.
        char xText[32],yText[32];
        calc_decimal::format(xText,a,17);
        calc_decimal::format(yText,b,17);
        snprintf(buf,sizeof(buf),"#%u %.18s,%.18s",k+1,xText,yText);
    } else if (whole && (a || !std::signbit(a)) && (b || !std::signbit(b))) {
        snprintf(buf,sizeof(buf),"#%u  X=%d  Y=%d",k+1,int(a),int(b));
    } else {
        char xText[32],yText[32];
        for (int digits : {9,7}) {
            calc_decimal::format(xText,a,digits);
            calc_decimal::format(yText,b,digits);
            if (snprintf(buf,sizeof(buf),"#%u  X=%.18s  Y=%.18s",k+1,xText,yText)<=39) break;
        }
    }
    d->draw_text_centered(rx,ry_text,rw,8,UI_COL_MUTED,-1,buf);
}

inline void number(char (&buf)[32],double v) {
    if (std::isnan(v)) strcpy(buf, ui_tr("n/a", "无"));
    else if (!std::isfinite(v)) strcpy(buf, ui_tr("out of range", "超出范围"));
    else if (std::fabs(v)>=1e12 && std::fabs(v)<=9007199254740992.0 && std::floor(v)==v)
        calc_decimal::format(buf,v,17);
    else calc_decimal::format(buf,v==0.0 ? 0.0 : v,13);
}

inline void distribution(UI_Display *d,const CalcStats &s,bool second) {
    calc_stats::Box box;
    if (!calc_stats::box(s,second,box)) return;
    const auto &c=second ? s.y : s.x;
    const int mx = kStatsCompact ? 1 : 6;
    const int my = kStatsCompact ? (UI_CONTENT_Y + 1) : 15;
    const int mw = kStatsCompact ? (LCD_PIX_W - 2) : 244;
    const int mh = kStatsCompact ? (UI_CONTENT_H - 2) : 96;
    const int x0 = px(0), x1 = px(255);
    const int by = kStatsCompact ? (my + 16) : 39;
    const int l=px(box.mark[0]), mid=px(box.mark[1]), r=px(box.mark[2]);
    if (c.low!=c.high) {
        d->draw_hline(x0,x1,by,UI_COL_INK);
        d->draw_vline(x0,by-3,by+3,UI_COL_INK);
        d->draw_vline(x1,by-3,by+3,UI_COL_INK);
    }
    if (r>l) d->draw_rect(l,by-4,r-l+1,9,UI_COL_INK,kStatsMono1 ? UI_COL_WHITE : UI_COL_PILL_BG);
    d->draw_vline(mid,by-5,by+5,UI_COL_INK);
    char a[32],b[32];
    number(a,c.low); number(b,c.high);
    if (!kStatsCompact && !UI_Display::hasNonAscii(a) && !UI_Display::hasNonAscii(b) && strlen(a)+strlen(b)>37) {
        calc_decimal::format(a,c.low,11);
        calc_decimal::format(b,c.high,11);
    }
    const uint8_t fa = (!kStatsCompact && UI_Display::hasNonAscii(a)) ? 12 : 8;
    const uint8_t fb = (!kStatsCompact && UI_Display::hasNonAscii(b)) ? 12 : 8;
    if (!kStatsCompact) {
        d->draw_text_raw(13, fa == 12 ? 46 : 48, fa, UI_COL_MUTED, -1, a);
        d->draw_text_raw(242 - d->measure_text_px(b, fb), fb == 12 ? 46 : 48, fb, UI_COL_MUTED, -1, b);
    }
    const int row0 = kStatsCompact ? (my + 22) : 58;
    const int step = kStatsCompact ? 7 : 13;
    const uint8_t rf = kStatsCompact ? 8 : 12;
    for (int i=0; i<3; ++i) {
        const int y=row0+i*step;
        if (!kStatsCompact && i==1) d->draw_rect(mx+2,y-1,mw-4,step,-1,UI_COL_ALT_ROW);
        d->draw_text_raw(mx+(kStatsCompact ? 3 : 7),y,rf,UI_COL_TEXT,-1,i==0 ? "Q1" : i==1 ? ui_tr("Median", "中位数") : "Q3");
        number(a,box.value[i]);
        if (i==1 && box.belowRange) strcpy(a, ui_tr("below range", "低于范围"));
        d->draw_text_raw(mx+mw-(kStatsCompact ? 3 : 2)-d->measure_text_px(a, rf), y, rf, UI_COL_INK, -1, a);
    }
    if (!kStatsCompact) {
        const char *fhint = ui_tr("Q1/3 ceil(np)  Med avg  ends min/max", "Q1/3取整  中位数取均  两端最值");
        const bool zf = UI_Display::hasNonAscii(fhint);
        d->draw_text_centered(mx+3, zf ? 97 : 99, mw-6, zf ? 12 : 8, UI_COL_MUTED, -1, fhint);
    }
    (void)mh;
}

inline void draw(UI_Display *d,const CalcStats &s,StatsPage page,unsigned point,int slot,Trace &t) {
    const bool pair=page==STAT_FIT || page==STAT_GRAPH;
    const bool flatX=s.x.low==s.x.high, flatY=s.y.low==s.y.high;
    const bool box=page==STAT_BOX_X || page==STAT_BOX_Y;
    const bool second=page==STAT_Y || page==STAT_BOX_Y;
    const bool zh = ui_is_zh();
    t.valid=false;
    const int mx = kStatsCompact ? 1 : 6;
    const int my = kStatsCompact ? (UI_CONTENT_Y + 1) : 15;
    const int mw = kStatsCompact ? (LCD_PIX_W - 2) : 244;
    const int mh = kStatsCompact ? (UI_CONTENT_H - 2) : 96;
    const int hdr_h = kStatsCompact ? 9 : 13;
    d->draw_round_rect(mx,my,mw,mh,UI_COL_INK,UI_COL_WHITE);
    d->draw_rect(mx+1,my+1,mw-2,hdr_h,-1,UI_COL_INK);
    char title[64];
    const char *t_graph = zh ? "散点 < >" : "Plot < >";
    const char *t_fit   = zh ? "Y = aX + b (小数)" : "Y = aX + b (dec)";
    const char *t_box   = zh ? "箱线图 (小数)" : "Box (dec)";
    const char *t_stat  = zh ? "统计 (小数)" : "Stats (dec)";
    if (!slot && pair)
        snprintf(title,sizeof(title),"%s   X, Y   n=%d",
                 page==STAT_GRAPH ? t_graph : t_fit, s.n);
    else if (!slot)
        snprintf(title,sizeof(title),"%s   %c   n=%d", box ? t_box : t_stat,
                 second ? 'Y' : 'X', s.n);
    else if (pair)
        snprintf(title,sizeof(title),"%s  X:L%d Y:L%d n=%d",
                 page==STAT_GRAPH ? t_graph : t_fit, slot, s.ySlot, s.n);
    else
        snprintf(title,sizeof(title),"%s   %c:L%d   n=%d", box ? t_box : t_stat,
                 second ? 'Y' : 'X', second ? s.ySlot : slot, s.n);
    const bool zt = UI_Display::hasNonAscii(title) && !kStatsCompact;
    d->draw_text_clipped(mx+(kStatsCompact ? 3 : 6), kStatsCompact ? (my+1) : (zt ? 17 : 19),
                         mw-(kStatsCompact ? 6 : 10), zt ? 12 : 8, UI_COL_WHITE, -1, title);
    if (box) { distribution(d,s,second); return; }
    if (page==STAT_GRAPH) {
        d->draw_box(mx+3, my+hdr_h+2, mx+mw-4, kStatsCompact ? (my+mh-10) : 90, UI_COL_BORDER, UI_COL_WHITE);
        if (!flatX)
            d->draw_line(px(s.line[0]),py(s.line[1]),px(s.line[2]),py(s.line[3]),UI_COL_BORDER);
        for (int i=0; i<s.n; ++i)
            d->draw_rect(px(s.point[i][0])-1,py(s.point[i][1])-1,3,3,-1,UI_COL_INK);
        cursor(d,s,point,t,false);
        return;
    }
    static const char *const one_en[]={"Mean","Population SD","Sample SD","Minimum","Maximum"};
    static const char *const one_zh[]={"均值","总体标准差","样本标准差","最小值","最大值"};
    static const char *const fit_en[]={"Slope a","Intercept b","Pearson r","Mean X","Mean Y"};
    static const char *const fit_zh[]={"斜率 a","截距 b","相关系数 r","X 均值","Y 均值"};
    const char *const *one = zh ? one_zh : one_en;
    const char *const *fit = zh ? fit_zh : fit_en;
    const auto &c=second ? s.y : s.x;
    const double values[]={pair ? s.slope : c.mean, pair ? s.intercept : c.population,
                           pair ? s.r : c.sample, pair ? s.x.mean : c.low,
                           pair ? s.y.mean : c.high};
    const int row0 = kStatsCompact ? (my + hdr_h + 2) : 32;
    const int step = kStatsCompact ? 6 : 13;
    const uint8_t rf = kStatsCompact ? 8 : 12;
    for (int i=0; i<5; ++i) {
        const int y=row0+i*step;
        if (!kStatsCompact && (i&1)) d->draw_rect(mx+2,y-1,mw-4,step,-1,UI_COL_ALT_ROW);
        d->draw_text_raw(mx+(kStatsCompact ? 3 : 7),y,rf,UI_COL_TEXT,-1,pair ? fit[i] : one[i]);
        char buf[32];
        number(buf,values[i]);
        d->draw_text_raw(mx+mw-(kStatsCompact ? 3 : 2)-d->measure_text_px(buf, rf), y, rf, UI_COL_INK, -1, buf);
    }
    if (!kStatsCompact) {
        const char *hint=pair && flatX ? ui_tr("Constant X: no unique fit", "X 为常数: 无法唯一拟合") :
                         pair && flatY ? ui_tr("Constant Y: r is undefined", "Y 为常数: r 无定义") :
                         !pair && s.n==1 ? ui_tr("Sample SD needs at least 2 points", "样本标准差至少需 2 个点") :
                         slot ? ui_tr("1-9: choose Y list    F6: catalog", "1-9: 选Y列表   F6: 目录") :
                                ui_tr("NUM: box plot     F6: output", "NUM: 箱线图   F6: 返回");
        const bool zhint = UI_Display::hasNonAscii(hint);
        d->draw_text_centered(mx+3, zhint ? 97 : 99, mw-6, zhint ? 12 : 8, UI_COL_MUTED, -1, hint);
    }
}
} // namespace stats_view
