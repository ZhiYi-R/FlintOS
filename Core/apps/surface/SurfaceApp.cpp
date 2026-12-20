#include "SurfaceApp.h"
#include "SurfacePlot.h"
#include "../calc/CalcDecimal.h"
#include "SystemUI.h"
#include "UICore.h"
#include "UI_Language.h"
#include "pal/pal.hpp"
#include <new>

extern "C" void SystemNotifyUserActivity(void);
extern "C" bool SystemCheckAutoPowerOff(void);
extern "C" volatile bool UIForceRefresh;

namespace surface {

static const char *const examples[]={
    "sin(x)*cos(y)", "x^2-y^2", "cos(2*sqrt(x^2+y^2))",
    "sqrt(9-x^2-y^2)", "x*y", "exp(-(x^2+y^2)/4)"
};

static constexpr bool kIsMono1 =
    (flint::pal::caps().display.format == flint::pal::PixelFormat::Mono1bpp);
static constexpr bool kCompact = flint::pal::caps().display.compact;

enum {
    GraphTop = UI_CONTENT_Y,
    GraphBottom = UI_SOFTKEY_Y - (kCompact ? 9 : 13),
    DisplayRight = LCD_PIX_W - 1
};

struct Reciprocals {
    uint16_t q16[195]{};
    constexpr Reciprocals() {
        for (unsigned d=2;d<195;++d) q16[d]=65536U/d;
    }
};

struct Painter {
    UI_Display::RasterBatch &pixels;
    bool lines, mustClip;

    // One multiply and a correction give exactly the old signed quotient.
    // Projected neighbor distances are bounded, so this normally needs no divide.
    static inline CALC_PLOT_OPT_O2 int slope(int dx,int d) {
        static constexpr Reciprocals reciprocals;
        const int n=dx*256;
        if (d==1) return n;
        const unsigned mag=n<0 ? -n : n;
        if (unsigned(d)>=195 || mag>=65536U) return n/d;
        unsigned q=(mag*reciprocals.q16[d])>>16;
        q+=(mag-q*d>=unsigned(d));
        return n<0 ? -int(q) : int(q);
    }

    static inline int lower(int a,int b) { return a<b ? a : b; }
    static inline int upper(int a,int b) { return a>b ? a : b; }

    // Rasterize the same two triangles along the same diagonal. Their
    // per-row spans usually touch: a folded quad can leave two intervals.
    // Merge only actual neighbours, never bridge a gap.
    struct Triangle {
        int first, last, middle;
        int edge, side, step, delta, start, tail;
        CALC_PLOT_ARM_O2 void init(const Point &pa,const Point &pb,const Point &pc) {
            int ax=pa.x,ay=pa.y,bx=pb.x,by=pb.y,cx=pc.x,cy=pc.y;
            auto exchange=[](int &x,int &y) { int t=x; x=y; y=t; };
            if (ay>by) { exchange(ax,bx); exchange(ay,by); }
            if (by>cy) { exchange(bx,cx); exchange(by,cy); }
            if (ay>by) { exchange(ax,bx); exchange(ay,by); }
            first=upper(ay,GraphTop); last=lower(cy,GraphBottom);
            if (first>last) return;
            if (ay==cy) {
                middle=GraphBottom+1;
                // Legacy horizontal faces pass signed integer pixels
                // directly; a negative coordinate must not round into x=0.
                edge=lower(ax,lower(bx,cx))*256-128;
                side=upper(ax,upper(bx,cx))*256-128;
                step=delta=0;
                return;
            }
            step=slope(cx-ax,cy-ay);
            edge=ax*256+(first-ay)*step;
            middle=by;
            start=bx*256;
            tail=by<cy ? slope(cx-bx,cy-by) : 0;
            if (first<by) {
                delta=slope(bx-ax,by-ay);
                side=ax*256+(first-ay)*delta;
            } else {
                delta=tail;
                side=start+(first-by)*delta;
            }
        }
        inline CALC_PLOT_OPT_O2 void row(int y,int &lo,int &hi) {
            if (y==middle) { side=start; delta=tail; }
            const int a=(edge+128)/256, b=(side+128)/256;
            edge+=step; side+=delta;
            lo=lower(a,b); hi=upper(a,b);
        }
    };

    CALC_PLOT_ARM_O2 void fill(const Point &a,const Point &b,const Point &c,
                              const Point &e,int shade) {
        Triangle u,v;
        u.init(a,b,c); v.init(a,c,e);
        const int first=lower(u.first,v.first),last=upper(u.last,v.last);
        for (int y=first; y<=last; ++y) {
            int lo,hi;
            if (y>=u.first && y<=u.last) {
                u.row(y,lo,hi);
                if (y>=v.first && y<=v.last) {
                    int l,h;
                    v.row(y,l,h);
                    if (l<=hi+1 && lo<=h+1) { lo=lower(lo,l); hi=upper(hi,h); }
                    else pixels.span(l,h,y,shade);
                }
            } else if (y>=v.first && y<=v.last) v.row(y,lo,hi);
            else continue;
            pixels.span(lo,hi,y,shade);
        }
    }

