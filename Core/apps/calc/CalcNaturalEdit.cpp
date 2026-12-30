#include "CalcNaturalEdit.h"
#include "CalcDms.hpp"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

namespace dms = flint::calc::dms;

namespace {

/* Symbol metadata matching CalcPretty.cpp glyphs & Giac spellings */
struct SymInfo {
    const char *giac;
    uint8_t width;
    uint8_t glyph[10];
};

static const SymInfo kNatSyms[NAT_SYM_COUNT] = {
    /* NAT_SYM_PI */     { "pi",       6, { 0x00, 0x00, 0xFC, 0x48, 0x48, 0x48, 0x48, 0x48, 0x84, 0x00 } },
    /* NAT_SYM_INF */    { "infinity", 7, { 0x00, 0x00, 0x00, 0x6C, 0x92, 0x92, 0x92, 0x6C, 0x00, 0x00 } },
    /* NAT_SYM_THETA */  { "theta",    6, { 0x00, 0x70, 0x88, 0x88, 0xF8, 0x88, 0x88, 0x70, 0x00, 0x00 } },
    /* NAT_SYM_ALPHA */  { "alpha",    6, { 0x00, 0x00, 0x64, 0x98, 0x88, 0x88, 0x98, 0x64, 0x00, 0x00 } },
    /* NAT_SYM_BETA */   { "beta",     6, { 0x00, 0x70, 0x88, 0x88, 0xF0, 0x88, 0x88, 0xF0, 0x80, 0x80 } },
    /* NAT_SYM_GAMMA */  { "gamma",    6, { 0x00, 0x00, 0x88, 0x88, 0x50, 0x50, 0x20, 0x20, 0x20, 0x00 } },
    /* NAT_SYM_DELTA */  { "delta",    6, { 0x00, 0x30, 0x40, 0x30, 0x48, 0x88, 0x88, 0x70, 0x00, 0x00 } },
    /* NAT_SYM_UDELTA */ { "Delta",    6, { 0x00, 0x20, 0x20, 0x50, 0x50, 0x88, 0x88, 0xF8, 0x00, 0x00 } },
    /* NAT_SYM_LAMBDA */ { "lambda",   6, { 0x00, 0x40, 0x20, 0x20, 0x50, 0x50, 0x88, 0x88, 0x00, 0x00 } },
    /* NAT_SYM_MU */     { "mu",       6, { 0x00, 0x00, 0x88, 0x88, 0x88, 0x88, 0xD8, 0xA4, 0x80, 0x80 } },
    /* NAT_SYM_SIGMA */  { "sigma",    6, { 0x00, 0x00, 0x7C, 0x88, 0x88, 0x88, 0x88, 0x70, 0x00, 0x00 } },
    /* NAT_SYM_OMEGA */  { "omega",    6, { 0x00, 0x00, 0x88, 0x88, 0xA8, 0xA8, 0xA8, 0x50, 0x00, 0x00 } },
    /* NAT_SYM_LE */     { "<=",       6, { 0x00, 0x10, 0x20, 0x40, 0x20, 0x10, 0x00, 0x78, 0x00, 0x00 } },
    /* NAT_SYM_GE */     { ">=",       6, { 0x00, 0x40, 0x20, 0x10, 0x20, 0x40, 0x00, 0x78, 0x00, 0x00 } },
    /* NAT_SYM_NE */     { "!=",       6, { 0x00, 0x08, 0x10, 0xF8, 0x20, 0xF8, 0x40, 0x80, 0x00, 0x00 } },
    /* NAT_SYM_PM */     { "+-",       6, { 0x00, 0x20, 0x20, 0xF8, 0x20, 0x20, 0x00, 0xF8, 0x00, 0x00 } },
    /* NAT_SYM_ARROW */  { "->",       6, { 0x00, 0x00, 0x10, 0x08, 0xFC, 0x08, 0x10, 0x00, 0x00, 0x00 } },
    /* NAT_SYM_ASSIGN */ { ":=",      10, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 } },
    /* NAT_SYM_ANGLE */  { "|_",       6, { 0x00, 0x00, 0x08, 0x10, 0x20, 0x40, 0x80, 0xFC, 0x00, 0x00 } },
    /* NAT_SYM_DEGREE */ { dms::text(dms::Mark::Degree), 5, { 0, 0x60, 0x90, 0x90, 0x60, 0, 0, 0, 0, 0 } },
    /* NAT_SYM_MINUTE */ { dms::text(dms::Mark::Minute), 4, { 0, 0x40, 0x40, 0x80, 0, 0, 0, 0, 0, 0 } },
    /* NAT_SYM_SECOND */ { dms::text(dms::Mark::Second), 6, { 0, 0x50, 0x50, 0xA0, 0, 0, 0, 0, 0, 0 } }
};

static const uint8_t kSmallBeta[8] = { 0x70, 0x88, 0x88, 0xF0, 0x88, 0x88, 0xF0, 0x80 };
static const uint8_t kDotGlyph[10] = { 0x00, 0x00, 0x00, 0x00, 0x30, 0x30, 0x00, 0x00, 0x00, 0x00 };

static bool isSymOperator(NatSym sym) {
    return sym == NAT_SYM_LE || sym == NAT_SYM_GE || sym == NAT_SYM_NE ||
           sym == NAT_SYM_PM || sym == NAT_SYM_ARROW || sym == NAT_SYM_ASSIGN ||
           sym == NAT_SYM_ANGLE;
}

static NatSym dmsNatSym(dms::Mark mark) {
    switch (mark) {
    case dms::Mark::Degree: return NAT_SYM_DEGREE;
    case dms::Mark::Minute: return NAT_SYM_MINUTE;
    case dms::Mark::Second: return NAT_SYM_SECOND;
    default: return NAT_SYM_COUNT;
    }
}

static bool isDmsSym(uint8_t sym) { return sym >= NAT_SYM_DEGREE && sym <= NAT_SYM_SECOND; }

static bool isCharStopOp(char c) {
    return c == '+' || c == '-' || c == '*' || c == '/' || c == '=' ||
           c == ',' || c == ';' || c == '<' || c == '>' || c == ':' ||
           c == ' ' || c == '|';
}

static bool isIdentChar(char c) {
    unsigned char uc = (unsigned char)c;
    return isalnum(uc) || c == '_';
}

static bool appendStr(char *out, size_t cap, size_t *pos, const char *s) {
    if (!s) return true;
    size_t n = strlen(s);
    if (*pos + n >= cap) return false;
    memcpy(out + *pos, s, n);
    *pos += n;
    out[*pos] = '\0';
    return true;
}

static bool appendChar(char *out, size_t cap, size_t *pos, char c) {
    if (*pos + 1 >= cap) return false;
    out[*pos] = c;
    (*pos)++;
    out[*pos] = '\0';
    return true;
}

static bool rowIsSingleChar(const CalcNaturalEditor *ed, int16_t row_id, char expected) {
    if (row_id < 0) return false;
    int16_t h = ed->rows[row_id].head;
    if (h < 0 || ed->items[h].next >= 0) return false;
    return ed->items[h].kind == NAT_CHAR && ed->items[h].data == (uint8_t)expected;
}

} // namespace

// Pool Management & Tree Primitives

void CalcNaturalEditor::init() {
    clear();
}

void CalcNaturalEditor::clear() {
    memset(rows, 0, sizeof(rows));
    memset(items, 0, sizeof(items));
    memset(mats, 0, sizeof(mats));
    for (int i = 0; i < NAT_MAX_ROWS; ++i) {
        rows[i].parent_item = -1;
        rows[i].head = -1;
        rows[i].tail = -1;
    }
    for (int i = 0; i < NAT_MAX_ITEMS; ++i) {
        items[i].parent_row = -1;
        items[i].prev = -1;
        items[i].next = -1;
        for (int s = 0; s < 4; ++s) items[i].slots[s] = -1;
    }
    for (int m = 0; m < NAT_MAX_MATRICES; ++m) {
        for (int k = 0; k < NAT_MAT_MAX_DIM * NAT_MAT_MAX_DIM; ++k) mats[m].cells[k] = -1;
    }
    root_row = allocRow(-1, 0);
    cur_row = root_row;
    cur_after = -1;
    scroll_x = 0;
    scroll_y = 0;
    cur_px_x = 0;
    cur_px_y = 0;
    cur_px_h = 12;
    layout_dirty = true;
}

bool CalcNaturalEditor::isEmpty() const {
    return root_row < 0 || rows[root_row].head < 0;
}

bool CalcNaturalEditor::has2DStructure() const {
    if (root_row < 0) return false;
    for (int i = 0; i < NAT_MAX_ITEMS; ++i) {
        uint8_t k = items[i].kind;
        if (k == NAT_FREE || k == NAT_CHAR || k == NAT_SYM) continue;
        if (k == NAT_PAREN && items[i].data == 0) {
            /* Single-line parens only need 2D height if they contain 2D items */
            continue;
        }
        return true;
    }
    return false;
}

int16_t CalcNaturalEditor::allocRow(int16_t parent_item, uint8_t parent_slot) {
    for (int i = 0; i < NAT_MAX_ROWS; ++i) {
        if (!rows[i].used) {
            NatRow &r = rows[i];
            memset(&r, 0, sizeof(r));
            r.used = 1;
            r.parent_item = parent_item;
            r.parent_slot = parent_slot;
            r.head = -1;
            r.tail = -1;
            return (int16_t)i;
        }
    }
    return -1;
}

int16_t CalcNaturalEditor::allocItem(NatItemKind kind, uint8_t data) {
    for (int i = 0; i < NAT_MAX_ITEMS; ++i) {
        if (items[i].kind == NAT_FREE) {
            NatItem &it = items[i];
            memset(&it, 0, sizeof(it));
            it.kind = (uint8_t)kind;
            it.data = data;
            it.parent_row = -1;
            it.prev = -1;
            it.next = -1;
            for (int s = 0; s < 4; ++s) it.slots[s] = -1;
            return (int16_t)i;
        }
    }
    return -1;
}

int16_t CalcNaturalEditor::allocMatrix(uint8_t r, uint8_t c) {
    if (r < 1 || c < 1 || r > NAT_MAT_MAX_DIM || c > NAT_MAT_MAX_DIM) return -1;
    for (int i = 0; i < NAT_MAX_MATRICES; ++i) {
        if (!mats[i].used) {
            mats[i].used = 1;
            mats[i].rows = r;
            mats[i].cols = c;
            for (int k = 0; k < NAT_MAT_MAX_DIM * NAT_MAT_MAX_DIM; ++k) mats[i].cells[k] = -1;
            return (int16_t)i;
        }
    }
    return -1;
}

int16_t CalcNaturalEditor::slotCount(int16_t item_id) const {
    if (item_id < 0) return 0;
    const NatItem &it = items[item_id];
    switch (it.kind) {
    case NAT_SUP:
    case NAT_SQRT:
    case NAT_PAREN:
    case NAT_ABS:     return 1;
    case NAT_FRAC:
    case NAT_NROOT:
    case NAT_INDINT:
    case NAT_DIFF:
    case NAT_LOGB:    return 2;
    case NAT_LIMIT:   return 3;
    case NAT_DEFINT:
    case NAT_SUM:
    case NAT_PROD:    return 4;
    case NAT_MATRIX: {
        if (it.data >= NAT_MAX_MATRICES || !mats[it.data].used) return 0;
        return (int16_t)(mats[it.data].rows * mats[it.data].cols);
    }
    default:          return 0;
    }
}

int16_t CalcNaturalEditor::slotRow(int16_t item_id, int slot) const {
    if (item_id < 0 || slot < 0) return -1;
    const NatItem &it = items[item_id];
    if (it.kind == NAT_MATRIX) {
        if (it.data >= NAT_MAX_MATRICES || !mats[it.data].used) return -1;
        int n = mats[it.data].rows * mats[it.data].cols;
        return (slot < n) ? mats[it.data].cells[slot] : -1;
    }
    if (slot < 4 && slot < slotCount(item_id)) return it.slots[slot];
    return -1;
}

bool CalcNaturalEditor::itemAllSlotsEmpty(int16_t item_id) const {
    int n = slotCount(item_id);
    for (int s = 0; s < n; ++s) {
        int16_t r = slotRow(item_id, s);
        if (r >= 0 && rows[r].head >= 0) return false;
    }
    return true;
}

void CalcNaturalEditor::freeRow(int16_t row_id) {
    if (row_id < 0 || !rows[row_id].used) return;
    int16_t it = rows[row_id].head;
    while (it >= 0) {
        int16_t nxt = items[it].next;
        freeSubtreeItem(it);
        it = nxt;
    }
    rows[row_id].used = 0;
    rows[row_id].parent_item = -1;
    rows[row_id].head = -1;
    rows[row_id].tail = -1;
}

void CalcNaturalEditor::freeSubtreeItem(int16_t item_id) {
    if (item_id < 0 || items[item_id].kind == NAT_FREE) return;
    int n = slotCount(item_id);
    for (int s = 0; s < n; ++s) {
        int16_t r = slotRow(item_id, s);
        if (r >= 0) freeRow(r);
    }
    if (items[item_id].kind == NAT_MATRIX && items[item_id].data < NAT_MAX_MATRICES) {
        mats[items[item_id].data].used = 0;
    }
    items[item_id].kind = NAT_FREE;
    items[item_id].parent_row = -1;
    items[item_id].prev = -1;
    items[item_id].next = -1;
    for (int s = 0; s < 4; ++s) items[item_id].slots[s] = -1;
}

void CalcNaturalEditor::linkItemAfter(int16_t row_id, int16_t after_id, int16_t item_id) {
    NatRow &r = rows[row_id];
    NatItem &it = items[item_id];
    it.parent_row = row_id;
    if (after_id < 0) {
        it.prev = -1;
        it.next = r.head;
        if (r.head >= 0) items[r.head].prev = item_id;
        else r.tail = item_id;
        r.head = item_id;
    } else {
        int16_t nxt = items[after_id].next;
        it.prev = after_id;
        it.next = nxt;
        items[after_id].next = item_id;
        if (nxt >= 0) items[nxt].prev = item_id;
        else r.tail = item_id;
    }
    layout_dirty = true;
}

void CalcNaturalEditor::unlinkItem(int16_t item_id) {
    NatItem &it = items[item_id];
    int16_t row_id = it.parent_row;
    if (row_id < 0) return;
    NatRow &r = rows[row_id];
    if (it.prev >= 0) items[it.prev].next = it.next;
    else r.head = it.next;
    if (it.next >= 0) items[it.next].prev = it.prev;
    else r.tail = it.prev;
    it.parent_row = -1;
    it.prev = -1;
    it.next = -1;
    layout_dirty = true;
}

void CalcNaturalEditor::spliceRowAfter(int16_t src_row, int16_t dst_row, int16_t after_id) {
    int16_t it = rows[src_row].head;
    int16_t cur = after_id;
    while (it >= 0) {
        int16_t nxt = items[it].next;
        unlinkItem(it);
        linkItemAfter(dst_row, cur, it);
        cur = it;
        it = nxt;
    }
}

void CalcNaturalEditor::unwrapSlotIntoParent(int16_t item_id, int slot) {
    int16_t prow = items[item_id].parent_row;
    int16_t prev_id = items[item_id].prev;
    int16_t srow = slotRow(item_id, slot);
    if (prow < 0 || srow < 0) return;
    spliceRowAfter(srow, prow, prev_id);
    unlinkItem(item_id);
    freeSubtreeItem(item_id);
    cur_row = prow;
    cur_after = prev_id;
    layout_dirty = true;
}

// Editing Operations

bool CalcNaturalEditor::insertChar(char ch) {
    if (cur_row < 0 || ch == '\0') return false;
    int16_t it = allocItem(NAT_CHAR, (uint8_t)ch);
    if (it < 0) return false;
    linkItemAfter(cur_row, cur_after, it);
    cur_after = it;
    return true;
}

bool CalcNaturalEditor::insertText(const char *s) {
    if (!s) return true;
    for (const char *p = s; *p != '\0'; ++p) {
        if (!insertChar(*p)) return false;
    }
    return true;
}

bool CalcNaturalEditor::insertSym(NatSym sym) {
    if (cur_row < 0 || sym >= NAT_SYM_COUNT) return false;
    int16_t it = allocItem(NAT_SYM, (uint8_t)sym);
    if (it < 0) return false;
    linkItemAfter(cur_row, cur_after, it);
    cur_after = it;
    return true;
}

