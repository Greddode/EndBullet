#include "script/lua_api.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct LuaApi {
    LuaApiItem *items;
    int count, cap;
    char **owners;                 // owner names, kept for the items' `owner` pointers
    LuaApiOwnerKind *owner_kinds;
    int owner_count, owner_cap;
};

static const char *own(LuaApi *a, const char *name, LuaApiOwnerKind kind) {
    for (int i = 0; i < a->owner_count; i++)
        if (a->owner_kinds[i] == kind && strcmp(a->owners[i], name) == 0) return a->owners[i];
    if (a->owner_count == a->owner_cap) {
        a->owner_cap = a->owner_cap ? a->owner_cap * 2 : 64;
        a->owners = realloc(a->owners, (size_t)a->owner_cap * sizeof *a->owners);
        a->owner_kinds = realloc(a->owner_kinds, (size_t)a->owner_cap * sizeof *a->owner_kinds);
    }
    a->owners[a->owner_count] = strdup(name);
    a->owner_kinds[a->owner_count] = kind;
    return a->owners[a->owner_count++];
}

static LuaApiItem *add(LuaApi *a, const char *owner, LuaApiOwnerKind kind, const char *name) {
    if (a->count == a->cap) {
        a->cap = a->cap ? a->cap * 2 : 512;
        a->items = realloc(a->items, (size_t)a->cap * sizeof *a->items);
    }
    LuaApiItem *it = &a->items[a->count++];
    memset(it, 0, sizeof *it);
    it->owner = own(a, owner, kind);
    it->owner_kind = kind;
    snprintf(it->name, sizeof it->name, "%s", name);
    it->doc = strdup("");
    return it;
}

static const char *str(const cJSON *o, const char *key) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    return cJSON_IsString(v) && v->valuestring ? v->valuestring : "";
}
static bool flag(const cJSON *o, const char *key) { return cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, key)); }

static void set_doc(LuaApiItem *it, const char *doc) { free(it->doc); it->doc = strdup(doc); }

static void read_group(LuaApi *a, const cJSON *g, const char *owner, LuaApiOwnerKind kind) {
    const cJSON *f;
    cJSON_ArrayForEach(f, cJSON_GetObjectItemCaseSensitive(g, "fields")) {
        LuaApiItem *it = add(a, owner, kind, str(f, "name"));
        snprintf(it->returns, sizeof it->returns, "%s", str(f, "type"));
        set_doc(it, str(f, "doc"));
    }
    cJSON_ArrayForEach(f, cJSON_GetObjectItemCaseSensitive(g, "functions")) {
        LuaApiItem *it = add(a, owner, kind, str(f, "name"));
        it->is_function = true;
        const cJSON *ps = cJSON_GetObjectItemCaseSensitive(f, "params");
        int n = cJSON_GetArraySize(ps), k = 0;
        it->params = n ? calloc((size_t)n, sizeof *it->params) : NULL;
        const cJSON *p;
        cJSON_ArrayForEach(p, ps) {
            LuaApiParam *q = &it->params[k++];
            snprintf(q->name, sizeof q->name, "%s", str(p, "name"));
            snprintf(q->type, sizeof q->type, "%s", str(p, "type"));
            q->optional = flag(p, "optional");
            q->variadic = flag(p, "variadic");
        }
        it->param_count = n;
        const cJSON *r;
        int len = 0;
        cJSON_ArrayForEach(r, cJSON_GetObjectItemCaseSensitive(f, "returns"))
            if (cJSON_IsString(r))
                len += snprintf(it->returns + len, sizeof it->returns - (size_t)len, "%s%s", len ? ", " : "", r->valuestring),
                len = len >= (int)sizeof it->returns ? (int)sizeof it->returns - 1 : len;
        set_doc(it, str(f, "doc"));
    }
}

