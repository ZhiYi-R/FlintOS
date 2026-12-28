#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "gfx/Canvas.hpp"

/*
 * HP Prime-style 2D structured natural math editor for FlintOS Calc.
 *
 * Fixed-pool Row/Item tree (~8 KiB) with:
 *   - 2D templates with dashed placeholder slots (fractions, powers, roots,
 *     n-th roots, definite/indefinite integrals, derivatives, sums, products,
 *     limits, base-b logarithms, auto-stretching parens/abs, and 2D matrices)
 *   - 2D horizontal & vertical cursor navigation with structural backspace unwrapping
 *   - Precedence-safe Giac serialization (toGiacString) & reverse parser
 *     (fromString) for history copy/paste round-trips
 *   - Adaptive-height 4bpp rendering & 2D template picker icon helpers
 */

static constexpr int NAT_MAX_ROWS     = 72;
static constexpr int NAT_MAX_ITEMS    = 224;
static constexpr int NAT_MAX_MATRICES = 4;
static constexpr int NAT_MAT_MAX_DIM  = 4;
static constexpr int NAT_MAX_DEPTH    = 12;

enum NatItemKind : uint8_t {
    NAT_FREE = 0,
    NAT_CHAR,       /* data = ASCII char */
    NAT_SYM,        /* data = NatSym */
    NAT_FRAC,       /* slots: 0=num, 1=den */
    NAT_SUP,        /* slots: 0=exp (suffix superscript) */
    NAT_SQRT,       /* slots: 0=radicand */
    NAT_NROOT,      /* slots: 0=index, 1=radicand */
    NAT_PAREN,      /* slots: 0=inner; data: 0=(), 1=[], 2={} */
    NAT_ABS,        /* slots: 0=inner */
    NAT_DEFINT,     /* slots: 0=lo, 1=hi, 2=body, 3=var */
    NAT_INDINT,     /* slots: 0=body, 1=var */
    NAT_DIFF,       /* slots: 0=var, 1=body */
    NAT_SUM,        /* slots: 0=var, 1=lo, 2=hi, 3=body */
    NAT_PROD,       /* slots: 0=var, 1=lo, 2=hi, 3=body */
    NAT_LIMIT,      /* slots: 0=var, 1=pt, 2=body */
    NAT_LOGB,       /* slots: 0=base, 1=arg */
    NAT_MATRIX      /* data = matrix pool index (0..NAT_MAX_MATRICES-1) */
};

enum NatSym : uint8_t {
    NAT_SYM_PI = 0,
    NAT_SYM_INF,
    NAT_SYM_THETA,
    NAT_SYM_ALPHA,
    NAT_SYM_BETA,
    NAT_SYM_GAMMA,
    NAT_SYM_DELTA,
    NAT_SYM_UDELTA,
    NAT_SYM_LAMBDA,
    NAT_SYM_MU,
    NAT_SYM_SIGMA,
    NAT_SYM_OMEGA,
    NAT_SYM_LE,
    NAT_SYM_GE,
    NAT_SYM_NE,
    NAT_SYM_PM,
    NAT_SYM_ARROW,
    NAT_SYM_ASSIGN,
    NAT_SYM_ANGLE,
    NAT_SYM_DEGREE,
    NAT_SYM_MINUTE,
    NAT_SYM_SECOND,
    NAT_SYM_COUNT
};

/* Visual template picker IDs (4x3 grid in SHIFT+F1 popup) */
enum NatTemplateId : uint8_t {
    NAT_TMPL_FRAC = 0,
    NAT_TMPL_SUP,
    NAT_TMPL_SQRT,
    NAT_TMPL_NROOT,
    NAT_TMPL_DEFINT,
    NAT_TMPL_INDINT,
    NAT_TMPL_DIFF,
    NAT_TMPL_SUM,
    NAT_TMPL_PROD,
    NAT_TMPL_LIMIT,
    NAT_TMPL_LOGB,
    NAT_TMPL_MAT22,
    NAT_TMPL_COUNT
};

struct NatRow {
    int16_t parent_item;  /* -1 for root row */
    uint8_t parent_slot;  /* slot index in parent item (or r*cols+c for matrix) */
    uint8_t used;
    int16_t head;
    int16_t tail;
    /* Cached layout geometry (relative to root origin) */
    int16_t w, h, base;
    int16_t x, y;
};

struct NatItem {
    uint8_t kind;
    uint8_t data;
    int16_t parent_row;
    int16_t prev;
    int16_t next;
    int16_t slots[4];
    /* Cached layout geometry (relative to root origin) */
    int16_t w, h, base;
    int16_t x, y;
};

struct NatMatrix {
    uint8_t used;
    uint8_t rows;
    uint8_t cols;
    uint8_t pad;
    int16_t cells[NAT_MAT_MAX_DIM * NAT_MAT_MAX_DIM];
};