bool CalcNaturalEditor::insertDmsMark() {
    int16_t it = cur_after;
    const auto mark = dms::next_mark([&]() -> int {
        if (it < 0) return 0;
        const NatItem &item = items[it];
        it = item.prev;
        if (item.kind == NAT_CHAR) return item.data;
        if (item.kind == NAT_SYM && isDmsSym(item.data))
            return static_cast<int>(dms::kMarks[item.data - NAT_SYM_DEGREE]);
        return 0;
    });
    return mark == dms::Mark::None || insertSym(dmsNatSym(mark));
}

/* Grabs one contiguous left operand (e.g. 12, x, 2x^2, (a+b), sin(x)) into dst_row. */
bool CalcNaturalEditor::grabLeftOperandInto(int16_t dst_row) {
    if (cur_after < 0) return false;
    int16_t first = -1;
    int16_t p = cur_after;
    while (p >= 0) {
        const NatItem &it = items[p];
        if (it.kind == NAT_CHAR) {
            char c = (char)it.data;
            if (isCharStopOp(c)) break;
            first = p;
            p = it.prev;
            continue;
        }
        if (it.kind == NAT_SYM) {
            if (isSymOperator((NatSym)it.data)) break;
            first = p;
            p = it.prev;
            continue;
        }
        if (it.kind == NAT_SUP) {
            first = p;
            p = it.prev;
            continue;
        }
        if (it.kind == NAT_PAREN || it.kind == NAT_ABS ||
            it.kind == NAT_SQRT || it.kind == NAT_NROOT ||
            it.kind == NAT_FRAC || it.kind == NAT_LOGB ||
            it.kind == NAT_MATRIX) {
            first = p;
            /* If preceded by function identifier (e.g. sin(x)), grab the name too */
            if (it.kind == NAT_PAREN && it.data == 0 && it.prev >= 0 &&
                items[it.prev].kind == NAT_CHAR && isalpha((unsigned char)items[it.prev].data)) {
                p = it.prev;
                while (p >= 0 && items[p].kind == NAT_CHAR && isIdentChar((char)items[p].data)) {
                    first = p;
                    p = items[p].prev;
                }
                break;
            }
            /* Stop after grabbing one structured atom unless preceded by digits/vars (e.g. 2(x+1)) */
            p = it.prev;
            if (p >= 0 && items[p].kind == NAT_CHAR && isalnum((unsigned char)items[p].data)) {
                continue;
            }
            break;
        }
        break;
    }
    if (first < 0) return false;

    int16_t before_first = items[first].prev;
    int16_t last = cur_after;
    int16_t dst_tail = rows[dst_row].tail;

    /* If we grabbed a single plain parenthesized group (a+b), unwrap outer parens */
    if (first == last && items[first].kind == NAT_PAREN && items[first].data == 0) {
        int16_t inner = items[first].slots[0];
        spliceRowAfter(inner, dst_row, dst_tail);
        unlinkItem(first);
        freeSubtreeItem(first);
        cur_after = before_first;
        return true;
    }

    int16_t cur = first;
    while (cur >= 0) {
        int16_t nxt = (cur == last) ? -1 : items[cur].next;
        unlinkItem(cur);
        linkItemAfter(dst_row, dst_tail, cur);
        dst_tail = cur;
        cur = nxt;
    }
    cur_after = before_first;
    return true;
}

bool CalcNaturalEditor::insertFraction(bool grab_left) {
    int16_t it = allocItem(NAT_FRAC, 0);
    if (it < 0) return false;
    int16_t num = allocRow(it, 0);
    int16_t den = allocRow(it, 1);
    if (num < 0 || den < 0) {
        if (num >= 0) freeRow(num);
        if (den >= 0) freeRow(den);
        items[it].kind = NAT_FREE;
        return false;
    }
    items[it].slots[0] = num;
    items[it].slots[1] = den;

    bool grabbed = grab_left && grabLeftOperandInto(num);
    linkItemAfter(cur_row, cur_after, it);
    cur_row = grabbed ? den : num;
    cur_after = -1;
    layout_dirty = true;
    return true;
}

bool CalcNaturalEditor::insertSuperscript(const char *prefill) {
    int16_t it = allocItem(NAT_SUP, 0);
    if (it < 0) return false;
    int16_t exp = allocRow(it, 0);
    if (exp < 0) {
        items[it].kind = NAT_FREE;
        return false;
    }
    items[it].slots[0] = exp;
    linkItemAfter(cur_row, cur_after, it);
    if (prefill && prefill[0] != '\0') {
        int16_t saved_row = cur_row;
        cur_row = exp;
        cur_after = -1;
        if (!insertText(prefill)) {
            unlinkItem(it);
            freeSubtreeItem(it);
            cur_row = saved_row;
            cur_after = rows[saved_row].tail;
            return false;
        }
        cur_row = saved_row;
        cur_after = it;
    } else {
        cur_row = exp;
        cur_after = -1;
    }
    layout_dirty = true;
    return true;
}

bool CalcNaturalEditor::insertSqrt() {
    int16_t it = allocItem(NAT_SQRT, 0);
    if (it < 0) return false;
    int16_t rad = allocRow(it, 0);
    if (rad < 0) {
        items[it].kind = NAT_FREE;
        return false;
    }
    items[it].slots[0] = rad;
    linkItemAfter(cur_row, cur_after, it);
    cur_row = rad;
    cur_after = -1;
    layout_dirty = true;
    return true;
}

bool CalcNaturalEditor::insertNthRoot(bool grab_left) {
    int16_t it = allocItem(NAT_NROOT, 0);
    if (it < 0) return false;
    int16_t idx = allocRow(it, 0);
    int16_t rad = allocRow(it, 1);
    if (idx < 0 || rad < 0) {
        if (idx >= 0) freeRow(idx);
        if (rad >= 0) freeRow(rad);
        items[it].kind = NAT_FREE;
        return false;
    }
    items[it].slots[0] = idx;
    items[it].slots[1] = rad;
    bool grabbed = grab_left && grabLeftOperandInto(idx);
    linkItemAfter(cur_row, cur_after, it);
    cur_row = grabbed ? rad : idx;
    cur_after = -1;
    layout_dirty = true;
    return true;
}

bool CalcNaturalEditor::insertParen(uint8_t style) {
    int16_t it = allocItem(NAT_PAREN, style);
    if (it < 0) return false;
    int16_t inner = allocRow(it, 0);
    if (inner < 0) {
        items[it].kind = NAT_FREE;
        return false;
    }
    items[it].slots[0] = inner;
    linkItemAfter(cur_row, cur_after, it);
    cur_row = inner;
    cur_after = -1;
    layout_dirty = true;
    return true;
}

bool CalcNaturalEditor::closeParen(uint8_t style) {
    /* Walk up to find matching enclosing NAT_PAREN and jump right past it */
    int16_t r = cur_row;
    while (r >= 0) {
        int16_t p = rows[r].parent_item;
        if (p < 0) break;
        if (items[p].kind == NAT_PAREN && items[p].data == style) {
            cur_row = items[p].parent_row;
            cur_after = p;
            layout_dirty = true;
            return true;
        }
        r = items[p].parent_row;
    }
    /* No enclosing matching paren: ignore */
    return false;
}

bool CalcNaturalEditor::insertAbs() {
    int16_t it = allocItem(NAT_ABS, 0);
    if (it < 0) return false;
    int16_t inner = allocRow(it, 0);
    if (inner < 0) {
        items[it].kind = NAT_FREE;
        return false;
    }
    items[it].slots[0] = inner;
    linkItemAfter(cur_row, cur_after, it);
    cur_row = inner;
    cur_after = -1;
    layout_dirty = true;
    return true;
}

bool CalcNaturalEditor::insertFunction(const char *name) {
    if (!name) return false;
    /* Check pool headroom first */
    size_t n = strlen(name);
    int free_items = 0, free_rows = 0;
    for (int i = 0; i < NAT_MAX_ITEMS; ++i) if (items[i].kind == NAT_FREE) free_items++;
    for (int i = 0; i < NAT_MAX_ROWS; ++i) if (!rows[i].used) free_rows++;
    if (free_items < (int)n + 1 || free_rows < 1) return false;
    if (!insertText(name)) return false;
    return insertParen(0);
}

bool CalcNaturalEditor::insertDefInt(bool prefill_var) {
    int16_t it = allocItem(NAT_DEFINT, 0);
    if (it < 0) return false;
    for (int s = 0; s < 4; ++s) {
        int16_t r = allocRow(it, (uint8_t)s);
        if (r < 0) {
            freeSubtreeItem(it);
            return false;
        }
        items[it].slots[s] = r;
    }
    linkItemAfter(cur_row, cur_after, it);
    if (prefill_var) {
        cur_row = items[it].slots[3];
        cur_after = -1;
        (void)insertChar('x');
    }
    cur_row = items[it].slots[0]; /* cursor starts in lower bound */
    cur_after = -1;
    layout_dirty = true;
    return true;
}

bool CalcNaturalEditor::insertIndInt(bool prefill_var) {
    int16_t it = allocItem(NAT_INDINT, 0);
    if (it < 0) return false;
    for (int s = 0; s < 2; ++s) {
        int16_t r = allocRow(it, (uint8_t)s);
        if (r < 0) {
            freeSubtreeItem(it);
            return false;
        }
        items[it].slots[s] = r;
    }
    linkItemAfter(cur_row, cur_after, it);
    if (prefill_var) {
        cur_row = items[it].slots[1];
        cur_after = -1;
        (void)insertChar('x');
    }
    cur_row = items[it].slots[0]; /* cursor starts in integrand body */
    cur_after = -1;
    layout_dirty = true;
    return true;
}

bool CalcNaturalEditor::insertDiff(bool prefill_var) {
    int16_t it = allocItem(NAT_DIFF, 0);
    if (it < 0) return false;
    for (int s = 0; s < 2; ++s) {
        int16_t r = allocRow(it, (uint8_t)s);
        if (r < 0) {
            freeSubtreeItem(it);
            return false;
        }
        items[it].slots[s] = r;
    }
    linkItemAfter(cur_row, cur_after, it);
    if (prefill_var) {
        cur_row = items[it].slots[0];
        cur_after = -1;
        (void)insertChar('x');
        cur_row = items[it].slots[1]; /* cursor starts in body when var prefilled */
    } else {
        cur_row = items[it].slots[0];
    }
    cur_after = -1;
    layout_dirty = true;
    return true;
}

bool CalcNaturalEditor::insertSum(bool prefill_var) {
    int16_t it = allocItem(NAT_SUM, 0);
    if (it < 0) return false;
    for (int s = 0; s < 4; ++s) {
        int16_t r = allocRow(it, (uint8_t)s);
        if (r < 0) {
            freeSubtreeItem(it);
            return false;
        }
        items[it].slots[s] = r;
    }
    linkItemAfter(cur_row, cur_after, it);
    if (prefill_var) {
        cur_row = items[it].slots[0];
        cur_after = -1;
        (void)insertChar('k');
        cur_row = items[it].slots[1]; /* start at lower bound */
    } else {
        cur_row = items[it].slots[0];
    }
    cur_after = -1;
    layout_dirty = true;
    return true;
}

bool CalcNaturalEditor::insertProd(bool prefill_var) {
    int16_t it = allocItem(NAT_PROD, 0);
    if (it < 0) return false;
    for (int s = 0; s < 4; ++s) {
        int16_t r = allocRow(it, (uint8_t)s);
        if (r < 0) {
            freeSubtreeItem(it);
            return false;
        }
        items[it].slots[s] = r;
    }
    linkItemAfter(cur_row, cur_after, it);
    if (prefill_var) {
        cur_row = items[it].slots[0];
        cur_after = -1;
        (void)insertChar('k');
        cur_row = items[it].slots[1];
    } else {
        cur_row = items[it].slots[0];
    }
    cur_after = -1;
    layout_dirty = true;
    return true;
}

bool CalcNaturalEditor::insertLimit(bool prefill_var) {
    int16_t it = allocItem(NAT_LIMIT, 0);
    if (it < 0) return false;
    for (int s = 0; s < 3; ++s) {
        int16_t r = allocRow(it, (uint8_t)s);
        if (r < 0) {
            freeSubtreeItem(it);
            return false;
        }
        items[it].slots[s] = r;
    }
    linkItemAfter(cur_row, cur_after, it);
    if (prefill_var) {
        cur_row = items[it].slots[0];
        cur_after = -1;
        (void)insertChar('x');
        cur_row = items[it].slots[1]; /* cursor starts at limit point */
    } else {
        cur_row = items[it].slots[0];
    }
    cur_after = -1;
    layout_dirty = true;
    return true;
}

bool CalcNaturalEditor::insertLogB() {
    int16_t it = allocItem(NAT_LOGB, 0);
    if (it < 0) return false;
    for (int s = 0; s < 2; ++s) {
        int16_t r = allocRow(it, (uint8_t)s);
        if (r < 0) {
            freeSubtreeItem(it);
            return false;
        }
        items[it].slots[s] = r;
    }
    linkItemAfter(cur_row, cur_after, it);
    cur_row = items[it].slots[0]; /* cursor starts in base */
    cur_after = -1;
    layout_dirty = true;
    return true;
}

bool CalcNaturalEditor::insertMatrix(uint8_t r, uint8_t c) {
    int16_t mid = allocMatrix(r, c);
    if (mid < 0) return false;
    int16_t it = allocItem(NAT_MATRIX, (uint8_t)mid);
    if (it < 0) {
        mats[mid].used = 0;
        return false;
    }
    int n = r * c;
    for (int k = 0; k < n; ++k) {
        int16_t cell = allocRow(it, (uint8_t)k);
        if (cell < 0) {
            freeSubtreeItem(it);
            return false;
        }
        mats[mid].cells[k] = cell;
    }
    linkItemAfter(cur_row, cur_after, it);
    cur_row = mats[mid].cells[0];
    cur_after = -1;
    layout_dirty = true;
    return true;
}

bool CalcNaturalEditor::insertTemplate(NatTemplateId id, bool grab_left) {
    switch (id) {
    case NAT_TMPL_FRAC:   return insertFraction(grab_left);
    case NAT_TMPL_SUP:    return insertSuperscript(NULL);
    case NAT_TMPL_SQRT:   return insertSqrt();
    case NAT_TMPL_NROOT:  return insertNthRoot(grab_left);
    case NAT_TMPL_DEFINT: return insertDefInt(true);
    case NAT_TMPL_INDINT: return insertIndInt(true);
    case NAT_TMPL_DIFF:   return insertDiff(true);
    case NAT_TMPL_SUM:    return insertSum(true);
    case NAT_TMPL_PROD:   return insertProd(true);
    case NAT_TMPL_LIMIT:  return insertLimit(true);
    case NAT_TMPL_LOGB:   return insertLogB();
    case NAT_TMPL_MAT22:  return insertMatrix(2, 2);
    default:              return false;
    }
}

bool CalcNaturalEditor::insertMatrixRow() {
    int16_t r = cur_row;
    while (r >= 0) {
        int16_t p = rows[r].parent_item;
        if (p < 0) return false;
        if (items[p].kind == NAT_MATRIX) {
            NatMatrix &m = mats[items[p].data];
            if (m.rows >= NAT_MAT_MAX_DIM) return false;
            int old_n = m.rows * m.cols;
            int16_t added[NAT_MAT_MAX_DIM];
            for (int c = 0; c < m.cols; ++c) {
                added[c] = allocRow(p, (uint8_t)(old_n + c));
                if (added[c] < 0) {
                    for (int k = 0; k < c; ++k) freeRow(added[k]);
                    return false;
                }
            }
            for (int c = 0; c < m.cols; ++c) m.cells[old_n + c] = added[c];
            m.rows++;
            cur_row = added[0];
            cur_after = -1;
            layout_dirty = true;
            return true;
        }
        r = items[p].parent_row;
    }
    return false;
}

