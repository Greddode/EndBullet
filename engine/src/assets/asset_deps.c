// What uses what in a project (asset_deps.h).
#include "engine/asset_deps.h"
#include <raylib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The files that name others by their path in the project
#define TEXT_FILES ".scene;.prefab;.json;.lua;.js;.mjs;.py;.cpp;.cc;.cxx;.hpp;.h;.mat;.theme;.sheet;.timeline;.tileset;.shadergraph"

#define PATH_LEN 1024

typedef struct { char *from, *to; } Edge;

struct AssetDependencies {
    char  root[PATH_LEN];
    const AssetDatabase *db;
    Edge *edges;
    int   count, cap;
};

static char *dup(const char *s) {
    size_t n = strlen(s) + 1;
    char *c = malloc(n);
    if (c) memcpy(c, s, n);
    return c;
}

static void add_edge(AssetDependencies *d, const char *from, const char *to) {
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
static void string_found(AssetDependencies *d, const char *from, char *s) {
    for (char *c = s; *c; c++) if (*c == '\\') *c = '/';
    while (s[0] == '.' && s[1] == '/') s += 2;
    if (Asset_IsRef(s)) {
        const AssetInfo *a = d->db ? AssetDatabase_FindGuid(d->db, s) : NULL;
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
static void scan_text(AssetDependencies *d, const char *rel) {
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

static void walk(AssetDependencies *d, const char *rel, int depth) {
    char full[PATH_LEN * 2 + 2];
    snprintf(full, sizeof full, "%s%s%s", d->root, rel[0] ? "/" : "", rel);
    FilePathList list = LoadDirectoryFiles(full);
    for (unsigned i = 0; i < list.count; i++) {
        const char *name = GetFileName(list.paths[i]);
        char child[PATH_LEN];
        if (snprintf(child, sizeof child, "%s%s%s", rel, rel[0] ? "/" : "", name) >= (int)sizeof child) continue;
        if (DirectoryExists(list.paths[i])) { if (!skipped_dir(name, depth) && depth < 32) walk(d, child, depth + 1); }
        else if (IsFileExtension(name, TEXT_FILES)) scan_text(d, child);
    }
    UnloadDirectoryFiles(list);
}

AssetDependencies *AssetDependencies_Build(const char *root, const AssetDatabase *database) {
    AssetDependencies *d = calloc(1, sizeof *d);
    if (!d) return NULL;
    snprintf(d->root, sizeof d->root, "%s", root ? root : ".");
    size_t n = strlen(d->root);
    while (n > 1 && (d->root[n - 1] == '/' || d->root[n - 1] == '\\')) d->root[--n] = '\0';
    d->db = database;
    walk(d, "", 0);
    for (int i = 0; database && i < AssetDatabase_Count(database); i++) {
        const AssetInfo *a = AssetDatabase_At(database, i);
        for (int k = 0; k < a->dep_count; k++) add_edge(d, a->path, a->deps[k]);
    }
    d->db = NULL;                       // not kept: the graph is a snapshot
    return d;
}

void AssetDependencies_Free(AssetDependencies *d) {
    if (!d) return;
    for (int i = 0; i < d->count; i++) { free(d->edges[i].from); free(d->edges[i].to); }
    free(d->edges);
    free(d);
}

int AssetDependencies_EdgeCount(const AssetDependencies *d) { return d ? d->count : 0; }

static int query(const AssetDependencies *d, const char *path, bool uses, const char **out, int max) {
    int n = 0;
    for (int i = 0; d && path && i < d->count; i++) {
        const Edge *e = &d->edges[i];
        if (strcmp(uses ? e->from : e->to, path) != 0) continue;
        if (n < max && out) out[n] = uses ? e->to : e->from;
        n++;
    }
    return n;
}

int AssetDependencies_Uses(const AssetDependencies *d, const char *path, const char **out, int max) { return query(d, path, true, out, max); }
int AssetDependencies_UsedBy(const AssetDependencies *d, const char *path, const char **out, int max) { return query(d, path, false, out, max); }

// ---------- Moving files ----------

bool AssetDependencies_MovedPath(const char *path, const char *from, const char *to, char *out, size_t size) {
    size_t n = strlen(from);
    if (!n || strncmp(path, from, n) != 0 || (path[n] != '\0' && path[n] != '/')) return false;
    return snprintf(out, size, "%s%s", to, path + n) < (int)size;
}

typedef struct { char *p; size_t n, cap; bool failed; } Buf;

static void put(Buf *b, const char *s, size_t n) {
    if (b->failed) return;
    if (b->n + n + 1 > b->cap) {
        size_t cap = (b->n + n + 1) * 2;
        char *g = realloc(b->p, cap);
        if (!g) { b->failed = true; return; }
        b->p = g;
        b->cap = cap;
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = '\0';
}

char *AssetDependencies_ReplaceInText(const char *text, const char *from, const char *to, int *count) {
    *count = 0;
    Buf b = { 0 };
    const char *p = text;
    while (*p) {
        if (*p != '"' && *p != '\'') { const char *q = p; while (*q && *q != '"' && *q != '\'') q++; put(&b, p, (size_t)(q - p)); p = q; continue; }
        char q = *p;                                     // a quoted string: to its closing quote
        const char *end = p + 1;
        bool plain = true;
        while (*end && *end != q && *end != '\n') { if (*end == '\\' && end[1]) { plain = false; end++; } end++; }
        size_t sl = (size_t)(end - p - 1);
        char s[PATH_LEN], moved[PATH_LEN];
        if (*end == q && plain && sl < PATH_LEN) {
            memcpy(s, p + 1, sl);
            s[sl] = '\0';
            if (AssetDependencies_MovedPath(s, from, to, moved, sizeof moved)) {
                put(&b, &q, 1);
                put(&b, moved, strlen(moved));
                put(&b, &q, 1);
                p = end + 1;
                (*count)++;
                continue;
            }
        }
        if (*end == q) end++;
        put(&b, p, (size_t)(end - p));
        p = end;
    }
    if (b.failed || !*count) { free(b.p); return NULL; }
    return b.p;
}

int AssetDependencies_Retarget(const AssetDependencies *d, const char *root, const char *from, const char *to,
                       void (*on_file)(const char *rel, void *user), void *user) {
    int changed = 0;
    for (int i = 0; d && i < d->count; i++) {
        const Edge *e = &d->edges[i];
        char tmp[PATH_LEN];
        if (!AssetDependencies_MovedPath(e->to, from, to, tmp, sizeof tmp)) continue;
        if (!IsFileExtension(e->from, TEXT_FILES)) continue;   // a model's own files: not ours to edit
        bool done = false;                                 // the same user seen through another edge
        for (int k = 0; k < i && !done; k++)
            done = strcmp(d->edges[k].from, e->from) == 0 && AssetDependencies_MovedPath(d->edges[k].to, from, to, tmp, sizeof tmp) &&
                   IsFileExtension(e->from, TEXT_FILES);
        if (done) continue;
        char rel[PATH_LEN], full[PATH_LEN * 2 + 2];
        if (!AssetDependencies_MovedPath(e->from, from, to, rel, sizeof rel)) snprintf(rel, sizeof rel, "%s", e->from);
        snprintf(full, sizeof full, "%s/%s", root, rel);
        char *text = LoadFileText(full);
        if (!text) continue;
        int count;
        char *now = AssetDependencies_ReplaceInText(text, from, to, &count);
        UnloadFileText(text);
        if (!now) continue;
        if (SaveFileText(full, now)) { changed++; if (on_file) on_file(rel, user); }
        free(now);
    }
    return changed;
}