    CALC_PLOT_OPT_O2 void fillDithered(const Point &a,const Point &b,const Point &c,
                                       const Point &e,int tone) {
        static constexpr uint8_t bayer[2][2] = {{0, 2}, {3, 1}};
        const int level = (tone - 6) / 2;
        auto ditherSpan = [&](int lo, int hi, int y) {
            if (lo < 0) lo = 0;
            if (hi > DisplayRight) hi = DisplayRight;
            const uint8_t *row_b = bayer[y & 1];
            for (int x = lo; x <= hi; ++x) {
                pixels.span(x, x, y, (level > row_b[x & 1]) ? UI_COL_WHITE : UI_COL_INK);
            }
        };
        Triangle u,v;
        u.init(a,b,c); v.init(a,c,e);
        const int first=lower(u.first,v.first),last=upper(u.last,v.last);
        for (int y=first; y<=last; ++y) {
            int lo,hi;
            if (y>=u.first && y<=u.last) {
                u.row(y,lo,hi);
                if (y>=v.first && y<=v.last) {
                    int l,h;
                    v.row(y,l,h);
                    if (l<=hi+1 && lo<=h+1) { lo=lower(lo,l); hi=upper(hi,h); }
                    else ditherSpan(l,h,y);
                }
            } else if (y>=v.first && y<=v.last) v.row(y,lo,hi);
            else continue;
            ditherSpan(lo,hi,y);
        }
    }

    CALC_PLOT_OPT_O2 void face(const Point &a,const Point &b,const Point &c,const Point &e,int tone,bool lastX,bool lastY) {
        if (mustClip && (upper(upper(a.x,b.x),upper(c.x,e.x))<-1 ||
            lower(lower(a.x,b.x),lower(c.x,e.x))>DisplayRight ||
            upper(upper(a.y,b.y),upper(c.y,e.y))<GraphTop ||
            lower(lower(a.y,b.y),lower(c.y,e.y))>GraphBottom)) return;
        if constexpr (kIsMono1) {
            if (lines) fill(a,b,c,e,UI_COL_WHITE);
            else fillDithered(a,b,c,e,tone);
        } else {
            fill(a,b,c,e,17*tone);
        }
        if (lines) {
            // The following cell redraws shared edges; keep exposed hole edges.
            pixels.edge(a.x,a.y,b.x,b.y,UI_COL_INK);
            pixels.edge(a.x,a.y,e.x,e.y,UI_COL_INK);
            if (lastX) pixels.edge(b.x,b.y,c.x,c.y,UI_COL_INK);
            if (lastY) pixels.edge(e.x,e.y,c.x,c.y,UI_COL_INK);
        }
    }
};

static CALC_PLOT_ARM_O2 void renderMesh(UI_Display *d,const Mesh &mesh,const Camera &view,bool wire) {
    d->setClip(0,GraphTop,DisplayRight,GraphBottom);
    {
        UI_Display::RasterBatch pixels(*d);
        Painter paint={pixels,wire,view.zoom>3};
        paintMesh(mesh,view,paint,LCD_PIX_W,GraphTop,GraphBottom);
    }
    d->resetClip();
}

static void keys(UI_Display *d,const char *a,const char *b,const char *c,
                 const char *e,const char *f,const char *g) {
    const char *names[]={a,b,c,e,f,g};
    d->draw_rect(0,UI_SOFTKEY_Y,LCD_PIX_W,UI_SOFTKEY_H,-1,UI_COL_SURFACE);
    d->draw_hline(0,LCD_PIX_W-1,UI_SOFTKEY_Y,UI_COL_BORDER);
    for (int i=0;i<UI_SOFTKEY_COUNT;++i) {
        int x=i*LCD_PIX_W/UI_SOFTKEY_COUNT;
        if (i) d->draw_vline(x,UI_SOFTKEY_Y+(kCompact ? 1 : 3),LCD_PIX_H-(kCompact ? 2 : 3),UI_COL_BORDER);
        if (names[i] && names[i][0]) {
            const bool zh = UI_Display::hasNonAscii(names[i]);
            const int ty = kCompact ? (zh ? UI_SOFTKEY_Y : UI_SOFTKEY_Y+1) : (zh ? UI_SOFTKEY_Y+2 : UI_SOFTKEY_Y+4);
            d->draw_text_centered(x, ty, LCD_PIX_W/UI_SOFTKEY_COUNT, zh ? 12 : 8, UI_COL_INK, -1, names[i]);
        }
    }
}

// Cross-sections use the committed mesh, never the staging floats or
// axis caches (a cancelled edit is allowed to have changed both). The
// vertical scale is the same in every cut, including empty and flat rows.
struct Section {
    const Mesh &mesh;
    int fixed;
    bool alongY;

    int height(int i) const {
        return mesh.heights[alongY ? i*Side+fixed : fixed*Side+i];
    }
    bool joins(int i) const {
        // An edge must belong to a drawable face. This also honors a
        // denominator sign change strictly between two valid samples.
        const int stride=alongY ? 1 : Side-1;
        const int at=alongY ? i*(Side-1)+fixed : fixed*(Side-1)+i;
        return (fixed<Side-1 && mesh.tones[at]) || (fixed>0 && mesh.tones[at-stride]);
    }
    static Point point(int i,int h) {
        if constexpr (!kCompact) {
            return {int16_t(8+10*i),int16_t(h==Hole ? 28 : 32+((1024-h+16)>>5))};
        } else {
            const int yTop = GraphTop + 4, yBot = GraphBottom - 4, ySpan = yBot - yTop;
            const int x = 4 + i * (LCD_PIX_W - 8) / (Side - 1);
            const int y = (h == Hole) ? (GraphTop + 2) : (yTop + ((1024 - h) * ySpan + 1024) / 2048);
            return {int16_t(x), int16_t(y)};
        }
    }
    void paint(UI_Display *d) const {
        const int x0 = kCompact ? 4 : 8, x1 = kCompact ? (LCD_PIX_W - 5) : 248;
        const int yTop = kCompact ? (GraphTop + 4) : 32, yBot = kCompact ? (GraphBottom - 4) : 96;
        const int xMid = kCompact ? (LCD_PIX_W / 2) : 128;
        if constexpr (kIsMono1) {
            for (int y = yTop; y <= yBot; y += 2) d->draw_point(xMid, y, UI_COL_INK);
        } else {
            d->draw_vline(xMid, yTop, yBot, UI_COL_BORDER);
        }
        if (mesh.low<=0 && mesh.high>=0) {
            const int span = yBot - yTop;
            const int zero=mesh.high==mesh.low ? (yTop + span/2) :
                yTop+int(double(span)*mesh.high/(double(mesh.high)-mesh.low)+.5);
            if constexpr (kIsMono1) {
                for (int x = x0; x <= x1; x += 2) d->draw_point(x, zero, UI_COL_INK);
            } else {
                d->draw_hline(x0, x1, zero, UI_COL_BORDER);
            }
        }
        bool any=false;
        Point prev{};
        for (int i=0;i<Side;++i) {
            const int h=height(i);
            if (h==Hole) continue;
            const Point p=point(i,h);
            if (i && height(i-1)!=Hole && joins(i-1)) d->draw_line(prev.x,prev.y,p.x,p.y,UI_COL_INK);
            d->draw_rect(p.x-1,p.y-1,3,3,-1,UI_COL_BLACK);
            any=true;
            prev=p;
        }
        if (!any) d->draw_text_centered(4, kCompact ? ((yTop+yBot)/2 - 4) : 57, LCD_PIX_W - 8,
                                         kCompact ? 8 : 12, UI_COL_INK, UI_COL_WHITE,
                                         ui_tr("No points. Up/down: move cut", "当前截面无有效点，上下键移动"));
    }
};

struct App {
    Mesh mesh;
    Camera view;
    bool editing, trace, wire, shift, replace, help, redraw, traceOnly, progressOnly, cameraOnly, marker, traceSwitch;
    bool section, alongY;
    uint8_t helpPage;
    int col, row, demo, nextDemo, caret, firstChar;
    Point anchor;
    uint8_t underlay[49];
    char readout[42];
    char draft[ExprBytes], limits[40];
    const char *message;

