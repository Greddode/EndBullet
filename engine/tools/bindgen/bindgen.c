// bindgen: writes the Lua glue for engine functions marked EB_SCRIPT.
//
//     eb_bindgen <output.c> <api.json> <api.h> <api.d.ts> <api.pyi> <api.hpp> <api.cpp> <api.rs> <header.h>... <file.api>...
//
// Reads each header, finds every declaration that starts with EB_SCRIPT (see
// engine/include/engine/script_bind.h for what is supported) and writes one C file with a
// lua_CFunction for each and Script_OpenBindings(), which puts them in Lua tables named by
// their prefix (Terrain_HeightAt -> Terrain.HeightAt). Enums used by marked functions are
// exported as tables of their values.
//
// The same functions, with the ones described in the .api files (engine/api), are written to
// api.json: the whole script API, for other languages' bindings, editors and docs (manifest.c).
//
// This is not a C parser: it knows the shape of our own headers. Comments, strings and
// preprocessor lines are skipped; a marked declaration it cannot handle stops the build with
// file:line and the reason.
#include "bindgen.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_TOKEN   128
#define MAX_PARAMS  16
#define MAX_ENUMS   256
#define MAX_ENUM_VALUES 256

// ---------- Small helpers ----------

const char *current_file = "";

void fail(int line, const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    fprintf(stderr, "%s:%d: error: ", current_file, line);
    vfprintf(stderr, fmt, a);
    fprintf(stderr, "\n");
    va_end(a);
    exit(1);
}

void *xrealloc(void *p, size_t n) {
    void *q = realloc(p, n);
    if (!q) { fprintf(stderr, "bindgen: out of memory\n"); exit(1); }
    return q;
}

char *xstrdup(const char *s) {
    size_t n = strlen(s) + 1;
    char *d = xrealloc(NULL, n);
    memcpy(d, s, n);
    return d;
}

char *read_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    size_t cap = 4096, len = 0;
    char *buf = xrealloc(NULL, cap);
    size_t n;
    while ((n = fread(buf + len, 1, cap - len - 1, f)) > 0) {
        len += n;
        if (cap - len < 2) { cap *= 2; buf = xrealloc(buf, cap); }
    }
    fclose(f);
    buf[len] = 0;
    return buf;
}

void write_file(const char *path, const char *text, size_t size) {
    FILE *f = fopen(path, "wb");
    if (!f || fwrite(text, 1, size, f) != size || fclose(f) != 0) { fprintf(stderr, "bindgen: cannot write %s\n", path); exit(1); }
}

void out(Text *t, const char *fmt, ...) {
    va_list a, b;
    va_start(a, fmt);
    va_copy(b, a);
    int n = vsnprintf(NULL, 0, fmt, a);
    va_end(a);
    if (n < 0) { va_end(b); return; }
    if (t->len + (size_t)n + 1 > t->cap) {
        while (t->len + (size_t)n + 1 > t->cap) t->cap = t->cap ? t->cap * 2 : 4096;
        t->s = xrealloc(t->s, t->cap);
    }
    vsnprintf(t->s + t->len, (size_t)n + 1, fmt, b);
    va_end(b);
    t->len += (size_t)n;
}

// ---------- Tokens ----------

typedef enum { TOK_IDENT, TOK_NUMBER, TOK_STRING, TOK_PUNCT } TokKind;
typedef struct { TokKind kind; char text[MAX_TOKEN]; int line; } Token;
typedef struct { Token *t; int count, cap; } Tokens;

