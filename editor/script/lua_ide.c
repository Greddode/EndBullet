#include "script/lua_ide.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------- Tokens ----------

typedef enum { T_NAME, T_KEYWORD, T_NUMBER, T_STRING, T_OP, T_EOF } TokKind;
typedef struct { int off, len, line; TokKind kind; } Tok;

static const char *const keywords[] = {
    "and", "break", "do", "else", "elseif", "end", "false", "for", "function", "goto", "if", "in", "local",
    "nil", "not", "or", "repeat", "return", "then", "true", "until", "while", NULL };

bool LuaIde_IsKeyword(const char *s) {
    for (int i = 0; keywords[i]; i++) if (strcmp(s, keywords[i]) == 0) return true;
    return false;
}
bool LuaIde_ValidName(const char *s) {
    if (!(isalpha((unsigned char)s[0]) || s[0] == '_')) return false;
    for (const char *p = s; *p; p++) if (!(isalnum((unsigned char)*p) || *p == '_')) return false;
    return !LuaIde_IsKeyword(s);
}

// Lua's own library: what a script can use with no help from the engine
static const char *const lua_globals[] = {
    "assert", "collectgarbage", "dofile", "error", "getmetatable", "ipairs", "load", "loadfile", "next", "pairs", "pcall", "print",
    "rawequal", "rawget", "rawlen", "rawset", "require", "select", "setmetatable", "tonumber", "tostring", "type", "xpcall",
    "_G", "_VERSION", "string", "table", "math", "io", "os", "utf8", "coroutine", "debug", "package", NULL };

// Signatures of the library's tables, "table.name(args)"
static const char *const lua_members[] = {
    "string.byte(s, i?, j?)", "string.char(...)", "string.find(s, pattern, init?, plain?)", "string.format(format, ...)",
    "string.gmatch(s, pattern)", "string.gsub(s, pattern, repl, n?)", "string.len(s)", "string.lower(s)", "string.match(s, pattern, init?)",
    "string.rep(s, n, sep?)", "string.reverse(s)", "string.sub(s, i, j?)", "string.upper(s)",
    "table.concat(list, sep?, i?, j?)", "table.insert(list, pos?, value)", "table.move(a1, f, e, t, a2?)", "table.pack(...)",
    "table.remove(list, pos?)", "table.sort(list, comp?)", "table.unpack(list, i?, j?)",
    "math.abs(x)", "math.acos(x)", "math.asin(x)", "math.atan(y, x?)", "math.ceil(x)", "math.cos(x)", "math.deg(x)", "math.exp(x)",
    "math.floor(x)", "math.fmod(x, y)", "math.huge", "math.log(x, base?)", "math.max(x, ...)", "math.maxinteger", "math.min(x, ...)",
    "math.mininteger", "math.modf(x)", "math.pi", "math.rad(x)", "math.random(m?, n?)", "math.randomseed(x?)", "math.sin(x)",
    "math.sqrt(x)", "math.tan(x)", "math.tointeger(x)", "math.type(x)", "math.ult(m, n)",
    "os.clock()", "os.date(format?, time?)", "os.difftime(t2, t1)", "os.getenv(name)", "os.time(t?)",
    "utf8.char(...)", "utf8.codepoint(s, i?, j?)", "utf8.len(s, i?, j?)", "utf8.offset(s, n, i?)",
    "coroutine.create(f)", "coroutine.isyieldable()", "coroutine.resume(co, ...)", "coroutine.running()", "coroutine.status(co)",
    "coroutine.wrap(f)", "coroutine.yield(...)",
    NULL };

static bool in_list(const char *const *list, const char *s) {
    for (int i = 0; list[i]; i++) if (strcmp(list[i], s) == 0) return true;
    return false;
}

typedef struct { Tok *v; int n, cap; } Toks;

static void push_tok(Toks *t, int off, int len, int line, TokKind kind) {
    if (t->n == t->cap) { t->cap = t->cap ? t->cap * 2 : 1024; t->v = realloc(t->v, (size_t)t->cap * sizeof *t->v); }
    t->v[t->n++] = (Tok){ off, len, line, kind };
}

// [==[ ... ]==] starting at i (on the first '['): its level, or -1
static int long_level(const char *s, int n, int i) {
    if (i >= n || s[i] != '[') return -1;
    int k = i + 1, level = 0;
    while (k < n && s[k] == '=') { level++; k++; }
    return k < n && s[k] == '[' ? level : -1;
}
static int long_end(const char *s, int n, int i, int level, int *lines) {    // after the closing bracket
    int k = i + level + 2;
    for (; k < n; k++) {
        if (s[k] == '\n') (*lines)++;
        if (s[k] == ']') {
            int m = k + 1, l = 0;
            while (m < n && s[m] == '=') { l++; m++; }
            if (l == level && m < n && s[m] == ']') return m + 1;
        }
    }
    return n;
}

static void tokenize(const char *s, int n, Toks *t, int lang) {
    int i = 0, line = 1;
    while (i < n) {
        char c = s[i];
        if (c == '\n') { line++; i++; continue; }
        if (isspace((unsigned char)c)) { i++; continue; }
        if (lang == LUAIDE_JS && c == '/' && i + 1 < n && (s[i + 1] == '/' || s[i + 1] == '*')) {
            if (s[i + 1] == '/') { while (i < n && s[i] != '\n') i++; }
            else { i += 2; while (i + 1 < n && !(s[i] == '*' && s[i + 1] == '/')) { if (s[i] == '\n') line++; i++; } i = i + 2 < n ? i + 2 : n; }
            continue;
        }
        if (lang == LUAIDE_PYTHON && c == '#') { while (i < n && s[i] != '\n') i++; continue; }
        if (lang == LUAIDE_PYTHON && (c == '"' || c == '\'') && i + 2 < n && s[i + 1] == c && s[i + 2] == c) {     // a triple-quoted text
            int st = i, sl = line;
            i += 3;
            while (i + 2 < n && !(s[i] == c && s[i + 1] == c && s[i + 2] == c)) { if (s[i] == '\n') line++; i++; }
            i = i + 3 <= n ? i + 3 : n;
            push_tok(t, st, i - st, sl, T_STRING);
            continue;
        }
        if (lang == LUAIDE_JS && c == '`') {
            int st = i, sl = line;
            i++;
            while (i < n && s[i] != '`') { if (s[i] == '\\') i++; else if (s[i] == '\n') line++; i++; }
            i = i < n ? i + 1 : n;
            push_tok(t, st, i - st, sl, T_STRING);
            continue;
        }
        if (lang == LUAIDE_LUA && c == '-' && i + 1 < n && s[i + 1] == '-') {
            int level = long_level(s, n, i + 2);
            if (level >= 0) i = long_end(s, n, i + 2, level, &line);
            else while (i < n && s[i] != '\n') i++;
            continue;
        }
        int start = i, startline = line;
        if (isalpha((unsigned char)c) || c == '_') {
            while (i < n && (isalnum((unsigned char)s[i]) || s[i] == '_')) i++;
            char word[32];
            int len = i - start;
            bool kw = false;
            if (lang == LUAIDE_LUA && len < (int)sizeof word) { memcpy(word, s + start, (size_t)len); word[len] = 0; kw = LuaIde_IsKeyword(word); }
            push_tok(t, start, len, startline, kw ? T_KEYWORD : T_NAME);
        } else if (isdigit((unsigned char)c) || (c == '.' && i + 1 < n && isdigit((unsigned char)s[i + 1]))) {
            bool hex = c == '0' && i + 1 < n && (s[i + 1] == 'x' || s[i + 1] == 'X');
            i++;
            while (i < n) {
                char d = s[i];
                if (isalnum((unsigned char)d) || d == '.' ) {
                    if (d == '.' && i + 1 < n && s[i + 1] == '.') break;           // 1..2
                    i++;
                } else if ((d == '+' || d == '-') && (s[i - 1] == 'e' || s[i - 1] == 'E') && !hex) i++;
                else if ((d == '+' || d == '-') && (s[i - 1] == 'p' || s[i - 1] == 'P')) i++;
                else break;
            }
            push_tok(t, start, i - start, startline, T_NUMBER);
        } else if (c == '"' || c == '\'') {
            i++;
            while (i < n && s[i] != c && s[i] != '\n') { if (s[i] == '\\' && i + 1 < n) { i++; if (s[i] == '\n') line++; } i++; }
            if (i < n && s[i] == c) i++;
            push_tok(t, start, i - start, startline, T_STRING);
        } else if (lang == LUAIDE_LUA && c == '[' && long_level(s, n, i) >= 0) {
            i = long_end(s, n, i, long_level(s, n, i), &line);
            push_tok(t, start, i - start, startline, T_STRING);
        } else {
            int len = 1;
            if (i + 2 < n && s[i] == '.' && s[i + 1] == '.' && s[i + 2] == '.') len = 3;
            else if (i + 1 < n) {
                char d = s[i + 1];
                if ((c == '=' || c == '~' || c == '<' || c == '>') && d == '=') len = 2;
                else if ((c == '.' && d == '.') || (c == ':' && d == ':') || (c == '/' && d == '/') || (c == '<' && d == '<') || (c == '>' && d == '>')) len = 2;
            }
            i += len;
            push_tok(t, start, len, startline, T_OP);
        }
    }
    push_tok(t, n, 0, line, T_EOF);
}