    void init() {
        view.reset();
        col=row=Half;
        wire=redraw=true;
        mesh.start(examples[0],4);
    }

    void beginEdit() {
        strcpy(draft,mesh.ready ? mesh.shown.text : examples[0]);
        caret=strlen(draft); firstChar=0;
        editing=replace=true;
        trace=false;
    }

    void plot(const char *text,int radius,int example) {
        if (!mesh.start(text,radius)) {
            message=ui_tr("Check syntax, nesting or size", "请检查语法、嵌套深度或长度");
            return;
        }
        nextDemo=example;
    }

    void advance() {
        Mesh::Result r=mesh.advance();
        if (r==Mesh::Running) {
            if (mesh.row%5==0) progressOnly=true;
            return;
        }
        redraw=true;
        if (r==Mesh::NoSurface) {
            message=ui_tr("No drawable cells in this range", "当前范围内无有效曲面面片");
            if (!mesh.ready && !editing) beginEdit();
            return;
        }
        editing=trace=section=false;
        demo=nextDemo;
        col=row=Half;
        snprintf(limits,sizeof(limits),"XY +/-%d  Z %.3g..%.3g",mesh.span,
                 double(mesh.low),double(mesh.high));
    }

    void insert(const char *s) {
        int n=replace ? 0 : strlen(draft), k=strlen(s);
        if (n+k>=ExprBytes) { message=ui_tr("Expression full", "表达式已满"); return; }
        if (replace) { draft[0]=0; caret=0; replace=false; }
        memmove(draft+caret+k,draft+caret,n-caret+1);
        memcpy(draft+caret,s,k);
        caret+=k;
    }

    void editKey(int k,bool sh) {
        if (k==KEY_F6 || k==KEY_ON) {
            if (mesh.ready) editing=false;
            else message=ui_tr("HOME: return to menu", "按 HOME 返回主菜单");
            return;
        }
        if (k==KEY_ENTER || k==KEY_F5 || k==KEY_PLOT) {
            replace=false;
            plot(draft,mesh.ready ? mesh.span : 4,-1);
            return;
        }
        if (k==KEY_F4 || (k==KEY_BACKSPACE && (replace || sh))) {
            replace=false;
            draft[0]=0; caret=0;
            return;
        }
        if (k==KEY_LEFT || k==KEY_RIGHT || k==KEY_UP || k==KEY_DOWN || k==KEY_BACKSPACE) {
            replace=false;
            if (k==KEY_LEFT && caret) --caret;
            if (k==KEY_RIGHT && draft[caret]) ++caret;
            if (k==KEY_UP) caret=0;
            if (k==KEY_DOWN) caret=strlen(draft);
            if (k==KEY_BACKSPACE && caret) {
                memmove(draft+caret-1,draft+caret,strlen(draft+caret)+1);
                --caret;
            }
            return;
        }
        if (k==KEY_F1) { insert(sh ? "y" : "x"); return; }
        if (k==KEY_F2 || k==KEY_VARS) { insert("y"); return; }
        if (k==KEY_F3) { insert(sh ? "abs(" : "sqrt("); return; }

        using flint::pal::keymap::CalcAction;
        if (sh) {
            switch (flint::pal::keymap::calc_action(static_cast<uint32_t>(k), true)) {
            case CalcAction::ConstE:  insert("y"); return;
            case CalcAction::Asin:    insert("asin("); return;
            case CalcAction::Acos:    insert("acos("); return;
            case CalcAction::Atan:    insert("atan("); return;
            case CalcAction::Exp:     insert("exp("); return;
            case CalcAction::Sqrt:    insert("sqrt("); return;
            case CalcAction::ConstPi: insert("pi"); return;
            default: break;
            }
        }
        switch (flint::pal::keymap::calc_action(static_cast<uint32_t>(k), false)) {
        case CalcAction::Digit0: insert("0"); break;
        case CalcAction::Digit1: insert("1"); break;
        case CalcAction::Digit2: insert("2"); break;
        case CalcAction::Digit3: insert("3"); break;
        case CalcAction::Digit4: insert("4"); break;
        case CalcAction::Digit5: insert("5"); break;
        case CalcAction::Digit6: insert("6"); break;
        case CalcAction::Digit7: insert("7"); break;
        case CalcAction::Digit8: insert("8"); break;
        case CalcAction::Digit9: insert("9"); break;
        case CalcAction::VarX: insert("x"); break;
        case CalcAction::Sin: insert("sin("); break;
        case CalcAction::Cos: insert("cos("); break;
        case CalcAction::Tan: insert("tan("); break;
        case CalcAction::Ln: insert("ln("); break;
        case CalcAction::Log10: insert("log10("); break;
        case CalcAction::Square: insert("^2"); break;
        case CalcAction::Power: insert("^"); break;
        case CalcAction::LParen: insert("("); break;
        case CalcAction::RParen: insert(")"); break;
        case CalcAction::Fraction:
        case CalcAction::ConstPi: insert("pi"); break;
        case CalcAction::Add: insert("+"); break;
        case CalcAction::Negate:
        case CalcAction::Sub: insert("-"); break;
        case CalcAction::Mul: insert("*"); break;
        case CalcAction::Div: insert("/"); break;
        case CalcAction::Dot: insert("."); break;
        default: break;
        }
    }

