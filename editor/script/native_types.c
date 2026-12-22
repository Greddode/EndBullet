#include "script/native_types.h"
#include "engine/reflect.h"
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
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

// ---------- Names ----------

static bool in_list(const char *name, const char *const *list) {
    for (int i = 0; list[i]; i++) if (strcmp(list[i], name) == 0) return true;
    return false;
}

static const char *const cpp_words[] = {
    "alignas", "alignof", "and", "asm", "auto", "bool", "break", "case", "catch", "char", "class", "concept", "const", "continue", "default", "delete",
    "do", "double", "else", "enum", "explicit", "export", "extern", "false", "float", "for", "friend", "goto", "if", "inline", "int", "long", "mutable",
    "namespace", "new", "noexcept", "not", "operator", "or", "private", "protected", "public", "register", "requires", "return", "short", "signed",
    "sizeof", "static", "struct", "switch", "template", "this", "throw", "true", "try", "typedef", "typename", "union", "unsigned", "using",
    "virtual", "void", "volatile", "while", "xor", NULL
};

// Any text as a name of the language: "Point light" is Point_light
static void identifier(const char *name, char *to, size_t size) {
    size_t n = 0;
    if (name[0] >= '0' && name[0] <= '9') to[n++] = '_';
    for (const char *p = name; *p && n + 2 < size; p++)
        to[n++] = (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') ? *p : '_';
    if (!n) to[n++] = '_';
    to[n] = 0;
    if (in_list(to, cpp_words)) { to[n] = '_'; to[n + 1] = 0; }
}

// "blend_mode" as the name of a type: BlendMode
static void type_identifier(const char *name, char *to, size_t size) {
    size_t n = 0;
    bool upper = true;
    for (const char *p = name; *p && n + 1 < size; p++) {
        if (*p == '_') { upper = true; continue; }
        to[n++] = upper && *p >= 'a' && *p <= 'z' ? (char)(*p - 'a' + 'A') : *p;
        upper = false;
    }
    to[n] = 0;
}

static void comment(Text *t, const char *indent, const char *text, const char *more) {
    if ((!text || !text[0]) && !more[0]) return;
    out(t, "%s// ", indent);
    for (const char *p = text ? text : ""; *p; p++) out(t, "%c", *p == '\n' || *p == '\r' || *p == '\\' ? ' ' : *p);
    out(t, "%s%s\n", text && text[0] && more[0] ? " " : "", more);
}

static uint32_t kind_align(const FieldInfo *f) {
    return f->kind == FIELD_BOOL || f->kind == FIELD_COLOR || f->kind == FIELD_STRING || f->kind == FIELD_ASSET ? 1 : f->kind == FIELD_STRUCT ? (f->type ? f->type->align : 1) : 4;
}

// ---------- C++ ----------

static void cpp_float(Text *t, float x) {
    char s[48];
    if (!isfinite(x)) x = 0;
    snprintf(s, sizeof s, "%.9g", x);
    out(t, "%s%sf", s, strpbrk(s, ".e") ? "" : ".0");
}

// The value a new component has, as an initializer without its braces
static void cpp_value(Text *t, const FieldInfo *f, const char *p, const char *enum_type) {
    uint32_t one = f->size / (f->count ? f->count : 1);
    for (uint32_t i = 0; i < f->count; i++, p += one) {
        if (i) out(t, ", ");
        switch (f->kind) {
        case FIELD_BOOL: out(t, *(const bool *)p ? "true" : "false"); break;
        case FIELD_I32: { int32_t x; memcpy(&x, p, 4); out(t, x == INT32_MIN ? "INT32_MIN" : "%d", x); break; }
        case FIELD_U32: case FIELD_ENTITY: { uint32_t x; memcpy(&x, p, 4); out(t, "%uu", x); break; }
        case FIELD_ENUM: { int32_t x; memcpy(&x, p, 4); if (enum_type[0]) out(t, "%s(%d)", enum_type, x); else out(t, "%d", x); break; }
        case FIELD_COLOR: out(t, "Color{ %u, %u, %u, %u }", (unsigned char)p[0], (unsigned char)p[1], (unsigned char)p[2], (unsigned char)p[3]); break;
        case FIELD_STRING: case FIELD_ASSET:
            out(t, "\"");
            for (uint32_t k = 0; k + 1 < f->size && p[k]; k++) {
                unsigned char c = (unsigned char)p[k];
                if (c == '"' || c == '\\' || c < 32 || c > 126) out(t, "\\%03o", c); else out(t, "%c", c);
            }
            out(t, "\"");
            break;
        case FIELD_STRUCT: break;                             // its own values
        default: {
            float x[4] = { 0 };
            int parts = f->kind == FIELD_F32 ? 1 : f->kind == FIELD_VEC2 ? 2 : f->kind == FIELD_VEC3 ? 3 : 4;
            memcpy(x, p, (size_t)parts * 4);
            if (parts > 1) out(t, "%s{ ", f->kind == FIELD_VEC2 ? "Vector2" : f->kind == FIELD_VEC3 ? "Vector3" : f->kind == FIELD_QUAT ? "Quaternion" : "Vector4");
            for (int k = 0; k < parts; k++) { if (k) out(t, ", "); cpp_float(t, x[k]); }
            if (parts > 1) out(t, " }");
        }
        }
    }
}

// A project's component may have any name; one that is taken gets a "_"
static void cpp_type_name(const char *api, const char *name, char *to, size_t size, bool *functions) {
    static const char *const core[] = {
        "Color", "Constant", "Each", "Entity", "EntityScript", "Error", "Function", "Lua", "LuaGlobals", "Object", "Quaternion", "Ray", "State", "Text", "Value",
        "Vector2", "Vector3", "Vector4", "World", "WorldFunctions", "detail", "eb", "log", "nil", "no_entity", "print", "to_text", "world", NULL
    };
    identifier(name, to, size - 1);
    char find[3][160];
    snprintf(find[0], sizeof find[0], "struct %s ", to);
    snprintf(find[1], sizeof find[1], "namespace %s ", to);
    snprintf(find[2], sizeof find[2], "struct %sFunctions ", to);
    *functions = strcmp(to, "World") != 0 && strstr(api, find[2]) != NULL;
    if (in_list(to, core) || strstr(api, find[0]) || strstr(api, find[1])) strcat(to, "_");
}

typedef struct { const TypeInfo **types; int count; } Done;

static void cpp_struct(Text *t, const TypeInfo *type, const char *api, bool is_component, Done *done);

static void cpp_struct_of(Text *t, const TypeInfo *type, const char *api, Done *done) {
    for (int i = 0; i < done->count; i++) if (done->types[i] == type || strcmp(done->types[i]->name, type->name) == 0) return;
    bool is_component = false;
    for (int i = 0; i < Reflect_Count(); i++) is_component |= Reflect_At(i) == type;
    cpp_struct(t, type, api, is_component, done);
}

static int by_offset(const void *a, const void *b) {
    uint32_t x = (*(const FieldInfo *const *)a)->offset, y = (*(const FieldInfo *const *)b)->offset;
    return x < y ? -1 : x > y;
}

static void cpp_struct(Text *t, const TypeInfo *type, const char *api, bool is_component, Done *done) {
    done->types = realloc(done->types, (size_t)(done->count + 1) * sizeof *done->types);
    if (!done->types) abort();
    done->types[done->count++] = type;
    for (int i = 0; i < type->field_count; i++) if (type->fields[i].kind == FIELD_STRUCT && type->fields[i].type) cpp_struct_of(t, type->fields[i].type, api, done);

    char name[160], field[160], enum_type[160];
    bool functions;
    cpp_type_name(api, type->name, name, sizeof name, &functions);
    const FieldInfo **fields = malloc((size_t)(type->field_count + 1) * sizeof *fields);
    if (!fields) abort();
    for (int i = 0; i < type->field_count; i++) fields[i] = &type->fields[i];
    qsort(fields, (size_t)type->field_count, sizeof *fields, by_offset);

    comment(t, "", type->tooltip, "");
    out(t, "struct %s%s%s%s {\n", name, functions ? " : " : "", functions ? name : "", functions ? "Functions" : "");
    if (is_component) out(t, "    static constexpr const char *component_name = \"%s\";\n", type->name);
    uint32_t at = 0;
    int gaps = 0;
    Text checks = { 0 };
    for (int i = 0; i < type->field_count; i++) {
        const FieldInfo *f = fields[i];
        if (f->offset < at || !f->size) continue;             // in the same place as the one before
        uint32_t align = kind_align(f), next = (at + align - 1) / align * align;
        if (next != f->offset) out(t, "    unsigned char engine_%d_[%u];             // the engine's\n", gaps++, f->offset - at);
        at = f->offset + f->size;
        identifier(f->name, field, sizeof field);
        enum_type[0] = 0;
        if (f->kind == FIELD_ENUM && f->enum_count && f->enum_names) {
            type_identifier(f->name, enum_type, sizeof enum_type - 1);
            if (strcmp(enum_type, name) == 0 || strcmp(enum_type, field) == 0 || in_list(enum_type, cpp_words)) strcat(enum_type, "_");
            out(t, "    enum class %s : int32_t { ", enum_type);
            for (int k = 0; k < f->enum_count; k++) {
                char value[160];
                identifier(f->enum_names[k] ? f->enum_names[k] : "", value, sizeof value);
                out(t, "%s%s = %d", k ? ", " : "", value, k);
            }
            out(t, " };\n");
        }
        comment(t, "    ", f->tooltip, f->flags & FIELD_READONLY ? "(only to read)" : "");
        static const char *const names[FIELD_KIND_COUNT] = {
            [FIELD_BOOL] = "bool", [FIELD_I32] = "int32_t", [FIELD_U32] = "uint32_t", [FIELD_F32] = "float", [FIELD_VEC2] = "Vector2", [FIELD_VEC3] = "Vector3",
            [FIELD_VEC4] = "Vector4", [FIELD_QUAT] = "Quaternion", [FIELD_COLOR] = "Color", [FIELD_ENTITY] = "Entity", [FIELD_ENUM] = "int32_t",
        };
        if (f->kind == FIELD_STRING || f->kind == FIELD_ASSET) out(t, "    Text<%u> %s", f->size, field);
        else if (f->kind == FIELD_STRUCT) {
            char other[160];
            bool unused;
            cpp_type_name(api, f->type->name, other, sizeof other, &unused);
            out(t, "    eb::%s %s", other, field);
        } else out(t, "    %s %s", enum_type[0] ? enum_type : names[f->kind], field);
        if (f->count > 1 && f->kind != FIELD_STRING && f->kind != FIELD_ASSET && f->kind != FIELD_STRUCT) out(t, "[%u]", f->count);
        out(t, "{ ");
        if (type->defaults) cpp_value(t, f, (const char *)type->defaults + f->offset, enum_type);
        out(t, " };\n");
        out(&checks, "static_assert(offsetof(%s, %s) == %u, \"%s.%s\");\n", name, field, f->offset, type->name, f->name);
    }
    uint32_t align = type->align ? type->align : 1;
    if ((at + align - 1) / align * align != type->size) out(t, "    unsigned char engine_%d_[%u];             // the engine's\n", gaps, type->size - at);
    out(t, "};\n");
    if (type->size) out(t, "static_assert(sizeof(%s) == %u && alignof(%s) <= %u, \"%s\");\n%s\n", name, type->size, name, align, type->name, checks.s ? checks.s : "");
    free(checks.s);
    free(fields);
}

char *NativeTypes_Cpp(const char *api) {
    Text t = { 0 };
    Done done = { 0 };
    out(&t, "#pragma once\n// Every component of the game, for C++ scripts. Written by the editor before each build: do not edit.\n// Included by endbullet.hpp.\n\n"
            "#if defined(__GNUC__) && !defined(__clang__)\n#pragma GCC diagnostic push\n#pragma GCC diagnostic ignored \"-Winvalid-offsetof\"\n#endif\n\nnamespace eb {\n\n");
    for (int i = 0; i < Reflect_Count(); i++) cpp_struct_of(&t, Reflect_At(i), api, &done);
    out(&t, "} // namespace eb\n\n#if defined(__GNUC__) && !defined(__clang__)\n#pragma GCC diagnostic pop\n#endif\n");
    free(done.types);
    return t.s;
}
