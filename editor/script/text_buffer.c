#include "script/text_buffer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The text buffer (text_buffer.h): one flat array of bytes, a lazily rebuilt index of line
// starts, and a list of edits for undo. Scripts are small, so moving bytes on each edit is fine.

typedef enum { K_OTHER, K_TYPE, K_BACK, K_DEL } Kind;

typedef struct {
    size_t pos;
    char  *del, *ins;                // removed and inserted bytes
    size_t del_n, ins_n;
    size_t cur0, anc0, cur1, anc1;   // the selection before and after
    unsigned step;
    Kind kind;
} Rec;

struct TextBuffer {
    char  *s;
    size_t n, cap;
    size_t cur, anc;
    unsigned version;
    size_t *lines;                   // where each line starts
    int    line_n, line_cap;
    bool   lines_ok;
    Rec   *recs;
    int    rec_n, rec_cap, applied;  // applied: recs[0..applied) are in the text
    int    saved;                    // applied when saved; -1: that text is gone
    unsigned next_step, open_step;
    int    depth;
    bool   brk;                      // the next edit starts a new step
    char   unit[8];
};

static void *grow(void *p, size_t *cap, size_t need, size_t item) {
    if (need <= *cap) return p;
    size_t c = *cap ? *cap : 16;
    while (c < need) c *= 2;
    void *q = realloc(p, c * item);
    if (!q) abort();
    *cap = c;
    return q;
}

static char *dup_bytes(const char *s, size_t n) {
    char *d = malloc(n + 1);
    if (!d) abort();
    if (n) memcpy(d, s, n);
    d[n] = 0;
    return d;
}

TextBuffer *TextBuffer_Create(void) {
    TextBuffer *b = calloc(1, sizeof *b);
    if (!b) abort();
    b->s = grow(NULL, &b->cap, 1, 1);
    b->s[0] = 0;
    strcpy(b->unit, "    ");
    return b;
}

static void free_recs(TextBuffer *b, int from) {
    for (int i = from; i < b->rec_n; i++) { free(b->recs[i].del); free(b->recs[i].ins); }
    b->rec_n = from;
    if (b->applied > from) b->applied = from;
}

void TextBuffer_Free(TextBuffer *b) {
    if (!b) return;
    free_recs(b, 0);
    free(b->recs);
    free(b->lines);
    free(b->s);
    free(b);
}

const char *TextBuffer_Text(const TextBuffer *b) { return b->s; }
size_t TextBuffer_Length(const TextBuffer *b) { return b->n; }
unsigned TextBuffer_Version(const TextBuffer *b) { return b->version; }

static void raw_replace(TextBuffer *b, size_t pos, size_t del_n, const char *ins, size_t ins_n) {
    size_t n = b->n - del_n + ins_n;
    b->s = grow(b->s, &b->cap, n + 1, 1);
    memmove(b->s + pos + ins_n, b->s + pos + del_n, b->n - pos - del_n + 1);   // with the NUL
    if (ins_n) memcpy(b->s + pos, ins, ins_n);
    b->n = n;
    b->version++;
    b->lines_ok = false;
}

void TextBuffer_SetText(TextBuffer *b, const char *text, size_t len) {
    free_recs(b, 0);
    raw_replace(b, 0, b->n, text ? text : "", text ? len : 0);
    b->cur = b->anc = 0;
    b->saved = 0;
    b->depth = 0;
    b->brk = true;
}

// ---------- Lines ----------

static void index_lines(TextBuffer *b) {
    if (b->lines_ok) return;
    b->line_n = 0;
    size_t cap = (size_t)b->line_cap;
    b->lines = grow(b->lines, &cap, 1, sizeof *b->lines);
    b->lines[b->line_n++] = 0;
    for (const char *p = b->s; (p = memchr(p, '\n', b->n - (size_t)(p - b->s))) != NULL; p++) {
        b->lines = grow(b->lines, &cap, (size_t)b->line_n + 1, sizeof *b->lines);
        b->lines[b->line_n++] = (size_t)(p - b->s) + 1;
    }
    b->line_cap = (int)cap;
    b->lines_ok = true;
}

