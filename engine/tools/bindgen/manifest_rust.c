// The script API as Rust (languages/rust): one file, a part of the crate that scripts use.
#include "manifest.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const rust_words[] = {
    "abstract", "as", "async", "await", "become", "box", "break", "const", "continue", "do", "dyn", "else", "enum", "extern", "false", "final", "fn",
    "for", "gen", "if", "impl", "in", "let", "loop", "macro", "match", "mod", "move", "mut", "override", "priv", "pub", "ref", "return", "static",
    "struct", "trait", "true", "try", "type", "typeof", "unsafe", "unsized", "use", "virtual", "where", "while", "yield", NULL
};
static const char *const no_raw_words[] = { "self", "Self", "super", "crate", NULL };       // not even as r#self
static const char *before(const char *name) { return in_words(name, rust_words) ? "r#" : ""; }
static const char *after(const char *name) { return in_words(name, no_raw_words) ? "_" : ""; }

// ---------- Types ----------

static bool named(const ApiType *t, const char *name) { return t->kind == TYPE_NAME && strcmp(t->name, name) == 0; }
static bool is_text(const ApiType *t) {
    if (named(t, "string") || is_texts(t)) return true;
    for (int i = 0; i < constants_count; i++) if (constants[i].c_enum && named(t, constants[i].name)) return true;
    return false;
}
static bool is_record(const ApiType *t) { return t->kind == TYPE_NAME && find_group(GROUP_RECORD, t->name); }
static bool is_class(const ApiType *t) { return t->kind == TYPE_NAME && find_group(GROUP_CLASS, t->name); }
static bool is_value(const ApiType *t) { return (t->kind == TYPE_UNION && !is_text(t)) || named(t, "table") || named(t, "any"); }

static void bare_type(Text *o, const ApiType *t) {
    static const char *const names[][2] = {
        { "boolean", "bool" }, { "integer", "i64" }, { "number", "f64" }, { "entity", "Entity" }, { "vector2", "Vector2" }, { "vector3", "Vector3" },
        { "vector4", "Vector4" }, { "quaternion", "Quaternion" }, { "color", "Color" }, { "ray", "Ray" }, { "object", "Object" }, { NULL, NULL }
    };
    if (is_text(t)) out(o, "String");
    else if (is_value(t)) out(o, "Value");
    else if (t->kind == TYPE_FUNCTION) out(o, "Function");
    else if (t->kind == TYPE_LIST || t->kind == TYPE_MAP) {
        out(o, t->kind == TYPE_LIST ? "Vec<" : "BTreeMap<String, ");
        bare_type(o, t->of);
        out(o, ">");
    } else {
        int i = 0;
        while (names[i][0] && strcmp(names[i][0], t->name) != 0) i++;
        out(o, "%s", names[i][0] ? names[i][1] : t->name);
    }
}

// Of a field or a result. A Value says itself that there is nothing.
static void full_type(Text *o, const ApiType *t, bool optional) {
    optional = (optional || t->optional) && !is_value(t);
    if (optional) out(o, "Option<");
    bare_type(o, t);
    if (optional) out(o, ">");
}

// ---------- Functions ----------

static bool is_closure(const ApiField *p) {
    ApiType *t = parse_type(p->type);
    bool closure = t->kind == TYPE_FUNCTION && !t->optional && !p->optional;
    free_type(t);
    return closure;
}

static void parameter(Text *o, const ApiField *p, int index) {
    ApiType *t = parse_type(p->type);
    bool optional = p->optional || t->optional;
    out(o, "%s%s%s: ", before(p->name), p->name, after(p->name));
    if (p->variadic) out(o, "impl IntoArguments");
    else if (is_text(t)) out(o, optional ? "impl MaybeStr" : "impl Str");
    else if (named(t, "number")) out(o, optional ? "impl MaybeNumber" : "impl Number");
    else if (named(t, "integer")) out(o, optional ? "impl MaybeInteger" : "impl Integer");
    else if (is_value(t)) out(o, "impl Into<Value>");
    else if (t->kind == TYPE_FUNCTION && !optional) out(o, "impl IntoFunction<A%d>", index);
    else if (t->kind == TYPE_LIST) {
        out(o, optional ? "Option<&[" : "&[");
        if (is_text(t->of) && !optional) out(o, "impl Str"); else bare_type(o, t->of);
        out(o, optional ? "]>" : "]");
    } else if (is_class(t) || named(t, "object") || t->kind == TYPE_MAP || (is_record(t) && !optional)) {
        out(o, optional ? "Option<&" : "&");
        bare_type(o, t);
        if (optional) out(o, ">");
    } else {
        if (optional) out(o, "impl Into<Option<");
        bare_type(o, t);
        if (optional) out(o, ">>");
    }
    free_type(t);
}