bool CalcNaturalEditor::insertMatrixCol() {
    int16_t r = cur_row;
    while (r >= 0) {
        int16_t p = rows[r].parent_item;
        if (p < 0) return false;
        if (items[p].kind == NAT_MATRIX) {
            NatMatrix &m = mats[items[p].data];
            if (m.cols >= NAT_MAT_MAX_DIM) return false;
            int16_t added[NAT_MAT_MAX_DIM];
            for (int rr = 0; rr < m.rows; ++rr) {
                added[rr] = allocRow(p, 0);
                if (added[rr] < 0) {
                    for (int k = 0; k < rr; ++k) freeRow(added[k]);
                    return false;
                }
            }
            uint8_t new_cols = (uint8_t)(m.cols + 1);
            int16_t next_cells[NAT_MAT_MAX_DIM * NAT_MAT_MAX_DIM];
            for (int rr = 0; rr < m.rows; ++rr) {
                for (int cc = 0; cc < m.cols; ++cc) {
                    next_cells[rr * new_cols + cc] = m.cells[rr * m.cols + cc];
                }
                next_cells[rr * new_cols + m.cols] = added[rr];
            }
            for (int k = 0; k < m.rows * new_cols; ++k) {
                m.cells[k] = next_cells[k];
                rows[m.cells[k]].parent_slot = (uint8_t)k;
            }
            m.cols = new_cols;
            cur_row = added[0];
            cur_after = -1;
            layout_dirty = true;
            return true;
        }
        r = items[p].parent_row;
    }
    return false;
}

// Backspace & 2D Cursor Navigation

bool CalcNaturalEditor::backspace() {
    if (cur_row < 0) return false;

    if (cur_after >= 0) {
        int16_t target = cur_after;
        uint8_t k = items[target].kind;
        if (k == NAT_CHAR || k == NAT_SYM) {
            cur_after = items[target].prev;
            unlinkItem(target);
            freeSubtreeItem(target);
            return true;
        }
        /* Structured 2D item immediately before cursor: delete if empty, else enter last slot */
        if (itemAllSlotsEmpty(target)) {
            cur_after = items[target].prev;
            unlinkItem(target);
            freeSubtreeItem(target);
            return true;
        }
        int sc = slotCount(target);
        if (sc > 0) {
            int16_t last_slot = slotRow(target, sc - 1);
            if (last_slot >= 0) {
                cur_row = last_slot;
                cur_after = rows[last_slot].tail;
                layout_dirty = true;
                return true;
            }
        }
        return false;
    }

    /* Cursor is at start of a sub-row */
    if (cur_row == root_row) return false;
    int16_t p = rows[cur_row].parent_item;
    uint8_t slot = rows[cur_row].parent_slot;
    if (p < 0) return false;
    uint8_t pk = items[p].kind;

    if (pk == NAT_FRAC) {
        int16_t prow = items[p].parent_row;
        int16_t prev_id = items[p].prev;
        int16_t num = items[p].slots[0];
        int16_t den = items[p].slots[1];
        if (slot == 1) {
            /* Unwrap num + den into parent row, cursor between them */
            int16_t num_tail = rows[num].tail;
            spliceRowAfter(num, prow, prev_id);
            int16_t mid = (num_tail >= 0) ? num_tail : prev_id;
            spliceRowAfter(den, prow, mid);
            unlinkItem(p);
            freeSubtreeItem(p);
            cur_row = prow;
            cur_after = mid;
            layout_dirty = true;
            return true;
        }
        if (rows[den].head < 0) {
            unwrapSlotIntoParent(p, 0);
            return true;
        }
        cur_row = prow;
        cur_after = prev_id;
        layout_dirty = true;
        return true;
    }

    if (pk == NAT_SUP || pk == NAT_SQRT || pk == NAT_PAREN || pk == NAT_ABS) {
        unwrapSlotIntoParent(p, 0);
        return true;
    }

    if (pk == NAT_NROOT) {
        if (slot == 0) {
            if (rows[items[p].slots[0]].head < 0) {
                unwrapSlotIntoParent(p, 1);
                return true;
            }
            cur_row = items[p].parent_row;
            cur_after = items[p].prev;
            layout_dirty = true;
            return true;
        }
        if (rows[items[p].slots[0]].head < 0) {
            unwrapSlotIntoParent(p, 1);
            return true;
        }
        cur_row = items[p].slots[0];
        cur_after = rows[cur_row].tail;
        layout_dirty = true;
        return true;
    }

    if (pk == NAT_MATRIX) {
        NatMatrix &m = mats[items[p].data];
        if (!itemAllSlotsEmpty(p)) {
            const int r = static_cast<int>(slot) / m.cols;
            const int c = static_cast<int>(slot) % m.cols;
            /* Backspace at start of an all-empty trailing row trims that row */
            if (m.rows > 1 && r == m.rows - 1 && c == 0) {
                bool row_empty = true;
                for (int cc = 0; cc < m.cols; ++cc) {
                    const int16_t cell = m.cells[r * m.cols + cc];
                    if (cell >= 0 && rows[cell].head >= 0) { row_empty = false; break; }
                }
                if (row_empty) {
                    for (int cc = 0; cc < m.cols; ++cc) {
                        freeRow(m.cells[r * m.cols + cc]);
                        m.cells[r * m.cols + cc] = -1;
                    }
                    m.rows--;
                    int16_t dst = m.cells[(m.rows - 1) * m.cols + (m.cols - 1)];
                    cur_row = dst;
                    cur_after = rows[dst].tail;
                    layout_dirty = true;
                    return true;
                }
            }
            /* Backspace at start of an all-empty trailing column trims that column */
            if (m.cols > 1 && c == m.cols - 1) {
                bool col_empty = true;
                for (int rr = 0; rr < m.rows; ++rr) {
                    const int16_t cell = m.cells[rr * m.cols + c];
                    if (cell >= 0 && rows[cell].head >= 0) { col_empty = false; break; }
                }
                if (col_empty) {
                    for (int rr = 0; rr < m.rows; ++rr) {
                        freeRow(m.cells[rr * m.cols + c]);
                    }
                    const uint8_t new_cols = static_cast<uint8_t>(m.cols - 1);
                    int16_t next_cells[NAT_MAT_MAX_DIM * NAT_MAT_MAX_DIM];
                    for (int k = 0; k < NAT_MAT_MAX_DIM * NAT_MAT_MAX_DIM; ++k) next_cells[k] = -1;
                    for (int rr = 0; rr < m.rows; ++rr) {
                        for (int cc = 0; cc < new_cols; ++cc) {
                            next_cells[rr * new_cols + cc] = m.cells[rr * m.cols + cc];
                        }
                    }
                    for (int k = 0; k < NAT_MAT_MAX_DIM * NAT_MAT_MAX_DIM; ++k) m.cells[k] = next_cells[k];
                    m.cols = new_cols;
                    for (int k = 0; k < m.rows * m.cols; ++k) {
                        if (m.cells[k] >= 0) rows[m.cells[k]].parent_slot = static_cast<uint8_t>(k);
                    }
                    int16_t dst = m.cells[r * m.cols + (m.cols - 1)];
                    cur_row = dst;
                    cur_after = rows[dst].tail;
                    layout_dirty = true;
                    return true;
                }
            }
        }
    }

    /* Calculus / log / matrix templates: delete entire template if trivially empty */
    bool trivially_empty = itemAllSlotsEmpty(p);
    if (!trivially_empty) {
        if (pk == NAT_DEFINT &&
            rows[items[p].slots[0]].head < 0 &&
            rows[items[p].slots[1]].head < 0 &&
            rows[items[p].slots[2]].head < 0 &&
            (rows[items[p].slots[3]].head < 0 || rowIsSingleChar(this, items[p].slots[3], 'x'))) {
            trivially_empty = true;
        } else if (pk == NAT_INDINT &&
                   rows[items[p].slots[0]].head < 0 &&
                   (rows[items[p].slots[1]].head < 0 || rowIsSingleChar(this, items[p].slots[1], 'x'))) {
            trivially_empty = true;
        } else if (pk == NAT_DIFF &&
                   rows[items[p].slots[1]].head < 0 &&
                   (rows[items[p].slots[0]].head < 0 || rowIsSingleChar(this, items[p].slots[0], 'x'))) {
            trivially_empty = true;
        } else if ((pk == NAT_SUM || pk == NAT_PROD) &&
                   rows[items[p].slots[1]].head < 0 &&
                   rows[items[p].slots[2]].head < 0 &&
                   rows[items[p].slots[3]].head < 0 &&
                   (rows[items[p].slots[0]].head < 0 || rowIsSingleChar(this, items[p].slots[0], 'k'))) {
            trivially_empty = true;
        } else if (pk == NAT_LIMIT &&
                   rows[items[p].slots[1]].head < 0 &&
                   rows[items[p].slots[2]].head < 0 &&
                   (rows[items[p].slots[0]].head < 0 || rowIsSingleChar(this, items[p].slots[0], 'x'))) {
            trivially_empty = true;
        }
    }
    if (trivially_empty) {
        int16_t prow = items[p].parent_row;
        int16_t prev_id = items[p].prev;
        unlinkItem(p);
        freeSubtreeItem(p);
        cur_row = prow;
        cur_after = prev_id;
        layout_dirty = true;
        return true;
    }

    if (slot > 0) {
        int16_t prev_slot = slotRow(p, slot - 1);
        if (prev_slot >= 0) {
            cur_row = prev_slot;
            cur_after = rows[prev_slot].tail;
            layout_dirty = true;
            return true;
        }
    }
    cur_row = items[p].parent_row;
    cur_after = items[p].prev;
    layout_dirty = true;
    return true;
}

bool CalcNaturalEditor::moveRight() {
    if (cur_row < 0) return false;
    int16_t nxt = (cur_after < 0) ? rows[cur_row].head : items[cur_after].next;
    if (nxt >= 0) {
        int sc = slotCount(nxt);
        if (sc > 0) {
            cur_row = slotRow(nxt, 0);
            cur_after = -1;
            layout_dirty = true;
            return true;
        }
        cur_after = nxt;
        layout_dirty = true;
        return true;
    }
    if (cur_row == root_row) return false;
    int16_t p = rows[cur_row].parent_item;
    int slot = rows[cur_row].parent_slot;
    int sc = slotCount(p);
    if (slot + 1 < sc) {
        cur_row = slotRow(p, slot + 1);
        cur_after = -1;
        layout_dirty = true;
        return true;
    }
    cur_row = items[p].parent_row;
    cur_after = p;
    layout_dirty = true;
    return true;
}

bool CalcNaturalEditor::moveLeft() {
    if (cur_row < 0) return false;
    if (cur_after >= 0) {
        int16_t target = cur_after;
        int sc = slotCount(target);
        if (sc > 0) {
            int16_t last_slot = slotRow(target, sc - 1);
            cur_row = last_slot;
            cur_after = rows[last_slot].tail;
            layout_dirty = true;
            return true;
        }
        cur_after = items[target].prev;
        layout_dirty = true;
        return true;
    }
    if (cur_row == root_row) return false;
    int16_t p = rows[cur_row].parent_item;
    int slot = rows[cur_row].parent_slot;
    if (slot > 0) {
        int16_t prev_slot = slotRow(p, slot - 1);
        cur_row = prev_slot;
        cur_after = rows[prev_slot].tail;
        layout_dirty = true;
        return true;
    }
    cur_row = items[p].parent_row;
    cur_after = items[p].prev;
    layout_dirty = true;
    return true;
}

void CalcNaturalEditor::placeCursorNearestX(int16_t row_id, int target_x) {
    cur_row = row_id;
    int16_t it = rows[row_id].head;
    if (it < 0) {
        cur_after = -1;
        layout_dirty = true;
        return;
    }
    int best_dist = target_x - rows[row_id].x;
    if (best_dist < 0) best_dist = -best_dist;
    int16_t best_after = -1;
    while (it >= 0) {
        int right_x = items[it].x + items[it].w;
        int d = target_x - right_x;
        if (d < 0) d = -d;
        if (d <= best_dist) {
            best_dist = d;
            best_after = it;
        }
        it = items[it].next;
    }
    cur_after = best_after;
    layout_dirty = true;
}

bool CalcNaturalEditor::moveUp() {
    ensureLayout();
    int target_x = cur_px_x;
    int16_t r = cur_row;
    while (r >= 0) {
        int16_t p = rows[r].parent_item;
        if (p < 0) return false;
        int slot = rows[r].parent_slot;
        uint8_t pk = items[p].kind;
        int16_t dst = -1;
        if (pk == NAT_FRAC && slot == 1) dst = items[p].slots[0];
        else if (pk == NAT_DEFINT && slot == 0) dst = items[p].slots[1];
        else if ((pk == NAT_SUM || pk == NAT_PROD) && (slot == 0 || slot == 1)) dst = items[p].slots[2];
        else if (pk == NAT_NROOT && slot == 1) dst = items[p].slots[0];
        else if (pk == NAT_LOGB && slot == 0) dst = items[p].slots[1];
        else if (pk == NAT_LIMIT && (slot == 0 || slot == 1)) dst = items[p].slots[2];
        else if (pk == NAT_MATRIX) {
            const NatMatrix &m = mats[items[p].data];
            int rr = slot / m.cols;
            int cc = slot % m.cols;
            if (rr > 0) dst = m.cells[(rr - 1) * m.cols + cc];
        }
        if (dst >= 0) {
            placeCursorNearestX(dst, target_x);
            return true;
        }
        r = items[p].parent_row;
    }
    return false;
}

bool CalcNaturalEditor::moveDown() {
    ensureLayout();
    int target_x = cur_px_x;
    int16_t r = cur_row;
    while (r >= 0) {
        int16_t p = rows[r].parent_item;
        if (p < 0) return false;
        int slot = rows[r].parent_slot;
        uint8_t pk = items[p].kind;
        int16_t dst = -1;
        if (pk == NAT_FRAC && slot == 0) dst = items[p].slots[1];
        else if (pk == NAT_DEFINT && slot == 1) dst = items[p].slots[0];
        else if ((pk == NAT_SUM || pk == NAT_PROD) && slot == 2) dst = items[p].slots[1];
        else if (pk == NAT_NROOT && slot == 0) dst = items[p].slots[1];
        else if (pk == NAT_LOGB && slot == 1) dst = items[p].slots[0];
        else if (pk == NAT_LIMIT && slot == 2) dst = items[p].slots[1];
        else if (pk == NAT_SUP && slot == 0) {
            /* Drop back onto the baseline right after the superscript */
            cur_row = items[p].parent_row;
            cur_after = p;
            layout_dirty = true;
            return true;
        } else if (pk == NAT_MATRIX) {
            const NatMatrix &m = mats[items[p].data];
            int rr = slot / m.cols;
            int cc = slot % m.cols;
            if (rr + 1 < m.rows) dst = m.cells[(rr + 1) * m.cols + cc];
        }
        if (dst >= 0) {
            placeCursorNearestX(dst, target_x);
            return true;
        }
        r = items[p].parent_row;
    }
    return false;
}

void CalcNaturalEditor::moveHome() {
    cur_row = root_row;
    cur_after = -1;
    layout_dirty = true;
}

void CalcNaturalEditor::moveEnd() {
    cur_row = root_row;
    cur_after = (root_row >= 0) ? rows[root_row].tail : -1;
    layout_dirty = true;
}

bool CalcNaturalEditor::findEmptySlotInRow(int16_t row_id) {
    if (row_id < 0) return false;
    if (row_id != root_row && rows[row_id].head < 0) {
        cur_row = row_id;
        cur_after = -1;
        layout_dirty = true;
        return true;
    }
    for (int16_t it = rows[row_id].head; it >= 0; it = items[it].next) {
        if (items[it].kind == NAT_DEFINT) {
            bool lo_empty = rows[items[it].slots[0]].head < 0;
            bool hi_empty = rows[items[it].slots[1]].head < 0;
            /* Leaving BOTH bounds empty is valid (indefinite integral);
             * filling only one bound requires filling the other. */
            if (!(lo_empty && hi_empty)) {
                if (findEmptySlotInRow(items[it].slots[0])) return true;
                if (findEmptySlotInRow(items[it].slots[1])) return true;
            }
            if (findEmptySlotInRow(items[it].slots[2])) return true;
            if (findEmptySlotInRow(items[it].slots[3])) return true;
            continue;
        }
        int sc = slotCount(it);
        for (int s = 0; s < sc; ++s) {
            if (findEmptySlotInRow(slotRow(it, s))) return true;
        }
    }
    return false;
}

bool CalcNaturalEditor::jumpToFirstEmptySlot() {
    return findEmptySlotInRow(root_row);
}

// Giac Expression Serialization (precedence-safe & token-boundary-safe)