int TextBuffer_LineCount(TextBuffer *b) { index_lines(b); return b->line_n; }

size_t TextBuffer_LineStart(TextBuffer *b, int line) {
    index_lines(b);
    if (line < 0) line = 0;
    if (line >= b->line_n) line = b->line_n - 1;
    return b->lines[line];
}

size_t TextBuffer_LineEnd(TextBuffer *b, int line) {
    index_lines(b);
    if (line < 0) line = 0;
    if (line >= b->line_n - 1) return b->n;
    return b->lines[line + 1] - 1;
}

int TextBuffer_LineOf(TextBuffer *b, size_t pos) {
    index_lines(b);
    int lo = 0, hi = b->line_n - 1;
    while (lo < hi) {                                   // the last start <= pos
        int mid = (lo + hi + 1) / 2;
        if (b->lines[mid] <= pos) lo = mid; else hi = mid - 1;
    }
    return lo;
}

// ---------- Characters and words ----------

static bool cont(unsigned char c) { return (c & 0xC0) == 0x80; }

static size_t boundary(const TextBuffer *b, size_t pos) {
    if (pos > b->n) pos = b->n;
    while (pos > 0 && pos < b->n && cont((unsigned char)b->s[pos])) pos--;
    return pos;
}

size_t TextBuffer_PrevChar(const TextBuffer *b, size_t pos) {
    if (pos > b->n) pos = b->n;
    if (pos == 0) return 0;
    pos--;
    while (pos > 0 && cont((unsigned char)b->s[pos])) pos--;
    return pos;
}

size_t TextBuffer_NextChar(const TextBuffer *b, size_t pos) {
    if (pos >= b->n) return b->n;
    pos++;
    while (pos < b->n && cont((unsigned char)b->s[pos])) pos++;
    return pos;
}

enum { C_SPACE, C_WORD, C_PUNCT, C_NEWLINE };

static int cls(char ch) {
    unsigned char c = (unsigned char)ch;
    if (c == '\n') return C_NEWLINE;
    if (c == ' ' || c == '\t' || c == '\r') return C_SPACE;
    if (c >= 0x80 || c == '_' || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) return C_WORD;
    return C_PUNCT;
}

size_t TextBuffer_WordLeft(const TextBuffer *b, size_t pos) {
    size_t p = pos > b->n ? b->n : pos;
    while (p > 0 && cls(b->s[p - 1]) == C_SPACE) p--;
    if (p == 0) return 0;
    if (b->s[p - 1] == '\n') return p == pos ? p - 1 : p;
    int c = cls(b->s[p - 1]);
    while (p > 0 && cls(b->s[p - 1]) == c) p--;
    return p;
}

size_t TextBuffer_WordRight(const TextBuffer *b, size_t pos) {
    size_t p = pos;
    if (p >= b->n) return b->n;
    if (b->s[p] == '\n') return p + 1;
    int c = cls(b->s[p]);
    if (c != C_SPACE) while (p < b->n && cls(b->s[p]) == c) p++;
    while (p < b->n && cls(b->s[p]) == C_SPACE) p++;
    return p;
}

// ---------- Cursor and selection ----------

size_t TextBuffer_Cursor(const TextBuffer *b) { return b->cur; }
size_t TextBuffer_Anchor(const TextBuffer *b) { return b->anc; }
bool TextBuffer_HasSelection(const TextBuffer *b) { return b->cur != b->anc; }

void TextBuffer_Selection(const TextBuffer *b, size_t *from, size_t *to) {
    *from = b->cur < b->anc ? b->cur : b->anc;
    *to = b->cur < b->anc ? b->anc : b->cur;
}

// Without ending the undo step (edits move the cursor themselves)
static void set_sel(TextBuffer *b, size_t anc, size_t cur) {
    b->anc = boundary(b, anc);
    b->cur = boundary(b, cur);
}

void TextBuffer_SetCursor(TextBuffer *b, size_t pos, bool extend) {
    b->cur = boundary(b, pos);
    if (!extend) b->anc = b->cur;
    b->brk = true;
}

void TextBuffer_Select(TextBuffer *b, size_t anchor, size_t cursor) {
    set_sel(b, anchor, cursor);
    b->brk = true;
}

