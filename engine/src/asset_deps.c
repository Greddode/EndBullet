// What uses what in a project (asset_deps.h).
#include "engine/asset_deps.h"
#include <raylib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PATH_LEN 1024

typedef struct { char *from, *to; } Edge;

struct AssetDeps {
    char  root[PATH_LEN];
    const AssetDB *db;
    Edge *edges;
    int   count, cap;
};

static char *dup(const char *s) {
    size_t n = strlen(s) + 1;
    char *c = malloc(n);
    if (c) memcpy(c, s, n);
    return c;
}

static void add_edge(AssetDeps *d, const char *from, const char *to) {
    if (!from[0] || !to[0] || strcmp(from, to) == 0) return;
    for (int i = d->count - 1; i >= 0 && strcmp(d->edges[i].from, from) == 0; i--)   // one file's edges are added together
        if (strcmp(d->edges[i].to, to) == 0) return;
    if (d->count == d->cap) {
        int cap = d->cap ? d->cap * 2 : 64;
        Edge *e = realloc(d->edges, (size_t)cap * sizeof *e);
        if (!e) return;
        d->edges = e;
        d->cap = cap;
    }
    Edge e = { dup(from), dup(to) };
    if (!e.from || !e.to) { free(e.from); free(e.to); return; }
    d->edges[d->count++] = e;
}

// A string found in 'from': a use when it names an asset or an existing project file
static void string_found(AssetDeps *d, const char *from, char *s) {
    for (char *c = s; *c; c++) if (*c == '\\') *c = '/';
    while (s[0] == '.' && s[1] == '/') s += 2;
    if (Asset_IsRef(s)) {
        const AssetInfo *a = d->db ? AssetDB_FindGuid(d->db, s) : NULL;
        add_edge(d, from, a ? a->path : s);
        return;
    }
    const char *dot = strrchr(s, '.'), *slash = strrchr(s, '/');
    if (!dot || (slash && dot < slash) || dot == s || s[0] == '/' || strchr(s, ':')) return;   // no extension, or absolute
    char full[PATH_LEN * 2 + 2];
    snprintf(full, sizeof full, "%s/%s", d->root, s);
    if (FileExists(full) && !DirectoryExists(full)) add_edge(d, from, s);
}

// Every quoted string ("..." or '...') in the file's text
static void scan_text(AssetDeps *d, const char *rel) {
    char full[PATH_LEN * 2 + 2];
    snprintf(full, sizeof full, "%s/%s", d->root, rel);
    char *text = LoadFileText(full);
    if (!text) return;
    char s[PATH_LEN];
    for (const char *p = text; *p; p++) {
        if (*p != '"' && *p != '\'') continue;
        char q = *p++;
        int n = 0;
        bool ok = true;
        for (; *p && *p != q && *p != '\n'; p++) {
            if (*p == '\\' && p[1]) { p++; if (*p != '\\' && *p != '/' && *p != q) ok = false; }
            if (n < PATH_LEN - 1) s[n++] = *p; else ok = false;
        }
        s[n] = '\0';
        if (ok && n > 2) string_found(d, rel, s);
        if (!*p) break;
    }
    UnloadFileText(text);
}

static bool skipped_dir(const char *name, int depth) {
    return name[0] == '.' || (depth == 0 && (strncmp(name, "build", 5) == 0 || strcmp(name, "dist") == 0 ||
                                              strcmp(name, "extern") == 0));
}

static void walk(AssetDeps *d, const char *rel, int depth) {
    char full[PATH_LEN * 2 + 2];
    snprintf(full, sizeof full, "%s%s%s", d->root, rel[0] ? "/" : "", rel);
    FilePathList list = LoadDirectoryFiles(full);
    for (unsigned i = 0; i < list.count; i++) {
        const char *name = GetFileName(list.paths[i]);
        char child[PATH_LEN];
        if (snprintf(child, sizeof child, "%s%s%s", rel, rel[0] ? "/" : "", name) >= (int)sizeof child) continue;
        if (DirectoryExists(list.paths[i])) { if (!skipped_dir(name, depth) && depth < 32) walk(d, child, depth + 1); }
        else if (IsFileExtension(name, ".scene;.prefab;.json;.lua")) scan_text(d, child);
    }
    UnloadDirectoryFiles(list);
}

AssetDeps *AssetDeps_Build(const char *root, const AssetDB *db) {
    AssetDeps *d = calloc(1, sizeof *d);
    if (!d) return NULL;
    snprintf(d->root, sizeof d->root, "%s", root ? root : ".");
    size_t n = strlen(d->root);
    while (n > 1 && (d->root[n - 1] == '/' || d->root[n - 1] == '\\')) d->root[--n] = '\0';
    d->db = db;
    walk(d, "", 0);
    for (int i = 0; db && i < AssetDB_Count(db); i++) {
        const AssetInfo *a = AssetDB_At(db, i);
        for (int k = 0; k < a->dep_count; k++) add_edge(d, a->path, a->deps[k]);
    }
    d->db = NULL;                       // not kept: the graph is a snapshot
    return d;
}

void AssetDeps_Free(AssetDeps *d) {
    if (!d) return;
    for (int i = 0; i < d->count; i++) { free(d->edges[i].from); free(d->edges[i].to); }
    free(d->edges);
    free(d);
}

int AssetDeps_EdgeCount(const AssetDeps *d) { return d ? d->count : 0; }

static int query(const AssetDeps *d, const char *path, bool uses, const char **out, int max) {
    int n = 0;
    for (int i = 0; d && path && i < d->count; i++) {
        const Edge *e = &d->edges[i];
        if (strcmp(uses ? e->from : e->to, path) != 0) continue;
        if (n < max && out) out[n] = uses ? e->to : e->from;
        n++;
    }
    return n;
}

int AssetDeps_Uses(const AssetDeps *d, const char *path, const char **out, int max) { return query(d, path, true, out, max); }
int AssetDeps_UsedBy(const AssetDeps *d, const char *path, const char **out, int max) { return query(d, path, false, out, max); }