    void sectionKey(int k) {
        if (k==KEY_F5 || k==KEY_ENTER || k==KEY_NUM) { trace=true; k=KEY_F6; }
        if (k==KEY_F6 || k==KEY_ON || k==KEY_PLOT) {
            section=false; redraw=true; return;
        }
        if (k==KEY_F1 || k==KEY_F2) {
            redraw|=alongY!=(k==KEY_F2);
            alongY=k==KEY_F2;
            return;
        }
        int &i=alongY ? row : col, &fixed=alongY ? col : row;
        int next=i+(k==KEY_RIGHT)-(k==KEY_LEFT);
        int cut=fixed+(k==KEY_UP)-(k==KEY_DOWN);
        if (k==KEY_F3) next=0;
        if (k==KEY_F4) next=Side-1;
        if (k==KEY_BACKSPACE) next=cut=Half;
        if (unsigned(cut)<Side && cut!=fixed) { fixed=cut; redraw=true; }
        if (unsigned(next)<Side && next!=i) { i=next; traceOnly=true; }
    }

    int key(int k) {
        bool sh=shift;
        if (k==KEY_HOME) return SURFACE_HOME;
        if (k==KEY_APPS) return SURFACE_CALC;
        if (k==KEY_ON && sh) return SURFACE_SHUTDOWN;
        if (k==KEY_SHIFT) { shift=!sh; redraw=true; return -1; }
        if (mesh.busy) {
            if (k==KEY_ON || k==KEY_F6) {
                shift=false; redraw=true;
                mesh.cancel();
                if (!mesh.ready && !editing) beginEdit();
                message=ui_tr("Cancelled", "已取消");
            }
            return -1;
        }
        redraw|=shift || message;
        shift=false; message=NULL;
        if (help) {
            if (kCompact && (k==KEY_LEFT || k==KEY_RIGHT || k==KEY_UP || k==KEY_DOWN)) {
                helpPage ^= 1U;
            } else {
                help=false;
            }
            redraw=true;
            return -1;
        }
        if (k==KEY_MATH || k==KEY_VIEWS) { help=true; helpPage=0; redraw=true; return -1; }
        if (editing) {
            if (!mesh.ready && (k==KEY_F6 || k==KEY_ON)) return SURFACE_HOME;
            redraw=true;
            editKey(k,sh);
            return -1;
        }
        if (section) { sectionKey(k); return -1; }
        if (mesh.ready && (k==KEY_PLOT || (sh && k==KEY_F5))) {
            section=redraw=true; alongY=false;
            return -1;
        }
        int dx=(k==KEY_RIGHT)-(k==KEY_LEFT), dy=(k==KEY_UP)-(k==KEY_DOWN);
        // One key replaces six orbit redraws. These keys are digits in
        // the editor; Trace arrows keep their existing data-point meaning.
        if (!trace) {
            if (k==KEY_4 || k==KEY_6) dx=k==KEY_4 ? -6 : 6;
            if (k==KEY_2 || k==KEY_8) dy=k==KEY_2 ? -5 : 5;
        }
        if (dx || dy) {
            if (trace) {
                if (unsigned(col+dx)<Side && unsigned(row+dy)<Side) {
                    col+=dx; row+=dy;
                    traceOnly=true;
                }
                return -1;
            }
        } else if (k==KEY_PLUS || k==KEY_SUBTRACTION) {
            // Zoom is view-only; changing the XY domain is an explicit F4 operation.
        } else if (k==KEY_BACKSPACE) {
            const Camera before=view;
            view.reset();
            cameraOnly|=before.azimuth!=view.azimuth || before.elevation!=view.elevation ||
                        before.zoom!=view.zoom;
            traceOnly|=trace && (col!=Half || row!=Half);
            col=row=Half;
            return -1;
        } else if (k==KEY_F1 || k==KEY_SYMB) {
            beginEdit(); redraw=true; return -1;
        } else if (k==KEY_F2) {
            const int example=(demo+1)%(sizeof(examples)/sizeof(examples[0]));
            plot(examples[example],4,example);
            redraw=true; return -1;
        } else if (k==KEY_F3) {
            wire=!wire; redraw=true; return -1;
        } else if (k==KEY_F4) {
            plot(mesh.shown.text,mesh.span<16 ? mesh.span*2 : 1,demo);
            redraw=true; return -1;
        } else if (k==KEY_ENTER || k==KEY_F5 || k==KEY_NUM) {
            trace=!trace; traceSwitch=true; return -1;
        } else if ((k==KEY_F6 || k==KEY_ON) && trace) {
            trace=false; traceSwitch=true; return -1;
        } else if (k==KEY_F6 || k==KEY_ON) return SURFACE_HOME;
        else return -1;
        const Camera before=view;
        const int dz=(k==KEY_PLUS)-(k==KEY_SUBTRACTION);
        view.move(dx,dy,dz);
        cameraOnly|=before.azimuth!=view.azimuth || before.elevation!=view.elevation ||
                before.zoom!=view.zoom;
        return -1;
    }
    void drawEdit(UI_Display *d) {
        const auto &lbl = flint::pal::keymap::labels();
        const int bx = kCompact ? 20 : 28;
        const int by = kCompact ? 11 : 18;
        const int bw = LCD_PIX_W - bx - 1;
        const int bh = kCompact ? 14 : 21;
        const int text_y = kCompact ? (by + 3) : 22;
        d->draw_text_raw(kCompact ? 2 : 6, text_y, kCompact ? 8 : 12, UI_COL_INK, -1, "z =");
        enum { Chars = kCompact ? 16 : 33 };
        const int chars_x = bx + (kCompact ? 4 : 11);
        if (caret<firstChar) firstChar=caret;
        if (caret>firstChar+Chars) firstChar=caret-Chars;
        int n=strlen(draft+firstChar);
        char screen[Chars+1];
        const int shown=n<Chars ? n : Chars;
        memcpy(screen,draft+firstChar,shown); screen[shown]=0;
        d->draw_rect(bx, by, bw, bh, UI_COL_INK, replace ? UI_COL_FOCUS_BG : UI_COL_WHITE);
        const int color=replace ? UI_COL_WHITE : UI_COL_INK;
        if constexpr (!kCompact) {
            if (firstChar) d->draw_text_raw(bx+2, text_y, 12, color, -1, "<");
            if (n>shown) d->draw_text_raw(bx+bw-11, text_y, 12, color, -1, ">");
        }
        d->draw_text_raw(chars_x, text_y, kCompact ? 8 : 12, color, -1, screen);
        if (!replace) d->draw_vline(chars_x+6*(caret-firstChar), by+2, by+bh-3, color);
        const bool zh = ui_is_zh();
        char kbd_hint[56];
        char done_hint[56];
        snprintf(kbd_hint, sizeof(kbd_hint), "%s: exp   SH+F3: abs   %s: pi", lbl.exp_combo, lbl.pi_key);
        snprintf(done_hint, sizeof(done_hint),
                 zh ? "弧度制  %s:绘图  %s:返回" : "Use radians. %s: plot   %s: back",
                 lbl.enter, lbl.on);
        if constexpr (kCompact) {
            d->draw_text_clipped(2, 28, LCD_PIX_W - 4, 8, UI_COL_TEXT, -1,
                                 replace ? "Type replace / L/R edit" : "Arrows: move  BS: del");
            d->draw_text_clipped(2, 37, LCD_PIX_W - 4, 8, UI_COL_MUTED, -1, done_hint);
        } else {
            const uint8_t hf = zh ? 12 : 8;
            const char *h0 = replace ? ui_tr("Type to replace; left/right to edit", "输入即替换；按左右键进入微调")
                                     : ui_tr("Arrows: move   UP/DOWN: start/end", "左右:移动光标  上下:跳至首尾");
            d->draw_text_clipped(7, zh ? 44 : 46, LCD_PIX_W - 10, hf, UI_COL_TEXT, -1, h0);
            d->draw_text_clipped(7, zh ? 57 : 59, LCD_PIX_W - 10, hf, UI_COL_MUTED, -1,
                                 ui_tr("Use x*y, x^2, sin(x), sqrt(x+y)", "示例: x*y, x^2, sin(x), sqrt(x+y)"));
            d->draw_text_clipped(7, 72, LCD_PIX_W - 10, 8, UI_COL_MUTED, -1, kbd_hint);
            d->draw_text_clipped(7, zh ? 83 : 85, LCD_PIX_W - 10, hf, UI_COL_MUTED, -1, done_hint);
        }
        keys(d, "x", "y", shift ? "abs" : "sqrt",
             ui_tr("Clear", "清空"), ui_tr("Draw", "绘图"), ui_tr("Back", "返回"));
    }