char *TextBuffer_Copy(const TextBuffer *b, size_t from, size_t to) {
    if (to > b->n) to = b->n;
    if (from > to) from = to;
    return dup_bytes(b->s + from, to - from);
}

void TextBuffer_SelectAll(TextBuffer *b) { TextBuffer_Select(b, 0, b->n); }

void TextBuffer_SelectWord(TextBuffer *b, size_t pos) {
    pos = boundary(b, pos);
    if (pos >= b->n || b->s[pos] == '\n') {
        if (pos == 0 || b->s[pos - 1] == '\n') { TextBuffer_Select(b, pos, pos); return; }
        pos = TextBuffer_PrevChar(b, pos);
    }
    int c = cls(b->s[pos]);
    size_t a = pos, z = pos;
    while (a > 0 && cls(b->s[a - 1]) == c) a--;
    while (z < b->n && cls(b->s[z]) == c) z++;
    TextBuffer_Select(b, a, z);
}

void TextBuffer_SelectLine(TextBuffer *b, int line) {
    size_t a = TextBuffer_LineStart(b, line);
    size_t z = line + 1 < TextBuffer_LineCount(b) ? TextBuffer_LineStart(b, line + 1) : b->n;
    TextBuffer_Select(b, a, z);
}

static size_t first_nonblank(TextBuffer *b, int line) {
    size_t p = TextBuffer_LineStart(b, line), end = TextBuffer_LineEnd(b, line);
    while (p < end && (b->s[p] == ' ' || b->s[p] == '\t')) p++;
    return p;
}

void TextBuffer_Move(TextBuffer *b, TextMove m, bool extend) {
    size_t from, to, pos = b->cur;
    TextBuffer_Selection(b, &from, &to);
    int line = TextBuffer_LineOf(b, b->cur);
    switch (m) {
    case TEXT_LEFT:  pos = !extend && from != to ? from : TextBuffer_PrevChar(b, b->cur); break;
    case TEXT_RIGHT: pos = !extend && from != to ? to : TextBuffer_NextChar(b, b->cur); break;
    case TEXT_WORD_LEFT:  pos = TextBuffer_WordLeft(b, b->cur); break;
    case TEXT_WORD_RIGHT: pos = TextBuffer_WordRight(b, b->cur); break;
    case TEXT_HOME: {
        size_t text = first_nonblank(b, line);
        pos = b->cur == text ? TextBuffer_LineStart(b, line) : text;
        break;
    }
    case TEXT_END:       pos = TextBuffer_LineEnd(b, line); break;
    case TEXT_DOC_START: pos = 0; break;
    case TEXT_DOC_END:   pos = b->n; break;
    }
    TextBuffer_SetCursor(b, pos, extend);
}

// ---------- Edits and undo ----------

static bool is_blank(char c) { return c == ' ' || c == '\t'; }

// Typing a space right after a word starts a new step
static bool word_break(const Rec *prev, const char *ins, size_t ins_n) {
    if (memchr(ins, '\n', ins_n)) return true;
    return is_blank(ins[0]) && prev->ins_n && !is_blank(prev->ins[prev->ins_n - 1]);
}