bool CalcNaturalEditor::rowIsSimpleAtom(int16_t row_id) const {
    if (row_id < 0) return false;
    int16_t h = rows[row_id].head;
    if (h < 0) return true;
    /* Single structured self-delimiting atom */
    if (items[h].next < 0) {
        uint8_t k = items[h].kind;
        if (k == NAT_SYM && !isSymOperator((NatSym)items[h].data)) return true;
        if (k == NAT_PAREN || k == NAT_ABS || k == NAT_SQRT ||
            k == NAT_NROOT || k == NAT_LOGB || k == NAT_MATRIX) return true;
        if (k == NAT_CHAR && isalnum((unsigned char)items[h].data)) return true;
        return false;
    }
    /* Pure unsigned number (e.g. 123, 3.14), pure identifier (e.g. ans, x1),
     * or single function call identifier + (args) (e.g. sin(x)) */
    bool all_num = true, all_id = true;
    bool first = true;
    for (int16_t it = h; it >= 0; it = items[it].next) {
        if (items[it].kind == NAT_PAREN && items[it].data == 0 &&
            items[it].next < 0 && !first && all_id) {
            return true;
        }
        if (items[it].kind != NAT_CHAR) return false;
        char c = (char)items[it].data;
        if (!isdigit((unsigned char)c) && c != '.') all_num = false;
        if (first) {
            if (!isalpha((unsigned char)c) && c != '_') all_id = false;
            first = false;
        } else {
            if (!isIdentChar(c)) all_id = false;
        }
    }
    return all_num || all_id;
}

bool CalcNaturalEditor::serializeRowWrapped(int16_t row_id, char *out, size_t cap, size_t *pos,
                                            bool force_parens, int depth) const {
    bool wrap = force_parens || !rowIsSimpleAtom(row_id);
    if (wrap && !appendChar(out, cap, pos, '(')) return false;
    if (!serializeRow(row_id, out, cap, pos, depth + 1)) return false;
    if (wrap && !appendChar(out, cap, pos, ')')) return false;
    return true;
}

bool CalcNaturalEditor::serializeRow(int16_t row_id, char *out, size_t cap, size_t *pos, int depth) const {
    if (row_id < 0 || depth > NAT_MAX_DEPTH + 4) return false;
    uint8_t prev_kind = NAT_FREE;
    uint8_t prev_data = 0;

    for (int16_t it_id = rows[row_id].head; it_id >= 0; it_id = items[it_id].next) {
        const NatItem &it = items[it_id];
        uint8_t k = it.kind;

        /* Insert explicit '*' between adjacent atoms that would fuse or misparse */
        bool prev_is_atom = false;
        bool prev_is_ident_char = false;
        if (prev_kind == NAT_CHAR) {
            char pc = (char)prev_data;
            prev_is_ident_char = isalpha((unsigned char)pc) || pc == '_';
            prev_is_atom = isalnum((unsigned char)pc) || pc == '_' || pc == '!';
        } else if (prev_kind == NAT_SYM) {
            prev_is_atom = !isSymOperator((NatSym)prev_data) && !isDmsSym(prev_data);
        } else if (prev_kind != NAT_FREE) {
            prev_is_atom = true;
        }

        bool cur_starts_atom = false;
        bool cur_is_paren0 = (k == NAT_PAREN && it.data == 0);
        if (k == NAT_CHAR) {
            char cc = (char)it.data;
            cur_starts_atom = isalnum((unsigned char)cc) || cc == '_' || cc == '.';
        } else if (k == NAT_SYM) {
            cur_starts_atom = !isSymOperator((NatSym)it.data) && !isDmsSym(it.data);
        } else if (k != NAT_SUP && k != NAT_FREE) {
            cur_starts_atom = true;
        }

        bool need_mul = false;
        if (prev_is_atom && cur_starts_atom) {
            if (prev_kind == NAT_CHAR && k == NAT_CHAR) {
                /* Keep contiguous numbers/identifiers intact (e.g. 12, sin, 2x) */
                need_mul = false;
            } else if (prev_is_ident_char && cur_is_paren0) {
                /* Function call: sin(x), f(x) */
                need_mul = false;
            } else if (prev_kind == NAT_CHAR && prev_data == '!' && cur_starts_atom) {
                need_mul = true;
            } else if (prev_kind == NAT_CHAR && k == NAT_PAREN && it.data == 1 && prev_is_ident_char) {
                /* Indexing: A[1] */
                need_mul = false;
            } else {
                need_mul = true;
            }
        }
        if (need_mul && !appendChar(out, cap, pos, '*')) return false;

        switch (k) {
        case NAT_CHAR:
            if (!appendChar(out, cap, pos, (char)it.data)) return false;
            break;
        case NAT_SYM:
            if (it.data < NAT_SYM_COUNT) {
                if (!appendStr(out, cap, pos, kNatSyms[it.data].giac)) return false;
            }
            break;
        case NAT_FRAC: {
            bool need_outer = (it.next >= 0 && items[it.next].kind == NAT_SUP) ||
                              (prev_kind == NAT_CHAR && prev_data == '/');
            if (need_outer && !appendChar(out, cap, pos, '(')) return false;
            if (!serializeRowWrapped(it.slots[0], out, cap, pos, false, depth)) return false;
            if (!appendChar(out, cap, pos, '/')) return false;
            if (!serializeRowWrapped(it.slots[1], out, cap, pos, false, depth)) return false;
            if (need_outer && !appendChar(out, cap, pos, ')')) return false;
            break;
        }
        case NAT_SUP:
            if (!appendChar(out, cap, pos, '^')) return false;
            if (!serializeRowWrapped(it.slots[0], out, cap, pos, false, depth)) return false;
            break;
        case NAT_SQRT:
            if (!appendStr(out, cap, pos, "sqrt(")) return false;
            if (!serializeRow(it.slots[0], out, cap, pos, depth + 1)) return false;
            if (!appendChar(out, cap, pos, ')')) return false;
            break;
        case NAT_NROOT:
            if (!appendStr(out, cap, pos, "surd(")) return false;
            if (!serializeRow(it.slots[1], out, cap, pos, depth + 1)) return false;
            if (!appendChar(out, cap, pos, ',')) return false;
            if (!serializeRow(it.slots[0], out, cap, pos, depth + 1)) return false;
            if (!appendChar(out, cap, pos, ')')) return false;
            break;
        case NAT_PAREN: {
            char lch = (it.data == 1) ? '[' : (it.data == 2) ? '{' : '(';
            char rch = (it.data == 1) ? ']' : (it.data == 2) ? '}' : ')';
            if (!appendChar(out, cap, pos, lch)) return false;
            if (!serializeRow(it.slots[0], out, cap, pos, depth + 1)) return false;
            if (!appendChar(out, cap, pos, rch)) return false;
            break;
        }
        case NAT_ABS:
            if (!appendStr(out, cap, pos, "abs(")) return false;
            if (!serializeRow(it.slots[0], out, cap, pos, depth + 1)) return false;
            if (!appendChar(out, cap, pos, ')')) return false;
            break;
        case NAT_DEFINT: {
            bool both_bounds_empty = (rows[it.slots[0]].head < 0 && rows[it.slots[1]].head < 0);
            if (!appendStr(out, cap, pos, "int(")) return false;
            if (!serializeRow(it.slots[2], out, cap, pos, depth + 1)) return false;
            if (!appendChar(out, cap, pos, ',')) return false;
            if (rows[it.slots[3]].head < 0) {
                if (!appendChar(out, cap, pos, 'x')) return false;
            } else if (!serializeRow(it.slots[3], out, cap, pos, depth + 1)) return false;
            if (!both_bounds_empty) {
                if (!appendChar(out, cap, pos, ',')) return false;
                if (!serializeRow(it.slots[0], out, cap, pos, depth + 1)) return false;
                if (!appendChar(out, cap, pos, ',')) return false;
                if (!serializeRow(it.slots[1], out, cap, pos, depth + 1)) return false;
            }
            if (!appendChar(out, cap, pos, ')')) return false;
            break;
        }
        case NAT_INDINT:
            if (!appendStr(out, cap, pos, "int(")) return false;
            if (!serializeRow(it.slots[0], out, cap, pos, depth + 1)) return false;
            if (!appendChar(out, cap, pos, ',')) return false;
            if (rows[it.slots[1]].head < 0) {
                if (!appendChar(out, cap, pos, 'x')) return false;
            } else if (!serializeRow(it.slots[1], out, cap, pos, depth + 1)) return false;
            if (!appendChar(out, cap, pos, ')')) return false;
            break;
        case NAT_DIFF:
            if (!appendStr(out, cap, pos, "diff(")) return false;
            if (!serializeRow(it.slots[1], out, cap, pos, depth + 1)) return false;
            if (!appendChar(out, cap, pos, ',')) return false;
            if (rows[it.slots[0]].head < 0) {
                if (!appendChar(out, cap, pos, 'x')) return false;
            } else if (!serializeRow(it.slots[0], out, cap, pos, depth + 1)) return false;
            if (!appendChar(out, cap, pos, ')')) return false;
            break;
        case NAT_SUM:
        case NAT_PROD:
            if (!appendStr(out, cap, pos, (k == NAT_SUM) ? "sum(" : "product(")) return false;
            if (!serializeRow(it.slots[3], out, cap, pos, depth + 1)) return false;
            if (!appendChar(out, cap, pos, ',')) return false;
            if (rows[it.slots[0]].head < 0) {
                if (!appendChar(out, cap, pos, 'k')) return false;
            } else if (!serializeRow(it.slots[0], out, cap, pos, depth + 1)) return false;
            if (!appendChar(out, cap, pos, ',')) return false;
            if (!serializeRow(it.slots[1], out, cap, pos, depth + 1)) return false;
            if (!appendChar(out, cap, pos, ',')) return false;
            if (!serializeRow(it.slots[2], out, cap, pos, depth + 1)) return false;
            if (!appendChar(out, cap, pos, ')')) return false;
            break;
        case NAT_LIMIT:
            if (!appendStr(out, cap, pos, "limit(")) return false;
            if (!serializeRow(it.slots[2], out, cap, pos, depth + 1)) return false;
            if (!appendChar(out, cap, pos, ',')) return false;
            if (rows[it.slots[0]].head < 0) {
                if (!appendChar(out, cap, pos, 'x')) return false;
            } else if (!serializeRow(it.slots[0], out, cap, pos, depth + 1)) return false;
            if (!appendChar(out, cap, pos, ',')) return false;
            if (!serializeRow(it.slots[1], out, cap, pos, depth + 1)) return false;
            if (!appendChar(out, cap, pos, ')')) return false;
            break;
        case NAT_LOGB:
            if (!appendStr(out, cap, pos, "logb(")) return false;
            if (!serializeRow(it.slots[1], out, cap, pos, depth + 1)) return false;
            if (!appendChar(out, cap, pos, ',')) return false;
            if (!serializeRow(it.slots[0], out, cap, pos, depth + 1)) return false;
            if (!appendChar(out, cap, pos, ')')) return false;
            break;
        case NAT_MATRIX: {
            if (it.data >= NAT_MAX_MATRICES || !mats[it.data].used) break;
            const NatMatrix &m = mats[it.data];
            if (!appendChar(out, cap, pos, '[')) return false;
            for (int rr = 0; rr < m.rows; ++rr) {
                if (rr > 0 && !appendChar(out, cap, pos, ',')) return false;
                if (!appendChar(out, cap, pos, '[')) return false;
                for (int cc = 0; cc < m.cols; ++cc) {
                    if (cc > 0 && !appendChar(out, cap, pos, ',')) return false;
                    if (!serializeRow(m.cells[rr * m.cols + cc], out, cap, pos, depth + 1)) return false;
                }
                if (!appendChar(out, cap, pos, ']')) return false;
            }
            if (!appendChar(out, cap, pos, ']')) return false;
            break;
        }
        default:
            break;
        }
        prev_kind = k;
        prev_data = it.data;
    }
    return true;
}

bool CalcNaturalEditor::toGiacString(char *out, size_t cap) const {
    if (!out || cap < 2) return false;
    out[0] = '\0';
    size_t pos = 0;
    return serializeRow(root_row, out, cap, &pos, 0);
}

// 2D Measurement, Placement, and 4bpp Rendering

namespace {

static void drawDashedBox(flint::gfx::Canvas *disp, int x, int y, int w, int h, bool active) {
    if (w < 4 || h < 4) return;
    if (active) {
        disp->drawRect(x + 1, y + 1, w - 2, h - 2, flint::gfx::Color::None, flint::gfx::Color::AltRow);
    }
    flint::gfx::Color col = active ? flint::gfx::Color::Muted : flint::gfx::Color::Border;
    int x1 = x + w - 1;
    int y1 = y + h - 1;
    for (int px = x; px <= x1; px += 2) {
        disp->drawPoint(px, y, col);
        disp->drawPoint(px, y1, col);
    }
    for (int py = y; py <= y1; py += 2) {
        disp->drawPoint(x, py, col);
        disp->drawPoint(x1, py, col);
    }
}

static void drawNatSymGlyph(flint::gfx::Canvas *disp, int x, int baseline, uint8_t sym, bool small, flint::gfx::Color col) {
    if (sym >= NAT_SYM_COUNT) return;
    if (sym == NAT_SYM_ASSIGN) {
        uint8_t fsz = small ? 8 : 12;
        int ty = baseline - (small ? 6 : 9);
        disp->drawCharAscii(x, ty, ':', fsz, col, flint::gfx::Color::None);
        disp->drawCharAscii(x + 4, ty, '=', fsz, col, flint::gfx::Color::None);
        return;
    }
    const uint8_t *g = kNatSyms[sym].glyph;
    if (small) g = (sym == NAT_SYM_BETA) ? kSmallBeta : (g + (g[1] ? 1 : 2));
    disp->drawMathGlyph(x, baseline - (small ? 6 : 8), g, kNatSyms[sym].width, small ? 8 : 10, col);
}

static void drawNatParen(flint::gfx::Canvas *disp, int x, int y, int h, uint8_t style, bool right, flint::gfx::Color col) {
    if (h < 5) h = 5;
    if (style == 1) { /* [ ] */
        if (!right) {
            disp->drawVLine(x + 1, y, y + h - 1, col);
            disp->drawHLine(x + 1, x + 3, y, col);
            disp->drawHLine(x + 1, x + 3, y + h - 1, col);
        } else {
            disp->drawVLine(x + 2, y, y + h - 1, col);
            disp->drawHLine(x, x + 2, y, col);
            disp->drawHLine(x, x + 2, y + h - 1, col);
        }
        return;
    }
    if (style == 2) { /* { } */
        int mid = y + h / 2;
        if (!right) {
            disp->drawPoint((x + 3), y, col);
            disp->drawVLine(x + 2, y + 1, mid - 1, col);
            disp->drawPoint((x + 1), mid, col);
            disp->drawVLine(x + 2, mid + 1, y + h - 2, col);
            disp->drawPoint((x + 3), (y + h - 1), col);
        } else {
            disp->drawPoint((x + 1), y, col);
            disp->drawVLine(x + 2, y + 1, mid - 1, col);
            disp->drawPoint((x + 3), mid, col);
            disp->drawVLine(x + 2, mid + 1, y + h - 2, col);
            disp->drawPoint((x + 1), (y + h - 1), col);
        }
        return;
    }
    /* Curved ( ) */
    if (h <= 10) {
        if (!right) {
            disp->drawPoint((x + 2), y, col);
            disp->drawVLine(x + 1, y + 1, y + h - 2, col);
            disp->drawPoint((x + 2), (y + h - 1), col);
        } else {
            disp->drawPoint((x + 1), y, col);
            disp->drawVLine(x + 2, y + 1, y + h - 2, col);
            disp->drawPoint((x + 1), (y + h - 1), col);
        }
    } else if (!right) {
        disp->drawVLine(x + 1, y + 2, y + h - 3, col);
        disp->drawPoint((x + 2), (y + 1), col);
        disp->drawPoint((x + 3), y, col);
        disp->drawPoint((x + 2), (y + h - 2), col);
        disp->drawPoint((x + 3), (y + h - 1), col);
    } else {
        disp->drawVLine(x + 2, y + 2, y + h - 3, col);
        disp->drawPoint((x + 1), (y + 1), col);
        disp->drawPoint(x, y, col);
        disp->drawPoint((x + 1), (y + h - 2), col);
        disp->drawPoint(x, (y + h - 1), col);
    }
}

static void drawNatIntegral(flint::gfx::Canvas *disp, int x, int y0, int y1, flint::gfx::Color col) {
    if (y1 - y0 < 12) y1 = y0 + 12;
    int sx = x + 3;
    disp->drawPoint((sx + 3), (y0 + 1), col);
    disp->drawPoint((sx + 2), y0, col);
    disp->drawPoint((sx + 1), y0, col);
    disp->drawPoint((sx + 1), (y0 + 1), col);
    disp->drawVLine(sx + 1, y0 + 1, y0 + 3, col);
    disp->drawVLine(sx, y0 + 3, y1 - 3, col);
    disp->drawVLine(sx - 1, y1 - 3, y1 - 1, col);
    disp->drawPoint((sx - 1), y1, col);
    disp->drawPoint((sx - 2), y1, col);
    disp->drawPoint((sx - 3), (y1 - 1), col);
}

static void drawNatBigOp(flint::gfx::Canvas *disp, int x, int y0, int w, int h, bool is_prod, flint::gfx::Color col) {
    int y1 = y0 + h - 1;
    int x1 = x + w - 1;
    if (is_prod) {
        disp->drawHLine(x, x1, y0, col);
        disp->drawVLine(x + 2, y0, y1, col);
        disp->drawVLine(x1 - 2, y0, y1, col);
        disp->drawHLine(x + 1, x + 3, y1, col);
        disp->drawHLine(x1 - 3, x1 - 1, y1, col);
    } else {
        int mid = y0 + h / 2;
        disp->drawHLine(x, x1, y0, col);
        disp->drawPoint(x1, (y0 + 1), col);
        disp->drawLine(x, y0, (x + w / 2), mid, col);
        disp->drawLine((x + w / 2), mid, x, y1, col);
        disp->drawHLine(x, x1, y1, col);
        disp->drawPoint(x1, (y1 - 1), col);
    }
}

static void drawNatLit(flint::gfx::Canvas *disp, int x, int y, const char *s, uint8_t fsz, flint::gfx::Color col) {
    for (int i = 0; s[i] != '\0'; ++i) {
        disp->drawCharAscii(x + i * 6, y, s[i], fsz, col, flint::gfx::Color::None);
    }
}

static void drawNatRadical(flint::gfx::Canvas *disp, int x, int top_y, int rad_h, int rad_w, flint::gfx::Color col) {
    int bot_y = top_y + rad_h + 1;
    int mid_y = bot_y - (rad_h / 2) - 1;
    if (mid_y < top_y + 2) mid_y = top_y + 2;
    disp->drawHLine(x, x + 1, mid_y, col);
    disp->drawLine((x + 1), mid_y, (x + 3), bot_y, col);
    disp->drawLine((x + 3), bot_y, (x + 6), top_y, col);
    disp->drawHLine(x + 6, x + 6 + rad_w + 1, top_y, col);
}

static bool slotUsesSmallFont(uint8_t parent_kind, int slot, bool parent_small) {
    if (parent_small) return true;
    switch (parent_kind) {
    case NAT_FRAC:
    case NAT_SUP:
    case NAT_MATRIX:
        return true;
    case NAT_NROOT:
        return slot == 0;
    case NAT_DEFINT:
        return slot == 0 || slot == 1;
    case NAT_DIFF:
        return true; /* d / d[var] uses small stacked fraction, body uses normal? handled per slot */
    case NAT_SUM:
    case NAT_PROD:
        return slot != 3;
    case NAT_LIMIT:
        return slot != 2;
    case NAT_LOGB:
        return slot == 0;
    default:
        return false;
    }
}

} // namespace