    void restoreMarker(UI_Display *d) {
        if (marker) {
            d->setClip(0,GraphTop,DisplayRight,GraphBottom);
            // Same clipped pixels, one invalidation instead of 49.
            d->draw_bmp(reinterpret_cast<const char *>(underlay),anchor.x-3,anchor.y-3,7,7);
            d->resetClip();
        }
        marker=false;
    }

    void drawTrace(UI_Display *d,bool partial) {
        const bool previous=marker;
        const Point old=anchor;
        if (partial) {
            d->beginFrame();
            restoreMarker(d);
        } else marker=false;
        const int height=mesh.heights[row*Side+col];
        const double x=Mesh::axis(col,mesh.span), y=Mesh::axis(row,mesh.span);
        double z=0;
        const bool valid=height!=Hole && mesh.shown.point(x,y,z);
        if (section) anchor=Section::point(alongY ? row : col,valid ? height : Hole);
        else if (valid) anchor=Projection(view,LCD_PIX_W,GraphTop,GraphBottom).point(col,row,height);
        marker=(section || valid) && anchor.x>=-3 && anchor.x<=DisplayRight+3 &&
               anchor.y>=GraphTop-3 && anchor.y<=GraphBottom+3;
        if (marker) {
            // Split far-apart markers on First/Last, reset, or a steep step.
            if (partial && previous && (abs(old.x-anchor.x)+7)*(abs(old.y-anchor.y)+7)>1024) {
                d->endFrame(); d->beginFrame();
            }
            for (int y=0;y<7;++y)
                for (int x=0;x<7;++x)
                    underlay[y*7+x]=d->pixelAt(anchor.x+x-3,anchor.y+y-3);
            d->setClip(0,GraphTop,DisplayRight,GraphBottom);
            if (valid) {
                d->draw_round_rect(anchor.x-3,anchor.y-3,7,7,UI_COL_BLACK,UI_COL_WHITE);
                d->draw_point(anchor.x,anchor.y,UI_COL_BLACK);
            } else {
                // A missing sample is a caret above the graph, not a fake z.
                d->draw_hline(anchor.x-2,anchor.x+2,anchor.y-1,UI_COL_BLACK);
                d->draw_hline(anchor.x-1,anchor.x+1,anchor.y,UI_COL_BLACK);
                d->draw_point(anchor.x,anchor.y+1,UI_COL_BLACK);
            }
            d->resetClip();
        }
        char xs[32],ys[32],zs[32],buf[64];
        calc_decimal::format(xs,x,4);
        calc_decimal::format(ys,y,4);
        if (valid) calc_decimal::format(zs,z,6);
        int n=0;
        const char *parts[]={"x=",xs," y=",ys," z=",valid ? zs : ui_tr("undefined", "无定义"),
                             valid && !marker ? ui_tr(" off", " 超界") : ""};
        for (const char *s : parts) {
            while (*s && n<int(sizeof(buf))-1) buf[n++]=*s++;
        }
        buf[n]=0;
        if (partial) {
            // Flush the cursor and its readout separately, not the large
            // bounding rectangle between them. The base graph is untouched.
            d->endFrame();
            d->beginFrame();
        }
        const bool zb = UI_Display::hasNonAscii(buf);
        const int info_y = GraphBottom + (kCompact ? 1 : 2);
        if (zb || !partial || !*readout || n>=int(sizeof(readout)) || !d->updateLabel8(4,info_y,readout,buf)) {
            if (partial) d->draw_rect(0,GraphBottom+1,LCD_PIX_W,UI_SOFTKEY_Y-GraphBottom-1,-1,UI_COL_WHITE);
            d->draw_text_clipped(kCompact ? 2 : 4, zb ? GraphBottom+1 : info_y, LCD_PIX_W-(kCompact ? 4 : 8), zb ? 12 : 8, UI_COL_INK, -1, buf);
        }
        if (!zb && n<int(sizeof(readout))) memcpy(readout,buf,n+1);
        else readout[0]=0;
        if (partial) d->endFrame();
    }