static void edit(TextBuffer *b, size_t pos, size_t del_n, const char *ins, size_t ins_n, Kind kind) {
    if (del_n == 0 && ins_n == 0) return;
    size_t cur0 = b->cur, anc0 = b->anc, after = pos + ins_n;
    Rec *prev = b->applied > 0 && b->applied == b->rec_n && !b->brk && b->depth == 0 && b->saved != b->applied
                ? &b->recs[b->applied - 1] : NULL;
    if (prev && prev->kind == kind) {
        bool join = false;
        if (kind == K_TYPE && del_n == 0 && pos == prev->pos + prev->ins_n && !word_break(prev, ins, ins_n)) {
            prev->ins = realloc(prev->ins, prev->ins_n + ins_n + 1);
            if (!prev->ins) abort();
            memcpy(prev->ins + prev->ins_n, ins, ins_n);
            prev->ins[prev->ins_n += ins_n] = 0;
            join = true;
        } else if (kind == K_BACK && ins_n == 0 && pos + del_n == prev->pos) {
            char *d = malloc(prev->del_n + del_n + 1);
            if (!d) abort();
            memcpy(d, b->s + pos, del_n);
            memcpy(d + del_n, prev->del, prev->del_n + 1);
            free(prev->del);
            prev->del = d;
            prev->del_n += del_n;
            prev->pos = pos;
            join = true;
        } else if (kind == K_DEL && ins_n == 0 && pos == prev->pos) {
            prev->del = realloc(prev->del, prev->del_n + del_n + 1);
            if (!prev->del) abort();
            memcpy(prev->del + prev->del_n, b->s + pos, del_n);
            prev->del[prev->del_n += del_n] = 0;
            join = true;
        }
        if (join) {
            raw_replace(b, pos, del_n, ins, ins_n);
            b->cur = b->anc = after;
            prev->cur1 = prev->anc1 = after;
            return;
        }
    }
    if (b->saved > b->applied) b->saved = -1;        // the redo steps that led there are dropped
    free_recs(b, b->applied);
    size_t cap = (size_t)b->rec_cap;
    b->recs = grow(b->recs, &cap, (size_t)b->rec_n + 1, sizeof *b->recs);
    b->rec_cap = (int)cap;
    Rec *r = &b->recs[b->rec_n++];
    *r = (Rec){ .pos = pos, .del = dup_bytes(b->s + pos, del_n), .del_n = del_n, .ins = dup_bytes(ins, ins_n), .ins_n = ins_n,
                .cur0 = cur0, .anc0 = anc0, .cur1 = after, .anc1 = after,
                .step = b->depth > 0 ? b->open_step : ++b->next_step, .kind = kind };
    b->applied = b->rec_n;
    raw_replace(b, pos, del_n, ins, ins_n);
    b->cur = b->anc = after;
    b->brk = false;
}

void TextBuffer_BeginStep(TextBuffer *b) {
    if (b->depth++ == 0) b->open_step = ++b->next_step;
}

void TextBuffer_EndStep(TextBuffer *b) {
    if (b->depth == 0 || --b->depth > 0) return;
    if (b->applied > 0 && b->recs[b->applied - 1].step == b->open_step) {
        b->recs[b->applied - 1].cur1 = b->cur;       // redo puts the selection back as it ends
        b->recs[b->applied - 1].anc1 = b->anc;
    }
    b->brk = true;
}

void TextBuffer_BreakUndo(TextBuffer *b) { b->brk = true; }
bool TextBuffer_CanUndo(const TextBuffer *b) { return b->applied > 0 && b->depth == 0; }
bool TextBuffer_CanRedo(const TextBuffer *b) { return b->applied < b->rec_n && b->depth == 0; }

bool TextBuffer_Undo(TextBuffer *b) {
    if (!TextBuffer_CanUndo(b)) return false;
    unsigned step = b->recs[b->applied - 1].step;
    const Rec *first = NULL;
    while (b->applied > 0 && b->recs[b->applied - 1].step == step) {
        const Rec *r = &b->recs[--b->applied];
        raw_replace(b, r->pos, r->ins_n, r->del, r->del_n);
        first = r;
    }
    set_sel(b, first->anc0, first->cur0);
    b->brk = true;
    return true;
}

bool TextBuffer_Redo(TextBuffer *b) {
    if (!TextBuffer_CanRedo(b)) return false;
    unsigned step = b->recs[b->applied].step;
    const Rec *last = NULL;
    while (b->applied < b->rec_n && b->recs[b->applied].step == step) {
        const Rec *r = &b->recs[b->applied++];
        raw_replace(b, r->pos, r->del_n, r->ins, r->ins_n);
        last = r;
    }
    set_sel(b, last->anc1, last->cur1);
    b->brk = true;
    return true;
}

void TextBuffer_MarkSaved(TextBuffer *b) { b->saved = b->applied; b->brk = true; }
bool TextBuffer_Modified(const TextBuffer *b) { return b->saved != b->applied; }

// ---------- Editing ----------

