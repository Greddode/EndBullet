// The script API as C++ (languages/cpp): declarations that editors can complete from, with the documentation,
// and the definitions, which a project compiles once.
#include "manifest.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const cpp_words[] = {
    "alignas", "alignof", "and", "asm", "auto", "bool", "break", "case", "catch", "char", "class", "concept", "const", "continue", "default", "delete",
    "do", "double", "else", "enum", "explicit", "export", "extern", "false", "float", "for", "friend", "goto", "if", "inline", "int", "long", "mutable",
    "namespace", "new", "noexcept", "not", "operator", "or", "private", "protected", "public", "register", "requires", "return", "short", "signed",
    "sizeof", "static", "struct", "switch", "template", "this", "throw", "true", "try", "typedef", "typename", "union", "unsigned", "using",
    "virtual", "void", "volatile", "while", "xor", NULL
};
static const char *mark(const char *name) { return in_words(name, cpp_words) ? "_" : ""; }

// Modules with the name of a component. The component is the struct of that name (the editor writes it), and
// has the module's functions from the struct that is written here: Camera2DFunctions.
static const char *const with_component[] = {
    "Animator", "Camera2D", "Prefab", "Scatter", "SpriteAnimator", "Stats", "Terrain", "Timeline", "TileMap", "Water", NULL
};
bool Manifest_WithComponent(const char *module) { return in_words(module, with_component); }
static const char *functions_mark(const char *module) { return Manifest_WithComponent(module) ? "Functions" : ""; }

// ---------- Types ----------

typedef enum { RESULT, PARAMETER } Use;                        // RESULT also for fields

static bool named(const ApiType *t, const char *name) { return t->kind == TYPE_NAME && strcmp(t->name, name) == 0; }
static bool is_text(const ApiType *t) {
    if (named(t, "string") || is_texts(t)) return true;
    for (int i = 0; i < constants_count; i++) if (constants[i].c_enum && named(t, constants[i].name)) return true;
    return false;
}
static bool is_record(const ApiType *t) { return t->kind == TYPE_NAME && find_group(GROUP_RECORD, t->name); }
static bool is_class(const ApiType *t) { return t->kind == TYPE_NAME && find_group(GROUP_CLASS, t->name); }
static bool is_value(const ApiType *t) { return (t->kind == TYPE_UNION && !is_text(t)) || named(t, "table") || named(t, "any"); }
// Has a way of its own to say that there is none
static bool has_none(const ApiType *t) { return is_value(t) || is_class(t) || named(t, "entity") || named(t, "object") || t->kind == TYPE_FUNCTION; }
static bool all_optional(const Group *g) {
    for (int i = 0; i < g->field_count; i++) if (!g->fields[i].optional) return false;
    return true;
}
static bool is_options(const ApiType *t) { return is_record(t) && all_optional(find_group(GROUP_RECORD, t->name)); }

static void bare_type(Text *o, const ApiType *t, Use use) {
    static const char *const names[][2] = {
        { "boolean", "bool" }, { "integer", "int64_t" }, { "number", "double" }, { "entity", "Entity" }, { "vector2", "Vector2" }, { "vector3", "Vector3" },
        { "vector4", "Vector4" }, { "quaternion", "Quaternion" }, { "color", "Color" }, { "ray", "Ray" }, { "object", "Object" }, { NULL, NULL }
    };
    if (is_text(t)) out(o, use == PARAMETER ? "std::string_view" : "std::string");
    else if (is_value(t)) out(o, "Value");
    else if (t->kind == TYPE_FUNCTION) out(o, "Function");
    else if (t->kind == TYPE_LIST || t->kind == TYPE_MAP) {
        out(o, t->kind == TYPE_LIST ? "std::vector<" : "std::map<std::string, ");
        bare_type(o, t->of, RESULT);
        out(o, ">");
    } else {
        int i = 0;
        while (names[i][0] && strcmp(names[i][0], t->name) != 0) i++;
        out(o, "%s", names[i][0] ? names[i][1] : t->name);
    }
}

static void full_type(Text *o, const ApiType *t, bool optional, Use use) {
    optional = (optional || t->optional) && !has_none(t);
    if (optional) out(o, "std::optional<");
    bare_type(o, t, use);
    if (optional) out(o, ">");
}

static void parameter(Text *o, const ApiField *p, bool default_value) {
    ApiType *t = parse_type(p->type);
    bool options = p->optional && is_options(t);
    bool by_reference = is_value(t) || is_class(t) || is_record(t) || named(t, "object") || named(t, "ray") || t->kind == TYPE_FUNCTION || t->kind == TYPE_LIST || t->kind == TYPE_MAP;
    if (by_reference) out(o, "const ");
    full_type(o, t, p->optional && !options, PARAMETER);
    out(o, by_reference ? " &%s%s" : " %s%s", p->name, mark(p->name));
    if (default_value && p->optional) out(o, " = {}");
    free_type(t);
}