    void drawInfo(UI_Display *d) {
        if (trace) drawTrace(d,false);
        else if constexpr (kCompact) {
            char combined[40];
            snprintf(combined,sizeof(combined),"A%d E%d %d%% +/-%d",
                     view.azimuth*15,view.elevation*15,view.zoom*25,mesh.span);
            d->draw_text_clipped(2,GraphBottom+1,LCD_PIX_W-4,8,UI_COL_INK,-1,combined);
        } else {
            char angle[24];
            snprintf(angle,sizeof(angle),"A%d E%d %d%%",view.azimuth*15,view.elevation*15,view.zoom*25);
            d->draw_text_raw(4,GraphBottom+2,8,UI_COL_INK,-1,angle);
            d->draw_text_clipped(92,GraphBottom+2,LCD_PIX_W-96,8,UI_COL_MUTED,-1,limits);
        }
    }

    void graphKeys(UI_Display *d) {
        const bool zh = ui_is_zh();
        keys(d,
             zh ? "编辑" : "Edit",
             zh ? "演示" : "Demo",
             wire ? (zh ? "着色" : "Shade") : (zh ? "网格" : "Mesh"),
             zh ? "量程" : "Range",
             shift ? (zh ? "切片" : "Slice") : trace ? (zh ? "旋转" : "Orbit") : (zh ? "追踪" : "Trace"),
             trace ? (zh ? "返回" : "Back") : (zh ? "主页" : "Home"));
    }