void TextBuffer_SetIndentUnit(TextBuffer *b, const char *unit) {
    if (!unit || !unit[0] || strlen(unit) >= sizeof b->unit) unit = "    ";
    strcpy(b->unit, unit);
}

const char *TextBuffer_IndentUnit(const TextBuffer *b) { return b->unit; }

void TextBuffer_GuessIndent(TextBuffer *b) {
    int tabs = 0, spaces = 0;
    for (size_t p = 0; p < b->n; p++) {
        if (p != 0 && b->s[p - 1] != '\n') continue;
        if (b->s[p] == '\t') tabs++;
        else if (b->s[p] == ' ' && p + 1 < b->n && b->s[p + 1] == ' ') spaces++;
    }
    TextBuffer_SetIndentUnit(b, tabs > spaces ? "\t" : "    ");
}

static void replace_selection(TextBuffer *b, const char *text, Kind kind) {
    size_t from, to;
    TextBuffer_Selection(b, &from, &to);
    edit(b, from, to - from, text, strlen(text), kind);
}

void TextBuffer_Type(TextBuffer *b, const char *text) { replace_selection(b, text, K_TYPE); }
void TextBuffer_Insert(TextBuffer *b, const char *text) { replace_selection(b, text, K_OTHER); b->brk = true; }

void TextBuffer_Replace(TextBuffer *b, size_t from, size_t to, const char *text) {
    from = boundary(b, from);
    to = boundary(b, to);
    if (to < from) { size_t t = from; from = to; to = t; }
    edit(b, from, to - from, text, strlen(text), K_OTHER);
    b->brk = true;
}

void TextBuffer_Backspace(TextBuffer *b, bool word) {
    size_t from, to;
    TextBuffer_Selection(b, &from, &to);
    if (from != to) { edit(b, from, to - from, "", 0, K_OTHER); b->brk = true; return; }
    if (b->cur == 0) return;
    size_t start = word ? TextBuffer_WordLeft(b, b->cur) : TextBuffer_PrevChar(b, b->cur);
    // In an indent of spaces, back to the previous indent stop
    size_t ls = TextBuffer_LineStart(b, TextBuffer_LineOf(b, b->cur)), w = strlen(b->unit);
    if (!word && b->unit[0] == ' ' && b->cur > ls) {
        size_t p = ls;
        while (p < b->cur && b->s[p] == ' ') p++;
        if (p == b->cur) {
            size_t col = b->cur - ls, back = col % w ? col % w : w;
            start = b->cur - back;
        }
    }
    edit(b, start, b->cur - start, "", 0, K_BACK);
}

void TextBuffer_Delete(TextBuffer *b, bool word) {
    size_t from, to;
    TextBuffer_Selection(b, &from, &to);
    if (from != to) { edit(b, from, to - from, "", 0, K_OTHER); b->brk = true; return; }
    if (b->cur >= b->n) return;
    size_t end = word ? TextBuffer_WordRight(b, b->cur) : TextBuffer_NextChar(b, b->cur);
    edit(b, b->cur, end - b->cur, "", 0, K_DEL);
}

static bool ends_with_word(const char *s, size_t n, const char *w) {
    size_t k = strlen(w);
    if (n < k || memcmp(s + n - k, w, k) != 0) return false;
    return n == k || cls(s[n - k - 1]) != C_WORD;
}

static bool has_word(const char *s, size_t n, const char *w) {
    size_t k = strlen(w);
    for (size_t i = 0; i + k <= n; i++)
        if (memcmp(s + i, w, k) == 0 && (i == 0 || cls(s[i - 1]) != C_WORD) && (i + k == n || cls(s[i + k]) != C_WORD))
            return true;
    return false;
}

// The text before the cursor opens a block, in Lua, JavaScript or Python
static bool opens_block(const char *s, size_t n) {
    while (n > 0 && (is_blank(s[n - 1]) || s[n - 1] == '\r')) n--;
    if (n == 0) return false;
    char last = s[n - 1];
    if (last == '{' || last == '(' || last == '[') return true;
    if (last == ':') return n < 2 || s[n - 2] != ':';                                   // (not Lua's ::label::)
    if (ends_with_word(s, n, "then") || ends_with_word(s, n, "do") || ends_with_word(s, n, "else") ||
        ends_with_word(s, n, "repeat")) return true;
    return last == ')' && has_word(s, n, "function");
}