// The parameter on its way to the engine
static void argument(Text *o, const ApiField *p) {
    ApiType *t = parse_type(p->type);
    bool optional = p->optional || t->optional;
    char name[160];
    snprintf(name, sizeof name, "%s%s%s", before(p->name), p->name, after(p->name));
    if (p->variadic) out(o, "&Spread(%s.into_arguments())", name);
    else if (is_text(t) || named(t, "number") || named(t, "integer")) out(o, "&%s", name);
    else if (is_value(t)) out(o, "&Into::<Value>::into(%s)", name);
    else if (t->kind == TYPE_FUNCTION && !optional) out(o, "&%s.into_function()", name);
    else if (t->kind == TYPE_LIST || t->kind == TYPE_MAP || is_class(t) || named(t, "object") || !optional) out(o, "&%s", name);
    else { out(o, "&Into::<Option<"); bare_type(o, t); out(o, ">>::into(%s)", name); }
    free_type(t);
}

static void comment(Text *o, const char *indent, const char *doc) { if (doc && doc[0]) out(o, "%s/// %s\n", indent, doc); }

static bool needs_words(const char *type_text) {               // what the type here does not tell
    ApiType *t = parse_type(type_text);
    bool needs = t->kind == TYPE_FUNCTION || t->kind == TYPE_UNION || is_texts(t);
    free_type(t);
    return needs;
}

static void write_function(Text *o, const char *module, const ApiFunction *f, const char *self, const char *name) {
    comment(o, "    ", f->doc);
    bool said = f->doc && f->doc[0];
    for (int i = 0; i < f->param_count; i++) {
        if (!needs_words(f->params[i].type)) continue;
        if (said) out(o, "    ///\n");
        said = true;
        out(o, "    /// `%s`: `%s`\n", f->params[i].name, f->params[i].type);
    }
    if (f->return_count == 1 && needs_words(f->returns[0])) out(o, "%s    /// Gives `%s`\n", said ? "    ///\n" : "", f->returns[0]);
    out(o, "    #[track_caller]\n    pub fn %s%s%s", before(name), name, after(name));
    int closures = 0;
    for (int i = 0; i < f->param_count; i++) if (is_closure(&f->params[i])) out(o, "%sA%d", closures++ ? ", " : "<", i);
    out(o, "%s(%s", closures ? ">" : "", self);
    for (int i = 0; i < f->param_count; i++) { if (i || self[0]) out(o, ", "); parameter(o, &f->params[i], i); }
    out(o, ")");
    if (f->return_count) out(o, " -> ");
    if (f->return_count > 1) out(o, "(");
    for (int i = 0; i < f->return_count; i++) {
        ApiType *t = parse_type(f->returns[i]);
        if (i) out(o, ", ");
        full_type(o, t, false);
        free_type(t);
    }
    if (f->return_count > 1) out(o, ")");
    bool method = strcmp(self, "&self") == 0;
    out(o, " {\n        static ENGINE: EngineFunction = EngineFunction::new(\"%s\", \"%s\", %s);\n        ENGINE.%s%s(%s&[", module, f->name, gives_object(f) ? "true" : "false",
        method ? "call_on" : "call", f->return_count > 1 ? "" : f->return_count ? "::<One<_>>" : "::<One<()>>", method ? "&self.0, " : "");
    for (int i = 0; i < f->param_count; i++) { if (i) out(o, ", "); argument(o, &f->params[i]); }
    out(o, "])%s\n    }\n", f->return_count > 1 ? "" : ".0");
}

