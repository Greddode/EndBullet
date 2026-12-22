#include "script/script_types.h"
#include "engine/log.h"
#include "engine/reflect.h"
#include "engine/script_language.h"
#include <raylib.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { char *s; size_t n, cap; } Text;

static void out(Text *t, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (t->n + (size_t)n + 1 > t->cap) {
        t->cap = (t->n + (size_t)n + 1) * 2;
        t->s = realloc(t->s, t->cap);
        if (!t->s) abort();
    }
    va_start(ap, fmt);
    vsnprintf(t->s + t->n, t->cap - t->n, fmt, ap);
    va_end(ap);
    t->n += (size_t)n;
}

static void fields_of(Text *t, const TypeInfo *type, int depth);

static void field_type(Text *t, const FieldInfo *f, int depth) {
    static const char *const names[FIELD_KIND_COUNT] = {
        [FIELD_BOOL] = "boolean", [FIELD_I32] = "number", [FIELD_U32] = "number", [FIELD_F32] = "number", [FIELD_VEC2] = "Vector2",
        [FIELD_VEC3] = "Vector3", [FIELD_VEC4] = "Vector4", [FIELD_QUAT] = "Quaternion", [FIELD_COLOR] = "Color",
        [FIELD_STRING] = "string", [FIELD_ASSET] = "string", [FIELD_ENTITY] = "(Entity | undefined)",
    };
    bool list = f->count > 1 && f->kind != FIELD_STRING && f->kind != FIELD_ASSET && f->kind != FIELD_STRUCT;
    if (f->kind == FIELD_STRUCT) {
        out(t, "{\n");
        fields_of(t, f->type, depth + 1);
        out(t, "%*s}", depth * 4, "");
    } else if (f->kind == FIELD_ENUM) {
        out(t, "(");
        for (int i = 0; i < f->enum_count; i++) out(t, "%s\"%s\"", i ? " | " : "", f->enum_names && f->enum_names[i] ? f->enum_names[i] : "?");
        out(t, "%s)", f->enum_count ? "" : "number");
    } else out(t, "%s", names[f->kind] ? names[f->kind] : "any");
    if (list) out(t, "[]");
}

static void doc(Text *t, const char *text, int depth) {
    if (!text || !text[0]) return;
    out(t, "%*s/** ", depth * 4, "");
    for (const char *p = text; *p; p++) out(t, p[0] == '*' && p[1] == '/' ? "* " : "%c", *p);
    out(t, " */\n");
}

static void fields_of(Text *t, const TypeInfo *type, int depth) {
    for (int i = 0; type && i < type->field_count; i++) {
        const FieldInfo *f = &type->fields[i];
        doc(t, f->tooltip, depth);
        out(t, "%*s%s%s: ", depth * 4, "", f->flags & FIELD_READONLY ? "readonly " : "", f->name);
        field_type(t, f, depth);
        out(t, ";\n");
    }
}

char *ScriptTypes_Components(void) {
    Text t = { 0 };
    out(&t, "\n// ---------- Components ----------\n\ninterface Components {\n");
    for (int i = 0; i < Reflect_Count(); i++) {
        const TypeInfo *type = Reflect_At(i);
        doc(&t, type->tooltip, 1);
        out(&t, "    \"%s\": {\n", type->name);
        fields_of(&t, type, 2);
        out(&t, "    };\n");
    }
    out(&t, "}\n");
    return t.s;
}

static bool same_as_file(const char *path, const char *text) {
    char *now = FileExists(path) ? LoadFileText(path) : NULL;
    bool same = now && strcmp(now, text) == 0;
    if (now) UnloadFileText(now);
    return same;
}

// ---------- Python ----------