// ---------- The document ----------

#define NAME_MAX_LEN 64
typedef struct {
    char name[NAME_MAX_LEN];
    bool global;
    bool defined;                  // a global: assigned or defined in this text
    bool param, is_function;
    bool used;                     // read somewhere after its definition
    int  decl_off, decl_len;       // where it is defined (globals: the first place)
    int  scope_end;                // last byte where a local is visible
    char sig[160];                 // a function defined here: "name(a, b)"
    char type[48];                 // a class or record of the API it is known to hold, or ""
} Sym;

typedef struct { int off, len, sym; bool decl; } Occ;

struct LuaIdeDoc {
    const LuaApi *api;
    int text_len;
    Toks toks;
    Sym *syms; int sym_n, sym_cap;
    Occ *occ; int occ_n, occ_cap;
    LuaIdeDiag *diag; int diag_n, diag_cap;
    const char *text;
    int lang;
    char (*extra)[NAME_MAX_LEN]; int extra_n;    // globals other scripts of the project define
};

static int new_sym(LuaIdeDoc *d, const char *name, int len, bool global) {
    if (d->sym_n == d->sym_cap) { d->sym_cap = d->sym_cap ? d->sym_cap * 2 : 128; d->syms = realloc(d->syms, (size_t)d->sym_cap * sizeof *d->syms); }
    Sym *s = &d->syms[d->sym_n];
    memset(s, 0, sizeof *s);
    snprintf(s->name, sizeof s->name, "%.*s", len, name);
    s->global = global;
    s->decl_off = -1;
    s->scope_end = d->text_len;
    return d->sym_n++;
}
static void add_occ(LuaIdeDoc *d, int off, int len, int sym, bool decl) {
    if (d->occ_n == d->occ_cap) { d->occ_cap = d->occ_cap ? d->occ_cap * 2 : 512; d->occ = realloc(d->occ, (size_t)d->occ_cap * sizeof *d->occ); }
    d->occ[d->occ_n++] = (Occ){ off, len, sym, decl };
}
static void add_diag(LuaIdeDoc *d, int off, int len, int line, LuaIdeSeverity sev, const char *fmt, ...) __attribute__((format(printf, 6, 7)));
#include <stdarg.h>
static void add_diag(LuaIdeDoc *d, int off, int len, int line, LuaIdeSeverity sev, const char *fmt, ...) {
    if (d->diag_n == d->diag_cap) { d->diag_cap = d->diag_cap ? d->diag_cap * 2 : 32; d->diag = realloc(d->diag, (size_t)d->diag_cap * sizeof *d->diag); }
    LuaIdeDiag *g = &d->diag[d->diag_n++];
    g->offset = off; g->len = len; g->line = line; g->severity = sev;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g->message, sizeof g->message, fmt, ap);
    va_end(ap);
}

static bool tok_is(const LuaIdeDoc *d, int i, const char *s) {
    if (i < 0 || i >= d->toks.n) return false;
    const Tok *t = &d->toks.v[i];
    return t->kind != T_STRING && t->kind != T_NUMBER && t->len == (int)strlen(s) && memcmp(d->text + t->off, s, (size_t)t->len) == 0;
}
static bool tok_name(const LuaIdeDoc *d, int i) { return i >= 0 && i < d->toks.n && d->toks.v[i].kind == T_NAME; }
static void tok_text(const LuaIdeDoc *d, int i, char *out, int size) {
    const Tok *t = &d->toks.v[i];
    snprintf(out, (size_t)size, "%.*s", t->len, d->text + t->off);
}

// Edit distance, for "did you mean"
static int distance(const char *a, const char *b) {
    int la = (int)strlen(a), lb = (int)strlen(b);
    if (la > 40 || lb > 40 || abs(la - lb) > 3) return 99;
    int prev[42], cur[42];
    for (int j = 0; j <= lb; j++) prev[j] = j;
    for (int i = 1; i <= la; i++) {
        cur[0] = i;
        for (int j = 1; j <= lb; j++) {
            int cost = tolower((unsigned char)a[i - 1]) == tolower((unsigned char)b[j - 1]) ? 0 : 1;
            int v = prev[j - 1] + cost;
            if (prev[j] + 1 < v) v = prev[j] + 1;
            if (cur[j - 1] + 1 < v) v = cur[j - 1] + 1;
            cur[j] = v;
        }
        memcpy(prev, cur, sizeof prev);
    }
    return prev[lb];
}
static bool close_enough(const char *a, const char *b) {
    int lim = strlen(a) >= 6 ? 2 : 1;
    return distance(a, b) <= lim && strcmp(a, b) != 0;
}

// ---------- Scopes ----------

typedef struct { int first_local; } Block;

typedef struct {
    LuaIdeDoc *d;
    int locals[1024]; int local_n;
    Block blocks[256]; int block_n;
    int *pending_do; int pending_n;
} Walk;