// ---------- Records and classes ----------

static void write_record(Text *o, const Group *g) {
    comment(o, "", g->doc);
    out(o, "#[derive(Clone, Debug, Default, PartialEq)]\npub struct %s {\n", g->name);
    for (int i = 0; i < g->field_count; i++) {
        const ApiField *f = &g->fields[i];
        ApiType *t = parse_type(f->type);
        comment(o, "    ", f->doc);
        if (needs_words(f->type)) out(o, "    /// `%s`\n", f->type);
        out(o, "    pub %s%s%s: ", before(f->name), f->name, after(f->name));
        full_type(o, t, f->optional);
        out(o, ",\n");
        free_type(t);
    }
    out(o, "}\nimpl Give for %s {\n    fn put(&self, r: &mut Row) {\n        r.start();\n", g->name);
    for (int i = 0; i < g->field_count; i++) {
        const char *name = g->fields[i].name;
        out(o, "        r.field(\"%s\", &self.%s%s%s);\n", name, before(name), name, after(name));
    }
    out(o, "        r.end();\n    }\n}\nimpl Take for %s {\n    fn take(v: &RawValue) -> Self {\n        let mut to = Self::default();\n        each_field(v, |name, item| match name {\n", g->name);
    for (int i = 0; i < g->field_count; i++) {
        const char *name = g->fields[i].name;
        out(o, "            \"%s\" => to.%s%s%s = Take::take(item),\n", name, before(name), name, after(name));
    }
    out(o, "            _ => {}\n        });\n        to\n    }\n}\n\n");
}

static bool has_function(const Group *g, const char *start, const char *name) {
    size_t n = strlen(start);
    for (int i = 0; i < g->function_count; i++)
        if (strncmp(g->functions[i].name, start, n) == 0 && strcmp(g->functions[i].name + n, name) == 0) return true;
    return false;
}

static void write_class(Text *o, const Group *g) {
    comment(o, "", g->doc);
    out(o, "#[derive(Clone, Debug, Default, PartialEq)]\npub struct %s(pub Object);\n", g->name);
    out(o, "impl std::ops::Deref for %s { type Target = Object; fn deref(&self) -> &Object { &self.0 } }\n", g->name);
    out(o, "impl Give for %s { fn put(&self, r: &mut Row) { self.0.put(r) } }\n", g->name);
    out(o, "impl Take for %s { fn take(v: &RawValue) -> Self { %s(Take::take(v)) } }\n", g->name, g->name);
    out(o, "impl From<%s> for Value { fn from(v: %s) -> Value { v.0.into() } }\nimpl %s {\n", g->name, g->name, g->name);
    for (int i = 0; i < g->field_count; i++) {
        const ApiField *f = &g->fields[i];
        ApiType *t = parse_type(f->type);
        if (!has_function(g, "", f->name)) {
            comment(o, "    ", f->doc);
            out(o, "    #[track_caller]\n    pub fn %s%s%s(&self) -> ", before(f->name), f->name, after(f->name));
            full_type(o, t, f->optional);
            out(o, " { get_field(&self.0, &text_key(\"%s\")) }\n", f->name);
        }
        if (!has_function(g, "set_", f->name)) {
            ApiField value = *f;
            value.name = "value";
            out(o, "    #[track_caller]\n    pub fn set_%s%s(&self, ", f->name, is_closure(&value) ? "<A0>" : "");
            parameter(o, &value, 0);
            out(o, ") { set(&self.0, &text_key(\"%s\"), ", f->name);
            argument(o, &value);
            out(o, ") }\n");
        }
        free_type(t);
    }
    for (int i = 0; i < g->function_count; i++) write_function(o, g->name, &g->functions[i], "&self", g->functions[i].name);
    out(o, "}\n\n");
}

// ---------- Entity scripts ----------