void CalcNaturalEditor::measureRow(int16_t row_id, bool small, int depth) {
    if (row_id < 0 || depth > NAT_MAX_DEPTH) return;
    NatRow &r = rows[row_id];
    int ch_h = small ? 8 : 12;
    int ch_base = small ? 6 : 9;

    if (r.head < 0) {
        if (row_id == root_row) {
            r.w = 2;
            r.h = (int16_t)ch_h;
            r.base = (int16_t)ch_base;
        } else {
            r.w = small ? 6 : 7;
            r.h = (int16_t)ch_h;
            r.base = (int16_t)ch_base;
        }
        return;
    }

    int total_w = 0;
    int above = ch_base;
    int below = ch_h - ch_base;
    for (int16_t it = r.head; it >= 0; it = items[it].next) {
        measureItem(it, small, depth + 1);
        total_w += items[it].w;
        if (items[it].base > above) above = items[it].base;
        int b = items[it].h - items[it].base;
        if (b > below) below = b;
    }
    r.w = (int16_t)total_w;
    r.base = (int16_t)above;
    r.h = (int16_t)(above + below);
}

void CalcNaturalEditor::measureItem(int16_t item_id, bool small, int depth) {
    if (item_id < 0 || depth > NAT_MAX_DEPTH) return;
    NatItem &it = items[item_id];
    int ch_h = small ? 8 : 12;
    int ch_base = small ? 6 : 9;

    switch (it.kind) {
    case NAT_CHAR: {
        char c = (char)it.data;
        if (c == '+' || c == '-' || c == '=' || c == '<' || c == '>') {
            it.w = (int16_t)(small ? 6 : 8);
        } else if (c == '*') {
            it.w = (int16_t)(small ? 5 : 6);
        } else {
            it.w = 6;
        }
        it.h = (int16_t)ch_h;
        it.base = (int16_t)ch_base;
        break;
    }
    case NAT_SYM: {
        uint8_t s = it.data;
        int sw = (s < NAT_SYM_COUNT) ? kNatSyms[s].width : 6;
        if (s < NAT_SYM_COUNT && isSymOperator((NatSym)s)) sw += (small ? 1 : 2);
        it.w = (int16_t)sw;
        it.h = (int16_t)ch_h;
        it.base = (int16_t)ch_base;
        break;
    }
    case NAT_FRAC: {
        measureRow(it.slots[0], true, depth + 1);
        measureRow(it.slots[1], true, depth + 1);
        const NatRow &rn = rows[it.slots[0]];
        const NatRow &rd = rows[it.slots[1]];
        int mw = (rn.w > rd.w) ? rn.w : rd.w;
        int bar_above_base = small ? 3 : 4;
        it.w = (int16_t)(mw + 4);
        it.base = (int16_t)(rn.h + 2 + bar_above_base);
        it.h = (int16_t)(rn.h + 5 + rd.h);
        break;
    }
    case NAT_SUP: {
        measureRow(it.slots[0], true, depth + 1);
        const NatRow &re = rows[it.slots[0]];
        int lift = small ? 3 : 5;
        if (it.prev >= 0 && items[it.prev].base > ch_base + 2) {
            lift = items[it.prev].base - 4;
        }
        int above = re.h + lift;
        if (ch_base > above) above = ch_base;
        it.w = (int16_t)(re.w + 1);
        it.base = (int16_t)above;
        it.h = (int16_t)(above + (ch_h - ch_base));
        break;
    }
    case NAT_SQRT: {
        measureRow(it.slots[0], small, depth + 1);
        const NatRow &ra = rows[it.slots[0]];
        it.w = (int16_t)(ra.w + 9);
        it.h = (int16_t)(ra.h + 3);
        it.base = (int16_t)(ra.base + 3);
        break;
    }
    case NAT_NROOT: {
        measureRow(it.slots[0], true, depth + 1);
        measureRow(it.slots[1], small, depth + 1);
        const NatRow &ri = rows[it.slots[0]];
        const NatRow &ra = rows[it.slots[1]];
        int idx_w = (ri.w > 3) ? (ri.w - 2) : 1;
        int extra_top = 3;
        int need_top = ri.h + 6 - ra.h;
        if (need_top > extra_top) extra_top = need_top;
        it.w = (int16_t)(idx_w + ra.w + 9);
        it.h = (int16_t)(ra.h + extra_top);
        it.base = (int16_t)(ra.base + extra_top);
        break;
    }
    case NAT_PAREN: {
        measureRow(it.slots[0], small, depth + 1);
        const NatRow &ri = rows[it.slots[0]];
        int pad = (it.data == 2) ? 10 : 8;
        it.w = (int16_t)(ri.w + pad);
        it.h = (int16_t)(ri.h + 2);
        it.base = (int16_t)(ri.base + 1);
        break;
    }
    case NAT_ABS: {
        measureRow(it.slots[0], small, depth + 1);
        const NatRow &ri = rows[it.slots[0]];
        it.w = (int16_t)(ri.w + 6);
        it.h = ri.h;
        it.base = ri.base;
        break;
    }
    case NAT_DEFINT: {
        measureRow(it.slots[0], true, depth + 1);   /* lo */
        measureRow(it.slots[1], true, depth + 1);   /* hi */
        measureRow(it.slots[2], small, depth + 1);  /* body */
        measureRow(it.slots[3], small, depth + 1);  /* var */
        const NatRow &rlo = rows[it.slots[0]];
        const NatRow &rhi = rows[it.slots[1]];
        const NatRow &rb  = rows[it.slots[2]];
        const NatRow &rv  = rows[it.slots[3]];
        int lim_w = (rlo.w > rhi.w) ? rlo.w : rhi.w;
        int above = (rb.base > rv.base) ? rb.base : rv.base;
        if (above < 10) above = 10;
        int below = (rb.h - rb.base > rv.h - rv.base) ? (rb.h - rb.base) : (rv.h - rv.base);
        if (below < 5) below = 5;
        int top_need = 6 + rhi.h;
        if (top_need > above) above = top_need;
        int bot_need = 4 + rlo.h;
        if (bot_need > below) below = bot_need;
        it.w = (int16_t)(8 + lim_w + 2 + rb.w + 3 + 6 + rv.w);
        it.base = (int16_t)above;
        it.h = (int16_t)(above + below);
        break;
    }
    case NAT_INDINT: {
        measureRow(it.slots[0], small, depth + 1);
        measureRow(it.slots[1], small, depth + 1);
        const NatRow &rb = rows[it.slots[0]];
        const NatRow &rv = rows[it.slots[1]];
        int above = (rb.base > rv.base) ? rb.base : rv.base;
        if (above < 11) above = 11;
        int below = (rb.h - rb.base > rv.h - rv.base) ? (rb.h - rb.base) : (rv.h - rv.base);
        if (below < 5) below = 5;
        it.w = (int16_t)(9 + rb.w + 3 + 6 + rv.w);
        it.base = (int16_t)above;
        it.h = (int16_t)(above + below);
        break;
    }
    case NAT_DIFF: {
        measureRow(it.slots[0], true, depth + 1);   /* var */
        measureRow(it.slots[1], small, depth + 1);  /* body */
        const NatRow &rv = rows[it.slots[0]];
        const NatRow &rb = rows[it.slots[1]];
        int den_w = 6 + rv.w;
        int num_w = 6;
        int frac_w = ((den_w > num_w) ? den_w : num_w) + 4;
        int bar_above_base = small ? 3 : 4;
        int frac_above = 8 + 2 + bar_above_base;
        int frac_below = (8 + 5 + rv.h) - frac_above;
        int paren_above = rb.base + 1;
        int paren_below = (rb.h - rb.base) + 1;
        int above = (frac_above > paren_above) ? frac_above : paren_above;
        int below = (frac_below > paren_below) ? frac_below : paren_below;
        it.w = (int16_t)(frac_w + 1 + rb.w + 8);
        it.base = (int16_t)above;
        it.h = (int16_t)(above + below);
        break;
    }
    case NAT_SUM:
    case NAT_PROD: {
        measureRow(it.slots[0], true, depth + 1);   /* var */
        measureRow(it.slots[1], true, depth + 1);   /* lo */
        measureRow(it.slots[2], true, depth + 1);   /* hi */
        measureRow(it.slots[3], small, depth + 1);  /* body */
        const NatRow &rv  = rows[it.slots[0]];
        const NatRow &rlo = rows[it.slots[1]];
        const NatRow &rhi = rows[it.slots[2]];
        const NatRow &rb  = rows[it.slots[3]];
        int lo_w = rv.w + 6 + rlo.w;
        int lo_above = (rv.base > rlo.base) ? rv.base : rlo.base;
        int lo_below = (rv.h - rv.base > rlo.h - rlo.base) ? (rv.h - rv.base) : (rlo.h - rlo.base);
        int lo_h = lo_above + lo_below;
        int op_w = 10;
        int col_w = op_w;
        if (lo_w > col_w) col_w = lo_w;
        if (rhi.w > col_w) col_w = rhi.w;
        int sym_above = 9;
        int sym_below = 5;
        int above = sym_above + 1 + rhi.h;
        if (rb.base > above) above = rb.base;
        int below = sym_below + 1 + lo_h;
        if (rb.h - rb.base > below) below = rb.h - rb.base;
        it.w = (int16_t)(col_w + 2 + rb.w);
        it.base = (int16_t)above;
        it.h = (int16_t)(above + below);
        break;
    }
    case NAT_LIMIT: {
        measureRow(it.slots[0], true, depth + 1);   /* var */
        measureRow(it.slots[1], true, depth + 1);   /* pt */
        measureRow(it.slots[2], small, depth + 1);  /* body */
        const NatRow &rv = rows[it.slots[0]];
        const NatRow &rp = rows[it.slots[1]];
        const NatRow &rb = rows[it.slots[2]];
        int sub_w = rv.w + 7 + rp.w;
        int sub_above = (rv.base > rp.base) ? rv.base : rp.base;
        int sub_below = (rv.h - rv.base > rp.h - rp.base) ? (rv.h - rv.base) : (rp.h - rp.base);
        int sub_h = sub_above + sub_below;
        int lim_w = 18;
        int col_w = (sub_w > lim_w) ? sub_w : lim_w;
        int above = (ch_base > rb.base) ? ch_base : rb.base;
        int below = (ch_h - ch_base) + 1 + sub_h;
        if (rb.h - rb.base > below) below = rb.h - rb.base;
        it.w = (int16_t)(col_w + 2 + rb.w);
        it.base = (int16_t)above;
        it.h = (int16_t)(above + below);
        break;
    }
    case NAT_LOGB: {
        measureRow(it.slots[0], true, depth + 1);   /* base */
        measureRow(it.slots[1], small, depth + 1);  /* arg */
        const NatRow &rbase = rows[it.slots[0]];
        const NatRow &rarg  = rows[it.slots[1]];
        int drop = small ? 2 : 3;
        int above = ch_base;
        if (rbase.base - drop > above) above = rbase.base - drop;
        if (rarg.base + 1 > above) above = rarg.base + 1;
        int below = ch_h - ch_base;
        int b_sub = drop + (rbase.h - rbase.base);
        if (b_sub > below) below = b_sub;
        int b_arg = (rarg.h - rarg.base) + 1;
        if (b_arg > below) below = b_arg;
        it.w = (int16_t)(18 + rbase.w + 1 + rarg.w + 8);
        it.base = (int16_t)above;
        it.h = (int16_t)(above + below);
        break;
    }
    case NAT_MATRIX: {
        if (it.data >= NAT_MAX_MATRICES || !mats[it.data].used) {
            it.w = 10; it.h = (int16_t)ch_h; it.base = (int16_t)ch_base;
            break;
        }
        const NatMatrix &m = mats[it.data];
        int col_w[NAT_MAT_MAX_DIM] = {0};
        int tot_h = 0;
        for (int rr = 0; rr < m.rows; ++rr) {
            int r_above = 0, r_below = 0;
            for (int cc = 0; cc < m.cols; ++cc) {
                int16_t cid = m.cells[rr * m.cols + cc];
                measureRow(cid, true, depth + 1);
                const NatRow &rc = rows[cid];
                if (rc.w > col_w[cc]) col_w[cc] = rc.w;
                if (rc.base > r_above) r_above = rc.base;
                if (rc.h - rc.base > r_below) r_below = rc.h - rc.base;
            }
            tot_h += r_above + r_below;
        }
        if (m.rows > 1) tot_h += (m.rows - 1) * 2;
        int tot_w = 10;
        for (int cc = 0; cc < m.cols; ++cc) {
            if (cc > 0) tot_w += 5;
            tot_w += col_w[cc];
        }
        it.w = (int16_t)tot_w;
        it.h = (int16_t)(tot_h + 4);
        it.base = (int16_t)(it.h / 2 + 3);
        break;
    }
    default:
        it.w = 0; it.h = (int16_t)ch_h; it.base = (int16_t)ch_base;
        break;
    }
}