static void result(Text *o, const ApiFunction *f) {
    if (!f->return_count) { out(o, "void"); return; }
    if (f->return_count > 1) out(o, "std::tuple<");
    for (int i = 0; i < f->return_count; i++) {
        ApiType *t = parse_type(f->returns[i]);
        if (i) out(o, ", ");
        full_type(o, t, false, RESULT);
        free_type(t);
    }
    if (f->return_count > 1) out(o, ">");
}

// ---------- Functions ----------

// What the C++ type does not tell is told in the comment
static bool needs_words(const char *type_text) {
    ApiType *t = parse_type(type_text);
    bool needs = t->kind == TYPE_FUNCTION || (t->kind == TYPE_UNION) || is_texts(t);
    free_type(t);
    return needs;
}

static void comment(Text *o, const char *indent, const char *doc) { if (doc && doc[0]) out(o, "%s// %s\n", indent, doc); }

static void function_comment(Text *o, const ApiFunction *f) {
    comment(o, "    ", f->doc);
    for (int i = 0; i < f->param_count; i++) if (needs_words(f->params[i].type)) out(o, "    // %s: %s\n", f->params[i].name, f->params[i].type);
    if (f->return_count == 1 && needs_words(f->returns[0])) out(o, "    // gives %s\n", f->returns[0]);
}

static bool is_variadic(const ApiFunction *f) { return f->param_count && f->params[f->param_count - 1].variadic; }

static void parameters(Text *o, const ApiFunction *f, bool defaults) {
    int count = f->param_count - is_variadic(f);
    for (int i = 0; i < count; i++) { if (i) out(o, ", "); parameter(o, &f->params[i], defaults); }
    if (is_variadic(f)) out(o, "%sconst std::vector<Value> &values", count ? ", " : "");
}

static void declare(Text *o, const ApiFunction *f, bool is_static) {
    function_comment(o, f);
    const char *start = is_static ? "static " : "", *end = is_static ? "" : " const";
    out(o, "    %s", start);
    result(o, f);
    out(o, " %s%s(", f->name, is_variadic(f) ? "_list" : mark(f->name));
    parameters(o, f, true);
    out(o, ")%s;\n", end);
    if (!is_variadic(f)) return;
    // Any number of values, of any type
    int count = f->param_count - 1;
    out(o, "    template <class... A> %s", start);
    result(o, f);
    out(o, " %s%s(", f->name, mark(f->name));
    for (int i = 0; i < count; i++) { parameter(o, &f->params[i], false); out(o, ", "); }
    out(o, "const A &...values)%s { return %s_list(", end, f->name);
    for (int i = 0; i < count; i++) out(o, "%s%s, ", f->params[i].name, mark(f->params[i].name));
    out(o, "{ Value(values)... }); }\n");
}

static void define(Text *o, const char *owner, const char *module, const ApiFunction *f, bool method) {
    result(o, f);
    out(o, " %s::%s%s(", owner, f->name, is_variadic(f) ? "_list" : mark(f->name));
    parameters(o, f, false);
    out(o, ")%s {\n    static detail::EngineFunction engine_{ \"%s\", \"%s\"%s };\n    return engine_.%s<", method || strcmp(module, "world") == 0 ? " const" : "",
        module, f->name, gives_object(f) ? ", true" : "", method ? "call_on" : "call");
    result(o, f);
    out(o, ">(%s", method ? "*this" : "");
    for (int i = 0; i < f->param_count; i++) {
        const ApiField *p = &f->params[i];
        ApiType *t = parse_type(p->type);
        const char *before = p->variadic ? "detail::Spread{ " : named(t, "entity") ? "detail::OfEntity{ " : p->optional && is_options(t) ? "detail::OrNil{ " : "";
        out(o, "%s%s%s%s%s", i || method ? ", " : "", before, p->name, mark(p->name), before[0] ? " }" : "");
        free_type(t);
    }
    out(o, ");\n}\n");
}

// ---------- Records and classes ----------

static void write_record(Text *o, const Group *g) {
    comment(o, "", g->doc);
    out(o, "struct %s {\n", g->name);
    for (int i = 0; i < g->field_count; i++) {
        const ApiField *f = &g->fields[i];
        ApiType *t = parse_type(f->type);
        comment(o, "    ", f->doc);
        if (needs_words(f->type)) out(o, "    // %s\n", f->type);
        out(o, "    ");
        full_type(o, t, f->optional, RESULT);
        out(o, " %s%s{};\n", f->name, mark(f->name));
        free_type(t);
    }
    out(o, "};\n");
}

static bool has_function(const Group *g, const char *before, const char *name) {
    size_t n = strlen(before);
    for (int i = 0; i < g->function_count; i++)
        if (strncmp(g->functions[i].name, before, n) == 0 && strcmp(g->functions[i].name + n, name) == 0) return true;
    return false;
}