static bool is_ident_start(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
static bool is_ident_char(char c)  { return is_ident_start(c) || (c >= '0' && c <= '9'); }

static void push_token(Tokens *ts, TokKind kind, const char *s, size_t n, int line) {
    if (ts->count == ts->cap) { ts->cap = ts->cap ? ts->cap * 2 : 1024; ts->t = xrealloc(ts->t, (size_t)ts->cap * sizeof(Token)); }
    Token *t = &ts->t[ts->count++];
    t->kind = kind;
    if (n >= MAX_TOKEN) n = MAX_TOKEN - 1;
    memcpy(t->text, s, n);
    t->text[n] = 0;
    t->line = line;
}

// Comments, preprocessor lines and the insides of strings are dropped.
static void tokenize(const char *src, Tokens *ts) {
    int line = 1;
    bool line_start = true;
    const char *p = src;
    while (*p) {
        char c = *p;
        if (c == '\n') { line++; line_start = true; p++; continue; }
        if (c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v') { p++; continue; }
        if (c == '/' && p[1] == '/') { while (*p && *p != '\n') p++; continue; }
        if (c == '/' && p[1] == '*') {
            p += 2;
            while (*p && !(p[0] == '*' && p[1] == '/')) { if (*p == '\n') line++; p++; }
            if (*p) p += 2;
            continue;
        }
        if (c == '#' && line_start) {               // a directive, with its continuation lines
            while (*p && *p != '\n') {
                if (*p == '\\' && p[1] == '\n') { line++; p += 2; continue; }
                if (*p == '\\' && p[1] == '\r' && p[2] == '\n') { line++; p += 3; continue; }
                if (p[0] == '/' && p[1] == '*') {   // a block comment may run past the line
                    p += 2;
                    while (*p && !(p[0] == '*' && p[1] == '/')) { if (*p == '\n') line++; p++; }
                    if (*p) p += 2;
                    continue;
                }
                p++;
            }
            continue;
        }
        line_start = false;
        if (c == '"' || c == '\'') {
            const char *s = p++;
            while (*p && *p != c && *p != '\n') { if (*p == '\\' && p[1]) p++; p++; }
            if (*p == c) p++;
            push_token(ts, TOK_STRING, s, (size_t)(p - s), line);
            continue;
        }
        if (is_ident_start(c)) {
            const char *s = p;
            while (is_ident_char(*p)) p++;
            push_token(ts, TOK_IDENT, s, (size_t)(p - s), line);
            continue;
        }
        if (c >= '0' && c <= '9') {
            const char *s = p;
            while (is_ident_char(*p) || *p == '.') p++;
            push_token(ts, TOK_NUMBER, s, (size_t)(p - s), line);
            continue;
        }
        if (c == '.' && p[1] == '.' && p[2] == '.') { push_token(ts, TOK_PUNCT, p, 3, line); p += 3; continue; }
        push_token(ts, TOK_PUNCT, p, 1, line);
        p++;
    }
}

static bool tok_is(const Token *t, const char *s) { return strcmp(t->text, s) == 0; }

// ---------- Enums ----------

typedef struct {
    char  name[MAX_TOKEN];        // the type as written in declarations: "FieldKind" or "enum Foo"
    char *values[MAX_ENUM_VALUES];
    int   value_count;
    bool  used;
} EnumInfo;

static EnumInfo enums[MAX_ENUMS];
static int      enum_count;

static EnumInfo *find_enum(const char *name) {
    for (int i = 0; i < enum_count; i++)
        if (strcmp(enums[i].name, name) == 0) return &enums[i];
    return NULL;
}

// typedef enum [Tag] { A, B = 2, ... } Name;   and   enum Tag { ... };
static void collect_enums(const Tokens *ts) {
    for (int i = 0; i < ts->count; i++) {
        if (!tok_is(&ts->t[i], "enum")) continue;
        bool typedefd = i > 0 && tok_is(&ts->t[i - 1], "typedef");
        int j = i + 1;
        const char *tag = NULL;
        if (j < ts->count && ts->t[j].kind == TOK_IDENT) tag = ts->t[j++].text;
        if (j >= ts->count || !tok_is(&ts->t[j], "{")) continue;     // just a use of the type
        EnumInfo e;
        memset(&e, 0, sizeof e);
        j++;
        bool expect_name = true;
        int depth = 0;
        for (; j < ts->count; j++) {
            const Token *t = &ts->t[j];
            if (depth == 0 && tok_is(t, "}")) break;
            if (tok_is(t, "(")) depth++;
            else if (tok_is(t, ")")) depth--;
            else if (depth == 0 && tok_is(t, ",")) { expect_name = true; continue; }
            if (expect_name && t->kind == TOK_IDENT && depth == 0) {
                if (e.value_count < MAX_ENUM_VALUES) e.values[e.value_count++] = xstrdup(t->text);
                expect_name = false;
            } else {
                expect_name = false;
            }
        }
        if (j >= ts->count) return;
        const char *name = NULL;
        char tagged[MAX_TOKEN + 8];
        if (typedefd && j + 1 < ts->count && ts->t[j + 1].kind == TOK_IDENT) name = ts->t[j + 1].text;
        if (enum_count + 2 > MAX_ENUMS) { fprintf(stderr, "bindgen: too many enums\n"); exit(1); }
        if (name && !find_enum(name)) {
            enums[enum_count] = e;
            snprintf(enums[enum_count].name, MAX_TOKEN, "%s", name);
            enum_count++;
        }
        if (tag) {
            snprintf(tagged, sizeof tagged, "enum %s", tag);
            if (!find_enum(tagged)) {
                enums[enum_count] = e;      // shares the value strings: they are never freed
                snprintf(enums[enum_count].name, MAX_TOKEN, "%.*s", MAX_TOKEN - 1, tagged);
                enum_count++;
            }
        }
    }
}

// ---------- Types ----------

typedef enum {
    T_VOID, T_BOOL, T_INT, T_NUMBER, T_STRING, T_ENTITY, T_ENUM, T_VALUE,  // T_VALUE: a struct with Script_Check/Push helpers
    T_WORLD, T_TERRAIN,                                                   // from the VM
    T_OUT,                                                                // pointer to one of the above values
} Cat;

typedef struct {
    Cat  cat;
    Cat  out_cat;                  // T_OUT: what it points to
    char ctype[MAX_TOKEN * 2];     // "const char *"
    char base[MAX_TOKEN * 2];      // T_OUT: the pointed-to type; T_VALUE: the helper suffix
} Type;

static const char *int_types[]   = { "int", "int32_t", "uint32_t", "unsigned", "unsigned int", "uint16_t", "uint8_t", NULL };
static const char *value_types[] = { "Vector2", "Vector3", "Vector4", "Quaternion", "Color", "Ray", NULL };

static bool in_list(const char *s, const char *const *list) {
    for (int i = 0; list[i]; i++) if (strcmp(s, list[i]) == 0) return true;
    return false;
}

// A plain (non-pointer) type's category, or -1.
static int value_cat(const char *s, Type *ty) {
    if (strcmp(s, "void") == 0)        return T_VOID;
    if (strcmp(s, "bool") == 0)        return T_BOOL;
    if (in_list(s, int_types))         return T_INT;
    if (strcmp(s, "float") == 0 || strcmp(s, "double") == 0) return T_NUMBER;
    if (strcmp(s, "Entity") == 0)      return T_ENTITY;
    if (in_list(s, value_types))       { snprintf(ty->base, sizeof ty->base, "%s", s); return T_VALUE; }
    EnumInfo *e = find_enum(s);
    if (e) { e->used = true; return T_ENUM; }
    return -1;
}

static bool classify(const char *ctype, Type *ty) {
    memset(ty, 0, sizeof *ty);
    snprintf(ty->ctype, sizeof ty->ctype, "%s", ctype);
    if (strcmp(ctype, "const char *") == 0) { ty->cat = T_STRING; return true; }
    if (strcmp(ctype, "World *") == 0 || strcmp(ctype, "const World *") == 0)     { ty->cat = T_WORLD; return true; }
    if (strcmp(ctype, "Terrain *") == 0 || strcmp(ctype, "const Terrain *") == 0) { ty->cat = T_TERRAIN; return true; }
    size_t n = strlen(ctype);
    if (n > 2 && strcmp(ctype + n - 2, " *") == 0 && strncmp(ctype, "const ", 6) != 0) {
        char base[MAX_TOKEN * 2];
        snprintf(base, sizeof base, "%.*s", (int)(n - 2), ctype);
        Type inner;
        int c = value_cat(base, &inner);
        if (c < 0 || c == T_VOID) return false;
        ty->cat = T_OUT;
        ty->out_cat = (Cat)c;
        snprintf(ty->base, sizeof ty->base, "%s", c == T_VALUE ? inner.base : base);
        return true;
    }
    int c = value_cat(ctype, ty);
    if (c < 0) return false;
    ty->cat = (Cat)c;
    return true;
}

static const char *base_keywords[] = { "int", "float", "double", "char", "bool", "void", "unsigned",
                                       "signed", "long", "short", "const", NULL };

// "const", "char", "*"  ->  "const char *". Returns the type; *name gets the parameter name.
static void normalize(const Token *toks, int n, char *type, size_t cap, char *name, size_t ncap, int line) {
    name[0] = 0;
    if (n >= 2 && toks[n - 1].kind == TOK_IDENT && !in_list(toks[n - 1].text, base_keywords)) {
        snprintf(name, ncap, "%s", toks[n - 1].text);
        n--;
    }
    type[0] = 0;
    size_t len = 0;
    for (int i = 0; i < n; i++) {
        const Token *t = &toks[i];
        if (t->kind == TOK_PUNCT && !tok_is(t, "*"))
            fail(line, "'%s' in a parameter or result type is not supported (arrays and function pointers need a wrapper)", t->text);
        if (tok_is(t, "extern")) continue;
        const char *sep = len == 0 ? "" : (tok_is(t, "*") && i > 0 && tok_is(&toks[i - 1], "*")) ? "" : " ";
        int w = snprintf(type + len, cap - len, "%s%s", sep, t->text);
        if (w < 0 || (size_t)w >= cap - len) fail(line, "type too long");
        len += (size_t)w;
    }
}

// ---------- Functions ----------

typedef struct {
    char  name[MAX_TOKEN];        // C name: Terrain_HeightAt
    char  module[MAX_TOKEN];      // Terrain
    char  lua_name[MAX_TOKEN];    // HeightAt
    char  header[256];            // "engine/terrain.h"
    Type  ret;
    Type  params[MAX_PARAMS];
    char  pnames[MAX_PARAMS][MAX_TOKEN];
    int   param_count;
    char *doc;                    // the comment next to it
} Func;

static Func *funcs;
static int   func_count;

static const char *cat_names = "bool, int, int32_t, uint32_t, unsigned, uint16_t, uint8_t, float, double, "
    "const char *, Entity, Vector2, Vector3, Vector4, Quaternion, Color, Ray, an enum from a scanned header, "
    "World *, Terrain * (from the VM), or a non-const pointer to one of the value types (an output)";

static void parse_decl(const Tokens *ts, int start, int end, const char *header, int line, char *doc) {
    // tokens start..end-1 are the declaration without EB_SCRIPT and ';'
    int open = -1;
    for (int i = start; i < end; i++) {
        if (tok_is(&ts->t[i], "{")) fail(line, "EB_SCRIPT goes on a declaration, not a definition");
        if (open < 0 && tok_is(&ts->t[i], "(")) open = i;
    }
    if (open < 0) fail(line, "EB_SCRIPT must be followed by a function declaration");
    if (open - 1 < start || ts->t[open - 1].kind != TOK_IDENT) fail(line, "cannot find the function's name");
    if (!tok_is(&ts->t[end - 1], ")")) fail(line, "expected ')' before ';' (attributes after the parameters are not supported)");

    Func f;
    memset(&f, 0, sizeof f);
    f.doc = doc;
    snprintf(f.name, sizeof f.name, "%s", ts->t[open - 1].text);
    snprintf(f.header, sizeof f.header, "%s", header);
    const char *us = strchr(f.name, '_');
    if (!us || us == f.name || !us[1]) fail(line, "%s: the name must be Module_Function (it becomes Module.Function in Lua)", f.name);
    snprintf(f.module, sizeof f.module, "%.*s", (int)(us - f.name), f.name);
    snprintf(f.lua_name, sizeof f.lua_name, "%s", us + 1);
    for (int i = 0; i < func_count; i++)
        if (strcmp(funcs[i].name, f.name) == 0) fail(line, "%s is marked EB_SCRIPT twice", f.name);

    char type[MAX_TOKEN * 2], pname[MAX_TOKEN];
    if (open - 1 == start) fail(line, "%s: no result type", f.name);
    // The result type has no name to strip: hand normalize() the name too and check it comes back
    normalize(&ts->t[start], open - start, type, sizeof type, pname, sizeof pname, line);
    if (strcmp(pname, f.name) != 0) fail(line, "%s: cannot read the result type", f.name);
    if (!classify(type, &f.ret) || f.ret.cat == T_WORLD || f.ret.cat == T_TERRAIN || f.ret.cat == T_OUT)
        fail(line, "%s: result type '%s' is not supported (supported: void, %s)", f.name, type, cat_names);

    int p = open + 1;
    int close = end - 1;
    if (close - p == 1 && tok_is(&ts->t[p], "void")) p = close;   // (void)
    while (p < close) {
        int q = p;
        while (q < close && !tok_is(&ts->t[q], ",")) {
            if (tok_is(&ts->t[q], "(") || tok_is(&ts->t[q], ")")) fail(line, "%s: function pointer parameters are not supported", f.name);
            q++;
        }
        if (q == p) fail(line, "%s: empty parameter", f.name);
        if (tok_is(&ts->t[p], "...")) fail(line, "%s: variadic functions are not supported; mark a wrapper that takes plain values", f.name);
        if (f.param_count == MAX_PARAMS) fail(line, "%s: too many parameters", f.name);
        normalize(&ts->t[p], q - p, type, sizeof type, pname, sizeof pname, line);
        snprintf(f.pnames[f.param_count], sizeof f.pnames[0], "%s", pname);
        Type *pt = &f.params[f.param_count++];
        if (!classify(type, pt) || pt->cat == T_VOID)
            fail(line, "%s: parameter '%s' has type '%s', which is not supported (supported: %s)",
                 f.name, pname[0] ? pname : "?", type, cat_names);
        p = q + 1;
    }
    funcs = xrealloc(funcs, (size_t)(func_count + 1) * sizeof(Func));
    funcs[func_count++] = f;
}

// The comment that belongs to the declaration on lines first..last: the one after it, with the
// lines that go on under it (indented past the code), else the // lines just above.
static const char *line_at(const char *src, int line) {
    for (int l = 1; l < line && src; l++) { src = strchr(src, '\n'); if (src) src++; }
    return src;
}

static const char *comment_only(const char *l, int *column) {       // the text of a line that is only a // comment
    if (!l) return NULL;
    const char *p = l;
    while (*p == ' ' || *p == '\t') p++;
    if (p[0] != '/' || p[1] != '/') return NULL;
    *column = (int)(p - l);
    return p + 2;
}

static void add_comment(Text *t, const char *s) {
    while (*s == ' ' || *s == '/') s++;
    int n = (int)strcspn(s, "\r\n");
    while (n > 0 && s[n - 1] == ' ') n--;
    if (n) out(t, "%s%.*s", t->len ? " " : "", n, s);
}

static char *declaration_comment(const char *src, int first, int last) {
    Text t = { 0 };
    int column = 0;
    const char *l = line_at(src, last), *semi = strchr(l, ';');
    const char *end = l + strcspn(l, "\n");
    const char *slashes = semi && semi < end ? strstr(semi, "//") : NULL;
    if (slashes && slashes < end) {
        add_comment(&t, slashes + 2);
        for (int k = last + 1;; k++) {
            const char *more = comment_only(line_at(src, k), &column);
            if (!more || column < 20) break;
            add_comment(&t, more);
        }
    } else {
        int from = first;
        while (from > 1 && comment_only(line_at(src, from - 1), &column) && column < 20) from--;
        for (int k = from; k < first; k++) add_comment(&t, comment_only(line_at(src, k), &column));
        if (strstr(t.s ? t.s : "", "----")) t.len = 0;               // a heading, not a description
    }
    return t.len ? t.s : xstrdup("");
}

static void scan_header(const char *path, const char *src, const Tokens *ts) {
    const char *slash = strrchr(path, '/');
    const char *bslash = strrchr(path, '\\');
    if (bslash && (!slash || bslash > slash)) slash = bslash;
    char header[256];
    snprintf(header, sizeof header, "engine/%s", slash ? slash + 1 : path);
    for (int i = 0; i < ts->count; i++) {
        if (!tok_is(&ts->t[i], "EB_SCRIPT")) continue;
        int line = ts->t[i].line;
        int j = i + 1;
        while (j < ts->count && !tok_is(&ts->t[j], ";")) {
            if (tok_is(&ts->t[j], "EB_SCRIPT")) fail(line, "EB_SCRIPT declaration does not end with ';'");
            j++;
        }
        if (j >= ts->count) fail(line, "EB_SCRIPT declaration does not end with ';'");
        parse_decl(ts, i + 1, j, header, line, declaration_comment(src, line, ts->t[j].line));
        i = j;
    }
}

// ---------- Output ----------

static void emit_check(Text *o, const Type *t, int idx, int lua_arg) {
    switch (t->cat) {
    case T_BOOL:    out(o, "    bool a%d = lua_toboolean(L, %d) != 0;\n", idx, lua_arg); break;
    case T_INT:     out(o, "    %s a%d = (%s)luaL_checkinteger(L, %d);\n", t->ctype, idx, t->ctype, lua_arg); break;
    case T_NUMBER:  out(o, "    %s a%d = (%s)luaL_checknumber(L, %d);\n", t->ctype, idx, t->ctype, lua_arg); break;
    case T_STRING:  out(o, "    const char *a%d = luaL_checkstring(L, %d);\n", idx, lua_arg); break;
    case T_ENTITY:  out(o, "    Entity a%d = Script_CheckEntity(L, %d);\n", idx, lua_arg); break;
    case T_ENUM:    out(o, "    %s a%d = (%s)luaL_checkinteger(L, %d);\n", t->ctype, idx, t->ctype, lua_arg); break;
    case T_VALUE:   out(o, "    %s a%d = Script_Check%s(L, %d);\n", t->ctype, idx, t->base, lua_arg); break;
    case T_WORLD:   out(o, "    World *a%d = Script_ContextWorld(L);\n", idx); break;
    case T_TERRAIN: out(o, "    Terrain *a%d = Script_ContextTerrain(L);\n", idx); break;
    case T_OUT:     out(o, "    %s o%d;\n    memset(&o%d, 0, sizeof o%d);\n", t->base, idx, idx, idx); break;
    case T_VOID:    break;
    }
}

static void emit_push(Text *o, Cat cat, const char *base, const char *expr) {
    switch (cat) {
    case T_BOOL:   out(o, "    lua_pushboolean(L, %s);\n", expr); break;
    case T_INT:
    case T_ENUM:   out(o, "    lua_pushinteger(L, (lua_Integer)%s);\n", expr); break;
    case T_NUMBER: out(o, "    lua_pushnumber(L, (lua_Number)%s);\n", expr); break;
    case T_STRING: out(o, "    if (%s) lua_pushstring(L, %s); else lua_pushnil(L);\n", expr, expr); break;
    case T_ENTITY: out(o, "    Script_PushEntity(L, %s);\n", expr); break;
    case T_VALUE:  out(o, "    Script_Push%s(L, %s);\n", base, expr); break;
    default: break;
    }
}

// One letter a tool can show: b bool, i integer or enum, n number, s string, e entity,
// 2 3 4 Vector2/3/4, q Quaternion, c Color, r Ray
static char kind_char(Cat c, const char *base) {
    switch (c) {
    case T_BOOL: return 'b';
    case T_INT: case T_ENUM: return 'i';
    case T_NUMBER: return 'n';
    case T_STRING: return 's';
    case T_ENTITY: return 'e';
    case T_VALUE:
        if (strcmp(base, "Vector2") == 0) return '2';
        if (strcmp(base, "Vector3") == 0) return '3';
        if (strcmp(base, "Vector4") == 0) return '4';
        if (strcmp(base, "Quaternion") == 0) return 'q';
        if (strcmp(base, "Color") == 0) return 'c';
        return 'r';
    default: return 'n';
    }
}

static void emit(Text *o) {
    out(o, "// Generated by tools/bindgen from the EB_SCRIPT declarations in engine/include/engine/*.h.\n");
    out(o, "// Do not edit: change the headers and rebuild.\n");
    out(o, "#include <string.h>\n#include \"scripting/script_internal.h\"\n#include \"engine/script.h\"\n");
    for (int i = 0; i < func_count; i++) {
        bool seen = false;
        for (int j = 0; j < i; j++) if (strcmp(funcs[j].header, funcs[i].header) == 0) seen = true;
        if (!seen) out(o, "#include \"%s\"\n", funcs[i].header);
    }
    out(o, "\n");
    for (int i = 0; i < func_count; i++) {
        const Func *f = &funcs[i];
        out(o, "static int eb_%s(lua_State *L) {\n", f->name);
        int lua_arg = 1;
        for (int k = 0; k < f->param_count; k++) {
            const Type *t = &f->params[k];
            emit_check(o, t, k, lua_arg);
            if (t->cat != T_WORLD && t->cat != T_TERRAIN && t->cat != T_OUT) lua_arg++;
        }
        out(o, "    ");
        if (f->ret.cat != T_VOID) out(o, "%s r = ", f->ret.ctype);
        out(o, "%s(", f->name);
        for (int k = 0; k < f->param_count; k++)
            out(o, f->params[k].cat == T_OUT ? "%s&o%d" : "%sa%d", k ? ", " : "", k);
        out(o, ");\n");
        int results = 0;
        if (f->ret.cat != T_VOID) { emit_push(o, f->ret.cat, f->ret.base, "r"); results++; }
        for (int k = 0; k < f->param_count; k++) {
            const Type *t = &f->params[k];
            if (t->cat != T_OUT) continue;
            char expr[32];
            snprintf(expr, sizeof expr, "o%d", k);
            emit_push(o, t->out_cat, t->base, expr);
            results++;
        }
        if (lua_arg == 1 && results == 0) out(o, "    (void)L;\n");
        out(o, "    return %d;\n}\n\n", results);
    }
    // One luaL_Reg list per module, in the order modules first appear
    for (int i = 0; i < func_count; i++) {
        bool first = true;
        for (int j = 0; j < i; j++) if (strcmp(funcs[j].module, funcs[i].module) == 0) first = false;
        if (!first) continue;
        out(o, "static const luaL_Reg eb_module_%s[] = {\n", funcs[i].module);
        for (int j = i; j < func_count; j++)
            if (strcmp(funcs[j].module, funcs[i].module) == 0)
                out(o, "    { \"%s\", eb_%s },\n", funcs[j].lua_name, funcs[j].name);
        out(o, "    { NULL, NULL }\n};\n\n");
    }
    out(o, "const int script_binding_count = %d;\n\n", func_count);
    // What each function takes and gives, for tools (the visual scripting editor lists them)
    out(o, "const ScriptFunction script_functions[] = {\n");
    for (int i = 0; i < func_count; i++) {
        const Func *f = &funcs[i];
        char params[512] = "", rets[64] = "";
        for (int k = 0; k < f->param_count; k++) {
            const Type *t = &f->params[k];
            if (t->cat == T_WORLD || t->cat == T_TERRAIN || t->cat == T_OUT) continue;
            size_t n = strlen(params);
            snprintf(params + n, sizeof params - n, "%s%s:%c", n ? " " : "", f->pnames[k][0] ? f->pnames[k] : "arg", kind_char(t->cat, t->base));
        }
        if (f->ret.cat != T_VOID) { rets[0] = kind_char(f->ret.cat, f->ret.base); rets[1] = 0; }
        for (int k = 0; k < f->param_count; k++) {
            const Type *t = &f->params[k];
            if (t->cat != T_OUT) continue;
            size_t n = strlen(rets);
            if (n + 2 < sizeof rets) { rets[n] = kind_char(t->out_cat, t->base); rets[n + 1] = 0; }
        }
        out(o, "    { \"%s\", \"%s\", \"%s\", \"%s\" },\n", f->module, f->lua_name, params, rets);
    }
    out(o, "    { 0, 0, 0, 0 }\n};\n\n");
    out(o, "void Script_OpenBindings(lua_State *L) {\n");
    for (int i = 0; i < func_count; i++) {
        bool first = true;
        for (int j = 0; j < i; j++) if (strcmp(funcs[j].module, funcs[i].module) == 0) first = false;
        if (first) out(o, "    Script_OpenModule(L, \"%s\", eb_module_%s);\n", funcs[i].module, funcs[i].module);
    }
    for (int i = 0; i < enum_count; i++) {
        const EnumInfo *e = &enums[i];
        if (!e->used) continue;
        const char *lua = strncmp(e->name, "enum ", 5) == 0 ? e->name + 5 : e->name;
        out(o, "    lua_createtable(L, 0, %d);\n", e->value_count);
        for (int k = 0; k < e->value_count; k++)
            out(o, "    lua_pushinteger(L, (lua_Integer)%s); lua_setfield(L, -2, \"%s\");\n", e->values[k], e->values[k]);
        out(o, "    lua_setglobal(L, \"%s\");\n", lua);
    }
    out(o, "}\n");
}

// ---------- For the manifest ----------

static const char *api_type(Cat cat, const char *ctype, const char *base) {
    switch (cat) {
    case T_BOOL:   return "boolean";
    case T_INT:    return "integer";
    case T_NUMBER: return "number";
    case T_STRING: return "string";
    case T_ENTITY: return "entity";
    case T_ENUM:   return strncmp(ctype, "enum ", 5) == 0 ? ctype + 5 : ctype;
    case T_VALUE:
        if (strcmp(base, "Vector2") == 0) return "vector2";
        if (strcmp(base, "Vector3") == 0) return "vector3";
        if (strcmp(base, "Vector4") == 0) return "vector4";
        if (strcmp(base, "Quaternion") == 0) return "quaternion";
        if (strcmp(base, "Color") == 0) return "color";
        return "ray";
    default: return "any";
    }
}

static void describe(const Func *f) {
    ApiFunction a = { 0 };
    a.name = xstrdup(f->lua_name);
    a.doc = f->doc;
    a.native = true;
    a.params = xrealloc(NULL, ((size_t)f->param_count + 1) * sizeof *a.params);
    a.returns = xrealloc(NULL, ((size_t)f->param_count + 1) * sizeof *a.returns);
    if (f->ret.cat == T_ENTITY) a.returns[a.return_count++] = xstrdup("entity?");
    else if (f->ret.cat != T_VOID) a.returns[a.return_count++] = xstrdup(api_type(f->ret.cat, f->ret.ctype, f->ret.base));
    for (int k = 0; k < f->param_count; k++) {
        const Type *t = &f->params[k];
        if (t->cat == T_WORLD || t->cat == T_TERRAIN) continue;
        if (t->cat == T_OUT) { a.returns[a.return_count++] = xstrdup(api_type(t->out_cat, t->base, t->base)); continue; }
        a.params[a.param_count++] = (ApiField){
            .name = xstrdup(f->pnames[k][0] ? f->pnames[k] : "value"), .type = xstrdup(api_type(t->cat, t->ctype, t->base)), .doc = xstrdup("") };
    }
    Manifest_AddFunction(f->module, &a);
}

static bool is_api_file(const char *path) {
    size_t n = strlen(path);
    return n > 4 && strcmp(path + n - 4, ".api") == 0;
}

int main(int argc, char **argv) {
    if (argc < 10) {
        fprintf(stderr, "usage: %s <output.c> <api.json> <api.h> <api.d.ts> <api.pyi> <api.hpp> <api.cpp> <api.rs> <header.h>... <file.api>...\n", argv[0]);
        return 2;
    }
    int n = argc - 9;
    char **files = argv + 9;
    char **text = xrealloc(NULL, (size_t)n * sizeof *text);
    Tokens *all = xrealloc(NULL, (size_t)n * sizeof(Tokens));
    for (int i = 0; i < n; i++) {
        current_file = files[i];
        text[i] = read_file(current_file);
        if (!text[i]) { fprintf(stderr, "bindgen: cannot read %s\n", current_file); return 1; }
        memset(&all[i], 0, sizeof all[i]);
        if (is_api_file(files[i])) continue;
        tokenize(text[i], &all[i]);
        collect_enums(&all[i]);           // every header's enums first: a function may use one from another
    }
    for (int i = 0; i < n; i++) {
        current_file = files[i];
        if (!is_api_file(files[i])) scan_header(current_file, text[i], &all[i]);
    }
    for (int i = 0; i < func_count; i++) describe(&funcs[i]);
    for (int i = 0; i < enum_count; i++) {
        const char *name = strncmp(enums[i].name, "enum ", 5) == 0 ? enums[i].name + 5 : enums[i].name;
        if (enums[i].used) Manifest_AddEnum(name, enums[i].values, enums[i].value_count);
    }
    for (int i = 0; i < n; i++) if (is_api_file(files[i])) Manifest_Read(files[i], text[i]);
    Manifest_Check();

    Text glue = { 0 }, json = { 0 }, header = { 0 }, types = { 0 }, python = { 0 }, cpp_header = { 0 }, cpp_source = { 0 }, rust = { 0 };
    emit(&glue);
    write_file(argv[1], glue.s, glue.len);
    Manifest_WriteJSON(&json);
    write_file(argv[2], json.s, json.len);
    Manifest_WriteHeader(&header);
    write_file(argv[3], header.s, header.len);
    Manifest_WriteTypes(&types);
    write_file(argv[4], types.s, types.len);
    Manifest_WritePythonTypes(&python);
    write_file(argv[5], python.s, python.len);
    Manifest_WriteCpp(&cpp_header, &cpp_source);
    write_file(argv[6], cpp_header.s, cpp_header.len);
    write_file(argv[7], cpp_source.s, cpp_source.len);
    Manifest_WriteRust(&rust);
    write_file(argv[8], rust.s, rust.len);
    for (int i = 0; i < n; i++) { free(all[i].t); free(text[i]); }
    free(all);
    free(text);
    free(glue.s);
    free(json.s);
    free(header.s);
    free(types.s);
    free(python.s);
    free(cpp_header.s);
    free(cpp_source.s);
    free(rust.s);
    free(funcs);
    return 0;
}