static void python_name(Text *t, const char *name) {          // a component's name as one of Python
    for (const char *p = name; *p; p++) out(t, "%c", (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') ? *p : '_');
}

static void python_doc(Text *t, const char *text, int depth) {
    if (!text || !text[0]) return;
    out(t, "%*s\"\"\"", depth * 4, "");
    for (const char *p = text; *p; p++) out(t, *p == '\\' || (*p == '"' && !p[1]) ? "\\%c" : "%c", *p);
    out(t, "\"\"\"\n");
}

static bool python_keyword(const char *name) {
    static const char *const words[] = { "and", "as", "assert", "async", "await", "break", "class", "continue", "def", "del", "elif", "else", "except", "finally", "for", "from",
                                         "global", "if", "import", "in", "is", "lambda", "nonlocal", "not", "or", "pass", "raise", "return", "try", "while", "with", "yield" };
    for (size_t i = 0; i < sizeof words / sizeof *words; i++) if (strcmp(words[i], name) == 0) return true;
    return false;
}

static void python_fields(Text *t, const TypeInfo *type, int depth) {
    static const char *const names[FIELD_KIND_COUNT] = {
        [FIELD_BOOL] = "bool", [FIELD_I32] = "int", [FIELD_U32] = "int", [FIELD_F32] = "float", [FIELD_VEC2] = "Vector2", [FIELD_VEC3] = "Vector3", [FIELD_VEC4] = "Vector4",
        [FIELD_QUAT] = "Quaternion", [FIELD_COLOR] = "Color", [FIELD_STRING] = "str", [FIELD_ASSET] = "str", [FIELD_ENTITY] = "Entity | None",
    };
    int written = 0;
    for (int i = 0; type && i < type->field_count; i++) {
        const FieldInfo *f = &type->fields[i];
        if (python_keyword(f->name)) continue;                // only getattr reaches it
        written++;
        bool list = f->count > 1 && f->kind != FIELD_STRING && f->kind != FIELD_ASSET && f->kind != FIELD_STRUCT;
        bool vector = f->kind == FIELD_VEC2 || f->kind == FIELD_VEC3 || f->kind == FIELD_VEC4 || f->kind == FIELD_QUAT || f->kind == FIELD_COLOR;
        if (f->kind == FIELD_STRUCT) {
            out(t, "%*sclass _Of_%s(Component):\n", depth * 4, "", f->name);
            python_fields(t, f->type, depth + 1);
            out(t, "%*s%s: _Of_%s\n", depth * 4, "", f->name, f->name);
        } else {
            out(t, "%*s%s: %s", depth * 4, "", f->name, list ? "list[" : "");
            if (f->kind == FIELD_ENUM && f->enum_count) {
                out(t, "Literal[");
                for (int k = 0; k < f->enum_count; k++) out(t, "%s\"%s\"", k ? ", " : "", f->enum_names && f->enum_names[k] ? f->enum_names[k] : "?");
                out(t, "]");
            } else if (vector && !list) out(t, "_%sField", names[f->kind]);
            else out(t, "%s", f->kind == FIELD_ENUM ? "int" : names[f->kind] ? names[f->kind] : "Any");
            out(t, "%s\n", list ? "]" : "");
        }
        python_doc(t, f->tooltip, depth);
    }
    if (!written) out(t, "%*spass\n", depth * 4, "");
}

char *ScriptTypes_Python(const char *api) {
    static const char begin[] = "    # components\n", end[] = "    # end of components\n";
    const char *a = strstr(api, begin), *b = a ? strstr(a, end) : NULL;
    if (!b) return NULL;
    Text t = { 0 };
    out(&t, "%.*s", (int)(a - api), api);
    static const char *const functions[] = {
        "    @overload\n    def get(self, entity: Entity | None, type: Literal[\"%s\"]) -> Component_",
        "    @overload\n    def add(self, entity: Entity, type: Literal[\"%s\"], fields: dict[str, Any] | Component | None = ..., **values: Any) -> Component_",
        "    @overload\n    def each(self, type: Literal[\"%s\"], /) -> Iterator[tuple[Entity, Component_",
    };
    static const char *const after[] = { " | None: ...\n", ": ...\n", "]]: ...\n" };
    static const char *const others[] = {
        "    def get(self, entity: Entity | None, type: str) -> Any: ...\n",
        "    def add(self, entity: Entity, type: str, fields: dict[str, Any] | Component | None = ..., **values: Any) -> Any: ...\n",
        "    def each(self, *types: str) -> Iterator[Any]: ...\n",
    };
    for (int k = 0; k < 3; k++) {
        for (int i = 0; i < Reflect_Count(); i++) {
            out(&t, functions[k], Reflect_At(i)->name);
            python_name(&t, Reflect_At(i)->name);
            out(&t, "%s", after[k]);
        }
        out(&t, "%s%s", Reflect_Count() ? "    @overload\n" : "", others[k]);
    }
    out(&t, "%s\n# ---------- Components ----------\n", b + sizeof end - 1);
    for (int i = 0; i < Reflect_Count(); i++) {
        out(&t, "\nclass Component_");
        python_name(&t, Reflect_At(i)->name);
        out(&t, "(Component):\n");
        python_doc(&t, Reflect_At(i)->tooltip, 1);
        python_fields(&t, Reflect_At(i), 1);
    }
    return t.s;
}

// ---------- Files ----------

// A file the runtimes folder has next to the language's library. Free with UnloadFileText.
static char *runtime_file(const char *script, const char *name) {
    const ScriptRuntime *runtime = Script_RuntimeOf(script);
    char path[1200];
    snprintf(path, sizeof path, "%s/%s", runtime ? GetDirectoryPath(Script_RuntimeLibrary(runtime)) : "", name);
    return FileExists(path) ? LoadFileText(path) : NULL;      // NULL: the runtime is not installed. Play says so
}

static void write(const char *root, const char *name, const char *text) {
    char path[1200];
    snprintf(path, sizeof path, "%s/%s", root, name);
    if (!same_as_file(path, text) && !SaveFileText(path, (char *)text)) Log_Warning("Script: cannot write %s", path);
}

static void update_js(const char *root) {
    char *api = runtime_file("a.js", "endbullet.d.ts");
    if (!api) return;
    char *components = ScriptTypes_Components();
    Text all = { 0 };
    out(&all, "%s%s", api, components);
    UnloadFileText(api);
    free(components);
    write(root, "endbullet.d.ts", all.s);
    free(all.s);

    char path[1200], other[1200];
    snprintf(path, sizeof path, "%s/jsconfig.json", root);
    snprintf(other, sizeof other, "%s/tsconfig.json", root);
    if (FileExists(path) || FileExists(other)) return;
    if (SaveFileText(path, "{\n    \"compilerOptions\": {\n        \"target\": \"es2023\",\n        \"module\": \"es2022\",\n        \"moduleResolution\": \"bundler\",\n"
                           "        \"lib\": [\"es2023\"],\n        \"strict\": false,\n        \"types\": [],\n        \"checkJs\": true\n    },\n"
                           "    \"include\": [\"endbullet.d.ts\", \"**/*.js\", \"**/*.mjs\"],\n    \"exclude\": [\"build\", \"export\", \"node_modules\"]\n}\n"))
        Log_Info("Script: made jsconfig.json and endbullet.d.ts, so that code editors know the engine's functions");
}

static void update_python(const char *root) {
    char *api = runtime_file("a.py", "endbullet.pyi");
    char *all = api ? ScriptTypes_Python(api) : NULL;
    if (api) UnloadFileText(api);
    if (!all) return;
    write(root, "endbullet.pyi", all);
    free(all);
    // The names are there without an import. Pyright, which VS Code's Python uses, reads that here.
    char path[1200];
    snprintf(path, sizeof path, "%s/__builtins__.pyi", root);
    if (FileExists(path)) return;
    if (SaveFileText(path, "# The engine's names are there without an import: this tells code editors so\nfrom endbullet import *\n"))
        Log_Info("Script: made endbullet.pyi and __builtins__.pyi, so that code editors know the engine's functions");
}

void ScriptTypes_Update(const char *root, bool js, bool python) {
    static char done_for[1024];
    static int  done_types;
    static bool done_js, done_python;
    static const void *done_last;                             // game code was loaded again: its types are new ones
    int types = Reflect_Count();
    const void *last = types ? Reflect_At(types - 1) : NULL;
    if (strcmp(done_for, root) != 0 || done_types != types || done_last != last) done_js = done_python = false;
    snprintf(done_for, sizeof done_for, "%s", root);
    done_types = types;
    done_last = last;
    if (js && !done_js) update_js(root);
    if (python && !done_python) update_python(root);
    done_js |= js;
    done_python |= python;
}