void TextBuffer_Newline(TextBuffer *b) {
    size_t from, to;
    TextBuffer_Selection(b, &from, &to);
    size_t ls = TextBuffer_LineStart(b, TextBuffer_LineOf(b, from)), p = ls;
    while (p < from && is_blank(b->s[p])) p++;
    size_t indent = p - ls, unit = strlen(b->unit);
    bool more = opens_block(b->s + ls, from - ls);
    char *text = malloc(indent + unit + 2);
    if (!text) abort();
    text[0] = '\n';
    memcpy(text + 1, b->s + ls, indent);
    size_t n = 1 + indent;
    if (more) { memcpy(text + n, b->unit, unit); n += unit; }
    text[n] = 0;
    edit(b, from, to - from, text, n, K_OTHER);
    free(text);
    b->brk = true;
}

// Where a position ends up after bytes [at, at+removed) became 'added' bytes
static size_t shift(size_t p, size_t at, size_t removed, size_t added) {
    if (p <= at) return p;
    if (p >= at + removed) return p - removed + added;
    return at + added;
}

// The lines a command acts on: the selection's, without a last line it only touches at its start
static void line_range(TextBuffer *b, int *l0, int *l1) {
    size_t from, to;
    TextBuffer_Selection(b, &from, &to);
    *l0 = TextBuffer_LineOf(b, from);
    *l1 = TextBuffer_LineOf(b, to);
    if (to > from && *l1 > *l0 && to == TextBuffer_LineStart(b, *l1)) (*l1)--;
}

// An edit that keeps the selection where it was in the text. Text inserted right at a
// position inside a line goes before it (a comment mark before the cursor); at a line's
// start, after it (a selection of whole lines keeps them whole).
static void edit_keep(TextBuffer *b, size_t pos, size_t del_n, const char *ins, size_t ins_n) {
    size_t cur = shift(b->cur, pos, del_n, ins_n), anc = shift(b->anc, pos, del_n, ins_n);
    bool line_start = pos == 0 || b->s[pos - 1] == '\n';
    if (del_n == 0 && !line_start) {
        if (b->cur == pos) cur += ins_n;
        if (b->anc == pos) anc += ins_n;
    }
    edit(b, pos, del_n, ins, ins_n, K_OTHER);
    set_sel(b, anc, cur);
}

static size_t unindent_width(TextBuffer *b, size_t ls) {
    if (ls < b->n && b->s[ls] == '\t') return 1;
    size_t n = 0;
    while (n < 4 && ls + n < b->n && b->s[ls + n] == ' ') n++;
    return n;
}

void TextBuffer_Indent(TextBuffer *b, bool out) {
    int l0, l1;
    line_range(b, &l0, &l1);
    if (l0 == l1 && !out) { TextBuffer_Insert(b, b->unit); return; }
    TextBuffer_BeginStep(b);
    for (int l = l1; l >= l0; l--) {
        size_t ls = TextBuffer_LineStart(b, l);
        if (out) {
            size_t w = unindent_width(b, ls);
            if (w) edit_keep(b, ls, w, "", 0);
        } else if (TextBuffer_LineEnd(b, l) > ls) {
            edit_keep(b, ls, 0, b->unit, strlen(b->unit));
        }
    }
    if (l0 != l1) {
        size_t from = TextBuffer_LineStart(b, l0), to = TextBuffer_LineEnd(b, l1);
        if (b->cur >= b->anc) set_sel(b, from, to); else set_sel(b, to, from);
    }
    TextBuffer_EndStep(b);
}