static void write_class(Text *o, const Group *g) {
    comment(o, "", g->doc);
    out(o, "struct %s : Object {\n", g->name);
    for (int i = 0; i < g->field_count; i++) {
        const ApiField *f = &g->fields[i];
        ApiType *t = parse_type(f->type);
        comment(o, "    ", f->doc);
        out(o, "    ");
        full_type(o, t, f->optional, RESULT);
        out(o, " %s%s() const;\n", f->name, mark(f->name));
        if (!has_function(g, "set_", f->name)) {
            out(o, "    void set_%s(const ", f->name);
            full_type(o, t, f->optional, RESULT);
            out(o, " &value) const;\n");
        }
        free_type(t);
    }
    for (int i = 0; i < g->function_count; i++) declare(o, &g->functions[i], false);
    out(o, "};\n");
}

static void define_class(Text *o, const Group *g) {
    for (int i = 0; i < g->field_count; i++) {
        const ApiField *f = &g->fields[i];
        ApiType *t = parse_type(f->type);
        full_type(o, t, f->optional, RESULT);
        out(o, " %s::%s%s() const { return detail::get_field<", g->name, f->name, mark(f->name));
        full_type(o, t, f->optional, RESULT);
        out(o, ">(*this, \"%s\"); }\n", f->name);
        if (!has_function(g, "set_", f->name)) {
            out(o, "void %s::set_%s(const ", g->name, f->name);
            full_type(o, t, f->optional, RESULT);
            out(o, " &value) const { detail::set_field(*this, \"%s\", %s); }\n", f->name, named(t, "entity") ? "detail::OfEntity{ value }" : "value");
        }
        free_type(t);
    }
    for (int i = 0; i < g->function_count; i++) define(o, g->name, g->name, &g->functions[i], true);
}

static void define_record(Text *o, const Group *g) {
    out(o, "void put(Row &r, const %s &v) {\n    r.add(EB_TABLE);\n", g->name);
    for (int i = 0; i < g->field_count; i++) {
        const ApiField *f = &g->fields[i];
        ApiType *t = parse_type(f->type);
        out(o, "    put_field(r, \"%s\", %sv.%s%s%s);\n", f->name, named(t, "entity") ? "OfEntity{ " : "", f->name, mark(f->name), named(t, "entity") ? " }" : "");
        free_type(t);
    }
    out(o, "    r.add(EB_END);\n}\n%s Take<%s>::take(const EbValue &v) {\n    %s record;\n    each_in(v, [&](const EbValue &key, const EbValue &item) {\n"
           "        if (key.kind != EB_STRING) return;\n        std::string_view name(key.as.string, key.length);\n", g->name, g->name, g->name);
    for (int i = 0; i < g->field_count; i++) {
        const ApiField *f = &g->fields[i];
        out(o, "        %sif (name == \"%s\") read(record.%s%s, item);\n", i ? "else " : "", f->name, f->name, mark(f->name));
    }
    out(o, "    });\n    return record;\n}\n");
}

// A struct is written after those it has in it, or takes a default value of
static bool *written;
static void write_after_its_parts(Text *o, int index) {
    if (written[index]) return;
    written[index] = true;
    const Group *g = &groups[index];
    for (int i = 0; i < g->field_count + g->function_count; i++) {
        const ApiFunction *f = i < g->field_count ? NULL : &g->functions[i - g->field_count];
        for (int k = 0; k < (f ? f->param_count : 1); k++) {
            ApiType *t = parse_type(f ? f->params[k].type : g->fields[i].type);
            const ApiType *in = t->kind == TYPE_LIST || t->kind == TYPE_MAP ? t->of : t;
            for (int other = 0; other < group_count; other++)
                if ((groups[other].kind == GROUP_RECORD || groups[other].kind == GROUP_CLASS) && named(in, groups[other].name) && strcmp(in->name, "World") != 0)
                    write_after_its_parts(o, other);
            free_type(t);
        }
    }
    if (g->kind == GROUP_RECORD) write_record(o, g); else write_class(o, g);
    out(o, "\n");
}

// ---------- Entity scripts ----------

static void hook_type(Text *o, const ApiField *p, bool parameter_of) {
    ApiType *t = parse_type(p->type);
    if (parameter_of && is_value(t)) out(o, "const Value &");
    else { full_type(o, t, p->optional, PARAMETER); if (parameter_of) out(o, " "); }
    free_type(t);
}