static void push_block(Walk *w) { if (w->block_n < 256) w->blocks[w->block_n++].first_local = w->local_n; }
static void pop_block(Walk *w, int off) {
    if (w->block_n == 0) return;
    int first = w->blocks[--w->block_n].first_local;
    for (int i = first; i < w->local_n; i++) w->d->syms[w->locals[i]].scope_end = off;
    w->local_n = first;
}

static int find_local(Walk *w, const char *name) {
    for (int i = w->local_n - 1; i >= 0; i--) if (strcmp(w->d->syms[w->locals[i]].name, name) == 0) return w->locals[i];
    return -1;
}
static int find_global(LuaIdeDoc *d, const char *name) {
    for (int i = 0; i < d->sym_n; i++) if (d->syms[i].global && strcmp(d->syms[i].name, name) == 0) return i;
    return -1;
}

static int declare(Walk *w, int tok, bool param) {
    LuaIdeDoc *d = w->d;
    const Tok *t = &d->toks.v[tok];
    int s = new_sym(d, d->text + t->off, t->len, false);
    d->syms[s].decl_off = t->off; d->syms[s].decl_len = t->len; d->syms[s].param = param;
    add_occ(d, t->off, t->len, s, true);
    if (w->local_n < 1024) w->locals[w->local_n++] = s;
    return s;
}

// The API type a value of "A.b(...)", "f(...)" or "name" has, when it is a class or record: into out ("" if unknown)
static void infer_type(LuaIdeDoc *d, Walk *w, int i, char *out, int size) {
    out[0] = 0;
    if (!d->api || !tok_name(d, i)) return;
    char base[NAME_MAX_LEN], member[NAME_MAX_LEN];
    tok_text(d, i, base, sizeof base);
    if (find_local(w, base) >= 0) return;
    const LuaApiItem *it;
    LuaApiOwnerKind kind;
    if (tok_is(d, i + 1, ".") && tok_name(d, i + 2) && LuaApi_IsOwner(d->api, base, &kind)) {
        tok_text(d, i + 2, member, sizeof member);
        it = LuaApi_Find(d->api, base, member);
        if (it && it->is_function && !tok_is(d, i + 3, "(")) return;
        if (it && !it->is_function && tok_is(d, i + 3, "(")) return;
    } else {
        if (tok_is(d, i + 1, ".") || tok_is(d, i + 1, ":") || tok_is(d, i + 1, "[")) return;     // a member of it: not known
        it = LuaApi_Find(d->api, "", base);
        if (it && it->is_function != tok_is(d, i + 1, "(")) return;
    }
    if (!it || !it->returns[0]) return;
    char ty[64];
    int n = 0;
    for (const char *p = it->returns; *p && *p != '?' && *p != ',' && *p != ' ' && *p != '[' && *p != '|' && n < 63; p++) ty[n++] = *p;
    ty[n] = 0;
    LuaApiOwnerKind tk;
    if (LuaApi_IsOwner(d->api, ty, &tk) && (tk == API_OWNER_CLASS || tk == API_OWNER_RECORD)) snprintf(out, (size_t)size, "%s", ty);
}

// A call's values: the commas of its own, not those of a function written inside it
static int count_args(const LuaIdeDoc *d, int open, int *last_may_expand) {
    int depth = 0, commas = 0, close = -1, nest = 0;
    bool any = false, pending_do = false;
    for (int i = open; i < d->toks.n; i++) {
        const Tok *t = &d->toks.v[i];
        if (t->kind == T_EOF) return -1;
        if (t->kind == T_KEYWORD) {
            if (tok_is(d, i, "function") || tok_is(d, i, "if") || tok_is(d, i, "repeat")) nest++;
            else if (tok_is(d, i, "while") || tok_is(d, i, "for")) { nest++; pending_do = true; }
            else if (tok_is(d, i, "do")) { if (pending_do) pending_do = false; else nest++; }
            else if (tok_is(d, i, "end") || tok_is(d, i, "until")) nest--;
        }
        if (t->kind == T_OP && t->len == 1) {
            char c = d->text[t->off];
            if (c == '(' || c == '[' || c == '{') { depth++; if (i > open) any = true; continue; }
            if (c == ')' || c == ']' || c == '}') { depth--; if (depth == 0) { close = i; break; } continue; }
            if (c == ',' && depth == 1 && nest == 0) { commas++; continue; }
        }
        if (i > open) any = true;
    }
    if (close < 0) return -1;
    *last_may_expand = close > open + 1 && (tok_is(d, close - 1, ")") || tok_is(d, close - 1, "..."));
    return any ? commas + 1 : 0;
}

static void suggest(LuaIdeDoc *d, Walk *w, const char *name, char *out, int size) {
    out[0] = 0;
    const char *best = NULL;
    int best_d = 99;
    #define TRY(cand) do { const char *c_ = (cand); int dd = distance(name, c_); if (close_enough(name, c_) && dd < best_d) { best = c_; best_d = dd; } } while (0)
    for (int i = 0; i < w->local_n; i++) TRY(d->syms[w->locals[i]].name);
    for (int i = 0; i < d->sym_n; i++) if (d->syms[i].global && d->syms[i].defined) TRY(d->syms[i].name);
    for (int i = 0; lua_globals[i]; i++) TRY(lua_globals[i]);
    for (int i = 0; i < LuaApi_Count(d->api); i++) {
        const LuaApiItem *it = LuaApi_At(d->api, i);
        if (it->owner_kind == API_OWNER_GLOBAL) TRY(it->name);
        else if (i == 0 || LuaApi_At(d->api, i - 1)->owner != it->owner) {
            if (it->owner_kind == API_OWNER_MODULE || it->owner_kind == API_OWNER_CONSTANTS) TRY(it->owner);
        }
    }
    #undef TRY
    if (best) snprintf(out, (size_t)size, " Did you mean '%s'?", best);
}

static void check_call(LuaIdeDoc *d, int name_tok, const LuaApiItem *it, const char *shown) {
    int open = name_tok + 1, expand = 0;
    if (!tok_is(d, open, "(") || !it->is_function) return;
    int args = count_args(d, open, &expand);
    if (args < 0) return;
    int lo, hi;
    LuaApi_ArgRange(it, &lo, &hi);
    const Tok *t = &d->toks.v[name_tok];
    if (hi >= 0 && args > hi)
        add_diag(d, t->off, t->len, t->line, LUAIDE_WARNING, "%s takes %s%d value%s, but is given %d", shown, lo == hi ? "" : "at most ", hi, hi == 1 ? "" : "s", args);
    else if (args < lo && !expand)
        add_diag(d, t->off, t->len, t->line, LUAIDE_WARNING, "%s needs %s%d value%s, but is given %d", shown, lo == hi ? "" : "at least ", lo, lo == 1 ? "" : "s", args);
}

// A name read (or assigned, when assign). An assignment to a name that is no local defines a global.
static void handle_name(LuaIdeDoc *d, Walk *w, int i, bool assign) {
    char name[NAME_MAX_LEN];
    const Tok *t = &d->toks.v[i];
    tok_text(d, i, name, sizeof name);
    int s = find_local(w, name);
    if (s >= 0) {
        add_occ(d, t->off, t->len, s, false);
        if (!assign) d->syms[s].used = true;
        return;
    }
    s = find_global(d, name);
    if (s < 0) s = new_sym(d, name, t->len, true);
    Sym *g = &d->syms[s];
    if (assign && !g->defined) { g->defined = true; g->decl_off = t->off; g->decl_len = t->len; }
    add_occ(d, t->off, t->len, s, assign && g->decl_off == t->off);
    if (!assign) g->used = true;
}