void TextBuffer_ToggleComment(TextBuffer *b, const char *prefix) {
    int l0, l1;
    line_range(b, &l0, &l1);
    size_t plen = strlen(prefix), min_ws = (size_t)-1;
    bool all = true, any = false;
    for (int l = l0; l <= l1; l++) {
        size_t ls = TextBuffer_LineStart(b, l), text = first_nonblank(b, l);
        if (text == TextBuffer_LineEnd(b, l)) continue;           // blank
        any = true;
        if (text - ls < min_ws) min_ws = text - ls;
        if (TextBuffer_LineEnd(b, l) - text < plen || memcmp(b->s + text, prefix, plen) != 0) all = false;
    }
    if (!any) return;
    char with[16];
    size_t wlen = (size_t)snprintf(with, sizeof with, "%s ", prefix);
    TextBuffer_BeginStep(b);
    for (int l = l1; l >= l0; l--) {
        size_t ls = TextBuffer_LineStart(b, l), text = first_nonblank(b, l), end = TextBuffer_LineEnd(b, l);
        if (text == end) continue;
        if (all) {
            size_t n = plen + (text + plen < end && b->s[text + plen] == ' ' ? 1 : 0);
            edit_keep(b, text, n, "", 0);
        } else {
            edit_keep(b, ls + min_ws, 0, with, wlen);
        }
    }
    TextBuffer_EndStep(b);
}

void TextBuffer_DuplicateLines(TextBuffer *b) {
    int l0, l1;
    line_range(b, &l0, &l1);
    size_t a = TextBuffer_LineStart(b, l0), z = TextBuffer_LineEnd(b, l1), n = z - a;
    char *text = malloc(n + 2);
    if (!text) abort();
    text[0] = '\n';
    memcpy(text + 1, b->s + a, n);
    text[n + 1] = 0;
    size_t cur = b->cur, anc = b->anc;
    edit(b, z, 0, text, n + 1, K_OTHER);
    free(text);
    set_sel(b, anc + n + 1, cur + n + 1);            // on the copy
    b->brk = true;
}

// ---------- Find and replace ----------

static char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c; }

static bool match_at(const TextBuffer *b, size_t p, const char *needle, size_t m, bool match_case) {
    if (p + m > b->n) return false;
    if (match_case) return memcmp(b->s + p, needle, m) == 0;
    for (size_t i = 0; i < m; i++) if (lower(b->s[p + i]) != lower(needle[i])) return false;
    return true;
}

bool TextBuffer_Find(const TextBuffer *b, const char *needle, size_t from, bool forward, bool match_case, size_t *at) {
    size_t m = needle ? strlen(needle) : 0;
    if (m == 0 || m > b->n) return false;
    size_t last = b->n - m;                          // the last place a match can start
    if (from > b->n) from = b->n;
    if (forward) {
        for (size_t p = from; p <= last; p++) if (match_at(b, p, needle, m, match_case)) { *at = p; return true; }
        for (size_t p = 0; p < from && p <= last; p++) if (match_at(b, p, needle, m, match_case)) { *at = p; return true; }
    } else {
        for (size_t p = from < last + 1 ? from : last + 1; p-- > 0;) if (match_at(b, p, needle, m, match_case)) { *at = p; return true; }
        for (size_t p = last + 1; p-- > from;) if (match_at(b, p, needle, m, match_case)) { *at = p; return true; }
    }
    return false;
}

int TextBuffer_ReplaceAll(TextBuffer *b, const char *needle, const char *with, bool match_case) {
    size_t m = needle ? strlen(needle) : 0, w = with ? strlen(with) : 0;
    if (m == 0) return 0;
    size_t first = (size_t)-1, end = 0, out_n = 0, cap = 0;
    char *out = NULL;
    int count = 0;
    for (size_t p = 0; p + m <= b->n;) {
        if (!match_at(b, p, needle, m, match_case)) { p++; continue; }
        if (count == 0) first = p;
        else {                                       // the text between the matches
            out = grow(out, &cap, out_n + (p - end) + 1, 1);
            memcpy(out + out_n, b->s + end, p - end);
            out_n += p - end;
        }
        out = grow(out, &cap, out_n + w + 1, 1);
        if (w) memcpy(out + out_n, with, w);
        out_n += w;
        end = p + m;
        p = end;
        count++;
    }
    if (count) {
        size_t cur = b->cur;
        edit(b, first, end - first, out, out_n, K_OTHER);
        size_t at = cur <= first ? cur : cur >= end ? cur - (end - first) + out_n : first + out_n;
        set_sel(b, at, at);
        b->brk = true;
    }
    free(out);
    return count;
}