void CalcNaturalEditor::placeRow(int16_t row_id, int x, int baseline, bool small, int depth) {
    if (row_id < 0 || depth > NAT_MAX_DEPTH) return;
    NatRow &r = rows[row_id];
    r.x = (int16_t)x;
    r.y = (int16_t)(baseline - r.base);
    int ch_h = small ? 8 : 12;
    int ch_base = small ? 6 : 9;

    int cx = x;
    if (row_id == cur_row && cur_after < 0) {
        if (r.head < 0 && row_id != root_row) {
            cur_px_x = (int16_t)(x + r.w / 2);
        } else {
            cur_px_x = (int16_t)cx;
        }
        cur_px_y = (int16_t)(baseline - ch_base);
        cur_px_h = (int16_t)ch_h;
    }

    for (int16_t it = r.head; it >= 0; it = items[it].next) {
        placeItem(it, cx, baseline, small, depth + 1);
        cx += items[it].w;
        if (row_id == cur_row && cur_after == it) {
            cur_px_x = (int16_t)cx;
            cur_px_y = (int16_t)(baseline - ch_base);
            cur_px_h = (int16_t)ch_h;
        }
    }
}

void CalcNaturalEditor::placeItem(int16_t item_id, int x, int baseline, bool small, int depth) {
    if (item_id < 0 || depth > NAT_MAX_DEPTH) return;
    NatItem &it = items[item_id];
    it.x = (int16_t)x;
    it.y = (int16_t)(baseline - it.base);
    int top_y = it.y;
    int ch_h = small ? 8 : 12;
    int ch_base = small ? 6 : 9;

    switch (it.kind) {
    case NAT_FRAC: {
        const NatRow &rn = rows[it.slots[0]];
        const NatRow &rd = rows[it.slots[1]];
        int nx = x + (it.w - rn.w) / 2;
        int dx = x + (it.w - rd.w) / 2;
        placeRow(it.slots[0], nx, top_y + rn.base, true, depth + 1);
        placeRow(it.slots[1], dx, top_y + rn.h + 5 + rd.base, true, depth + 1);
        break;
    }
    case NAT_SUP: {
        const NatRow &re = rows[it.slots[0]];
        int lift = small ? 3 : 5;
        if (it.prev >= 0 && items[it.prev].base > ch_base + 2) {
            lift = items[it.prev].base - 4;
        }
        int exp_top = baseline - lift - re.h;
        placeRow(it.slots[0], x + 1, exp_top + re.base, true, depth + 1);
        break;
    }
    case NAT_SQRT:
        placeRow(it.slots[0], x + 7, baseline, small, depth + 1);
        break;
    case NAT_NROOT: {
        const NatRow &ri = rows[it.slots[0]];
        const NatRow &ra = rows[it.slots[1]];
        int idx_w = (ri.w > 3) ? (ri.w - 2) : 1;
        int rad_top = baseline - ra.base - 3;
        int bot_y = rad_top + ra.h + 1;
        int idx_top = bot_y - 5 - ri.h;
        if (idx_top < top_y) idx_top = top_y;
        placeRow(it.slots[0], x, idx_top + ri.base, true, depth + 1);
        placeRow(it.slots[1], x + idx_w + 7, baseline, small, depth + 1);
        break;
    }
    case NAT_PAREN: {
        int lpad = (it.data == 2) ? 5 : 4;
        placeRow(it.slots[0], x + lpad, baseline, small, depth + 1);
        break;
    }
    case NAT_ABS:
        placeRow(it.slots[0], x + 3, baseline, small, depth + 1);
        break;
    case NAT_DEFINT: {
        const NatRow &rlo = rows[it.slots[0]];
        const NatRow &rhi = rows[it.slots[1]];
        const NatRow &rb  = rows[it.slots[2]];
        int lim_w = (rlo.w > rhi.w) ? rlo.w : rhi.w;
        int hi_top = baseline - 6 - rhi.h;
        int lo_top = baseline + 4;
        placeRow(it.slots[1], x + 8, hi_top + rhi.base, true, depth + 1);
        placeRow(it.slots[0], x + 8, lo_top + rlo.base, true, depth + 1);
        int bx = x + 8 + lim_w + 2;
        placeRow(it.slots[2], bx, baseline, small, depth + 1);
        placeRow(it.slots[3], bx + rb.w + 3 + 6, baseline, small, depth + 1);
        break;
    }
    case NAT_INDINT: {
        const NatRow &rb = rows[it.slots[0]];
        placeRow(it.slots[0], x + 9, baseline, small, depth + 1);
        placeRow(it.slots[1], x + 9 + rb.w + 3 + 6, baseline, small, depth + 1);
        break;
    }
    case NAT_DIFF: {
        const NatRow &rv = rows[it.slots[0]];
        int den_w = 6 + rv.w;
        int frac_w = ((den_w > 6) ? den_w : 6) + 4;
        int bar_y = baseline - (small ? 3 : 4);
        int dx = x + (frac_w - den_w) / 2;
        placeRow(it.slots[0], dx + 6, bar_y + 3 + rv.base, true, depth + 1);
        placeRow(it.slots[1], x + frac_w + 1 + 4, baseline, small, depth + 1);
        break;
    }
    case NAT_SUM:
    case NAT_PROD: {
        const NatRow &rv  = rows[it.slots[0]];
        const NatRow &rlo = rows[it.slots[1]];
        const NatRow &rhi = rows[it.slots[2]];
        int lo_w = rv.w + 6 + rlo.w;
        int lo_above = (rv.base > rlo.base) ? rv.base : rlo.base;
        int col_w = 10;
        if (lo_w > col_w) col_w = lo_w;
        if (rhi.w > col_w) col_w = rhi.w;
        int hi_top = baseline - 9 - 1 - rhi.h;
        placeRow(it.slots[2], x + (col_w - rhi.w) / 2, hi_top + rhi.base, true, depth + 1);
        int lo_base = baseline + 5 + 1 + lo_above;
        int lx = x + (col_w - lo_w) / 2;
        placeRow(it.slots[0], lx, lo_base, true, depth + 1);
        placeRow(it.slots[1], lx + rv.w + 6, lo_base, true, depth + 1);
        placeRow(it.slots[3], x + col_w + 2, baseline, small, depth + 1);
        break;
    }
    case NAT_LIMIT: {
        const NatRow &rv = rows[it.slots[0]];
        const NatRow &rp = rows[it.slots[1]];
        int sub_w = rv.w + 7 + rp.w;
        int sub_above = (rv.base > rp.base) ? rv.base : rp.base;
        int col_w = (sub_w > 18) ? sub_w : 18;
        int sub_base = baseline + (ch_h - ch_base) + 1 + sub_above;
        int sx = x + (col_w - sub_w) / 2;
        placeRow(it.slots[0], sx, sub_base, true, depth + 1);
        placeRow(it.slots[1], sx + rv.w + 7, sub_base, true, depth + 1);
        placeRow(it.slots[2], x + col_w + 2, baseline, small, depth + 1);
        break;
    }
    case NAT_LOGB: {
        const NatRow &rbase = rows[it.slots[0]];
        int drop = small ? 2 : 3;
        placeRow(it.slots[0], x + 18, baseline + drop, true, depth + 1);
        placeRow(it.slots[1], x + 18 + rbase.w + 1 + 4, baseline, small, depth + 1);
        break;
    }
    case NAT_MATRIX: {
        if (it.data >= NAT_MAX_MATRICES || !mats[it.data].used) break;
        const NatMatrix &m = mats[it.data];
        int col_w[NAT_MAT_MAX_DIM] = {0};
        for (int rr = 0; rr < m.rows; ++rr) {
            for (int cc = 0; cc < m.cols; ++cc) {
                int cw = rows[m.cells[rr * m.cols + cc]].w;
                if (cw > col_w[cc]) col_w[cc] = cw;
            }
        }
        int cy = top_y + 2;
        for (int rr = 0; rr < m.rows; ++rr) {
            int r_above = 0, r_below = 0;
            for (int cc = 0; cc < m.cols; ++cc) {
                const NatRow &rc = rows[m.cells[rr * m.cols + cc]];
                if (rc.base > r_above) r_above = rc.base;
                if (rc.h - rc.base > r_below) r_below = rc.h - rc.base;
            }
            int cx = x + 5;
            for (int cc = 0; cc < m.cols; ++cc) {
                int16_t cid = m.cells[rr * m.cols + cc];
                const NatRow &rc = rows[cid];
                placeRow(cid, cx + (col_w[cc] - rc.w) / 2, cy + r_above, true, depth + 1);
                cx += col_w[cc] + 5;
            }
            cy += r_above + r_below + 2;
        }
        break;
    }
    default:
        break;
    }
}

void CalcNaturalEditor::ensureLayout() {
    if (!layout_dirty || root_row < 0) return;
    measureRow(root_row, false, 0);
    placeRow(root_row, 0, rows[root_row].base, false, 0);
    layout_dirty = false;
}

int CalcNaturalEditor::desiredBoxHeight(int min_h, int max_h) {
    ensureLayout();
    int h = (root_row >= 0) ? (rows[root_row].h + 6) : min_h;
    if (h < min_h) h = min_h;
    if (h > max_h) h = max_h;
    return h;
}

void CalcNaturalEditor::drawRow(flint::gfx::Canvas *disp, int16_t row_id, int ox, int oy,
                                bool small, bool focused, int depth) const {
    if (row_id < 0 || depth > NAT_MAX_DEPTH) return;
    const NatRow &r = rows[row_id];
    if (r.head < 0) {
        if (row_id != root_row) {
            int bx = ox + r.x;
            int by = oy + r.y + (small ? 1 : 1);
            int bh = small ? 7 : 9;
            drawDashedBox(disp, bx, by, r.w, bh, focused && row_id == cur_row);
        }
        return;
    }
    for (int16_t it = r.head; it >= 0; it = items[it].next) {
        drawItem(disp, it, ox, oy, small, focused, depth + 1);
    }
}

void CalcNaturalEditor::drawItem(flint::gfx::Canvas *disp, int16_t item_id, int ox, int oy,
                                 bool small, bool focused, int depth) const {
    if (item_id < 0 || depth > NAT_MAX_DEPTH) return;
    const NatItem &it = items[item_id];
    int x = ox + it.x;
    int top_y = oy + it.y;
    int base_y = top_y + it.base;
    uint8_t fsz = small ? 8 : 12;
    int ch_base = small ? 6 : 9;
    flint::gfx::Color col = flint::gfx::Color::Ink;

    switch (it.kind) {
    case NAT_CHAR: {
        char c = (char)it.data;
        if (c == '*') {
            const uint8_t *g = small ? (kDotGlyph + 2) : kDotGlyph;
            disp->drawMathGlyph(x, base_y - (small ? 6 : 8), g, 6, small ? 8 : 10, col);
        } else {
            int dx = (it.w > 6) ? (it.w - 6) / 2 : 0;
            disp->drawCharAscii(x + dx, base_y - ch_base, c, fsz, col, flint::gfx::Color::None);
        }
        break;
    }
    case NAT_SYM: {
        int dx = (it.data < NAT_SYM_COUNT && isSymOperator((NatSym)it.data)) ? 1 : 0;
        drawNatSymGlyph(disp, x + dx, base_y, it.data, small, col);
        break;
    }
    case NAT_FRAC: {
        const NatRow &rn = rows[it.slots[0]];
        drawRow(disp, it.slots[0], ox, oy, true, focused, depth + 1);
        disp->drawHLine(x + 1, x + it.w - 2, top_y + rn.h + 2, col);
        drawRow(disp, it.slots[1], ox, oy, true, focused, depth + 1);
        break;
    }
    case NAT_SUP:
        drawRow(disp, it.slots[0], ox, oy, true, focused, depth + 1);
        break;
    case NAT_SQRT: {
        const NatRow &ra = rows[it.slots[0]];
        drawNatRadical(disp, x, top_y, ra.h, ra.w, col);
        drawRow(disp, it.slots[0], ox, oy, small, focused, depth + 1);
        break;
    }
    case NAT_NROOT: {
        const NatRow &ri = rows[it.slots[0]];
        const NatRow &ra = rows[it.slots[1]];
        int idx_w = (ri.w > 3) ? (ri.w - 2) : 1;
        int rad_top = base_y - ra.base - 3;
        drawRow(disp, it.slots[0], ox, oy, true, focused, depth + 1);
        drawNatRadical(disp, x + idx_w, rad_top, ra.h, ra.w, col);
        drawRow(disp, it.slots[1], ox, oy, small, focused, depth + 1);
        break;
    }
    case NAT_PAREN: {
        int rpad = (it.data == 2) ? 5 : 4;
        drawNatParen(disp, x, top_y, it.h, it.data, false, col);
        drawRow(disp, it.slots[0], ox, oy, small, focused, depth + 1);
        drawNatParen(disp, x + it.w - rpad, top_y, it.h, it.data, true, col);
        break;
    }
    case NAT_ABS:
        disp->drawVLine(x + 1, top_y, top_y + it.h - 1, col);
        drawRow(disp, it.slots[0], ox, oy, small, focused, depth + 1);
        disp->drawVLine(x + it.w - 2, top_y, top_y + it.h - 1, col);
        break;
    case NAT_DEFINT: {
        const NatRow &rlo = rows[it.slots[0]];
        const NatRow &rhi = rows[it.slots[1]];
        const NatRow &rb  = rows[it.slots[2]];
        int lim_w = (rlo.w > rhi.w) ? rlo.w : rhi.w;
        int int_y0 = base_y - 10;
        int int_y1 = base_y + 5;
        if (rb.base + 1 > 10) int_y0 = base_y - rb.base - 1;
        if ((rb.h - rb.base) + 1 > 5) int_y1 = base_y + (rb.h - rb.base) + 1;
        drawNatIntegral(disp, x, int_y0, int_y1, col);
        drawRow(disp, it.slots[1], ox, oy, true, focused, depth + 1);
        drawRow(disp, it.slots[0], ox, oy, true, focused, depth + 1);
        drawRow(disp, it.slots[2], ox, oy, small, focused, depth + 1);
        int dx = x + 8 + lim_w + 2 + rb.w + 3;
        disp->drawCharAscii(dx, base_y - ch_base, 'd', fsz, col, flint::gfx::Color::None);
        drawRow(disp, it.slots[3], ox, oy, small, focused, depth + 1);
        break;
    }
    case NAT_INDINT: {
        const NatRow &rb = rows[it.slots[0]];
        int int_y0 = base_y - ((rb.base + 1 > 10) ? (rb.base + 1) : 10);
        int int_y1 = base_y + (((rb.h - rb.base) + 1 > 5) ? ((rb.h - rb.base) + 1) : 5);
        drawNatIntegral(disp, x, int_y0, int_y1, col);
        drawRow(disp, it.slots[0], ox, oy, small, focused, depth + 1);
        disp->drawCharAscii(x + 9 + rb.w + 3, base_y - ch_base, 'd', fsz, col, flint::gfx::Color::None);
        drawRow(disp, it.slots[1], ox, oy, small, focused, depth + 1);
        break;
    }
    case NAT_DIFF: {
        const NatRow &rv = rows[it.slots[0]];
        const NatRow &rb = rows[it.slots[1]];
        int den_w = 6 + rv.w;
        int frac_w = ((den_w > 6) ? den_w : 6) + 4;
        int bar_y = base_y - (small ? 3 : 4);
        disp->drawCharAscii(x + (frac_w - 6) / 2, bar_y - 10, 'd', 8, col, flint::gfx::Color::None);
        disp->drawHLine(x + 1, x + frac_w - 2, bar_y, col);
        int dx = x + (frac_w - den_w) / 2;
        disp->drawCharAscii(dx, bar_y + 3 + rv.base - 6, 'd', 8, col, flint::gfx::Color::None);
        drawRow(disp, it.slots[0], ox, oy, true, focused, depth + 1);
        int px = x + frac_w + 1;
        int ph = rb.h + 2;
        int py = base_y - rb.base - 1;
        drawNatParen(disp, px, py, ph, 0, false, col);
        drawRow(disp, it.slots[1], ox, oy, small, focused, depth + 1);
        drawNatParen(disp, px + 4 + rb.w, py, ph, 0, true, col);
        break;
    }
    case NAT_SUM:
    case NAT_PROD: {
        const NatRow &rv  = rows[it.slots[0]];
        const NatRow &rlo = rows[it.slots[1]];
        const NatRow &rhi = rows[it.slots[2]];
        int lo_w = rv.w + 6 + rlo.w;
        int lo_above = (rv.base > rlo.base) ? rv.base : rlo.base;
        int col_w = 10;
        if (lo_w > col_w) col_w = lo_w;
        if (rhi.w > col_w) col_w = rhi.w;
        drawNatBigOp(disp, x + (col_w - 10) / 2, base_y - 9, 10, 14, it.kind == NAT_PROD, col);
        drawRow(disp, it.slots[2], ox, oy, true, focused, depth + 1);
        int lx = x + (col_w - lo_w) / 2;
        int lo_base = base_y + 5 + 1 + lo_above;
        drawRow(disp, it.slots[0], ox, oy, true, focused, depth + 1);
        disp->drawCharAscii(lx + rv.w, lo_base - 6, '=', 8, col, flint::gfx::Color::None);
        drawRow(disp, it.slots[1], ox, oy, true, focused, depth + 1);
        drawRow(disp, it.slots[3], ox, oy, small, focused, depth + 1);
        break;
    }
    case NAT_LIMIT: {
        const NatRow &rv = rows[it.slots[0]];
        const NatRow &rp = rows[it.slots[1]];
        int sub_w = rv.w + 7 + rp.w;
        int sub_above = (rv.base > rp.base) ? rv.base : rp.base;
        int col_w = (sub_w > 18) ? sub_w : 18;
        drawNatLit(disp, x + (col_w - 18) / 2, base_y - ch_base, "lim", fsz, col);
        int sx = x + (col_w - sub_w) / 2;
        int sub_base = base_y + ((small ? 8 : 12) - ch_base) + 1 + sub_above;
        drawRow(disp, it.slots[0], ox, oy, true, focused, depth + 1);
        drawNatSymGlyph(disp, sx + rv.w, sub_base, NAT_SYM_ARROW, true, col);
        drawRow(disp, it.slots[1], ox, oy, true, focused, depth + 1);
        drawRow(disp, it.slots[2], ox, oy, small, focused, depth + 1);
        break;
    }
    case NAT_LOGB: {
        const NatRow &rbase = rows[it.slots[0]];
        const NatRow &rarg  = rows[it.slots[1]];
        drawNatLit(disp, x, base_y - ch_base, "log", fsz, col);
        drawRow(disp, it.slots[0], ox, oy, true, focused, depth + 1);
        int px = x + 18 + rbase.w + 1;
        int ph = rarg.h + 2;
        int py = base_y - rarg.base - 1;
        drawNatParen(disp, px, py, ph, 0, false, col);
        drawRow(disp, it.slots[1], ox, oy, small, focused, depth + 1);
        drawNatParen(disp, px + 4 + rarg.w, py, ph, 0, true, col);
        break;
    }
    case NAT_MATRIX: {
        if (it.data >= NAT_MAX_MATRICES || !mats[it.data].used) break;
        const NatMatrix &m = mats[it.data];
        drawNatParen(disp, x, top_y, it.h, 1, false, col);
        for (int k = 0; k < m.rows * m.cols; ++k) {
            drawRow(disp, m.cells[k], ox, oy, true, focused, depth + 1);
        }
        drawNatParen(disp, x + it.w - 4, top_y, it.h, 1, true, col);
        break;
    }
    default:
        break;
    }
}