static void append(char *sig, int size, const char *fmt, const char *a, const char *b) {
    size_t l = strlen(sig);
    snprintf(sig + l, (size_t)size - l, fmt, a, b);
}

// The parameter list at token j (on "("): declares them in the current block and writes the signature.
// Returns the token of the closing ")".
static int read_params(LuaIdeDoc *d, Walk *w, int j, char *sig, int size) {
    int n = d->toks.n;
    append(sig, size, "%s%s", "(", "");
    bool first = true;
    int k = j + 1;
    for (; k < n && !tok_is(d, k, ")") && d->toks.v[k].kind != T_EOF; k++) {
        char pn[NAME_MAX_LEN];
        if (tok_name(d, k)) {
            int s = declare(w, k, true);
            d->syms[s].used = true;
            append(sig, size, "%s%s", first ? "" : ", ", d->syms[s].name);
            first = false;
        } else if (tok_is(d, k, "...")) {
            tok_text(d, k, pn, sizeof pn);
            append(sig, size, "%s%s", first ? "" : ", ", "...");
            first = false;
        }
    }
    append(sig, size, ")%s", "", "");
    return k;
}

static void walk_tokens(LuaIdeDoc *d) {
    Walk *w = calloc(1, sizeof *w);
    w->d = d;
    int braces = 0;
    bool pending_do = false;
    int local_fn = -1;                  // "local function name": its symbol, declared before the function is read
    int n = d->toks.n;
    for (int i = 0; i < n; i++) {
        const Tok *t = &d->toks.v[i];
        if (t->kind == T_EOF) break;
        if (t->kind == T_OP && t->len == 1) {
            char c = d->text[t->off];
            if (c == '{') braces++;
            else if (c == '}' && braces > 0) braces--;
            continue;
        }
        if (t->kind == T_KEYWORD) {
            char kw[16];
            tok_text(d, i, kw, sizeof kw);
            if (!strcmp(kw, "function")) {
                int j = i + 1, fsym = -1;
                char sig[160] = "";
                bool method = false;
                if (local_fn >= 0) {            // the name is declared already
                    fsym = local_fn;
                    local_fn = -1;
                    snprintf(sig, sizeof sig, "%s", d->syms[fsym].name);
                    j++;
                } else if (tok_name(d, j)) {
                    char base[NAME_MAX_LEN];
                    tok_text(d, j, base, sizeof base);
                    bool single = !(tok_is(d, j + 1, ".") || tok_is(d, j + 1, ":"));
                    handle_name(d, w, j, single && find_local(w, base) < 0);
                    if (single) fsym = find_local(w, base) >= 0 ? find_local(w, base) : find_global(d, base);
                    snprintf(sig, sizeof sig, "%s", base);
                    j++;
                    while ((tok_is(d, j, ".") || tok_is(d, j, ":")) && tok_name(d, j + 1)) {
                        char part[NAME_MAX_LEN];
                        method = tok_is(d, j, ":");
                        tok_text(d, j + 1, part, sizeof part);
                        append(sig, sizeof sig, method ? ":%s%s" : ".%s%s", part, "");
                        j += 2;
                    }
                }
                push_block(w);
                if (method) {
                    int s = new_sym(d, "self", 4, false);
                    d->syms[s].param = true; d->syms[s].used = true;
                    if (w->local_n < 1024) w->locals[w->local_n++] = s;
                }
                if (tok_is(d, j, "(")) {
                    i = read_params(d, w, j, sig, sizeof sig);
                    if (fsym >= 0) { snprintf(d->syms[fsym].sig, sizeof d->syms[fsym].sig, "%s", sig); d->syms[fsym].is_function = true; }
                } else i = j - 1;
                continue;
            }
            if (!strcmp(kw, "local")) {
                int j = i + 1;
                if (tok_is(d, j, "function") && tok_name(d, j + 1)) {
                    local_fn = declare(w, j + 1, false);
                    d->syms[local_fn].is_function = true;
                    i = j;                       // at "function": the next round reads it
                    i--;                         // (the loop adds one)
                    i = j - 1;
                    continue;
                }
                int names[16], cnt = 0;
                while (tok_name(d, j) && cnt < 16) {
                    names[cnt++] = j++;
                    if (tok_is(d, j, "<") && tok_name(d, j + 1) && tok_is(d, j + 2, ">")) j += 3;
                    if (tok_is(d, j, ",")) j++; else break;
                }
                char ty[48] = "";
                if (cnt == 1 && tok_is(d, j, "=")) infer_type(d, w, j + 1, ty, sizeof ty);
                for (int q = 0; q < cnt; q++) {
                    int s = declare(w, names[q], false);
                    if (q == 0) snprintf(d->syms[s].type, sizeof d->syms[s].type, "%s", ty);
                }
                i = j - 1;
                continue;
            }
            if (!strcmp(kw, "for")) {
                push_block(w);
                pending_do = true;
                int j = i + 1;
                while (tok_name(d, j)) { int s = declare(w, j, true); d->syms[s].used = true; j++; if (tok_is(d, j, ",")) j++; else break; }
                i = j - 1;
                continue;
            }
            if (!strcmp(kw, "while")) { push_block(w); pending_do = true; continue; }
            if (!strcmp(kw, "if") || !strcmp(kw, "repeat")) { push_block(w); continue; }
            if (!strcmp(kw, "do")) { if (pending_do) pending_do = false; else push_block(w); continue; }
            if (!strcmp(kw, "end") || !strcmp(kw, "until")) { pop_block(w, t->off); continue; }
            continue;
        }
        if (t->kind != T_NAME) continue;
        if (i > 0 && (tok_is(d, i - 1, ".") || tok_is(d, i - 1, ":"))) continue;      // a member
        if (braces > 0 && tok_is(d, i + 1, "=") && (tok_is(d, i - 1, "{") || tok_is(d, i - 1, ",") || tok_is(d, i - 1, ";"))) continue;   // a table's key

        bool assign = false;
        if (tok_is(d, i + 1, "=")) assign = true;
        else if (tok_is(d, i + 1, ",")) {            // a, b = 1, 2 (only at a statement's start)
            int j = i;
            while (tok_name(d, j) && tok_is(d, j + 1, ",")) j += 2;
            bool starts = i == 0 || !(tok_is(d, i - 1, ",") || tok_is(d, i - 1, "(") || tok_is(d, i - 1, "{") || tok_is(d, i - 1, "=") ||
                                      tok_is(d, i - 1, "return") || tok_is(d, i - 1, "in"));
            if (tok_name(d, j) && tok_is(d, j + 1, "=") && starts) assign = true;
        }
        handle_name(d, w, i, assign);
    }
    while (w->block_n > 0) pop_block(w, d->text_len);
    free(w);
}

