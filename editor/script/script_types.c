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

void ScriptTypes_Update(const char *root) {
    static char done_for[1024];
    static int  done_types;
    static const void *done_last;                             // game code was loaded again: its types are new ones
    int types = Reflect_Count();
    const void *last = types ? Reflect_At(types - 1) : NULL;
    if (strcmp(done_for, root) == 0 && done_types == types && done_last == last) return;
    snprintf(done_for, sizeof done_for, "%s", root);
    done_types = types;
    done_last = last;

    const ScriptRuntime *js = Script_RuntimeOf("a.js");
    char path[1200];
    snprintf(path, sizeof path, "%s/endbullet.d.ts", js ? GetDirectoryPath(Script_RuntimeLibrary(js)) : "");
    char *api = FileExists(path) ? LoadFileText(path) : NULL;
    if (!api) return;                                         // the runtime is not installed: Play says so
    char *components = ScriptTypes_Components();
    Text all = { 0 };
    out(&all, "%s%s", api, components);
    UnloadFileText(api);
    free(components);
    snprintf(path, sizeof path, "%s/endbullet.d.ts", root);
    if (!same_as_file(path, all.s) && !SaveFileText(path, all.s)) Log_Warning("Script: cannot write %s", path);
    free(all.s);

    char other[1200];
    snprintf(path, sizeof path, "%s/jsconfig.json", root);
    snprintf(other, sizeof other, "%s/tsconfig.json", root);
    if (FileExists(path) || FileExists(other)) return;
    if (SaveFileText(path, "{\n    \"compilerOptions\": {\n        \"target\": \"es2023\",\n        \"module\": \"es2022\",\n        \"moduleResolution\": \"bundler\",\n"
                           "        \"lib\": [\"es2023\"],\n        \"strict\": false,\n        \"types\": [],\n        \"checkJs\": true\n    },\n"
                           "    \"include\": [\"endbullet.d.ts\", \"**/*.js\", \"**/*.mjs\"],\n    \"exclude\": [\"build\", \"export\", \"node_modules\"]\n}\n"))
        Log_Info("Script: made jsconfig.json and endbullet.d.ts, so that code editors know the engine's functions");
}