void CalcNaturalEditor::render(flint::gfx::Canvas *disp, int bx, int by, int bw, int bh,
                               bool focused, bool cursor_visible) {
    if (!disp || !disp->hasBuffer() || bw < 16 || bh < 12) return;
    ensureLayout();

    disp->drawRoundRect(bx, by, bw, bh,
                          focused ? flint::gfx::Color::Ink : flint::gfx::Color::Border, flint::gfx::Color::Background);

    const int vx0 = bx + 4;
    const int vy0 = by + 2;
    const int vw  = bw - 8;
    const int vh  = bh - 4;

    const NatRow &root = rows[root_row];

    /* Keep cursor strictly inside the visible viewport */
    if (cur_px_x < scroll_x + 4) scroll_x = (int16_t)(cur_px_x - 4);
    if (cur_px_x > scroll_x + vw - 6) scroll_x = (int16_t)(cur_px_x - (vw - 6));
    if (scroll_x > root.w - vw + 4) scroll_x = (int16_t)(root.w - vw + 4);
    if (scroll_x < 0) scroll_x = 0;

    if (root.h <= vh) {
        scroll_y = 0;
    } else {
        if (cur_px_y < scroll_y) scroll_y = cur_px_y;
        if (cur_px_y + cur_px_h > scroll_y + vh) scroll_y = (int16_t)(cur_px_y + cur_px_h - vh);
        if (scroll_y > root.h - vh) scroll_y = (int16_t)(root.h - vh);
        if (scroll_y < 0) scroll_y = 0;
    }

    int ox = vx0 - scroll_x;
    int oy = vy0 + ((root.h < vh) ? ((vh - root.h) / 2) : (-scroll_y));

    disp->setClip(vx0, vy0, vx0 + vw - 1, vy0 + vh - 1);
    drawRow(disp, root_row, ox, oy, false, focused, 0);

    if (focused && cursor_visible) {
        int cx = ox + cur_px_x;
        int cy0 = oy + cur_px_y;
        int cy1 = cy0 + cur_px_h - 1;
        if (cy0 < vy0) cy0 = vy0;
        if (cy1 > vy0 + vh - 1) cy1 = vy0 + vh - 1;
        if (cx >= vx0 && cx <= vx0 + vw - 1 && cy0 <= cy1) {
            disp->drawVLine(cx, cy0, cy1, flint::gfx::Color::Ink);
        }
    }
    disp->resetClip();

    /* Scroll chevrons on the frame when panned */
    if (scroll_x > 0) {
        int my = by + bh / 2;
        disp->drawPoint((bx + 1), my, flint::gfx::Color::Muted);
        disp->drawPoint((bx + 2), (my - 1), flint::gfx::Color::Muted);
        disp->drawPoint((bx + 2), (my + 1), flint::gfx::Color::Muted);
    }
    if (root.w - scroll_x > vw) {
        int my = by + bh / 2;
        disp->drawPoint((bx + bw - 2), my, flint::gfx::Color::Muted);
        disp->drawPoint((bx + bw - 3), (my - 1), flint::gfx::Color::Muted);
        disp->drawPoint((bx + bw - 3), (my + 1), flint::gfx::Color::Muted);
    }
    if (scroll_y > 0) {
        int mx = bx + bw - 7;
        disp->drawPoint(mx, (by + 1), flint::gfx::Color::Muted);
        disp->drawPoint((mx - 1), (by + 2), flint::gfx::Color::Muted);
        disp->drawPoint((mx + 1), (by + 2), flint::gfx::Color::Muted);
    }
    if (root.h - scroll_y > vh) {
        int mx = bx + bw - 7;
        disp->drawPoint(mx, (by + bh - 2), flint::gfx::Color::Muted);
        disp->drawPoint((mx - 1), (by + bh - 3), flint::gfx::Color::Muted);
        disp->drawPoint((mx + 1), (by + bh - 3), flint::gfx::Color::Muted);
    }
}

// Reverse Parser: Giac Expression String -> 2D Natural Tree

namespace {

struct NatParser {
    CalcNaturalEditor *ed;
    const char *p;
    int depth;

    void skipWs() {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
    }

    static bool wordEq(const char *s, size_t n, const char *lit) {
        return strlen(lit) == n && strncmp(s, lit, n) == 0;
    }

    static int matchNamedSym(const char *s, size_t n) {
        if (wordEq(s, n, "pi"))       return NAT_SYM_PI;
        if (wordEq(s, n, "infinity") || wordEq(s, n, "inf")) return NAT_SYM_INF;
        if (wordEq(s, n, "theta"))    return NAT_SYM_THETA;
        if (wordEq(s, n, "alpha"))    return NAT_SYM_ALPHA;
        if (wordEq(s, n, "beta"))     return NAT_SYM_BETA;
        if (wordEq(s, n, "gamma"))    return NAT_SYM_GAMMA;
        if (wordEq(s, n, "delta"))    return NAT_SYM_DELTA;
        if (wordEq(s, n, "Delta"))    return NAT_SYM_UDELTA;
        if (wordEq(s, n, "lambda"))   return NAT_SYM_LAMBDA;
        if (wordEq(s, n, "mu"))       return NAT_SYM_MU;
        if (wordEq(s, n, "sigma"))    return NAT_SYM_SIGMA;
        if (wordEq(s, n, "omega"))    return NAT_SYM_OMEGA;
        return -1;
    }

    /* Split comma-separated top-level argument slices inside (...) */
    static int splitArgs(const char *start, const char *end,
                         const char *arg_s[4], const char *arg_e[4], int max_args) {
        int count = 0;
        int par = 0, brk = 0, brc = 0;
        const char *cur = start;
        for (const char *q = start; q <= end; ++q) {
            if (q == end || (*q == ',' && par == 0 && brk == 0 && brc == 0)) {
                if (count >= max_args) return -1;
                arg_s[count] = cur;
                arg_e[count] = q;
                count++;
                cur = q + 1;
            } else if (*q == '(') par++;
            else if (*q == ')' && par > 0) par--;
            else if (*q == '[') brk++;
            else if (*q == ']' && brk > 0) brk--;
            else if (*q == '{') brc++;
            else if (*q == '}' && brc > 0) brc--;
        }
        return count;
    }

    static const char *findMatchingClose(const char *open_pos, char open_ch, char close_ch) {
        int d = 0;
        for (const char *q = open_pos; *q != '\0'; ++q) {
            if (*q == open_ch) d++;
            else if (*q == close_ch) {
                d--;
                if (d == 0) return q;
            }
        }
        return NULL;
    }

    bool parseSliceInto(const char *s, const char *e, int16_t dst_row) {
        if (depth >= NAT_MAX_DEPTH) return false;
        while (s < e && (*s == ' ' || *s == '\t')) ++s;
        while (e > s && (e[-1] == ' ' || e[-1] == '\t')) --e;
        if (s >= e) return true;

        /* Strip redundant outer (...) wrapping the entire slice */
        while (s + 1 < e && *s == '(' && e[-1] == ')') {
            const char *m = findMatchingClose(s, '(', ')');
            if (m != e - 1) break;
            ++s;
            --e;
            while (s < e && (*s == ' ' || *s == '\t')) ++s;
            while (e > s && (e[-1] == ' ' || e[-1] == '\t')) --e;
        }

        char saved_buf[256];
        size_t len = (size_t)(e - s);
        if (len >= sizeof(saved_buf)) return false;
        memcpy(saved_buf, s, len);
        saved_buf[len] = '\0';

        int16_t prev_row = ed->cur_row;
        int16_t prev_after = ed->cur_after;
        ed->cur_row = dst_row;
        ed->cur_after = ed->rows[dst_row].tail;

        NatParser sub{ ed, saved_buf, depth + 1 };
        bool ok = sub.parseRange('\0');

        ed->cur_row = prev_row;
        ed->cur_after = prev_after;
        return ok;
    }

    bool tryParseMatrix(const char *open_brk, const char *close_brk) {
        /* Recognize [[a,b],[c,d]] up to NAT_MAT_MAX_DIM x NAT_MAT_MAX_DIM */
        const char *q = open_brk + 1;
        while (q < close_brk && *q == ' ') ++q;
        if (q >= close_brk || *q != '[') return false;

        const char *row_s[NAT_MAT_MAX_DIM];
        const char *row_e[NAT_MAT_MAX_DIM];
        int nrows = 0;
        while (q < close_brk) {
            while (q < close_brk && *q == ' ') ++q;
            if (q >= close_brk || *q != '[' || nrows >= NAT_MAT_MAX_DIM) return false;
            const char *rc = findMatchingClose(q, '[', ']');
            if (!rc || rc >= close_brk) return false;
            row_s[nrows] = q + 1;
            row_e[nrows] = rc;
            nrows++;
            q = rc + 1;
            while (q < close_brk && *q == ' ') ++q;
            if (q < close_brk) {
                if (*q != ',') return false;
                ++q;
            }
        }
        if (nrows < 1) return false;

        int ncols = -1;
        const char *cell_s[NAT_MAT_MAX_DIM][NAT_MAT_MAX_DIM];
        const char *cell_e[NAT_MAT_MAX_DIM][NAT_MAT_MAX_DIM];
        for (int r = 0; r < nrows; ++r) {
            int c = splitArgs(row_s[r], row_e[r], cell_s[r], cell_e[r], NAT_MAT_MAX_DIM);
            if (c < 1 || (ncols >= 0 && c != ncols)) return false;
            ncols = c;
        }
        if (nrows == 1 && ncols == 1) return false; /* keep [[x]] only if real matrix >= 2 cells or 2 rows */

        if (!ed->insertMatrix((uint8_t)nrows, (uint8_t)ncols)) return false;
        int16_t mat_item = ed->rows[ed->cur_row].parent_item;
        const NatMatrix &m = ed->mats[ed->items[mat_item].data];
        for (int r = 0; r < nrows; ++r) {
            for (int c = 0; c < ncols; ++c) {
                if (!parseSliceInto(cell_s[r][c], cell_e[r][c], m.cells[r * ncols + c]))
                    return false;
            }
        }
        ed->cur_row = ed->items[mat_item].parent_row;
        ed->cur_after = mat_item;
        return true;
    }