// Other languages: every name the script writes is a name of the script (there are no scopes here); the engine's own
// names stay what they are, so that their members and calls can be checked
static void walk_light(LuaIdeDoc *d) {
    for (int i = 0; i < d->toks.n; i++) {
        const Tok *t = &d->toks.v[i];
        if (t->kind != T_NAME || (i > 0 && tok_is(d, i - 1, "."))) continue;
        char name[NAME_MAX_LEN];
        tok_text(d, i, name, sizeof name);
        int s = find_global(d, name);
        if (s < 0) s = new_sym(d, name, t->len, true);
        Sym *g = &d->syms[s];
        bool engine = d->api && (LuaApi_IsOwner(d->api, name, NULL) || LuaApi_Find(d->api, "", name));
        if (!engine && !g->defined) { g->defined = true; g->decl_off = t->off; g->decl_len = t->len; }
        add_occ(d, t->off, t->len, s, g->decl_off == t->off);
    }
}

// ---------- Warnings ----------

static int tok_index_at(const LuaIdeDoc *d, int off) {       // the token that starts at off, or -1
    int lo = 0, hi = d->toks.n - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (d->toks.v[m].off == off) return m;
        if (d->toks.v[m].off < off) lo = m + 1; else hi = m - 1;
    }
    return -1;
}

// "Physics" has no 'x' (the owner's names are searched for a near one)
static void check_member(LuaIdeDoc *d, const char *owner, int member_tok, bool call) {
    char m[NAME_MAX_LEN];
    tok_text(d, member_tok, m, sizeof m);
    if (m[0] == '_') return;                      // private to the engine, not listed
    const LuaApiItem *it = LuaApi_Find(d->api, owner, m);
    const Tok *t = &d->toks.v[member_tok];
    if (it) { if (call) check_call(d, member_tok, it, m); return; }
    const char *best = NULL;
    int best_d = 99;
    for (int i = 0; i < LuaApi_Count(d->api); i++) {
        const LuaApiItem *c = LuaApi_At(d->api, i);
        if (strcmp(c->owner, owner) != 0 || !close_enough(m, c->name)) continue;
        int dd = distance(m, c->name);
        if (dd < best_d) { best = c->name; best_d = dd; }
    }
    if (best) add_diag(d, t->off, t->len, t->line, LUAIDE_WARNING, "%s has no '%s'. Did you mean '%s'?", owner, m, best);
    else add_diag(d, t->off, t->len, t->line, LUAIDE_WARNING, "%s has no '%s'", owner, m);
}

static void check_names(LuaIdeDoc *d) {
    // names in scope for "did you mean": all locals of the script (a little loose, but only for the wording)
    Walk *w = calloc(1, sizeof *w);
    w->d = d;
    for (int o = 0; o < d->occ_n; o++) {
        const Occ *c = &d->occ[o];
        Sym *s = &d->syms[c->sym];
        if (c->decl) continue;
        int ti = tok_index_at(d, c->off);
        if (ti < 0) continue;
        const Tok *t = &d->toks.v[ti];
        if (!s->global) {
            if (s->type[0] && d->api && (tok_is(d, ti + 1, ":") || tok_is(d, ti + 1, ".")) && tok_name(d, ti + 2))
                check_member(d, s->type, ti + 2, tok_is(d, ti + 1, ":") || tok_is(d, ti + 3, "("));
            continue;
        }
        if (s->defined || (d->lang == LUAIDE_LUA && in_list(lua_globals, s->name)) || !d->api) continue;
        bool other = false;
        for (int e = 0; e < d->extra_n; e++) if (strcmp(d->extra[e], s->name) == 0) other = true;
        if (other) continue;
        LuaApiOwnerKind kind;
        if (LuaApi_IsOwner(d->api, s->name, &kind)) {
            if (tok_is(d, ti + 1, ".") && tok_name(d, ti + 2)) check_member(d, s->name, ti + 2, tok_is(d, ti + 3, "("));
            continue;
        }
        const LuaApiItem *g = LuaApi_Find(d->api, "", s->name);
        if (g) {
            if (g->is_function) check_call(d, ti, g, s->name);
            else if (g->returns[0] && (tok_is(d, ti + 1, ".") || tok_is(d, ti + 1, ":")) && tok_name(d, ti + 2)) {
                char ty[64];
                int n = 0;
                for (const char *p = g->returns; *p && *p != '?' && *p != ' ' && *p != '|' && n < 63; p++) ty[n++] = *p;
                ty[n] = 0;
                LuaApiOwnerKind tk;
                if (LuaApi_IsOwner(d->api, ty, &tk) && tk != API_OWNER_CONSTANTS) check_member(d, ty, ti + 2, tok_is(d, ti + 1, ":") || tok_is(d, ti + 3, "("));
            }
            continue;
        }
        if (LuaApi_Find(d->api, "hooks", s->name) || LuaApi_Find(d->api, "events", s->name)) continue;
        if (d->lang != LUAIDE_LUA) continue;              // no scopes to tell what is unknown
        char hint[96];
        suggest(d, w, s->name, hint, sizeof hint);
        add_diag(d, t->off, t->len, t->line, LUAIDE_WARNING, "Unknown name '%s'.%s", s->name, hint);
    }
    free(w);
    for (int i = 0; i < d->sym_n; i++) {
        const Sym *s = &d->syms[i];
        if (s->global || s->used || s->param || s->name[0] == '_' || s->decl_off < 0) continue;
        int ti = tok_index_at(d, s->decl_off);
        add_diag(d, s->decl_off, s->decl_len, ti >= 0 ? d->toks.v[ti].line : 1, LUAIDE_HINT, "'%s' is never used", s->name);
    }
}

static int cmp_occ(const void *a, const void *b) { return ((const Occ *)a)->off - ((const Occ *)b)->off; }
static int cmp_diag(const void *a, const void *b) { return ((const LuaIdeDiag *)a)->offset - ((const LuaIdeDiag *)b)->offset; }

LuaIdeDoc *LuaIde_Analyze(const char *text, int len, const LuaApi *api) { return LuaIde_AnalyzeWith(text, len, api, NULL, 0); }

int LuaIde_Globals(const LuaIdeDoc *d, char (*names)[64], int max) {
    int n = 0;
    for (int i = 0; d && i < d->sym_n && n < max; i++)
        if (d->syms[i].global && d->syms[i].defined) snprintf(names[n++], 64, "%s", d->syms[i].name);
    return n;
}

LuaIdeDoc *LuaIde_AnalyzeWith(const char *text, int len, const LuaApi *api, const char *const *extra, int extra_count) {
    return LuaIde_AnalyzeLang(text, len, api, extra, extra_count, LUAIDE_LUA);
}

LuaIdeDoc *LuaIde_AnalyzeLang(const char *text, int len, const LuaApi *api, const char *const *extra, int extra_count, LuaIdeLang lang) {
    LuaIdeDoc *d = calloc(1, sizeof *d);
    if (extra_count > 0) {
        d->extra = calloc((size_t)extra_count, sizeof *d->extra);
        for (int i = 0; i < extra_count; i++) snprintf(d->extra[i], NAME_MAX_LEN, "%s", extra[i]);
        d->extra_n = extra_count;
    }
    d->api = api;
    d->text_len = len;
    char *copy = malloc((size_t)len + 1);
    memcpy(copy, text, (size_t)len);
    copy[len] = 0;
    d->text = copy;
    d->lang = lang;
    tokenize(copy, len, &d->toks, lang);
    if (lang == LUAIDE_LUA) walk_tokens(d); else walk_light(d);
    qsort(d->occ, (size_t)d->occ_n, sizeof *d->occ, cmp_occ);
    check_names(d);
    qsort(d->diag, (size_t)d->diag_n, sizeof *d->diag, cmp_diag);
    return d;
}