struct CalcNaturalEditor {
    NatRow rows[NAT_MAX_ROWS];
    NatItem items[NAT_MAX_ITEMS];
    NatMatrix mats[NAT_MAX_MATRICES];
    int16_t root_row;
    int16_t cur_row;
    int16_t cur_after;  /* item ID cursor sits after, or -1 for start of cur_row */
    int16_t scroll_x;
    int16_t scroll_y;
    int16_t cur_px_x;   /* cached cursor position relative to root origin */
    int16_t cur_px_y;
    int16_t cur_px_h;
    bool layout_dirty;

    void init();
    void clear();
    bool isEmpty() const;
    bool has2DStructure() const;

    /* Editing operations (return false if fixed node pool is full) */
    bool insertChar(char ch);
    bool insertText(const char *s);
    bool insertSym(NatSym sym);
    bool insertDmsMark();
    bool insertFraction(bool grab_left);
    bool insertSuperscript(const char *prefill = NULL);
    bool insertSqrt();
    bool insertNthRoot(bool grab_left);
    bool insertParen(uint8_t style = 0); /* 0=(), 1=[], 2={} */
    bool closeParen(uint8_t style = 0);
    bool insertAbs();
    bool insertFunction(const char *name);
    bool insertDefInt(bool prefill_var = true);
    bool insertIndInt(bool prefill_var = true);
    bool insertDiff(bool prefill_var = true);
    bool insertSum(bool prefill_var = true);
    bool insertProd(bool prefill_var = true);
    bool insertLimit(bool prefill_var = true);
    bool insertLogB();
    bool insertMatrix(uint8_t r, uint8_t c);
    bool insertTemplate(NatTemplateId id, bool grab_left = true);
    bool insertMatrixRow();
    bool insertMatrixCol();
    bool backspace();

    /* Cursor navigation */
    bool moveLeft();
    bool moveRight();
    bool moveUp();      /* returns false if no vertical slot above (enter history) */
    bool moveDown();    /* returns false if no vertical slot below */
    void moveHome();
    void moveEnd();
    bool jumpToFirstEmptySlot(); /* returns true if an empty required slot was found */

    /* Serialization & reverse parsing */
    bool toGiacString(char *out, size_t cap) const;
    bool fromString(const char *expr);
    bool insertParsedString(const char *expr);

    /* Layout & Canvas rendering */
    void ensureLayout();
    int desiredBoxHeight(int min_h = 20, int max_h = 58);
    void render(flint::gfx::Canvas *disp, int bx, int by, int bw, int bh,
                bool focused, bool cursor_visible);

private:
    int16_t allocRow(int16_t parent_item, uint8_t parent_slot);
    int16_t allocItem(NatItemKind kind, uint8_t data);
    int16_t allocMatrix(uint8_t r, uint8_t c);
    void freeSubtreeItem(int16_t item_id);
    void freeRow(int16_t row_id);
    void linkItemAfter(int16_t row_id, int16_t after_id, int16_t item_id);
    void unlinkItem(int16_t item_id);
    int16_t slotCount(int16_t item_id) const;
    int16_t slotRow(int16_t item_id, int slot) const;
    bool itemAllSlotsEmpty(int16_t item_id) const;
    bool grabLeftOperandInto(int16_t dst_row);
    void unwrapSlotIntoParent(int16_t item_id, int slot);
    void spliceRowAfter(int16_t src_row, int16_t dst_row, int16_t after_id);
    void placeCursorNearestX(int16_t row_id, int target_x);
    bool findEmptySlotInRow(int16_t row_id);

    /* Layout & draw internals */
    void measureRow(int16_t row_id, bool small, int depth);
    void measureItem(int16_t item_id, bool small, int depth);
    void placeRow(int16_t row_id, int x, int baseline, bool small, int depth);
    void placeItem(int16_t item_id, int x, int baseline, bool small, int depth);
    void drawRow(flint::gfx::Canvas *disp, int16_t row_id, int ox, int oy,
                 bool small, bool focused, int depth) const;
    void drawItem(flint::gfx::Canvas *disp, int16_t item_id, int ox, int oy,
                  bool small, bool focused, int depth) const;

    /* Serialization internals */
    bool serializeRow(int16_t row_id, char *out, size_t cap, size_t *pos, int depth) const;
    bool serializeRowWrapped(int16_t row_id, char *out, size_t cap, size_t *pos,
                             bool force_parens, int depth) const;
    bool rowIsSimpleAtom(int16_t row_id) const;
};

/* Draws a 2D template icon inside (x, y, w, h) for the SHIFT+F1 template picker. */
void calcNatDrawTemplateIcon(flint::gfx::Canvas *disp, NatTemplateId id,
                             int x, int y, int w, int h, flint::gfx::Color fg);
const char *calcNatTemplateName(NatTemplateId id, bool chinese = false);