    bool parseAtom() {
        skipWs();
        char c = *p;
        if (c == '\0') return false;
        const auto mark = dms::read(p);
        if (mark != dms::Mark::None) {
            p += dms::bytes(mark);
            return ed->insertSym(dmsNatSym(mark));
        }

        /* Multi-char operators */
        if (c == ':' && p[1] == '=') { p += 2; return ed->insertSym(NAT_SYM_ASSIGN); }
        if (c == '<' && p[1] == '=') { p += 2; return ed->insertSym(NAT_SYM_LE); }
        if (c == '>' && p[1] == '=') { p += 2; return ed->insertSym(NAT_SYM_GE); }
        if (c == '!' && p[1] == '=') { p += 2; return ed->insertSym(NAT_SYM_NE); }
        if (c == '+' && p[1] == '-') { p += 2; return ed->insertSym(NAT_SYM_PM); }
        if (c == '-' && p[1] == '>') { p += 2; return ed->insertSym(NAT_SYM_ARROW); }
        if (c == '|' && p[1] == '_') { p += 2; return ed->insertSym(NAT_SYM_ANGLE); }

        /* Grouped delimiters (), [], {} */
        if (c == '(' || c == '[' || c == '{') {
            char close_ch = (c == '(') ? ')' : (c == '[') ? ']' : '}';
            uint8_t style = (c == '(') ? 0 : (c == '[') ? 1 : 2;
            const char *cl = findMatchingClose(p, c, close_ch);
            if (!cl) {
                ++p;
                return ed->insertChar(c);
            }
            if (c == '[' && tryParseMatrix(p, cl)) {
                p = cl + 1;
                return true;
            }
            const char *in_s = p + 1;
            const char *in_e = cl;
            p = cl + 1;
            if (!ed->insertParen(style)) return false;
            int16_t par_item = ed->rows[ed->cur_row].parent_item;
            bool ok = parseSliceInto(in_s, in_e, ed->items[par_item].slots[0]);
            ed->cur_row = ed->items[par_item].parent_row;
            ed->cur_after = par_item;
            return ok;
        }

        /* Identifier or structured function call */
        if (isalpha((unsigned char)c) || c == '_') {
            const char *start = p;
            while (isIdentChar(*p)) ++p;
            size_t len = (size_t)(p - start);
            const char *after_id = p;
            while (*after_id == ' ') ++after_id;

            if (*after_id == '(') {
                const char *cl = findMatchingClose(after_id, '(', ')');
                if (cl) {
                    const char *arg_s[4], *arg_e[4];
                    int argc = splitArgs(after_id + 1, cl, arg_s, arg_e, 4);
                    if (argc == 1 && wordEq(start, len, "sqrt")) {
                        p = cl + 1;
                        if (!ed->insertSqrt()) return false;
                        int16_t it = ed->rows[ed->cur_row].parent_item;
                        bool ok = parseSliceInto(arg_s[0], arg_e[0], ed->items[it].slots[0]);
                        ed->cur_row = ed->items[it].parent_row;
                        ed->cur_after = it;
                        return ok;
                    }
                    if (argc == 2 && wordEq(start, len, "surd")) {
                        p = cl + 1;
                        if (!ed->insertNthRoot(false)) return false;
                        int16_t it = ed->rows[ed->cur_row].parent_item;
                        bool ok = parseSliceInto(arg_s[1], arg_e[1], ed->items[it].slots[0]) &&
                                  parseSliceInto(arg_s[0], arg_e[0], ed->items[it].slots[1]);
                        ed->cur_row = ed->items[it].parent_row;
                        ed->cur_after = it;
                        return ok;
                    }
                    if (argc == 1 && wordEq(start, len, "abs")) {
                        p = cl + 1;
                        if (!ed->insertAbs()) return false;
                        int16_t it = ed->rows[ed->cur_row].parent_item;
                        bool ok = parseSliceInto(arg_s[0], arg_e[0], ed->items[it].slots[0]);
                        ed->cur_row = ed->items[it].parent_row;
                        ed->cur_after = it;
                        return ok;
                    }
                    if (argc == 1 && wordEq(start, len, "exp")) {
                        p = cl + 1;
                        if (!ed->insertChar('e')) return false;
                        if (!ed->insertSuperscript(NULL)) return false;
                        int16_t it = ed->rows[ed->cur_row].parent_item;
                        bool ok = parseSliceInto(arg_s[0], arg_e[0], ed->items[it].slots[0]);
                        ed->cur_row = ed->items[it].parent_row;
                        ed->cur_after = it;
                        return ok;
                    }
                    if ((wordEq(start, len, "int") || wordEq(start, len, "integrate")) && argc == 4) {
                        p = cl + 1;
                        if (!ed->insertDefInt(false)) return false;
                        int16_t it = ed->rows[ed->cur_row].parent_item;
                        bool ok = parseSliceInto(arg_s[2], arg_e[2], ed->items[it].slots[0]) &&
                                  parseSliceInto(arg_s[3], arg_e[3], ed->items[it].slots[1]) &&
                                  parseSliceInto(arg_s[0], arg_e[0], ed->items[it].slots[2]) &&
                                  parseSliceInto(arg_s[1], arg_e[1], ed->items[it].slots[3]);
                        ed->cur_row = ed->items[it].parent_row;
                        ed->cur_after = it;
                        return ok;
                    }
                    if ((wordEq(start, len, "int") || wordEq(start, len, "integrate")) && argc == 2) {
                        p = cl + 1;
                        if (!ed->insertIndInt(false)) return false;
                        int16_t it = ed->rows[ed->cur_row].parent_item;
                        bool ok = parseSliceInto(arg_s[0], arg_e[0], ed->items[it].slots[0]) &&
                                  parseSliceInto(arg_s[1], arg_e[1], ed->items[it].slots[1]);
                        ed->cur_row = ed->items[it].parent_row;
                        ed->cur_after = it;
                        return ok;
                    }
                    if ((wordEq(start, len, "diff") || wordEq(start, len, "derive")) && argc == 2) {
                        p = cl + 1;
                        if (!ed->insertDiff(false)) return false;
                        int16_t it = ed->rows[ed->cur_row].parent_item;
                        bool ok = parseSliceInto(arg_s[1], arg_e[1], ed->items[it].slots[0]) &&
                                  parseSliceInto(arg_s[0], arg_e[0], ed->items[it].slots[1]);
                        ed->cur_row = ed->items[it].parent_row;
                        ed->cur_after = it;
                        return ok;
                    }
                    if ((wordEq(start, len, "sum") || wordEq(start, len, "product") || wordEq(start, len, "prod")) && argc == 4) {
                        p = cl + 1;
                        bool is_prod = (start[0] == 'p');
                        if (!(is_prod ? ed->insertProd(false) : ed->insertSum(false))) return false;
                        int16_t it = ed->rows[ed->cur_row].parent_item;
                        bool ok = parseSliceInto(arg_s[1], arg_e[1], ed->items[it].slots[0]) &&
                                  parseSliceInto(arg_s[2], arg_e[2], ed->items[it].slots[1]) &&
                                  parseSliceInto(arg_s[3], arg_e[3], ed->items[it].slots[2]) &&
                                  parseSliceInto(arg_s[0], arg_e[0], ed->items[it].slots[3]);
                        ed->cur_row = ed->items[it].parent_row;
                        ed->cur_after = it;
                        return ok;
                    }
                    if (wordEq(start, len, "limit") && argc == 3) {
                        p = cl + 1;
                        if (!ed->insertLimit(false)) return false;
                        int16_t it = ed->rows[ed->cur_row].parent_item;
                        bool ok = parseSliceInto(arg_s[1], arg_e[1], ed->items[it].slots[0]) &&
                                  parseSliceInto(arg_s[2], arg_e[2], ed->items[it].slots[1]) &&
                                  parseSliceInto(arg_s[0], arg_e[0], ed->items[it].slots[2]);
                        ed->cur_row = ed->items[it].parent_row;
                        ed->cur_after = it;
                        return ok;
                    }
                    if (wordEq(start, len, "logb") && argc == 2) {
                        p = cl + 1;
                        if (!ed->insertLogB()) return false;
                        int16_t it = ed->rows[ed->cur_row].parent_item;
                        bool ok = parseSliceInto(arg_s[1], arg_e[1], ed->items[it].slots[0]) &&
                                  parseSliceInto(arg_s[0], arg_e[0], ed->items[it].slots[1]);
                        ed->cur_row = ed->items[it].parent_row;
                        ed->cur_after = it;
                        return ok;
                    }
                }
            }

            int sym = matchNamedSym(start, len);
            if (sym >= 0) return ed->insertSym((NatSym)sym);

            for (size_t i = 0; i < len; ++i) {
                if (!ed->insertChar(start[i])) return false;
            }
            return true;
        }

        /* Numeric literal */
        if (isdigit((unsigned char)c) || (c == '.' && isdigit((unsigned char)p[1]))) {
            while (isdigit((unsigned char)*p) || *p == '.') {
                if (!ed->insertChar(*p)) return false;
                ++p;
            }
            return true;
        }

        ++p;
        return ed->insertChar(c);
    }

    bool parsePowAtom() {
        if (!parseAtom()) return false;
        skipWs();
        while (*p == '^') {
            ++p;
            skipWs();
            if (!ed->insertSuperscript(NULL)) return false;
            int16_t sup_item = ed->rows[ed->cur_row].parent_item;
            int16_t exp_row = ed->items[sup_item].slots[0];
            bool ok = true;
            if (*p == '(') {
                const char *cl = findMatchingClose(p, '(', ')');
                if (cl) {
                    ok = parseSliceInto(p + 1, cl, exp_row);
                    p = cl + 1;
                } else {
                    ok = parsePowAtom();
                }
            } else {
                int16_t saved_r = ed->cur_row;
                int16_t saved_a = ed->cur_after;
                ed->cur_row = exp_row;
                ed->cur_after = -1;
                if (*p == '-' || *p == '+') {
                    ok = ed->insertChar(*p++);
                }
                if (ok) ok = parsePowAtom();
                ed->cur_row = saved_r;
                ed->cur_after = saved_a;
            }
            ed->cur_row = ed->items[sup_item].parent_row;
            ed->cur_after = sup_item;
            if (!ok) return false;
            skipWs();
        }
        return true;
    }

    bool parseRange(char stop_ch) {
        while (true) {
            skipWs();
            if (*p == '\0' || *p == stop_ch) return true;
            if (*p == '/') {
                ++p;
                skipWs();
                if (!ed->insertFraction(true)) return false;
                int16_t frac_item = ed->rows[ed->cur_row].parent_item;
                int16_t den_row = ed->items[frac_item].slots[1];
                bool ok = true;
                if (*p == '(') {
                    const char *cl = findMatchingClose(p, '(', ')');
                    if (cl) {
                        ok = parseSliceInto(p + 1, cl, den_row);
                        p = cl + 1;
                    } else {
                        ok = parsePowAtom();
                    }
                } else {
                    ed->cur_row = den_row;
                    ed->cur_after = -1;
                    if (*p == '-' || *p == '+') ok = ed->insertChar(*p++);
                    if (ok) ok = parsePowAtom();
                }
                ed->cur_row = ed->items[frac_item].parent_row;
                ed->cur_after = frac_item;
                if (!ok) return false;
                continue;
            }
            if (!parsePowAtom()) return false;
        }
    }
};

} // namespace

bool CalcNaturalEditor::insertParsedString(const char *expr) {
    if (!expr || expr[0] == '\0') return true;
    /* Try rich 2D parse; on pool exhaustion, callers may handle or fall back */
    NatParser parser{ this, expr, 0 };
    bool ok = parser.parseRange('\0');
    layout_dirty = true;
    return ok;
}

bool CalcNaturalEditor::fromString(const char *expr) {
    clear();
    if (!expr || expr[0] == '\0') return true;
    if (insertParsedString(expr)) {
        moveEnd();
        return true;
    }
    /* Graceful fallback to plain ASCII chars if expression exceeded 2D node pool */
    clear();
    bool ok = true;
    for (const char *p = expr; *p != '\0'; ++p) {
        if (!insertChar(*p)) { ok = false; break; }
    }
    moveEnd();
    return ok;
}

// 2D Template Picker Icons

const char *calcNatTemplateName(NatTemplateId id, bool chinese) {
    static const char *const kNames[NAT_TMPL_COUNT] = {
        "Fraction  a/b",
        "Power  a^b",
        "Square Root",
        "N-th Root",
        "Definite Integral",
        "Indefinite Integral",
        "Derivative  d/dx",
        "Summation",
        "Product",
        "Limit",
        "Log Base  log_b",
        "2x2 Matrix"
    };
    static const char *const kNamesZh[NAT_TMPL_COUNT] = {
        "分数 a/b",
        "幂次 a^b",
        "平方根",
        "n次方根",
        "定积分",
        "不定积分",
        "导数 d/dx",
        "求和",
        "连乘",
        "极限",
        "对数 log_b",
        "2x2 矩阵"
    };
    if (id >= NAT_TMPL_COUNT) return "";
    return chinese ? kNamesZh[id] : kNames[id];
}

static void drawMiniSlot(flint::gfx::Canvas *disp, int x, int y, int w, int h, flint::gfx::Color fg) {
    int x1 = x + w - 1, y1 = y + h - 1;
    for (int px = x; px <= x1; px += 2) {
        disp->drawPoint(px, y, fg);
        disp->drawPoint(px, y1, fg);
    }
    for (int py = y; py <= y1; py += 2) {
        disp->drawPoint(x, py, fg);
        disp->drawPoint(x1, py, fg);
    }
}

void calcNatDrawTemplateIcon(flint::gfx::Canvas *disp, NatTemplateId id,
                             int x, int y, int w, int h, flint::gfx::Color fg) {
    if (!disp || !disp->hasBuffer()) return;
    int cx = x + w / 2;
    int cy = y + h / 2;

    switch (id) {
    case NAT_TMPL_FRAC:
        drawMiniSlot(disp, cx - 4, cy - 8, 9, 6, fg);
        disp->drawHLine(cx - 7, cx + 7, cy, fg);
        drawMiniSlot(disp, cx - 4, cy + 2, 9, 6, fg);
        break;
    case NAT_TMPL_SUP:
        drawMiniSlot(disp, cx - 9, cy - 2, 9, 8, fg);
        drawMiniSlot(disp, cx + 2, cy - 8, 7, 6, fg);
        break;
    case NAT_TMPL_SQRT:
        drawNatRadical(disp, cx - 10, cy - 5, 9, 10, fg);
        drawMiniSlot(disp, cx - 2, cy - 3, 9, 8, fg);
        break;
    case NAT_TMPL_NROOT:
        drawMiniSlot(disp, cx - 13, cy - 7, 5, 5, fg);
        drawNatRadical(disp, cx - 8, cy - 4, 8, 9, fg);
        drawMiniSlot(disp, cx, cy - 2, 8, 7, fg);
        break;
    case NAT_TMPL_DEFINT:
        drawNatIntegral(disp, cx - 15, cy - 7, cy + 7, fg);
        drawMiniSlot(disp, cx - 8, cy - 8, 5, 5, fg);
        drawMiniSlot(disp, cx - 8, cy + 3, 5, 5, fg);
        drawMiniSlot(disp, cx - 1, cy - 3, 7, 7, fg);
        disp->drawCharAscii(cx + 8, cy - 4, 'd', 8, fg, flint::gfx::Color::None);
        disp->drawCharAscii(cx + 13, cy - 4, 'x', 8, fg, flint::gfx::Color::None);
        break;
    case NAT_TMPL_INDINT:
        drawNatIntegral(disp, cx - 12, cy - 7, cy + 7, fg);
        drawMiniSlot(disp, cx - 4, cy - 3, 8, 7, fg);
        disp->drawCharAscii(cx + 6, cy - 4, 'd', 8, fg, flint::gfx::Color::None);
        disp->drawCharAscii(cx + 11, cy - 4, 'x', 8, fg, flint::gfx::Color::None);
        break;
    case NAT_TMPL_DIFF:
        disp->drawCharAscii(cx - 11, cy - 8, 'd', 8, fg, flint::gfx::Color::None);
        disp->drawHLine(cx - 14, cx - 3, cy, fg);
        disp->drawCharAscii(cx - 14, cy + 2, 'd', 8, fg, flint::gfx::Color::None);
        disp->drawCharAscii(cx - 8, cy + 2, 'x', 8, fg, flint::gfx::Color::None);
        drawNatParen(disp, cx, cy - 5, 11, 0, false, fg);
        drawMiniSlot(disp, cx + 4, cy - 3, 7, 7, fg);
        drawNatParen(disp, cx + 12, cy - 5, 11, 0, true, fg);
        break;
    case NAT_TMPL_SUM:
        drawNatBigOp(disp, cx - 12, cy - 6, 9, 12, false, fg);
        drawMiniSlot(disp, cx - 10, cy - 11, 5, 4, fg);
        drawMiniSlot(disp, cx - 10, cy + 7, 5, 4, fg);
        drawMiniSlot(disp, cx + 1, cy - 3, 9, 7, fg);
        break;
    case NAT_TMPL_PROD:
        drawNatBigOp(disp, cx - 12, cy - 6, 9, 12, true, fg);
        drawMiniSlot(disp, cx - 10, cy - 11, 5, 4, fg);
        drawMiniSlot(disp, cx - 10, cy + 7, 5, 4, fg);
        drawMiniSlot(disp, cx + 1, cy - 3, 9, 7, fg);
        break;
    case NAT_TMPL_LIMIT:
        drawNatLit(disp, cx - 16, cy - 7, "lim", 8, fg);
        drawMiniSlot(disp, cx - 16, cy + 2, 5, 5, fg);
        drawNatSymGlyph(disp, cx - 10, cy + 7, NAT_SYM_ARROW, true, fg);
        drawMiniSlot(disp, cx - 3, cy + 2, 5, 5, fg);
        drawMiniSlot(disp, cx + 6, cy - 5, 8, 7, fg);
        break;
    case NAT_TMPL_LOGB:
        drawNatLit(disp, cx - 18, cy - 5, "log", 8, fg);
        drawMiniSlot(disp, cx, cy, 5, 5, fg);
        drawNatParen(disp, cx + 6, cy - 5, 10, 0, false, fg);
        drawMiniSlot(disp, cx + 10, cy - 3, 6, 6, fg);
        drawNatParen(disp, cx + 16, cy - 5, 10, 0, true, fg);
        break;
    case NAT_TMPL_MAT22:
        drawNatParen(disp, cx - 12, cy - 7, 15, 1, false, fg);
        drawMiniSlot(disp, cx - 7, cy - 6, 6, 5, fg);
        drawMiniSlot(disp, cx + 2, cy - 6, 6, 5, fg);
        drawMiniSlot(disp, cx - 7, cy + 1, 6, 5, fg);
        drawMiniSlot(disp, cx + 2, cy + 1, 6, 5, fg);
        drawNatParen(disp, cx + 9, cy - 7, 15, 1, true, fg);
        break;
    default:
        break;
    }
}