void LuaIde_Free(LuaIdeDoc *d) {
    if (!d) return;
    free((char *)d->text); free(d->extra); free(d->toks.v); free(d->syms); free(d->occ); free(d->diag); free(d);
}

int LuaIde_DiagCount(const LuaIdeDoc *d) { return d ? d->diag_n : 0; }
const LuaIdeDiag *LuaIde_Diag(const LuaIdeDoc *d, int i) { return d && i >= 0 && i < d->diag_n ? &d->diag[i] : NULL; }

// ---------- Completion and signatures ----------

static bool ident_char(char c) { return isalnum((unsigned char)c) || c == '_'; }

static bool in_comment_or_string(const LuaIdeDoc *d, int offset) {
    for (int i = 0; i < d->toks.n; i++) {
        const Tok *t = &d->toks.v[i];
        if (t->off >= offset) break;
        if (t->kind == T_STRING && offset < t->off + t->len) {
            char q = d->text[t->off];
            if (q == '[' || offset > t->off) return !(offset == t->off + t->len);
        }
    }
    int ls = offset;
    while (ls > 0 && d->text[ls - 1] != '\n') ls--;
    char quote = 0;
    for (int i = ls; i < offset; i++) {
        char c = d->text[i];
        if (quote) { if (c == '\\') i++; else if (c == quote) quote = 0; }
        else if (c == '"' || c == '\'') quote = c;
        else if (d->lang == LUAIDE_LUA && c == '-' && i + 1 < offset && d->text[i + 1] == '-') return true;
        else if (d->lang == LUAIDE_JS && c == '/' && i + 1 < offset && d->text[i + 1] == '/') return true;
        else if (d->lang == LUAIDE_PYTHON && c == '#') return true;
    }
    return false;
}

// What a name at offset stands for, for member completion: an API table or class name, "" if unknown
static void owner_of(const LuaIdeDoc *d, const char *name, int offset, char *out, int size, bool *lua_lib) {
    out[0] = 0;
    *lua_lib = false;
    int best = -1;
    for (int i = 0; i < d->sym_n; i++) {
        const Sym *s = &d->syms[i];
        if (!s->global && strcmp(s->name, name) == 0 && s->decl_off < offset && offset <= s->scope_end && (best < 0 || s->decl_off > d->syms[best].decl_off)) best = i;
    }
    if (best >= 0) { snprintf(out, (size_t)size, "%s", d->syms[best].type); return; }
    if (d->lang == LUAIDE_LUA && in_list(lua_globals, name)) { snprintf(out, (size_t)size, "%s", name); *lua_lib = true; return; }
    LuaApiOwnerKind kind;
    if (LuaApi_IsOwner(d->api, name, &kind)) { snprintf(out, (size_t)size, "%s", name); return; }
    const LuaApiItem *g = LuaApi_Find(d->api, "", name);
    if (g && !g->is_function) {
        int n = 0;
        for (const char *p = g->returns; *p && *p != '?' && *p != ' ' && *p != '|' && n < size - 1; p++) out[n++] = *p;
        out[n] = 0;
    }
}

typedef struct { LuaIdeItem it; int score; } Cand;

static int fuzzy(const char *prefix, const char *label) {     // 0 best .. 3, -1 no match
    if (!prefix[0]) return 0;
    size_t pl = strlen(prefix);
    if (strncmp(label, prefix, pl) == 0) return 0;
    if (strncasecmp(label, prefix, pl) == 0) return 1;
    char lo_l[96], lo_p[96];
    snprintf(lo_l, sizeof lo_l, "%s", label); snprintf(lo_p, sizeof lo_p, "%s", prefix);
    for (char *p = lo_l; *p; p++) *p = (char)tolower((unsigned char)*p);
    for (char *p = lo_p; *p; p++) *p = (char)tolower((unsigned char)*p);
    if (strstr(lo_l, lo_p)) return 2;
    const char *q = lo_l;
    for (const char *p = lo_p; *p; p++) { q = strchr(q, *p); if (!q) return -1; q++; }
    return 3;
}

static int cmp_cand(const void *a, const void *b) {
    const Cand *x = a, *y = b;
    if (x->score != y->score) return x->score - y->score;
    if (x->it.kind != y->it.kind) {            // variables of the script first
        if (x->it.kind == LUAIDE_ITEM_VARIABLE) return -1;
        if (y->it.kind == LUAIDE_ITEM_VARIABLE) return 1;
    }
    return strcmp(x->it.label, y->it.label);
}

static void put(Cand **v, int *n, int *cap, const char *prefix, const char *label, const char *detail, const char *doc, LuaIdeItemKind kind, bool call) {
    int sc = fuzzy(prefix, label);
    if (sc < 0) return;
    for (int i = 0; i < *n; i++) if (strcmp((*v)[i].it.label, label) == 0 && (*v)[i].it.kind == kind) return;
    if (*n == *cap) { *cap = *cap ? *cap * 2 : 256; *v = realloc(*v, (size_t)*cap * sizeof **v); }
    Cand *c = &(*v)[(*n)++];
    memset(c, 0, sizeof *c);
    snprintf(c->it.label, sizeof c->it.label, "%s", label);
    snprintf(c->it.detail, sizeof c->it.detail, "%s", detail ? detail : "");
    c->it.doc = doc && doc[0] ? doc : NULL;
    c->it.kind = kind;
    c->it.call = call;
    c->score = sc;
}

static LuaIdeItemKind kind_of(const LuaApiItem *it) {
    if (it->is_function) return LUAIDE_ITEM_FUNCTION;
    return it->owner_kind == API_OWNER_CONSTANTS ? LUAIDE_ITEM_CONSTANT : LUAIDE_ITEM_FIELD;
}