    void draw(UI_Display *d) {
        const bool camera=cameraOnly, switched=traceSwitch;
        const bool full=redraw || (switched && camera);
        redraw=traceOnly=progressOnly=cameraOnly=traceSwitch=false;
        if (!full && !camera && !mesh.busy && (section || trace || switched)) {
            // Entering and leaving Trace do not change the base image.
            // Do not join a tiny marker and the footer into one large dirty box.
            if (switched) readout[0]=0;
            if (section || trace) drawTrace(d,true);
            else {
                d->beginFrame();
                restoreMarker(d);
                d->endFrame();
                d->beginFrame();
                d->draw_rect(0,GraphBottom+1,LCD_PIX_W,UI_SOFTKEY_Y-GraphBottom-1,-1,UI_COL_WHITE);
                drawInfo(d);
                d->endFrame();
            }
            if (switched) { d->beginFrame(); graphKeys(d); d->endFrame(); }
            return;
        }
        const int pb_x = kCompact ? 12 : 34;
        const int pb_y = kCompact ? 26 : 53;
        const int pb_w = LCD_PIX_W - 2 * pb_x;
        const int pb_h = kCompact ? 7 : 9;
        d->beginFrame();
        if (!full) {
            if (mesh.busy) d->draw_progress_bar(pb_x,pb_y,pb_w,pb_h,100*mesh.row/Side);
            else if (camera) {
                flint::pal::power::ScopedPerfBoost boost(flint::pal::power::PerfHint::Compute);
                d->draw_rect(0,GraphTop,LCD_PIX_W,UI_SOFTKEY_Y-GraphTop,-1,UI_COL_WHITE);
                renderMesh(d,mesh,view,wire);
                drawInfo(d);
            }
            d->endFrame();
            return;
        }
        const auto &lbl = flint::pal::keymap::labels();
        marker=false;
        d->clear(UI_COL_WHITE);
        d->draw_rect(0,0,LCD_PIX_W,UI_TOPBAR_H,-1,UI_COL_INK);
        const int ty = kCompact ? 0 : 3;
        d->draw_text_raw(kCompact ? 2 : 5, ty, 8, UI_COL_WHITE, -1, "3D");
        const char *rt = kCompact ? (shift ? "SH" : "RAD") : (shift ? "SH  RAD" : "RAD MATH?");
        const int rt_x = LCD_PIX_W - d->measure_text_px(rt, 8) - 3;
        d->draw_text_raw(rt_x, ty, 8, kIsMono1 ? UI_COL_WHITE : UI_COL_SURFACE, -1, rt);
        const bool zh = ui_is_zh();
        if (mesh.busy) {
            const int expr_x = kCompact ? 18 : 25;
            d->draw_text_clipped(expr_x, ty, rt_x - expr_x - 3, 8, UI_COL_WHITE, -1, mesh.next.text);
            d->draw_text_centered(0, kCompact ? 13 : 34, LCD_PIX_W, kCompact ? 8 : 12, UI_COL_INK, -1,
                                  zh ? "正在生成 25x25 曲面" : "Building 25 x 25 surface");
            d->draw_progress_bar(pb_x,pb_y,pb_w,pb_h,100*mesh.row/Side);
            char cancel_hint[40];
            snprintf(cancel_hint, sizeof(cancel_hint), zh ? "按 %s / F6 取消" : "%s / F6: cancel", lbl.on);
            d->draw_text_centered(0, kCompact ? 38 : (zh ? 71 : 73), LCD_PIX_W, kCompact ? 8 : (zh ? 12 : 8),
                                  UI_COL_MUTED, -1, cancel_hint);
            keys(d,"","","","","", zh ? "取消" : "Cancel");
        } else if (help) {
            char row6_en[48], row7_en[48], cut6_en[48], cut7_en[48];
            char row6_zh[56], row7_zh[56], cut6_zh[56], cut7_zh[56];
            snprintf(row6_en, sizeof(row6_en), "%s:back %s:menu %s:Calc", lbl.on, lbl.home, lbl.apps);
            snprintf(row7_en, sizeof(row7_en), "%s: slice through traced point", lbl.plot);
            snprintf(cut6_en, sizeof(cut6_en), "F6:back %s:menu %s:Calc", lbl.home, lbl.apps);
            snprintf(cut7_en, sizeof(cut7_en), "%s/%s:help  Any:close", lbl.math, lbl.views);
            snprintf(row6_zh, sizeof(row6_zh), "%s:返回 %s:主页 %s:计算", lbl.on, lbl.home, lbl.apps);
            snprintf(row7_zh, sizeof(row7_zh), "%s / SH+F5: 2D 截面切片", lbl.plot);
            snprintf(cut6_zh, sizeof(cut6_zh), "F6:退出 %s:主页 %s:计算", lbl.home, lbl.apps);
            snprintf(cut7_zh, sizeof(cut7_zh), "%s/%s:帮助 任意键关闭", lbl.math, lbl.views);
            const char *rows_en[8]={"Orbit: arrows  Zoom:+/-  BS:reset",
                "4/6: turn 90 deg  2/8: low/high",
                "F5: trace (L/R x, U/D y)", "F4: XY +/-1..16; Z auto",
                "F1:edit  F2:demo  F3:mesh/shade", "Type * for x*y. Radians.",
                row6_en, row7_en};
            const char *cuts_en[8]={"F1 X-Z: fix y  F2 Y-Z: fix x",
                "L/R: trace  U/D: move cut",
                "F3/F4: first/last  BS:(0,0)",
                "25 samples; shared Z scale",
                "Top caret = missing sample",
                "F5/ENTER: show point in 3D",
                cut6_en, cut7_en};
            const char *rows_zh[8]={
                "方向键:旋转  +/-:缩放  BS:复位",
                "4/6:水平转90度  2/8:最小/大俯仰",
                "F5:追踪顶点 (左右改x 上下改y)",
                "F4:量程 +/-1,2,4,8,16  Z轴自动",
                "F1:编辑  F2:演示  F3:网格/着色",
                "乘法请写 * (如 x*y)，固定弧度制",
                row6_zh, row7_zh
            };
            const char *cuts_zh[8]={
                "F1 X-Z:固定 y   F2 Y-Z:固定 x",
                "左右:沿截面追踪   上下:移动切片",
                "F3/F4:首/末点   BS:回到 (0,0)",
                "25点采样，Z轴比例与3D曲面一致",
                "顶部倒三角表示该点无定义",
                "F5 / ENTER: 携带坐标返回3D追踪",
                cut6_zh, cut7_zh
            };
            const char *htitle = section ? (zh ? "截面切片操作" : "Slice controls")
                                         : (zh ? "3D 曲面操作" : "Surface controls");
            d->draw_text_clipped(kCompact ? 18 : 25, kCompact ? 0 : (zh ? 1 : 3), rt_x - (kCompact ? 20 : 28),
                                 kCompact ? 8 : (zh ? 12 : 8), UI_COL_WHITE, -1, htitle);
            const char *const *lines = section ? (zh ? cuts_zh : cuts_en) : (zh ? rows_zh : rows_en);
            if constexpr (kCompact) {
                const int start = (helpPage & 1) ? 4 : 0;
                for (int i=0;i<4;++i) {
                    d->draw_text_clipped(2, UI_CONTENT_Y + 2 + i*9, LCD_PIX_W - 4, 8, UI_COL_TEXT, -1, lines[start + i]);
                }
                d->draw_text_centered(0, LCD_PIX_H - 9, LCD_PIX_W, 8, UI_COL_MUTED, -1,
                                      (helpPage & 1) ? "2/2 Arrows:p1 Other:close" : "1/2 Arrows:p2 Other:close");
            } else {
                for (int i=0;i<8;++i) {
                    d->draw_text_clipped(7, (zh ? 15 : 18) + i*12, LCD_PIX_W - 10, zh ? 12 : 8, UI_COL_TEXT, -1, lines[i]);
                }
            }
        } else if (section) {
            const int fixed=alongY ? col : row;
            char value[32];
            calc_decimal::format(value,Mesh::axis(fixed,mesh.span),4);
            const char *slbl = alongY ? (zh ? "Y-Z 切片 x=" : "Y-Z slice   x=")
                                      : (zh ? "X-Z 切片 y=" : "X-Z slice   y=");
            const uint8_t sf = kCompact ? 8 : (zh ? 12 : 8);
            const int sx = kCompact ? 18 : 25;
            d->draw_text_raw(sx, kCompact ? 0 : (zh ? 1 : 3), sf, UI_COL_WHITE, -1, kCompact ? (alongY ? "YZ x=" : "XZ y=") : slbl);
            d->draw_text_raw(sx + d->measure_text_px(kCompact ? (alongY ? "YZ x=" : "XZ y=") : slbl, sf), ty, 8, UI_COL_WHITE, -1, value);
            if constexpr (!kCompact) {
                d->draw_text_centered(4,16,LCD_PIX_W-8,8,UI_COL_MUTED,-1,limits);
            }
            Section{mesh,fixed,alongY}.paint(d);
            drawTrace(d,false);
            keys(d, alongY ? "X-Z" : "[X-Z]", alongY ? "[Y-Z]" : "Y-Z",
                 zh ? "首点" : "First", zh ? "末点" : "Last",
                 zh ? "追踪" : "Trace", zh ? "返回" : "Back");
        } else if (editing) {
            d->draw_text_clipped(kCompact ? 18 : 25, kCompact ? 0 : (zh ? 1 : 3), rt_x - (kCompact ? 20 : 28),
                                 kCompact ? 8 : (zh ? 12 : 8), UI_COL_WHITE, -1,
                                 zh ? "编辑 3D 曲面" : "Edit surface");
            drawEdit(d);
        } else if (mesh.ready) {
            const int ex = kCompact ? 18 : 25;
            d->draw_text_raw(ex, ty, 8, kIsMono1 ? UI_COL_WHITE : UI_COL_SURFACE, -1, "z=");
            d->draw_text_clipped(ex + 12, ty, rt_x - (ex + 12) - 3, 8, UI_COL_WHITE, -1, mesh.shown.text);
            renderMesh(d,mesh,view,wire);
            drawInfo(d);
            graphKeys(d);
        }
        if (message) {
            const bool zm = !kCompact && UI_Display::hasNonAscii(message);
            const int mh = kCompact ? 10 : 14;
            d->draw_rect(0,UI_SOFTKEY_Y-mh,LCD_PIX_W,mh,-1,UI_COL_INK);
            d->draw_text_clipped(kCompact ? 2 : 5, kCompact ? (UI_SOFTKEY_Y - mh + 1) : (zm ? 99 : 101),
                                 LCD_PIX_W - (kCompact ? 4 : 10), zm ? 12 : 8, UI_COL_WHITE, -1, message);
        }
        d->endFrame();
    }
};

static_assert(sizeof(App)<=6*1024, "3D heap budget");

} // namespace surface

