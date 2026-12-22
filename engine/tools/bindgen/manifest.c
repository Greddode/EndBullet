// The script API's description: reads the .api files (engine/api/README.md has the format), takes
// the EB_SCRIPT functions from bindgen.c, and writes them all as one JSON file. Other languages'
// bindings, type definitions and documentation are made from it.
#include "bindgen.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum { GROUP_MODULE, GROUP_CLASS, GROUP_RECORD, GROUP_GLOBAL, GROUP_HOOKS, GROUP_EVENTS } GroupKind;
static const char *const group_words[] = { "module", "class", "record", "global", "hooks", "events" };

typedef struct {
    GroupKind    kind;
    char        *name, *doc;                     // name: "" for global, hooks and events
    ApiFunction *functions;
    int          function_count;
    ApiField    *fields;
    int          field_count;
} Group;

typedef struct { char *name, *doc; char **values; int count; bool c_enum; } Constants;

static Group     *groups;
static int        group_count;
static Constants *constants;
static int        constants_count;

// Type names used, checked once everything is read
typedef struct { char *name; const char *file; int line; } Use;
static Use *uses;
static int  use_count;

// ---------- Reading ----------

typedef struct { const char *p; int line; } Cursor;

static bool is_name_start(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
static bool is_name_char(char c)  { return is_name_start(c) || (c >= '0' && c <= '9'); }
static void space(Cursor *c)      { while (*c->p == ' ' || *c->p == '\t' || *c->p == '\r') c->p++; }

static bool take(Cursor *c, const char *s) {
    space(c);
    size_t n = strlen(s);
    if (strncmp(c->p, s, n) != 0) return false;
    if (is_name_char(s[n - 1]) && is_name_char(c->p[n])) return false;      // only part of a longer word
    c->p += n;
    return true;
}

static void expect(Cursor *c, const char *s) {
    if (!take(c, s)) fail(c->line, "expected '%s' at \"%.30s\"", s, c->p);
}

static char *copy_range(const char *a, const char *b) {
    size_t n = (size_t)(b - a);
    char *s = xrealloc(NULL, n + 1);
    memcpy(s, a, n);
    s[n] = 0;
    return s;
}

// A name; dots allowed in event names ("level.loaded")
static char *name(Cursor *c, bool dots) {
    space(c);
    const char *a = c->p;
    if (!is_name_start(*a)) fail(c->line, "expected a name at \"%.30s\"", a);
    while (is_name_char(*c->p) || (dots && *c->p == '.')) c->p++;
    return copy_range(a, c->p);
}

static bool in_words(const char *s, const char *const *list) {
    for (int i = 0; list[i]; i++) if (strcmp(list[i], s) == 0) return true;
    return false;
}

static const char *const basic_types[] = {
    "boolean", "integer", "number", "string", "entity", "vector2", "vector3", "vector4", "quaternion", "color", "ray",
    "table", "object", "any", "function", "nil", NULL
};

static void read_params(Cursor *c, ApiField **params, int *count);
static void type(Cursor *c, Text *o);

static void single_type(Cursor *c, Text *o) {
    space(c);
    if (*c->p == '"') {                                  // one exact text
        const char *a = c->p++;
        while (*c->p && *c->p != '"') c->p++;
        if (!*c->p) fail(c->line, "a quoted type has no end");
        c->p++;
        out(o, "%.*s", (int)(c->p - a), a);
        return;
    }
    if (take(c, "(")) {
        out(o, "(");
        type(c, o);
        expect(c, ")");
        out(o, ")");
        return;
    }
    char *n = name(c, false);
    out(o, "%s", n);
    if (strcmp(n, "function") == 0 && take(c, "(")) {
        ApiField *params = NULL;
        int count = 0;
        read_params(c, &params, &count);
        out(o, "(");
        for (int i = 0; i < count; i++)
            out(o, "%s%s%s: %s", i ? ", " : "", params[i].variadic ? "..." : params[i].name, params[i].optional ? "?" : "", params[i].type);
        out(o, ")");
        if (take(c, ":")) { out(o, ": "); single_type(c, o); }
    } else if (strcmp(n, "table") == 0 && take(c, "<")) {
        out(o, "<");
        type(c, o);
        expect(c, ">");
        out(o, ">");
    } else if (!in_words(n, basic_types)) {
        uses = xrealloc(uses, (size_t)(use_count + 1) * sizeof *uses);
        uses[use_count++] = (Use){ xstrdup(n), current_file, c->line };
    }
    free(n);
    while (take(c, "[]")) out(o, "[]");
}

// Writes the type to o in one spelling, whatever the spaces in the file
static void type(Cursor *c, Text *o) {
    single_type(c, o);
    while (take(c, "|")) { out(o, " | "); single_type(c, o); }
    if (take(c, "?")) out(o, "?");
}

static char *read_type(Cursor *c) {
    Text t = { 0 };
    type(c, &t);
    return t.s;
}

// After the "(", up to and including the ")"
static void read_params(Cursor *c, ApiField **params, int *count) {
    if (take(c, ")")) return;
    do {
        ApiField f = { 0 };
        if (*count && (*params)[*count - 1].variadic) fail(c->line, "nothing can follow \"...\"");
        if (take(c, "...")) { f.variadic = true; f.name = xstrdup("values"); }
        else {
            f.name = name(c, false);
            f.optional = take(c, "?");
            if (!f.optional && *count && (*params)[*count - 1].optional)
                fail(c->line, "'%s' has to be optional too: it follows an optional parameter", f.name);
        }
        expect(c, ":");
        f.type = read_type(c);
        f.doc = xstrdup("");
        *params = xrealloc(*params, (size_t)(*count + 1) * sizeof **params);
        (*params)[(*count)++] = f;
    } while (take(c, ","));
    expect(c, ")");
}

static void add_return(ApiFunction *f, char *t) {
    f->returns = xrealloc(f->returns, (size_t)(f->return_count + 1) * sizeof *f->returns);
    f->returns[f->return_count++] = t;
}

static Group *find_group(GroupKind kind, const char *group_name) {
    for (int i = 0; i < group_count; i++)
        if (groups[i].kind == kind && strcmp(groups[i].name, group_name) == 0) return &groups[i];
    return NULL;
}

// The group, made if it is new. doc may be ""; the first one given is kept.
static Group *open_group(GroupKind kind, const char *group_name, const char *doc) {
    Group *g = find_group(kind, group_name);
    if (!g) {
        groups = xrealloc(groups, (size_t)(group_count + 1) * sizeof *groups);
        g = &groups[group_count++];
        memset(g, 0, sizeof *g);
        g->kind = kind;
        g->name = xstrdup(group_name);
        g->doc = xstrdup(doc);
    } else if (!g->doc[0] && doc[0]) {
        free(g->doc);
        g->doc = xstrdup(doc);
    }
    return g;
}

static void add_function(Group *g, const ApiFunction *f, int line) {
    for (int i = 0; i < g->function_count; i++)
        if (strcmp(g->functions[i].name, f->name) == 0) fail(line, "%s%s%s is described twice", g->name, g->name[0] ? "." : "", f->name);
    g->functions = xrealloc(g->functions, (size_t)(g->function_count + 1) * sizeof *g->functions);
    g->functions[g->function_count++] = *f;
}

static void read_constants(Cursor *c, const char *doc) {
    Constants k = { 0 };
    k.name = name(c, false);
    k.doc = xstrdup(doc);
    expect(c, ":");
    for (space(c); *c->p; space(c)) {
        const char *a = c->p;                             // Key.0 to Key.9 are names too
        while (is_name_char(*c->p)) c->p++;
        if (c->p == a) fail(c->line, "expected a constant's name at \"%.30s\"", a);
        k.values = xrealloc(k.values, (size_t)(k.count + 1) * sizeof *k.values);
        k.values[k.count++] = copy_range(a, c->p);
    }
    constants = xrealloc(constants, (size_t)(constants_count + 1) * sizeof *constants);
    constants[constants_count++] = k;
}

static void read_entry(Cursor *c, int *group, const char *doc) {
    if (take(c, "constants")) { read_constants(c, doc); return; }
    for (int k = 0; k < (int)(sizeof group_words / sizeof *group_words); k++) {
        Cursor before = *c;
        if (!take(c, group_words[k])) continue;
        space(c);
        bool named = k <= GROUP_RECORD;
        if (named ? !is_name_start(*c->p) : *c->p != 0) { *c = before; break; }     // a function with that name
        char *n = named ? name(c, false) : xstrdup("");
        *group = (int)(open_group((GroupKind)k, n, doc) - groups);
        free(n);
        return;
    }
    if (*group < 0) fail(c->line, "this belongs to nothing: start with a line such as \"module Name\"");
    Group *g = &groups[*group];
    Cursor before = *c;
    if (take(c, "field")) {
        space(c);
        if (is_name_start(*c->p)) {
            ApiField f = { 0 };
            f.name = name(c, false);
            f.optional = take(c, "?");
            expect(c, ":");
            f.type = read_type(c);
            f.doc = xstrdup(doc);
            for (int i = 0; i < g->field_count; i++)
                if (strcmp(g->fields[i].name, f.name) == 0) fail(c->line, "the field %s.%s is described twice", g->name, f.name);
            g->fields = xrealloc(g->fields, (size_t)(g->field_count + 1) * sizeof *g->fields);
            g->fields[g->field_count++] = f;
            return;
        }
        *c = before;
    }
    if (g->kind == GROUP_RECORD) fail(c->line, "a record has only fields: write \"field name: type\", or make it a class");
    ApiFunction f = { 0 };
    f.name = name(c, g->kind == GROUP_EVENTS);
    f.doc = xstrdup(doc);
    expect(c, "(");
    read_params(c, &f.params, &f.param_count);
    if (take(c, ":")) {
        Cursor list = *c;
        if (take(c, "(")) {
            do add_return(&f, read_type(c)); while (take(c, ","));
            expect(c, ")");
            space(c);
            if (*c->p) {                                  // it was a type in brackets: (A | B)[]
                *c = list;
                f.return_count = 0;
                add_return(&f, read_type(c));
            }
        } else {
            add_return(&f, read_type(c));
        }
    }
    add_function(g, &f, c->line);
}

void Manifest_Read(const char *path, const char *text) {
    current_file = path;
    int line = 0, group = -1;
    Text above = { 0 };                                   // the comment lines just above
    for (const char *p = text; *p;) {
        line++;
        const char *end = strchr(p, '\n');
        if (!end) end = p + strlen(p);
        char *s = copy_range(p, end);
        p = *end ? end + 1 : end;
        // The comment, outside quotes
        char *comment = NULL;
        bool quoted = false;
        for (char *q = s; *q && !comment; q++) {
            if (*q == '"') quoted = !quoted;
            else if (!quoted && q[0] == '/' && q[1] == '/') comment = q;
        }
        if (comment) { *comment = 0; comment += 2; while (*comment == ' ') comment++; }
        for (size_t n = strlen(s); n && strchr(" \t\r", s[n - 1]); n--) s[n - 1] = 0;
        if (comment) for (size_t n = strlen(comment); n && strchr(" \t\r", comment[n - 1]); n--) comment[n - 1] = 0;
        Cursor c = { s, line };
        space(&c);
        if (*c.p) {
            if (comment && comment[0]) out(&above, "%s%s", above.len ? " " : "", comment);
            read_entry(&c, &group, above.len ? above.s : "");
            space(&c);
            if (*c.p) fail(line, "did not expect \"%.30s\" here", c.p);
            above.len = 0;
        } else if (comment) {
            out(&above, "%s%s", above.len ? " " : "", comment);
        } else {
            above.len = 0;
        }
        free(s);
    }
    free(above.s);
}

// ---------- From the headers ----------

void Manifest_AddFunction(const char *module, const ApiFunction *fn) {
    add_function(open_group(GROUP_MODULE, module, ""), fn, 0);
}

void Manifest_AddEnum(const char *enum_name, char *const *values, int count) {
    Constants k = { xstrdup(enum_name), xstrdup(""), NULL, count, true };
    k.values = xrealloc(NULL, ((size_t)count + 1) * sizeof *k.values);
    for (int i = 0; i < count; i++) k.values[i] = xstrdup(values[i]);
    constants = xrealloc(constants, (size_t)(constants_count + 1) * sizeof *constants);
    constants[constants_count++] = k;
}

// ---------- Checks ----------

void Manifest_Check(void) {
    for (int i = 0; i < use_count; i++) {
        bool known = find_group(GROUP_CLASS, uses[i].name) || find_group(GROUP_RECORD, uses[i].name);
        for (int k = 0; k < constants_count && !known; k++) known = constants[k].c_enum && strcmp(constants[k].name, uses[i].name) == 0;
        if (known) continue;
        current_file = uses[i].file;
        fail(uses[i].line, "there is no type called '%s' (engine/api/README.md lists them)", uses[i].name);
    }
    // One name, one thing: they share the scripts' globals and the bindings' type names
    for (int i = 0; i < group_count; i++) {
        if (groups[i].kind > GROUP_RECORD) continue;
        for (int j = 0; j < i; j++)
            if (groups[j].kind <= GROUP_RECORD && strcmp(groups[i].name, groups[j].name) == 0) {
                fprintf(stderr, "bindgen: error: %s is both a %s and a %s\n", groups[i].name, group_words[groups[j].kind], group_words[groups[i].kind]);
                exit(1);
            }
    }
}

// ---------- JSON ----------

static void json_string(Text *o, const char *s) {
    out(o, "\"");
    for (; *s; s++) {
        unsigned char ch = (unsigned char)*s;
        if (ch == '"' || ch == '\\') out(o, "\\%c", ch);
        else if (ch < 32) out(o, "\\u%04x", ch);
        else out(o, "%c", ch);
    }
    out(o, "\"");
}

static void json_member(Text *o, const char *key, const char *value) {
    out(o, ", \"%s\": ", key);
    json_string(o, value);
}

static void json_field(Text *o, const ApiField *f) {
    out(o, "{\"name\": ");
    json_string(o, f->name);
    json_member(o, "type", f->type);
    if (f->optional) out(o, ", \"optional\": true");
    if (f->variadic) out(o, ", \"variadic\": true");
    if (f->doc[0]) json_member(o, "doc", f->doc);
    out(o, "}");
}

static void json_function(Text *o, const ApiFunction *f) {
    out(o, "{\"name\": ");
    json_string(o, f->name);
    if (f->native) out(o, ", \"native\": true");
    out(o, ", \"params\": [");
    for (int i = 0; i < f->param_count; i++) { if (i) out(o, ", "); json_field(o, &f->params[i]); }
    out(o, "], \"returns\": [");
    for (int i = 0; i < f->return_count; i++) { if (i) out(o, ", "); json_string(o, f->returns[i]); }
    out(o, "]");
    if (f->doc[0]) json_member(o, "doc", f->doc);
    out(o, "}");
}

static void json_group_body(Text *o, const Group *g, const char *indent) {
    if (g->field_count) {
        out(o, ",\n%s\"fields\": [", indent);
        for (int i = 0; i < g->field_count; i++) { out(o, "%s\n%s  ", i ? "," : "", indent); json_field(o, &g->fields[i]); }
        out(o, "]");
    }
    if (g->function_count) {
        out(o, ",\n%s\"functions\": [", indent);
        for (int i = 0; i < g->function_count; i++) { out(o, "%s\n%s  ", i ? "," : "", indent); json_function(o, &g->functions[i]); }
        out(o, "]");
    }
}

void Manifest_WriteJSON(Text *o) {
    out(o, "{\n\"generated\": \"by tools/bindgen from the EB_SCRIPT functions and engine/api: do not edit\",\n\"version\": 1");
    static const struct { GroupKind kind; const char *key; } named[] = {
        { GROUP_MODULE, "modules" }, { GROUP_CLASS, "classes" }, { GROUP_RECORD, "records" },
    };
    for (int k = 0; k < 3; k++) {
        out(o, ",\n\"%s\": [", named[k].key);
        bool first = true;
        for (int i = 0; i < group_count; i++) {
            if (groups[i].kind != named[k].kind) continue;
            out(o, "%s\n  {\"name\": ", first ? "" : ",");
            first = false;
            json_string(o, groups[i].name);
            if (groups[i].doc[0]) json_member(o, "doc", groups[i].doc);
            json_group_body(o, &groups[i], "   ");
            out(o, "}");
        }
        out(o, "]");
    }
    static const struct { GroupKind kind; const char *key; } single[] = {
        { GROUP_GLOBAL, "globals" }, { GROUP_HOOKS, "hooks" }, { GROUP_EVENTS, "events" },
    };
    for (int k = 0; k < 3; k++) {
        const Group *g = find_group(single[k].kind, "");
        out(o, ",\n\"%s\": {\"doc\": ", single[k].key);
        json_string(o, g ? g->doc : "");
        if (g) json_group_body(o, g, "   ");
        out(o, "}");
    }
    out(o, ",\n\"constants\": [");
    for (int i = 0; i < constants_count; i++) {
        out(o, "%s\n  {\"name\": ", i ? "," : "");
        json_string(o, constants[i].name);
        if (constants[i].c_enum) out(o, ", \"enum\": true");
        if (constants[i].doc[0]) json_member(o, "doc", constants[i].doc);
        out(o, ", \"values\": [");
        for (int v = 0; v < constants[i].count; v++) { if (v) out(o, ", "); json_string(o, constants[i].values[v]); }
        out(o, "]}");
    }
    out(o, "]\n}\n");
}

// ---------- For language libraries ----------

static bool gives_object(const ApiFunction *f) {
    for (int i = 0; i < f->return_count; i++) if (strcmp(f->returns[i], "object") == 0 || strcmp(f->returns[i], "object?") == 0) return true;
    return false;
}

// Python: a parameter may be given by name, so its name must not be a word of the language
static const char *const python_words[] = {
    "False", "None", "True", "and", "as", "assert", "async", "await", "break", "class", "continue", "def", "del", "elif", "else", "except",
    "finally", "for", "from", "global", "if", "import", "in", "is", "lambda", "match", "nonlocal", "not", "or", "pass", "raise", "return",
    "try", "while", "with", "yield", NULL
};
static const char *python_mark(const char *name) { return in_words(name, python_words) ? "_" : ""; }

// Whether every parameter from i on can be left out, so that i can be too
static bool can_end_before(const ApiFunction *f, int i) {
    for (; i < f->param_count; i++) if (!f->params[i].optional && !f->params[i].variadic) return false;
    return true;
}

// "raycast(origin, direction, max_distance=None, options=None)", for the languages that call by name
static void write_signatures(Text *o) {
    out(o, "\n#ifdef SCRIPT_API_SIGNATURES\n// Every function as Python writes it. module is World for the world's, \"\" for those with no table around\n"
           "// them. table: gives a table that is no list, so an empty one is an empty object.\n"
           "static const struct { const char *module, *name, *signature; bool table; } script_api_signatures[] = {");
    for (int i = 0; i < group_count; i++) {
        const Group *g = &groups[i];
        if (g->kind != GROUP_MODULE && g->kind != GROUP_GLOBAL && !(g->kind == GROUP_CLASS && strcmp(g->name, "World") == 0)) continue;
        for (int k = 0; k < g->function_count; k++) {
            const ApiFunction *f = &g->functions[k];
            out(o, "\n    { \"%s\", \"%s\", \"%s(", g->name, f->name, f->name);
            for (int p = 0; p < f->param_count; p++) {
                if (p) out(o, ", ");
                if (f->params[p].variadic) out(o, "*values");
                else out(o, "%s%s%s", f->params[p].name, python_mark(f->params[p].name), can_end_before(f, p) ? "=None" : "");
            }
            const char *type = f->return_count == 1 ? f->returns[0] : "";
            bool table = strncmp(type, "table", 5) == 0;
            size_t n = strlen(type);
            if (n && type[n - 1] == '?') n--;
            for (int r = 0; r < group_count && !table; r++) table = groups[r].kind == GROUP_RECORD && strlen(groups[r].name) == n && strncmp(groups[r].name, type, n) == 0;
            out(o, ")\", %s },", table ? "true" : "false");
        }
    }
    out(o, "\n    { 0, 0, 0, false }\n};\n#endif\n");
}

void Manifest_WriteHeader(Text *o) {
    out(o, "// Generated by tools/bindgen from the script API (engine/api): do not edit\n"
           "#include <stdbool.h>\n\n"
           "// Tables of functions or of constants\nstatic const char *const script_api_modules[] = {");
    for (int i = 0; i < group_count; i++) if (groups[i].kind == GROUP_MODULE) out(o, "\n    \"%s\",", groups[i].name);
    for (int i = 0; i < constants_count; i++) if (!constants[i].c_enum) out(o, "\n    \"%s\",", constants[i].name);
    out(o, "\n    0\n};\n\n// Functions with no table around them\nstatic const char *const script_api_globals[] = {");
    const Group *g = find_group(GROUP_GLOBAL, "");
    for (int i = 0; g && i < g->function_count; i++) out(o, "\n    \"%s\",", g->functions[i].name);
    out(o, "\n    0\n};\n\n// The world's functions\nstatic const char *const script_api_world[] = {");
    g = find_group(GROUP_CLASS, "World");
    for (int i = 0; g && i < g->function_count; i++) out(o, "\n    \"%s\",", g->functions[i].name);
    out(o, "\n    0\n};\n\n"
           "// Functions that give several results, or a table that belongs to the engine (object) and must\n"
           "// not be copied. module is \"\" for the functions of objects.\n"
           "static const struct { const char *module, *name; int results; bool object; } script_api_results[] = {");
    for (int i = 0; i < group_count; i++) {
        if (groups[i].kind != GROUP_MODULE && groups[i].kind != GROUP_CLASS) continue;
        for (int k = 0; k < groups[i].function_count; k++) {
            const ApiFunction *f = &groups[i].functions[k];
            if (f->return_count > 1 || gives_object(f))
                out(o, "\n    { \"%s\", \"%s\", %d, %s },", groups[i].kind == GROUP_MODULE ? groups[i].name : "", f->name, f->return_count, gives_object(f) ? "true" : "false");
        }
    }
    out(o, "\n    { 0, 0, 0, false }\n};\n");
    write_signatures(o);
}

// ---------- TypeScript ----------

// Editors read these types for JavaScript too: completion, and what a function takes.

static void ts_type(Cursor *c, Text *o);

static void ts_single(Cursor *c, Text *o) {
    static const char *const names[][2] = {
        { "integer", "number" }, { "entity", "Entity" }, { "vector2", "Vector2" }, { "vector3", "Vector3" }, { "vector4", "Vector4" },
        { "quaternion", "Quaternion" }, { "color", "Color" }, { "ray", "Ray" }, { "table", "Record<string, any>" }, { "object", "any" },
        { "nil", "undefined" }, { NULL, NULL }
    };
    Text t = { 0 };
    space(c);
    if (*c->p == '"') {
        const char *a = c->p++;
        while (*c->p != '"') c->p++;
        c->p++;
        out(&t, "%.*s", (int)(c->p - a), a);
    } else if (take(c, "(")) {
        out(&t, "(");
        ts_type(c, &t);
        expect(c, ")");
        out(&t, ")");
    } else {
        char *n = name(c, false);
        if (strcmp(n, "function") == 0) {
            out(&t, "((");
            if (take(c, "(")) {
                for (bool first = true; !take(c, ")"); first = false) {
                    if (!first) expect(c, ",");
                    bool rest = take(c, "...");
                    if (rest) out(&t, "%s...values", first ? "" : ", ");
                    else {
                        char *param = name(c, false);
                        out(&t, "%s%s", first ? "" : ", ", param);
                        free(param);
                    }
                    if (take(c, "?")) out(&t, "?");
                    expect(c, ":");
                    out(&t, ": ");
                    ts_type(c, &t);
                    if (rest) out(&t, "[]");
                }
            } else out(&t, "...values: any[]");
            out(&t, ") => ");
            if (take(c, ":")) ts_single(c, &t);
            else out(&t, "any");
            out(&t, ")");
        } else if (strcmp(n, "table") == 0 && take(c, "<")) {
            out(&t, "Record<string, ");
            ts_type(c, &t);
            expect(c, ">");
            out(&t, ">");
        } else {
            int i = 0;
            while (names[i][0] && strcmp(names[i][0], n) != 0) i++;
            out(&t, "%s", names[i][0] ? names[i][1] : n);
        }
        free(n);
    }
    while (take(c, "[]")) out(&t, "[]");
    out(o, "%s", t.s);
    free(t.s);
}

static void ts_type(Cursor *c, Text *o) {
    ts_single(c, o);
    while (take(c, "|")) { out(o, " | "); ts_single(c, o); }
    if (take(c, "?")) out(o, " | undefined");
}

static void ts(Text *o, const char *type_text) {
    Cursor c = { type_text, 0 };
    ts_type(&c, o);
}

static void ts_doc(Text *o, const char *indent, const char *doc) { if (doc && doc[0]) out(o, "%s/** %s */\n", indent, doc); }

static void ts_function(Text *o, const char *before, const ApiFunction *f) {
    static const char *const reserved[] = { "function", "in", "default", "delete", "new", "class", "var", "with", "this", "return", "case", NULL };
    out(o, "%s%s(", before, f->name);
    for (int i = 0; i < f->param_count; i++) {
        const ApiField *p = &f->params[i];
        // An optional one before one that is not can only be passed as undefined
        bool last = true;
        for (int k = i + 1; k < f->param_count; k++) last = last && (f->params[k].optional || f->params[k].variadic);
        if (p->variadic) out(o, "%s...values: ", i ? ", " : "");
        else out(o, "%s%s%s%s: ", i ? ", " : "", p->name, in_words(p->name, reserved) ? "_" : "", p->optional && last ? "?" : "");
        ts(o, p->type);
        if (p->variadic) out(o, "[]");
        if (p->optional && !last) out(o, " | undefined");
    }
    out(o, "): ");
    if (!f->return_count) out(o, "void");
    else if (f->return_count == 1) ts(o, f->returns[0]);
    else {
        out(o, "[");
        for (int i = 0; i < f->return_count; i++) { if (i) out(o, ", "); ts(o, f->returns[i]); }
        out(o, "]");
    }
    out(o, ";\n");
}

static void ts_field(Text *o, const char *before, const ApiField *f) {
    out(o, "%s%s%s: ", before, f->name, f->optional ? "?" : "");
    ts(o, f->type);
    out(o, ";\n");
}

void Manifest_WriteTypes(Text *o) {
    out(o, "%s",
        "// What scripts can call, for editors: completion, and what every function takes and gives.\n"
        "// Generated from the engine's script API: do not edit.\n\n"
        "/** An entity's number. No entity is undefined. */\ntype Entity = number;\n"
        "interface Vector2 { x: number; y: number }\n"
        "interface Vector3 { x: number; y: number; z: number }\n"
        "interface Vector4 { x: number; y: number; z: number; w: number }\n"
        "interface Quaternion { x: number; y: number; z: number; w: number }\n"
        "/** Each part is 0 to 255. */\ninterface Color { r: number; g: number; b: number; a: number }\n"
        "interface Ray { position: Vector3; direction: Vector3 }\n\n"
        "/** The components by name. The editor adds the project's to it. */\ninterface Components {}\n"
        "/** A component, in place: reading and writing its fields reads and writes the entity's. */\n"
        "type ComponentOf<K> = K extends keyof Components ? Components[K] : any;\n"
        "type ComponentName = keyof Components | (string & {});\n"
        "type PartsOf<T> = { [K in keyof T]?: T[K] extends object ? PartsOf<T[K]> | number[] : T[K] };\n\n"
        "/** Everything Lua scripts and the game's own C code define: Lua.name */\ndeclare const Lua: any;\n\n");
    for (int i = 0; i < group_count; i++) {
        const Group *g = &groups[i];
        if (g->kind == GROUP_CLASS || g->kind == GROUP_RECORD) {
            ts_doc(o, "", g->doc);
            out(o, "interface %s {\n", g->name);
            for (int k = 0; k < g->field_count; k++) { ts_doc(o, "    ", g->fields[k].doc); ts_field(o, "    ", &g->fields[k]); }
            for (int k = 0; k < g->function_count; k++) {
                const ApiFunction *f = &g->functions[k];
                ts_doc(o, "    ", f->doc);
                if (strcmp(g->name, "World") == 0 && strcmp(f->name, "get") == 0)
                    out(o, "    get<K extends ComponentName>(entity: Entity | undefined, type: K): ComponentOf<K> | undefined;\n");
                else if (strcmp(g->name, "World") == 0 && strcmp(f->name, "add") == 0)
                    out(o, "    add<K extends ComponentName>(entity: Entity, type: K, fields?: PartsOf<ComponentOf<K>>): ComponentOf<K>;\n");
                else if (strcmp(g->name, "World") == 0 && strcmp(f->name, "each") == 0)
                    out(o, "    each<K extends ComponentName[]>(...types: K): IterableIterator<[Entity, ...{ [I in keyof K]: ComponentOf<K[I]> }]>;\n");
                else ts_function(o, "    ", f);
            }
            out(o, "}\n\n");
        } else if (g->kind == GROUP_MODULE) {
            ts_doc(o, "", g->doc);
            out(o, "declare const %s: {\n", g->name);
            for (int k = 0; k < g->field_count; k++) { ts_doc(o, "    ", g->fields[k].doc); ts_field(o, "    ", &g->fields[k]); }
            for (int k = 0; k < g->function_count; k++) { ts_doc(o, "    ", g->functions[k].doc); ts_function(o, "    ", &g->functions[k]); }
            out(o, "};\n\n");
        } else if (g->kind == GROUP_GLOBAL) {
            for (int k = 0; k < g->field_count; k++) { ts_doc(o, "", g->fields[k].doc); ts_field(o, "declare const ", &g->fields[k]); }
            for (int k = 0; k < g->function_count; k++) { ts_doc(o, "", g->functions[k].doc); ts_function(o, "declare function ", &g->functions[k]); }
            out(o, "\n");
        } else if (g->kind == GROUP_HOOKS) {
            out(o, "/** What an entity's script may extend. The engine calls the functions it has. */\n"
                   "declare class EntityScript {\n    /** The entity the script is on */\n    entity: Entity;\n    world: World;\n}\ninterface EntityScript {\n");
            for (int k = 0; k < g->function_count; k++) {
                ApiFunction f = g->functions[k];
                char *optional = xrealloc(NULL, strlen(f.name) + 2);
                sprintf(optional, "%s?", f.name);
                f.name = optional;
                ts_doc(o, "    ", f.doc);
                ts_function(o, "    ", &f);
                free(optional);
            }
            out(o, "}\n\n");
        }
    }
    for (int i = 0; i < constants_count; i++) {
        ts_doc(o, "", constants[i].doc);
        if (constants[i].c_enum) {
            out(o, "type %s =", constants[i].name);
            for (int v = 0; v < constants[i].count; v++) out(o, "%s \"%s\"", v ? " |" : "", constants[i].values[v]);
            out(o, ";\n");
            continue;
        }
        out(o, "declare const %s: {", constants[i].name);
        for (int v = 0; v < constants[i].count; v++) out(o, " readonly \"%s\": number;", constants[i].values[v]);
        out(o, " };\n");
    }
    out(o, "declare const console: { log(...values: any[]): void; info(...values: any[]): void; debug(...values: any[]): void; warn(...values: any[]): void; error(...values: any[]): void };\n");
}