int LuaIde_Complete(const LuaIdeDoc *d, int offset, LuaIdeItem *out, int max, int *start) {
    if (!d || offset < 0 || offset > d->text_len) return 0;
    int s = offset;
    while (s > 0 && ident_char(d->text[s - 1])) s--;
    if (start) *start = s;
    if (in_comment_or_string(d, offset)) return 0;
    char prefix[64];
    snprintf(prefix, sizeof prefix, "%.*s", offset - s > 63 ? 63 : offset - s, d->text + s);
    Cand *v = NULL;
    int n = 0, cap = 0;
    char sig[256];
    char member = s > 0 && (d->text[s - 1] == '.' || (d->text[s - 1] == ':' && d->lang == LUAIDE_LUA)) ? d->text[s - 1] : 0;
    if (s > 1 && d->text[s - 1] == '.' && d->text[s - 2] == '.') member = 0;           // the .. operator
    if (member) {
        int e = s - 1, b = e;
        while (b > 0 && ident_char(d->text[b - 1])) b--;
        bool chained = b > 0 && (d->text[b - 1] == '.' || d->text[b - 1] == ':');
        if (b < e && !chained) {
            char base[NAME_MAX_LEN], owner[64];
            bool lib;
            snprintf(base, sizeof base, "%.*s", e - b, d->text + b);
            owner_of(d, base, offset, owner, sizeof owner, &lib);
            if (owner[0]) {
                if (lib) {
                    size_t ol = strlen(owner);
                    for (int i = 0; lua_members[i]; i++) {
                        if (strncmp(lua_members[i], owner, ol) || lua_members[i][ol] != '.') continue;
                        const char *nm = lua_members[i] + ol + 1;
                        int l = 0;
                        while (nm[l] && nm[l] != '(') l++;
                        char label[64];
                        snprintf(label, sizeof label, "%.*s", l, nm);
                        put(&v, &n, &cap, prefix, label, nm, NULL, nm[l] == '(' ? LUAIDE_ITEM_FUNCTION : LUAIDE_ITEM_CONSTANT, nm[l] == '(');
                    }
                } else {
                    for (int i = 0; i < LuaApi_Count(d->api); i++) {
                        const LuaApiItem *it = LuaApi_At(d->api, i);
                        if (strcmp(it->owner, owner) != 0) continue;
                        LuaApi_Signature(it, sig, sizeof sig);
                        put(&v, &n, &cap, prefix, it->name, sig, it->doc, kind_of(it), it->is_function);
                    }
                }
            } else if (member == ':') {             // an object of no known kind: every object function there is
                for (int i = 0; i < LuaApi_Count(d->api); i++) {
                    const LuaApiItem *it = LuaApi_At(d->api, i);
                    if (it->owner_kind != API_OWNER_CLASS || !it->is_function) continue;
                    LuaApi_Signature(it, sig, sizeof sig);
                    char detail[300];
                    snprintf(detail, sizeof detail, "%s  (%s)", sig, it->owner);
                    put(&v, &n, &cap, prefix, it->name, detail, it->doc, LUAIDE_ITEM_FUNCTION, true);
                }
            }
        }
    } else {
        if (d->lang == LUAIDE_LUA) for (int i = 0; keywords[i]; i++) put(&v, &n, &cap, prefix, keywords[i], "keyword", NULL, LUAIDE_ITEM_KEYWORD, false);
        // locals in scope (the innermost of a name wins)
        for (int i = d->sym_n - 1; i >= 0; i--) {
            const Sym *sy = &d->syms[i];
            if (sy->global || sy->decl_off >= s || offset > sy->scope_end) continue;
            put(&v, &n, &cap, prefix, sy->name, sy->sig[0] ? sy->sig : (sy->type[0] ? sy->type : "local"), NULL, LUAIDE_ITEM_VARIABLE, sy->is_function);
        }
        for (int i = 0; i < d->sym_n; i++) {
            const Sym *sy = &d->syms[i];
            if (!sy->global || !sy->defined || sy->decl_off >= s) continue;
            put(&v, &n, &cap, prefix, sy->name, sy->sig[0] ? sy->sig : "global", NULL, LUAIDE_ITEM_VARIABLE, sy->is_function);
        }
        if (d->lang == LUAIDE_LUA) for (int i = 0; lua_globals[i]; i++) put(&v, &n, &cap, prefix, lua_globals[i], "Lua", NULL, LUAIDE_ITEM_MODULE, false);
        for (int i = 0; i < LuaApi_Count(d->api); i++) {
            const LuaApiItem *it = LuaApi_At(d->api, i);
            if (it->owner_kind == API_OWNER_GLOBAL) {
                LuaApi_Signature(it, sig, sizeof sig);
                put(&v, &n, &cap, prefix, it->name, sig, it->doc, kind_of(it), it->is_function);
            } else if (it->owner_kind == API_OWNER_MODULE || it->owner_kind == API_OWNER_CONSTANTS) {
                put(&v, &n, &cap, prefix, it->owner, it->owner_kind == API_OWNER_MODULE ? "module" : "constants", NULL, LUAIDE_ITEM_MODULE, false);
            }
        }
    }
    if (n > 1) qsort(v, (size_t)n, sizeof *v, cmp_cand);
    int count = n < max ? n : max;
    for (int i = 0; i < count; i++) out[i] = v[i].it;
    free(v);
    return count;
}

bool LuaIde_Signature(const LuaIdeDoc *d, int offset, char *sig, int size, int *active, const char **doc) {
    if (!d || offset < 0 || offset > d->text_len || in_comment_or_string(d, offset)) return false;
    // read forward to the cursor, keeping what is open: brackets, and the blocks of functions written in an argument
    struct { int tok; int commas; char kind; } stack[256];
    int sp = 0;
    bool pending_do = false;
    for (int i = 0; i < d->toks.n && d->toks.v[i].kind != T_EOF && d->toks.v[i].off < offset; i++) {
        const Tok *t = &d->toks.v[i];
        if (t->kind == T_KEYWORD) {
            bool block = false;
            if (tok_is(d, i, "function") || tok_is(d, i, "if") || tok_is(d, i, "repeat")) block = true;
            else if (tok_is(d, i, "while") || tok_is(d, i, "for")) { block = true; pending_do = true; }
            else if (tok_is(d, i, "do")) { if (pending_do) pending_do = false; else block = true; }
            else if (tok_is(d, i, "end") || tok_is(d, i, "until")) { while (sp > 0 && stack[sp - 1].kind != 'b') sp--; if (sp > 0) sp--; }
            if (block && sp < 256) { stack[sp].tok = i; stack[sp].commas = 0; stack[sp++].kind = 'b'; }
        } else if (t->kind == T_OP && t->len == 1) {
            char c = d->text[t->off];
            if ((c == '(' || c == '[' || c == '{') && sp < 256) { stack[sp].tok = i; stack[sp].commas = 0; stack[sp++].kind = c; }
            else if ((c == ')' || c == ']' || c == '}') && sp > 0 && stack[sp - 1].kind != 'b') sp--;
            else if (c == ',' && sp > 0) stack[sp - 1].commas++;
        }
    }
    int open = -1, commas = 0;
    if (sp > 0 && stack[sp - 1].kind == '(') { open = stack[sp - 1].tok; commas = stack[sp - 1].commas; }
    if (open < 1 || !tok_name(d, open - 1)) return false;
    int name = open - 1;
    char fn[NAME_MAX_LEN];
    tok_text(d, name, fn, sizeof fn);
    char shown[300] = "";
    const char *help = NULL;
    const LuaApiItem *it = NULL;
    bool member = name >= 2 && (tok_is(d, name - 1, ".") || tok_is(d, name - 1, ":")) && tok_name(d, name - 2);
    if (member) {
        char base[NAME_MAX_LEN], owner[64];
        bool lib;
        tok_text(d, name - 2, base, sizeof base);
        bool chained = name >= 3 && (tok_is(d, name - 3, ".") || tok_is(d, name - 3, ":"));
        if (chained) return false;
        owner_of(d, base, d->toks.v[name].off, owner, sizeof owner, &lib);
        if (lib) {
            size_t ol = strlen(owner), fl = strlen(fn);
            for (int i = 0; lua_members[i]; i++)
                if (!strncmp(lua_members[i], owner, ol) && lua_members[i][ol] == '.' && !strncmp(lua_members[i] + ol + 1, fn, fl) && lua_members[i][ol + 1 + fl] == '(')
                    snprintf(shown, sizeof shown, "%s", lua_members[i] + ol + 1);
        } else if (owner[0]) it = LuaApi_Find(d->api, owner, fn);
        if (!it && !shown[0]) return false;
    } else {
        int s = -1;
        for (int i = 0; i < d->sym_n; i++) {
            const Sym *sy = &d->syms[i];
            if (strcmp(sy->name, fn) || !sy->sig[0]) continue;
            if (sy->global || (sy->decl_off < d->toks.v[name].off && d->toks.v[name].off <= sy->scope_end)) s = i;
        }
        if (s >= 0) snprintf(shown, sizeof shown, "%s", d->syms[s].sig);
        else { it = LuaApi_Find(d->api, "", fn); if (!it || !it->is_function) return false; }
    }
    int param_count = 0;
    bool variadic = false;
    if (it) {
        LuaApi_Signature(it, shown, sizeof shown);
        param_count = it->param_count;
        variadic = param_count && it->params[param_count - 1].variadic;
        help = it->doc;
    }
    snprintf(sig, (size_t)size, "%s", shown);
    if (active) *active = it && commas >= param_count && param_count > 0 ? (variadic ? param_count - 1 : param_count) : commas;
    if (doc) *doc = help && help[0] ? help : NULL;
    return true;
}