LuaApi *LuaApi_Parse(const char *json) {
    cJSON *root = json ? cJSON_Parse(json) : NULL;
    if (!root || !cJSON_IsObject(root) || !cJSON_GetObjectItemCaseSensitive(root, "modules")) { cJSON_Delete(root); return NULL; }
    LuaApi *a = calloc(1, sizeof *a);
    static const struct { const char *key; LuaApiOwnerKind kind; } named[] = {
        { "modules", API_OWNER_MODULE }, { "classes", API_OWNER_CLASS }, { "records", API_OWNER_RECORD } };
    for (int k = 0; k < 3; k++) {
        const cJSON *g;
        cJSON_ArrayForEach(g, cJSON_GetObjectItemCaseSensitive(root, named[k].key)) {
            const char *name = str(g, "name");
            own(a, name, named[k].kind);         // a table with nothing in it is still a table
            read_group(a, g, name, named[k].kind);
        }
    }
    read_group(a, cJSON_GetObjectItemCaseSensitive(root, "globals"), "", API_OWNER_GLOBAL);
    read_group(a, cJSON_GetObjectItemCaseSensitive(root, "hooks"), "hooks", API_OWNER_HOOKS);
    read_group(a, cJSON_GetObjectItemCaseSensitive(root, "events"), "events", API_OWNER_EVENTS);
    const cJSON *c;
    cJSON_ArrayForEach(c, cJSON_GetObjectItemCaseSensitive(root, "constants")) {
        bool global = flag(c, "enum");             // an enum's names stand alone, the others are in a table
        const cJSON *v;
        if (!global) own(a, str(c, "name"), API_OWNER_CONSTANTS);
        cJSON_ArrayForEach(v, cJSON_GetObjectItemCaseSensitive(c, "values")) {
            if (!cJSON_IsString(v)) continue;
            LuaApiItem *it = global ? add(a, "", API_OWNER_GLOBAL, v->valuestring) : add(a, str(c, "name"), API_OWNER_CONSTANTS, v->valuestring);
            snprintf(it->returns, sizeof it->returns, "integer");
            set_doc(it, str(c, "doc"));
        }
    }
    cJSON_Delete(root);
    return a;
}

void LuaApi_Free(LuaApi *a) {
    if (!a) return;
    for (int i = 0; i < a->count; i++) { free(a->items[i].params); free(a->items[i].doc); }
    for (int i = 0; i < a->owner_count; i++) free(a->owners[i]);
    free(a->items); free(a->owners); free(a->owner_kinds); free(a);
}

int LuaApi_Count(const LuaApi *a) { return a ? a->count : 0; }
const LuaApiItem *LuaApi_At(const LuaApi *a, int i) { return a && i >= 0 && i < a->count ? &a->items[i] : NULL; }

const LuaApiItem *LuaApi_Find(const LuaApi *a, const char *owner, const char *name) {
    for (int i = 0; a && i < a->count; i++)
        if (strcmp(a->items[i].name, name) == 0 && strcmp(a->items[i].owner, owner) == 0) return &a->items[i];
    return NULL;
}

bool LuaApi_IsOwner(const LuaApi *a, const char *name, LuaApiOwnerKind *kind) {
    for (int i = 0; a && i < a->owner_count; i++) {
        if (a->owner_kinds[i] == API_OWNER_GLOBAL || a->owner_kinds[i] == API_OWNER_HOOKS || a->owner_kinds[i] == API_OWNER_EVENTS) continue;
        if (strcmp(a->owners[i], name) == 0) { if (kind) *kind = a->owner_kinds[i]; return true; }
    }
    return false;
}

void LuaApi_Signature(const LuaApiItem *it, char *out, int size) {
    if (!it->is_function) { snprintf(out, (size_t)size, "%s: %s", it->name, it->returns); return; }
    int n = snprintf(out, (size_t)size, "%s(", it->name);
    for (int i = 0; i < it->param_count && n < size; i++) {
        const LuaApiParam *p = &it->params[i];
        n += snprintf(out + n, (size_t)(size - n), "%s%s%s%s: %s", i ? ", " : "", p->variadic ? "..." : "", p->name, p->optional ? "?" : "", p->type);
    }
    if (n < size) n += snprintf(out + n, (size_t)(size - n), ")%s%s", it->returns[0] ? ": " : "", it->returns);
}

void LuaApi_ArgRange(const LuaApiItem *it, int *min, int *max) {
    int lo = 0;
    *max = it->param_count;
    for (int i = 0; i < it->param_count; i++) {
        if (it->params[i].variadic) { *max = -1; break; }
        if (!it->params[i].optional) lo = i + 1;
    }
    *min = lo;
}