static void write_hooks(Text *h, Text *c) {
    const Group *g = find_group(GROUP_HOOKS, "");
    out(h, "class State;\n// The script of an entity: a class that extends this. The engine calls the functions it has.\n"
           "struct EntityScript {\n    EntityScript() : entity(detail::being_made) {}\n    virtual ~EntityScript() = default;\n    EntityScript(const EntityScript &) = delete;\n\n"
           "    const Entity entity;                      // the one the script is on\n\n");
    out(c, "int detail::call_hook(EntityScript &script, std::string_view name, const EbValue *args, int count) {\n"
           "    [[maybe_unused]] auto arg = [&](int i) -> const EbValue & { return i < count ? args[i] : nothing; };\n    missing = false;\n");
    for (int i = 0; g && i < g->function_count; i++) {
        const ApiFunction *f = &g->functions[i];
        comment(h, "    ", f->doc);
        out(h, "    virtual void %s(", f->name);
        out(c, "    %sif (name == \"%s\") script.%s(", i ? "else " : "", f->name, f->name);
        for (int k = 0; k < f->param_count; k++) {
            out(h, "%s", k ? ", " : "");
            hook_type(h, &f->params[k], true);
            out(h, "/*%s*/", f->params[k].name);
            out(c, "%stake<", k ? ", " : "");
            hook_type(c, &f->params[k], false);
            out(c, ">(arg(%d))", k);
        }
        out(h, ") { detail::missing = true; }\n");
        out(c, ");\n");
    }
    out(h, "    virtual void keep_state(State &) {}       // EB_KEEP writes it\n};\n\n");
    out(c, "    else return EB_CALL_MISSING;\n    return std::exchange(missing, false) ? EB_CALL_MISSING : EB_CALL_OK;\n}\n\n");
}

// ---------- All of it ----------

void Manifest_WriteCpp(Text *h, Text *c) {
    out(h, "#pragma once\n// Everything the engine offers to scripts. Generated from the engine's script API: do not edit.\n// Included by endbullet.hpp.\n\nnamespace eb {\n\n");
    out(c, "// Generated from the engine's script API: do not edit.\n#include \"endbullet.hpp\"\n\nnamespace eb {\n\n");

    written = xrealloc(NULL, (size_t)group_count * sizeof *written);
    memset(written, 0, (size_t)group_count * sizeof *written);
    for (int i = 0; i < group_count; i++) if (groups[i].kind == GROUP_RECORD || groups[i].kind == GROUP_CLASS) out(h, "struct %s;\n", strcmp(groups[i].name, "World") == 0 ? "WorldFunctions" : groups[i].name);
    out(h, "\n");
    for (int i = 0; i < group_count; i++)
        if ((groups[i].kind == GROUP_RECORD || groups[i].kind == GROUP_CLASS) && strcmp(groups[i].name, "World") != 0) write_after_its_parts(h, i);
    free(written);

    out(h, "namespace detail {\n");
    out(c, "namespace detail {\ntemplate <class T> static void read(T &to, const EbValue &from) { to = take<T>(from); }\n");
    for (int i = 0; i < group_count; i++) {
        if (groups[i].kind != GROUP_RECORD) continue;
        out(h, "void put(Row &r, const %s &v);\ntemplate <> struct Take<%s> { static %s take(const EbValue &v); };\n", groups[i].name, groups[i].name, groups[i].name);
        define_record(c, &groups[i]);
    }
    out(h, "} // namespace detail\n\n");
    out(c, "} // namespace detail\n\n");

    for (int i = 0; i < group_count; i++) {
        const Group *g = &groups[i];
        bool world = g->kind == GROUP_CLASS && strcmp(g->name, "World") == 0;
        if (g->kind == GROUP_CLASS && !world) { define_class(c, g); continue; }
        if (g->kind != GROUP_MODULE && !world) continue;
        char owner[128];
        snprintf(owner, sizeof owner, "%s%s", g->name, world ? "Functions" : functions_mark(g->name));
        comment(h, "", g->doc);
        out(h, "struct %s {\n", owner);
        for (int k = 0; k < g->function_count; k++) {
            const ApiFunction *f = &g->functions[k];
            // World has these itself, for a component's type
            if (world && (strcmp(f->name, "get") == 0 || strcmp(f->name, "add") == 0 || strcmp(f->name, "each") == 0)) continue;
            declare(h, f, !world);
            define(c, owner, world ? "world" : g->name, f, false);
        }
        out(h, "};\n\n");
    }

    for (int i = 0; i < constants_count; i++) {
        const Constants *k = &constants[i];
        if (k->c_enum) continue;
        comment(h, "", k->doc);
        out(h, "namespace %s {\n", k->name);
        for (int v = 0; v < k->count; v++) out(h, "    inline constexpr detail::Constant %s%s{ \"%s\", \"%s\" };\n", is_name_start(k->values[v][0]) ? "" : "_", k->values[v], k->name, k->values[v]);
        out(h, "}\n\n");
    }
    write_hooks(h, c);
    out(h, "} // namespace eb\n");
    out(c, "} // namespace eb\n");
}