// ---------- Names: definition, uses, rename ----------

static const Occ *occ_at(const LuaIdeDoc *d, int offset) {
    for (int i = 0; d && i < d->occ_n; i++) if (d->occ[i].off <= offset && offset <= d->occ[i].off + d->occ[i].len) return &d->occ[i];
    return NULL;
}

bool LuaIde_NameAt(const LuaIdeDoc *d, int offset, char *name, int size, bool *global) {
    const Occ *o = occ_at(d, offset);
    if (!o) return false;
    snprintf(name, (size_t)size, "%s", d->syms[o->sym].name);
    if (global) *global = d->syms[o->sym].global;
    return true;
}

bool LuaIde_Definition(const LuaIdeDoc *d, int offset, int *def_offset) {
    const Occ *o = occ_at(d, offset);
    if (!o || d->syms[o->sym].decl_off < 0) return false;
    if (d->syms[o->sym].global && !d->syms[o->sym].defined) return false;
    if (def_offset) *def_offset = d->syms[o->sym].decl_off;
    return true;
}

bool LuaIde_GlobalDefinition(const LuaIdeDoc *d, const char *name, int *def_offset) {
    for (int i = 0; d && i < d->sym_n; i++)
        if (d->syms[i].global && d->syms[i].defined && strcmp(d->syms[i].name, name) == 0) { if (def_offset) *def_offset = d->syms[i].decl_off; return true; }
    return false;
}

int LuaIde_Uses(const LuaIdeDoc *d, int offset, LuaIdeSpan *out, int max) {
    const Occ *o = occ_at(d, offset);
    if (!o) return 0;
    int n = 0, sym = o->sym;
    for (int i = 0; i < d->occ_n && n < max; i++)
        if (d->occ[i].sym == sym) out[n++] = (LuaIdeSpan){ d->occ[i].off, d->occ[i].len, d->occ[i].decl };
    return n;
}

int LuaIde_GlobalUses(const LuaIdeDoc *d, const char *name, LuaIdeSpan *out, int max) {
    int n = 0;
    for (int i = 0; d && i < d->occ_n && n < max; i++)
        if (d->syms[d->occ[i].sym].global && strcmp(d->syms[d->occ[i].sym].name, name) == 0)
            out[n++] = (LuaIdeSpan){ d->occ[i].off, d->occ[i].len, d->occ[i].decl };
    return n;
}

static char *replace_spans(const LuaIdeDoc *d, const LuaIdeSpan *spans, int count, const char *new_name) {
    size_t nl = strlen(new_name);
    char *out = malloc((size_t)d->text_len + (size_t)count * nl + 1);
    int pos = 0;
    size_t o = 0;
    for (int i = 0; i < count; i++) {
        memcpy(out + o, d->text + pos, (size_t)(spans[i].offset - pos)); o += (size_t)(spans[i].offset - pos);
        memcpy(out + o, new_name, nl); o += nl;
        pos = spans[i].offset + spans[i].len;
    }
    memcpy(out + o, d->text + pos, (size_t)(d->text_len - pos)); o += (size_t)(d->text_len - pos);
    out[o] = 0;
    return out;
}

char *LuaIde_Rename(const LuaIdeDoc *d, const char *text, int len, int offset, const char *new_name, int *count, char *error, int error_size) {
    (void)text; (void)len;
    #define FAIL(msg) do { if (error) snprintf(error, (size_t)error_size, "%s", msg); return NULL; } while (0)
    const Occ *o = occ_at(d, offset);
    if (!o) FAIL("Put the cursor on a name first");
    if (!LuaIde_ValidName(new_name)) FAIL("That is not a name Lua accepts");
    const Sym *s = &d->syms[o->sym];
    if (s->global && !s->defined) FAIL("That name is not defined in this script (it is built in or belongs to another script)");
    if (strcmp(s->name, new_name) == 0) FAIL("That is the name it has");
    int first = 1 << 30, last = -1;
    for (int i = 0; i < d->occ_n; i++) if (d->occ[i].sym == o->sym) { if (d->occ[i].off < first) first = d->occ[i].off; if (d->occ[i].off > last) last = d->occ[i].off; }
    for (int i = 0; i < d->sym_n; i++) {
        const Sym *c = &d->syms[i];
        if (i == o->sym || strcmp(c->name, new_name) != 0) continue;
        if (!c->global && !s->global) { if (c->decl_off <= last && first <= c->scope_end && s->decl_off <= c->scope_end && c->decl_off <= s->scope_end) FAIL("Another name in that place already has that name"); }
        else for (int k = 0; k < d->occ_n; k++) {
            const Occ *q = &d->occ[k];
            if (q->sym == i && q->off >= (s->global ? 0 : s->decl_off) && q->off <= (s->global ? d->text_len : s->scope_end) && (s->global || q->off >= first - 0))
                FAIL("Another name in that place already has that name");
        }
    }
    LuaIdeSpan spans[4096];
    int n = LuaIde_Uses(d, offset, spans, 4096);
    if (count) *count = n;
    return replace_spans(d, spans, n, new_name);
    #undef FAIL
}

char *LuaIde_RenameGlobal(const LuaIdeDoc *d, const char *text, int len, const char *old_name, const char *new_name, int *count) {
    (void)text; (void)len;
    if (!LuaIde_ValidName(new_name)) return NULL;
    LuaIdeSpan spans[4096];
    int n = LuaIde_GlobalUses(d, old_name, spans, 4096);
    if (count) *count = n;
    return n ? replace_spans(d, spans, n, new_name) : NULL;
}