int RunSurfaceApp(UI_Display *display) {
    if (!display || !display->hasBuffer()) return SURFACE_HOME;
    void *raw=malloc(sizeof(surface::App));
    if (!raw) {
        UI_Modal::drawCard(display, UI_APP_3D,
                           ui_tr("Out of memory", "内存不足"),
                           ui_tr("Returning...", "正在返回..."));
        flint::pal::os::sleep_ms(900);
        return SURFACE_HOME;
    }
    surface::App *a=new (raw) surface::App();
    a->init();
    uint32_t held=~0U, next=0, sec=flint::pal::power::rtc_get_sec();
    int result=-1;
    while (result<0) {
        flint::pal::sysinfo::poll_events();
        if (flint::pal::power::should_quit()) { result=SURFACE_SHUTDOWN; break; }
        flint::pal::os::check_ui_suspend_point();
        if (UIForceRefresh) { UIForceRefresh=false; a->redraw=true; held=~0U; }
        flint::pal::KeyEvent kev{};
        while (result<0 && flint::pal::input::pop_event(kev)) {
            uint32_t k=static_cast<uint32_t>(kev.key);
            if (!kev.pressed) { if (held==k) held=~0U; continue; }
            SystemNotifyUserActivity();
            result=a->key(k);
            held=(k==KEY_UP || k==KEY_DOWN || k==KEY_LEFT || k==KEY_RIGHT ||
                  (a->editing && k==KEY_BACKSPACE)) && !a->mesh.busy ? k : ~0U;
            next=flint::pal::os::ticks_ms()+260;
        }
        if (result>=0) break;
        if (held!=~0U) {
            uint32_t now=flint::pal::os::ticks_ms();
            if (!flint::pal::input::is_key_down(held)) held=~0U;
            else if (int32_t(now-next)>=0) {
                SystemNotifyUserActivity();
                a->key(held);
                next=now+75;
            }
        }
        if (a->mesh.busy) {
            flint::pal::power::ScopedPerfBoost boost(flint::pal::power::PerfHint::Compute);
            a->advance();
        }
        if (a->redraw || a->traceOnly || a->progressOnly || a->cameraOnly || a->traceSwitch) a->draw(display);
        uint32_t current=flint::pal::power::rtc_get_sec();
        if (current!=sec) {
            sec=current;
            if (SystemCheckAutoPowerOff()) { result=SURFACE_SHUTDOWN; break; }
        }
        if (a->mesh.busy) flint::pal::os::yield_tick();
        else flint::pal::os::sleep_ms(10);
    }
    a->~App();
    free(raw);
    return result;
}