static void write_hooks(Text *o) {
    const Group *g = find_group(GROUP_HOOKS, "");
    Text calls = { 0 };
    out(o, "/// The script of an entity. The engine calls the functions it has.\n#[allow(unused_variables)]\npub trait EntityScript: Sized + 'static {\n"
           "    /// Makes the script's object, for the entity it is on\n    fn new(entity: Entity) -> Self;\n");
    for (int i = 0; g && i < g->function_count; i++) {
        const ApiFunction *f = &g->functions[i];
        comment(o, "    ", f->doc);
        out(o, "    fn %s%s(&mut self", before(f->name), f->name);
        out(&calls, "        \"%s\" => script.%s%s(", f->name, before(f->name), f->name);
        for (int k = 0; k < f->param_count; k++) {
            const ApiField *p = &f->params[k];
            ApiType *t = parse_type(p->type);
            bool optional = (p->optional || t->optional) && !is_value(t), text = is_text(t) && !optional, value = is_value(t);
            out(o, ", %s%s%s: ", before(p->name), p->name, after(p->name));
            out(&calls, "%s%s", k ? ", " : "", text || value ? "&" : "");
            // f32 is what components have
            Text type = { 0 };
            if (named(t, "number")) out(&type, optional ? "Option<f32>" : "f32"); else full_type(&type, t, p->optional);
            out(o, "%s", text ? "&str" : value ? "&Value" : type.s);
            out(&calls, "<%s as Take>::take(argument(args, %d))", type.s, k);
            free(type.s);
            free_type(t);
        }
        out(o, ") { missing() }\n");
        out(&calls, "),\n");
    }
    out(o, "    /// `keep!` writes it\n    fn keep_state(&mut self, state: &mut State) {}\n}\n\n"
           "/// Calls the function of that name; false if no script has one\npub(crate) fn call_hook<T: EntityScript>(script: &mut T, name: &str, args: &[RawValue]) -> bool {\n"
           "    match name {\n%s        _ => return false,\n    }\n    true\n}\n", calls.s ? calls.s : "");
    free(calls.s);
}

// ---------- All of it ----------

void Manifest_WriteRust(Text *o) {
    out(o, "// Everything the engine offers to scripts. Generated from the engine's script API: do not edit.\n"
           "use crate::ffi::RawValue;\nuse std::collections::BTreeMap;\n\n");
    for (int i = 0; i < group_count; i++) {
        const Group *g = &groups[i];
        bool world = g->kind == GROUP_CLASS && strcmp(g->name, "World") == 0;
        if (g->kind == GROUP_RECORD) { write_record(o, g); continue; }
        if (g->kind == GROUP_CLASS && !world) { write_class(o, g); continue; }
        if (g->kind != GROUP_MODULE && !world) continue;
        if (Manifest_WithComponent(g->name)) out(o, "// with component: %s\n", g->name);        // its functions are the component's
        else if (!world) { comment(o, "", g->doc); out(o, "pub struct %s;\n", g->name); }
        out(o, "impl %s {\n", g->name);
        for (int k = 0; k < g->function_count; k++) {
            const ApiFunction *f = &g->functions[k];
            char name[160];
            // World has these itself, for a component's type
            static const char *const with_type[] = { "has", "remove", "count", NULL };
            if (world && (strcmp(f->name, "get") == 0 || strcmp(f->name, "add") == 0 || strcmp(f->name, "each") == 0)) continue;
            snprintf(name, sizeof name, "%s%s", f->name, world && in_words(f->name, with_type) ? "_named" : "");
            write_function(o, world ? "world" : g->name, f, world ? "self" : "", name);
        }
        out(o, "}\n\n");
    }
    for (int i = 0; i < constants_count; i++) {
        const Constants *k = &constants[i];
        if (k->c_enum) continue;
        comment(o, "", k->doc);
        out(o, "pub mod %s {\n    use crate::value::Constant;\n", k->name);
        for (int v = 0; v < k->count; v++)
            out(o, "    pub const %s%s: Constant = Constant { module: \"%s\", name: \"%s\" };\n", is_name_start(k->values[v][0]) ? "" : "_", k->values[v], k->name, k->values[v]);
        out(o, "}\n\n");
    }
    write_hooks(o);
}
