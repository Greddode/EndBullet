#include "engine/assets.h"
#include "engine/vfs.h"
#include "engine/savefile.h"
#include "engine/log.h"
#include "assets/asset_import.h"
#include "engine/jobs.h"
#include "engine/thread.h"
#include <stdatomic.h>
#include "core/path_util.h"
#include "cJSON.h"
#include <raylib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define CACHE_FILE    ASSET_CACHE_DIR "/assets.json"
#define CACHE_VERSION 1

typedef struct {
    AssetInfo info;                 // info.path, info.error and info.deps point into this entry
    char     *path, *error;
    long      mtime, meta_mtime;
    long long size;
    uint64_t  hash, settings;
    bool      seen, changed;        // in this scan; changed: its contents differ from before
} Entry;

struct AssetDatabase {
    char          root[PATH_UTIL_MAX];
    bool          runtime;
    Entry        *e;
    int           count, cap;
    cJSON        *cache;            // { "version", "importer", "assets": { guid: record } }
    bool          cache_dirty;
    int           imports;
    AssetChangeFn fn;
    void         *user;
    // While scanning, imports wait in a batch and run on the job threads; the events of
    // what they import wait for them (scan, flush_imports)
    bool          batching;
    struct ImportTask *tasks;
    int           task_count, task_cap;
    struct Later { char guid[ASSET_GUID_LEN + 1]; AssetEvent ev; } *later;
    int           later_count, later_cap;
    // How far a scan is (AssetDatabase_OpenAsync): files looked at, and imports run of those queued
    atomic_int    scan_done, scan_total, imp_done, imp_total;
};

// ---------- Small helpers ----------

static char *dup_str(const char *s) {
    char *d = malloc(strlen(s) + 1);
    if (d) strcpy(d, s);
    return d;
}

static uint64_t fnv(const void *data, size_t n, uint64_t h) {
    const unsigned char *p = data;
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 0x100000001b3ull; }
    return h;
}
#define FNV_START 0xcbf29ce484222325ull

static void hex64(uint64_t v, char out[17]) { snprintf(out, 17, "%016llx", (unsigned long long)v); }
static uint64_t parse_hex64(const char *s) { return s ? strtoull(s, NULL, 16) : 0; }

static bool ends_with(const char *s, const char *tail) {
    size_t a = strlen(s), b = strlen(tail);
    return a >= b && strcmp(s + a - b, tail) == 0;
}

static bool is_guid(const char *s) {
    if (!s) return false;
    for (int i = 0; i < ASSET_GUID_LEN; i++)
        if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return false;
    return s[ASSET_GUID_LEN] == '\0';
}

bool Asset_IsRef(const char *s) {
    size_t n = strlen(ASSET_REF_PREFIX);
    return s && strncmp(s, ASSET_REF_PREFIX, n) == 0 && is_guid(s + n);
}

static const char *strip_ref(const char *s) {
    return s && strncmp(s, ASSET_REF_PREFIX, strlen(ASSET_REF_PREFIX)) == 0 ? s + strlen(ASSET_REF_PREFIX) : s;
}

static uint64_t splitmix(uint64_t *x) {
    uint64_t z = (*x += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}

static void new_guid(const char *salt, char out[ASSET_GUID_LEN + 1]) {
    static uint64_t state, counter;
    if (!state) state = (uint64_t)time(NULL) ^ ((uint64_t)clock() << 32) ^ (uint64_t)(uintptr_t)&state;
    state ^= fnv(salt, strlen(salt), FNV_START) + ++counter;
    uint64_t a = splitmix(&state), b = splitmix(&state);
    snprintf(out, ASSET_GUID_LEN + 1, "%016llx%016llx", (unsigned long long)a, (unsigned long long)b);
}

static unsigned char *read_file(const char *path, size_t *size) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    unsigned char *data = NULL;
    long n = -1;
    if (fseek(f, 0, SEEK_END) == 0) n = ftell(f);
    if (n >= 0 && fseek(f, 0, SEEK_SET) == 0 && (data = malloc((size_t)n + 1))) {
        if (fread(data, 1, (size_t)n, f) != (size_t)n) { free(data); data = NULL; }
        else { data[n] = 0; *size = (size_t)n; }
    }
    fclose(f);
    return data;
}

static bool write_text(const char *path, const char *text) {
    char tmp[PATH_UTIL_MAX + 8];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) return false;
    bool ok = fwrite(text, 1, strlen(text), f) == strlen(text);
    ok = fclose(f) == 0 && ok;
    remove(path);                                       // Windows' rename does not replace
    return ok && rename(tmp, path) == 0;
}

static const char *full_of(const AssetDatabase *database, const char *rel) {
    static char buf[PATH_UTIL_MAX * 2 + 2];
    if (snprintf(buf, sizeof buf, "%s/%s", database->root, rel) >= (int)sizeof buf) buf[0] = '\0';   // too long: no path, not a wrong one
    return buf;
}

static long long file_size(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    long long n = fseek(f, 0, SEEK_END) == 0 ? (long long)ftell(f) : -1;
    fclose(f);
    return n;
}

const char *Asset_TypeName(AssetType t) {
    switch (t) {
    case ASSET_MODEL:   return "model";
    case ASSET_TEXTURE: return "texture";
    case ASSET_AUDIO:   return "audio";
    default:            return "data";
    }
}

static AssetType type_named(const char *s) {
    for (int t = ASSET_DATA; t <= ASSET_AUDIO; t++)
        if (s && strcmp(s, Asset_TypeName((AssetType)t)) == 0) return (AssetType)t;
    return ASSET_DATA;
}

// ---------- Entries ----------

static void clear_import(Entry *e) {
    for (int i = 0; i < e->info.dep_count; i++) free((char *)e->info.deps[i]);
    free(e->info.deps);
    free(e->error);
    e->error = NULL;
    char guid[ASSET_GUID_LEN + 1];
    memcpy(guid, e->info.guid, sizeof guid);
    AssetType type = e->info.type;
    memset(&e->info, 0, sizeof e->info);
    memcpy(e->info.guid, guid, sizeof guid);
    e->info.type = type;
    e->info.path = e->path;
    e->info.error = "";
}

static void set_error(Entry *e, const char *err) {
    free(e->error);
    e->error = err && err[0] ? dup_str(err) : NULL;
    e->info.error = e->error ? e->error : "";
}

static void free_entry(Entry *e) {
    clear_import(e);
    free(e->path);
}

static Entry *find_guid(const AssetDatabase *database, const char *guid) {
    for (int i = 0; i < database->count; i++)
        if (strcmp(database->e[i].info.guid, guid) == 0) return &database->e[i];
    return NULL;
}

static Entry *find_rel(const AssetDatabase *database, const char *rel) {
    for (int i = 0; i < database->count; i++)
        if (Path_Compare(database->e[i].path, rel) == 0) return &database->e[i];
    return NULL;
}

static Entry *add_entry(AssetDatabase *database, const char *guid, const char *rel) {
    if (database->count == database->cap) {
        int cap = database->cap ? database->cap * 2 : 64;
        Entry *e = realloc(database->e, sizeof *e * (size_t)cap);
        if (!e) return NULL;
        database->e = e;
        database->cap = cap;
        for (int i = 0; i < database->count; i++) { database->e[i].info.path = database->e[i].path; database->e[i].info.error = database->e[i].error ? database->e[i].error : ""; }
    }
    Entry *e = &database->e[database->count];
    memset(e, 0, sizeof *e);
    if (!(e->path = dup_str(rel))) return NULL;
    snprintf(e->info.guid, sizeof e->info.guid, "%s", guid);
    e->info.type = AssetImport_TypeOf(rel);
    e->info.path = e->path;
    e->info.error = "";
    database->count++;
    return e;
}

static void report(AssetDatabase *database, AssetEvent ev, const AssetInfo *a) {
    if (database->batching && ev != ASSET_REMOVED) {
        if (database->later_count == database->later_cap) {
            int cap = database->later_cap ? database->later_cap * 2 : 64;
            struct Later *n = realloc(database->later, (size_t)cap * sizeof *n);
            if (!n) return;
            database->later = n;
            database->later_cap = cap;
        }
        struct Later *l = &database->later[database->later_count++];
        memcpy(l->guid, a->guid, sizeof l->guid);
        l->ev = ev;
        return;
    }
    if (database->fn) database->fn(ev, a, database->user);
}

// ---------- The import cache ----------

static cJSON *cache_assets(AssetDatabase *database) {
    cJSON *a = cJSON_GetObjectItemCaseSensitive(database->cache, "assets");
    if (!cJSON_IsObject(a)) {
        cJSON_DeleteItemFromObjectCaseSensitive(database->cache, "assets");
        a = cJSON_AddObjectToObject(database->cache, "assets");
    }
    return a;
}

static cJSON *cache_record(AssetDatabase *database, const char *guid) {
    return cJSON_GetObjectItemCaseSensitive(cache_assets(database), guid);
}

static void load_cache(AssetDatabase *database) {
    size_t n = 0;
    unsigned char *data = read_file(full_of(database, CACHE_FILE), &n);
    database->cache = data ? cJSON_ParseWithLength((const char *)data, n) : NULL;
    free(data);
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(database->cache, "version");
    const cJSON *imp = cJSON_GetObjectItemCaseSensitive(database->cache, "importer");
    if (!cJSON_IsObject(database->cache) || !cJSON_IsNumber(v) || v->valueint != CACHE_VERSION ||
        !cJSON_IsNumber(imp) || imp->valueint != ASSET_IMPORTER_VERSION) {
        cJSON_Delete(database->cache);                       // missing, damaged or older: start again
        database->cache = cJSON_CreateObject();
        cJSON_AddNumberToObject(database->cache, "version", CACHE_VERSION);
        cJSON_AddNumberToObject(database->cache, "importer", ASSET_IMPORTER_VERSION);
    }
    cache_assets(database);
}

static void save_cache(AssetDatabase *database) {
    if (database->runtime || !database->cache || !database->cache_dirty) return;
    SaveFile_MakeFolder(full_of(database, ASSET_CACHE_DIR));
    char *text = cJSON_Print(database->cache);
    char path[PATH_UTIL_MAX * 2 + 2];
    snprintf(path, sizeof path, "%s", full_of(database, CACHE_FILE));
    if (!text || !write_text(path, text)) Log_Error("Assets: cannot write the import cache %s", path);
    else database->cache_dirty = false;
    cJSON_free(text);
}

static double num(const cJSON *o, const char *key) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    return cJSON_IsNumber(v) ? v->valuedouble : 0;
}

#define INFO_INTS(X) X(width) X(height) X(channels) X(meshes) X(primitives) X(materials) X(images) \
                     X(animations) X(skins) X(nodes) X(sample_rate) X(sample_size)
#define INFO_LONGS(X) X(vertices) X(triangles) X(frames)

static void store_record(AssetDatabase *database, const Entry *e) {
    cJSON *r = cJSON_CreateObject();
    char h[17];
    cJSON_AddStringToObject(r, "path", e->path);
    cJSON_AddNumberToObject(r, "size", (double)e->size);
    cJSON_AddNumberToObject(r, "mtime", (double)e->mtime);
    hex64(e->hash, h);
    cJSON_AddStringToObject(r, "hash", h);
    hex64(e->settings, h);
    cJSON_AddStringToObject(r, "settings", h);
    cJSON_AddStringToObject(r, "type", Asset_TypeName(e->info.type));
    cJSON_AddBoolToObject(r, "imported", e->info.imported);
    cJSON_AddStringToObject(r, "error", e->info.error);
    cJSON *info = cJSON_AddObjectToObject(r, "info");
#define PUT(f) if (e->info.f) cJSON_AddNumberToObject(info, #f, (double)e->info.f);
    INFO_INTS(PUT) INFO_LONGS(PUT)
#undef PUT
    if (e->info.has_alpha) cJSON_AddTrueToObject(info, "has_alpha");
    if (e->info.hdr) cJSON_AddTrueToObject(info, "hdr");
    if (e->info.seconds > 0) cJSON_AddNumberToObject(info, "seconds", e->info.seconds);
    cJSON *deps = cJSON_AddArrayToObject(r, "deps");
    for (int i = 0; i < e->info.dep_count; i++) cJSON_AddItemToArray(deps, cJSON_CreateString(e->info.deps[i]));
    cJSON *all = cache_assets(database);
    cJSON_DeleteItemFromObjectCaseSensitive(all, e->info.guid);
    cJSON_AddItemToObject(all, e->info.guid, r);
    database->cache_dirty = true;
}

static void load_record(Entry *e, const cJSON *r) {
    clear_import(e);
    const cJSON *info = cJSON_GetObjectItemCaseSensitive(r, "info");
#define GET(f) e->info.f = (int)num(info, #f);
    INFO_INTS(GET)
#undef GET
#define GET(f) e->info.f = (long long)num(info, #f);
    INFO_LONGS(GET)
#undef GET
    e->info.has_alpha = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(info, "has_alpha"));
    e->info.hdr = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(info, "hdr"));
    e->info.seconds = (float)num(info, "seconds");
    e->info.imported = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(r, "imported"));
    const cJSON *err = cJSON_GetObjectItemCaseSensitive(r, "error");
    set_error(e, cJSON_IsString(err) ? err->valuestring : "");
    const cJSON *d;
    int n = cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(r, "deps"));
    if (n > 0 && (e->info.deps = calloc((size_t)n, sizeof *e->info.deps)))
        cJSON_ArrayForEach(d, cJSON_GetObjectItemCaseSensitive(r, "deps"))
            if (cJSON_IsString(d) && (e->info.deps[e->info.dep_count] = dup_str(d->valuestring))) e->info.dep_count++;
}

// ---------- Meta files ----------

typedef struct { char guid[ASSET_GUID_LEN + 1]; uint64_t settings; bool ok; } Meta;

static Meta read_meta(const AssetDatabase *database, const char *meta_rel) {
    Meta m = { .ok = false };
    size_t n = 0;
    unsigned char *data = read_file(full_of(database, meta_rel), &n);
    cJSON *doc = data ? cJSON_ParseWithLength((const char *)data, n) : NULL;
    free(data);
    const cJSON *g = cJSON_GetObjectItemCaseSensitive(doc, "guid");
    if (cJSON_IsString(g) && is_guid(g->valuestring)) {
        memcpy(m.guid, g->valuestring, sizeof m.guid);
        m.ok = true;
    }
    const cJSON *s = cJSON_GetObjectItemCaseSensitive(doc, "settings");
    char *st = s ? cJSON_PrintUnformatted(s) : NULL;
    m.settings = st ? fnv(st, strlen(st), FNV_START) : 0;
    cJSON_free(st);
    cJSON_Delete(doc);
    return m;
}

// Writes a meta, keeping any settings already in it.
static bool write_meta(const AssetDatabase *database, const char *meta_rel, const char *guid, AssetType type) {
    size_t n = 0;
    unsigned char *data = read_file(full_of(database, meta_rel), &n);
    cJSON *old = data ? cJSON_ParseWithLength((const char *)data, n) : NULL;
    free(data);
    cJSON *doc = cJSON_CreateObject();
    cJSON_AddStringToObject(doc, "guid", guid);
    cJSON_AddStringToObject(doc, "type", Asset_TypeName(type));
    cJSON *s = cJSON_DetachItemFromObjectCaseSensitive(old, "settings");
    cJSON_AddItemToObject(doc, "settings", cJSON_IsObject(s) ? s : (cJSON_Delete(s), cJSON_CreateObject()));
    cJSON_Delete(old);
    char *text = cJSON_Print(doc);
    char path[PATH_UTIL_MAX * 2 + 2];
    snprintf(path, sizeof path, "%s", full_of(database, meta_rel));
    bool ok = text && write_text(path, text);
    cJSON_free(text);
    cJSON_Delete(doc);
    if (!ok) Log_Error("Assets: cannot write %s", path);
    return ok;
}

// ---------- Importing ----------

// One import waiting in the batch: the file is read; the work (parsing it) runs on any thread
struct ImportTask {
    char           guid[ASSET_GUID_LEN + 1];
    char          *full;
    unsigned char *data;
    size_t         size;
    AssetInfo      info;      // what the importer found (its deps are the task's until taken)
    char           err[256];
};

static bool queue_import(AssetDatabase *database, const Entry *e, const char *full, unsigned char *data, size_t n) {
    if (database->task_count == database->task_cap) {
        int cap = database->task_cap ? database->task_cap * 2 : 32;
        struct ImportTask *t = realloc(database->tasks, (size_t)cap * sizeof *t);
        if (!t) return false;
        database->tasks = t;
        database->task_cap = cap;
    }
    char *f = dup_str(full);
    if (!f) return false;
    struct ImportTask *t = &database->tasks[database->task_count++];
    memset(t, 0, sizeof *t);
    memcpy(t->guid, e->info.guid, sizeof t->guid);
    t->full = f;
    t->data = data;
    t->size = n;
    t->info.type = e->info.type;
    return true;
}

static void import_batch(void *data, int begin, int end, int thread) {
    AssetDatabase *database = data;
    (void)thread;
    for (int i = begin; i < end; i++) {
        struct ImportTask *t = &database->tasks[i];
        t->info.imported = AssetImport_Run(t->info.type, t->full, database->root, t->data, t->size, &t->info, t->err, sizeof t->err);
        atomic_fetch_add(&database->imp_done, 1);
    }
}

// Runs the batched imports (in parallel), stores what they found, then sends the events
// that waited for them
static void flush_imports(AssetDatabase *database) {
    atomic_store(&database->imp_done, 0);
    atomic_store(&database->imp_total, database->task_count);
    Jobs_ParallelFor(database->task_count, 1, import_batch, database);
    for (int i = 0; i < database->task_count; i++) {
        struct ImportTask *t = &database->tasks[i];
        Entry *e = find_guid(database, t->guid);
        if (e) {
            AssetInfo keep = e->info;                   // guid, path, type
            e->info = t->info;
            memcpy(e->info.guid, keep.guid, sizeof keep.guid);
            e->info.path = keep.path;
            e->info.type = keep.type;
            e->info.error = "";
            set_error(e, t->err);
            if (t->err[0]) Log_Error("Assets: %s: %s", e->path, t->err);
            database->imports++;
            store_record(database, e);
        } else {
            for (int d = 0; d < t->info.dep_count; d++) free((char *)t->info.deps[d]);
            free(t->info.deps);
        }
        free(t->full);
        free(t->data);
    }
    database->task_count = 0;
    bool was = database->batching;
    database->batching = false;
    for (int i = 0; i < database->later_count; i++) {
        Entry *e = find_guid(database, database->later[i].guid);
        if (e) report(database, database->later[i].ev, &e->info);
    }
    database->later_count = 0;
    database->batching = was;
}

// Brings an entry up to date with its file: from the cache when the file is unchanged,
// else by importing it. Sets e->changed when the contents differ from what was known.
static void refresh(AssetDatabase *database, Entry *e, uint64_t settings, bool force) {
    const char *full = full_of(database, e->path);
    char fullbuf[PATH_UTIL_MAX * 2 + 2];
    snprintf(fullbuf, sizeof fullbuf, "%s", full);
    long mtime = GetFileModTime(fullbuf);
    long long size = file_size(fullbuf);
    const cJSON *r = cache_record(database, e->info.guid);
    const cJSON *rp = cJSON_GetObjectItemCaseSensitive(r, "path");
    uint64_t rhash = parse_hex64(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(r, "hash")));
    uint64_t rset = parse_hex64(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(r, "settings")));
    bool same_settings = r && rset == settings;
    bool same_path = cJSON_IsString(rp) && Path_Compare(rp->valuestring, e->path) == 0;

    if (!force && same_settings && same_path && (long)num(r, "mtime") == mtime && (long long)num(r, "size") == size) {
        if (e->hash != rhash || e->size != size || e->mtime != mtime) load_record(e, r);
        e->hash = rhash; e->size = size; e->mtime = mtime; e->settings = settings;
        return;
    }
    size_t n = 0;
    unsigned char *data = read_file(fullbuf, &n);
    if (!data) {
        clear_import(e);
        set_error(e, "cannot read the file");
        e->mtime = mtime; e->size = size; e->changed = true;
        return;
    }
    uint64_t hash = fnv(data, n, FNV_START);
    e->mtime = mtime;
    e->size = (long long)n;
    e->settings = settings;
    if (!force && r && hash == rhash && same_settings) {       // touched, or moved: same contents
        if (e->hash != hash) load_record(e, r);
        e->hash = hash;
        free(data);
        store_record(database, e);
        return;
    }
    e->changed = e->changed || hash != e->hash || !r || hash != rhash;
    e->hash = hash;
    clear_import(e);
    if (database->batching && queue_import(database, e, fullbuf, data, n)) return;    // data is the task's now
    char err[256];
    e->info.imported = AssetImport_Run(e->info.type, fullbuf, database->root, data, n, &e->info, err, sizeof err);
    free(data);
    set_error(e, err);                                  // a failure, or files it needs that are missing
    if (err[0]) Log_Error("Assets: %s: %s", e->path, err);
    database->imports++;
    store_record(database, e);
}

// ---------- Scanning ----------

static bool skipped(const char *rel) {
    for (const char *s = rel; *s;) {
        if (*s == '.') return true;
        const char *slash = strchr(s, '/');
        if (!slash) break;
        s = slash + 1;
    }
    return ends_with(rel, ".tmp") || ends_with(rel, ".bak") || ends_with(rel, "~");
}

typedef struct { char **v; int n, cap; } List;

static void list_add(List *l, const char *s) {
    if (l->n == l->cap) {
        int cap = l->cap ? l->cap * 2 : 64;
        char **v = realloc(l->v, sizeof *v * (size_t)cap);
        if (!v) return;
        l->v = v;
        l->cap = cap;
    }
    if ((l->v[l->n] = dup_str(s))) l->n++;
}

static void list_free(List *l) {
    for (int i = 0; i < l->n; i++) free(l->v[i]);
    free(l->v);
}

static bool list_has(const List *l, const char *s) {
    for (int i = 0; i < l->n; i++)
        if (l->v[i] && Path_Compare(l->v[i], s) == 0) return true;
    return false;
}

// Every file under assets/, relative to the project: assets and meta files apart.
static void list_files(const AssetDatabase *database, List *files, List *metas) {
    char dir[PATH_UTIL_MAX * 2 + 2];
    snprintf(dir, sizeof dir, "%s", full_of(database, "assets"));
    if (!DirectoryExists(dir)) return;
    FilePathList all = LoadDirectoryFilesEx(dir, NULL, true);
    for (unsigned i = 0; i < all.count; i++) {
        char norm[PATH_UTIL_MAX];
        if (!Path_Normalize(all.paths[i], norm, sizeof norm)) continue;
        const char *rel = Path_Under(norm, database->root);
        if (!rel || !rel[0] || skipped(rel) || DirectoryExists(all.paths[i])) continue;
        list_add(ends_with(rel, ".meta") ? metas : files, rel);
    }
    UnloadDirectoryFiles(all);
}

static int scan(AssetDatabase *database, bool report_events) {
    List files = { 0 }, metas = { 0 }, pending = { 0 };
    list_files(database, &files, &metas);
    int events = 0;
    database->batching = true;
    for (int i = 0; i < database->count; i++) database->e[i].seen = database->e[i].changed = false;
    char meta_rel[PATH_UTIL_MAX + 8];

    // Files already known at their path go first, so a copy made with its meta never takes
    // the original's GUID, whatever order the folder lists them in
    for (int i = 0, k = 0; i < files.n; i++)
        if (find_rel(database, files.v[i])) {
            char *t = files.v[i];
            memmove(files.v + k + 1, files.v + k, (size_t)(i - k) * sizeof *files.v);
            files.v[k++] = t;
        }

    atomic_store(&database->scan_total, files.n);
    for (int i = 0; i < files.n; i++) {
        atomic_store(&database->scan_done, i);
        const char *rel = files.v[i];
        snprintf(meta_rel, sizeof meta_rel, "%s.meta", rel);
        if (!list_has(&metas, meta_rel)) { list_add(&pending, rel); continue; }
        char meta_full[PATH_UTIL_MAX * 2 + 8];
        snprintf(meta_full, sizeof meta_full, "%s", full_of(database, meta_rel));
        long meta_mtime = GetFileModTime(meta_full);
        Entry *known = find_rel(database, rel);
        Meta m;
        if (known && !known->seen && meta_mtime && known->meta_mtime == meta_mtime) {   // meta unchanged
            memcpy(m.guid, known->info.guid, sizeof m.guid);
            m.settings = known->settings;
            m.ok = true;
        } else {
            m = read_meta(database, meta_rel);
        }
        Entry *e = m.ok ? find_guid(database, m.guid) : NULL;
        if (!m.ok || (e && e->seen)) {                  // a damaged meta, or a copy of another's
            char guid[ASSET_GUID_LEN + 1];
            new_guid(rel, guid);
            if (m.ok) Log_Info("Assets: %s has the same GUID as %s; it gets a new one", rel, e->path);
            else Log_Error("Assets: %s has no valid GUID; it gets a new one", meta_rel);
            if (!write_meta(database, meta_rel, guid, AssetImport_TypeOf(rel))) continue;
            memcpy(m.guid, guid, sizeof guid);
            meta_mtime = GetFileModTime(meta_full);
            e = NULL;
        }
        AssetEvent ev = ASSET_CHANGED;
        bool existed = e != NULL;
        if (e && Path_Compare(e->path, rel) != 0) {     // moved along with its meta
            char *p = dup_str(rel);
            if (!p) continue;
            free(e->path);
            e->info.path = e->path = p;
            e->info.type = AssetImport_TypeOf(rel);
            ev = ASSET_MOVED;
            if (report_events) { report(database, ev, &e->info); events++; }
        }
        if (!e && !(e = add_entry(database, m.guid, rel))) continue;
        e->seen = true;
        e->meta_mtime = meta_mtime;
        refresh(database, e, m.settings, false);
        if (report_events && (!existed || (e->changed && ev != ASSET_MOVED))) {
            report(database, existed ? ASSET_CHANGED : ASSET_ADDED, &e->info);
            events++;
        }
    }

    // Files with no meta: a renamed file takes over the meta it left behind, else a new GUID.
    for (int i = 0; i < pending.n; i++) {
        const char *rel = pending.v[i];
        size_t n = 0;
        unsigned char *data = read_file(full_of(database, rel), &n);
        uint64_t hash = data ? fnv(data, n, FNV_START) : 0;
        free(data);
        Meta adopt = { .ok = false };
        char orphan[PATH_UTIL_MAX + 8] = "";
        for (int k = 0; data && k < metas.n && !adopt.ok; k++) {
            if (!metas.v[k]) continue;
            char asset[PATH_UTIL_MAX + 8];
            snprintf(asset, sizeof asset, "%.*s", (int)(strlen(metas.v[k]) - 5), metas.v[k]);
            if (list_has(&files, asset)) continue;         // not an orphan
            Meta m = read_meta(database, metas.v[k]);
            const cJSON *r = m.ok ? cache_record(database, m.guid) : NULL;
            Entry *other = m.ok ? find_guid(database, m.guid) : NULL;
            if (r && !(other && other->seen) &&
                parse_hex64(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(r, "hash"))) == hash) {
                adopt = m;
                snprintf(orphan, sizeof orphan, "%s", metas.v[k]);
                free(metas.v[k]);
                metas.v[k] = NULL;                          // taken
            }
        }
        snprintf(meta_rel, sizeof meta_rel, "%s.meta", rel);
        Entry *e = NULL;
        bool existed = false;
        if (adopt.ok) {
            char from[PATH_UTIL_MAX * 2 + 2], to[PATH_UTIL_MAX * 2 + 8];
            snprintf(from, sizeof from, "%s", full_of(database, orphan));
            snprintf(to, sizeof to, "%s", full_of(database, meta_rel));
            if (rename(from, to) != 0) {
                Log_Error("Assets: cannot move %s to %s", from, meta_rel);
                continue;
            }
            Log_Info("Assets: %.*s was renamed to %s; it keeps its GUID", (int)strlen(orphan) - 5, orphan, rel);
            e = find_guid(database, adopt.guid);
            existed = e != NULL;
            if (e) {
                char *p = dup_str(rel);
                if (!p) continue;
                free(e->path);
                e->info.path = e->path = p;
                e->info.type = AssetImport_TypeOf(rel);
            }
        } else {
            new_guid(rel, adopt.guid);
            adopt.settings = 0;
            if (!write_meta(database, meta_rel, adopt.guid, AssetImport_TypeOf(rel))) continue;
            Meta m = read_meta(database, meta_rel);
            adopt.settings = m.settings;
        }
        if (!e && !(e = add_entry(database, adopt.guid, rel))) continue;
        e->seen = true;
        refresh(database, e, adopt.settings, false);
        if (report_events) { report(database, existed ? ASSET_MOVED : ASSET_ADDED, &e->info); events++; }
    }

    flush_imports(database);                                  // dependencies below need what they found

    // Gone: dropped (their metas, if left, may be taken over by a renamed file later).
    for (int i = 0; i < database->count;) {
        if (database->e[i].seen) { i++; continue; }
        database->e[i].changed = true;
        if (report_events) { report(database, ASSET_REMOVED, &database->e[i].info); events++; }
        list_add(&pending, database->e[i].path);              // for the dependency check below
        free_entry(&database->e[i]);
        database->e[i] = database->e[--database->count];
        if (i < database->count) { database->e[i].info.path = database->e[i].path; database->e[i].info.error = database->e[i].error ? database->e[i].error : ""; }
    }

    // Models whose buffers or images changed are imported again.
    for (int i = 0; i < database->count; i++) {
        Entry *e = &database->e[i];
        if (e->changed) continue;
        bool dep_changed = false;
        for (int d = 0; d < e->info.dep_count && !dep_changed; d++) {
            Entry *dep = find_rel(database, e->info.deps[d]);
            dep_changed = dep ? dep->changed : list_has(&pending, e->info.deps[d]);   // or it went
        }
        if (!dep_changed) continue;
        refresh(database, e, e->settings, true);
        if (report_events) { report(database, ASSET_CHANGED, &e->info); events++; }
    }
    flush_imports(database);
    database->batching = false;
    list_free(&files);
    list_free(&metas);
    list_free(&pending);
    save_cache(database);
    return events;
}

// ---------- Opening ----------

static bool open_runtime(AssetDatabase *database) {
    char path[PATH_UTIL_MAX * 2 + 2];
    snprintf(path, sizeof path, "%s", full_of(database, ASSET_INDEX_FILE));
    if (!VirtualFiles_IsPacked(path)) return false;
    cJSON *doc = VirtualFiles_LoadJSON(path);
    if (!doc) return false;
    database->runtime = true;
    const cJSON *a;
    cJSON_ArrayForEach(a, cJSON_GetObjectItemCaseSensitive(doc, "assets")) {
        const char *guid = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(a, "guid"));
        const char *p = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(a, "path"));
        if (!is_guid(guid) || !p) continue;
        Entry *e = add_entry(database, guid, p);
        if (e) e->info.type = type_named(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(a, "type")));
    }
    cJSON_Delete(doc);
    return true;
}

static AssetDatabase *open_new(const char *root) {
    AssetDatabase *database = calloc(1, sizeof *database);
    if (!database) return NULL;
    if (!Path_Normalize(root && root[0] ? root : ".", database->root, sizeof database->root)) {
        Log_Error("Assets: path too long: %s", root);
        free(database);
        return NULL;
    }
    return database;
}

static AssetDatabase *open_work(AssetDatabase *database) {
    if (open_runtime(database)) {
        Log_Info("Assets: %d assets from the packed index", database->count);
        return database;
    }
    load_cache(database);
    scan(database, false);
    Log_Info("Assets: %d assets in %s/assets (%d imported, the rest from the cache)", database->count, database->root, database->imports);
    return database;
}

AssetDatabase *AssetDatabase_Open(const char *root) {
    AssetDatabase *database = open_new(root);
    return database ? open_work(database) : NULL;
}

// ---- Opening on a thread of its own, so a loading screen can show how far it is ----
struct AssetOpen {
    AssetDatabase *database;
    Thread thread;
    atomic_bool done;
    bool started;
};

static void open_thread(void *arg) {
    struct AssetOpen *o = arg;
    open_work(o->database);
    atomic_store(&o->done, true);
}

AssetOpen *AssetDatabase_OpenAsync(const char *root) {
    struct AssetOpen *o = calloc(1, sizeof *o);
    if (!o) return NULL;
    o->database = open_new(root);
    if (!o->database) { free(o); return NULL; }
    o->started = Thread_Create(&o->thread, open_thread, o);
    if (!o->started) { open_thread(o); }                 // no thread: done here, with no progress
    return o;
}

bool AssetDatabase_OpenProgress(const AssetOpen *o, float *fraction) {
    if (!o) { *fraction = 1; return true; }
    if (atomic_load(&o->done)) { *fraction = 1; return true; }
    const AssetDatabase *d = o->database;
    int total = atomic_load(&d->scan_total), done = atomic_load(&d->scan_done);
    int it = atomic_load(&d->imp_total), id = atomic_load(&d->imp_done);
    float reading = total > 0 ? (float)done / (float)total : 0.0f;
    float importing = it > 0 ? (float)id / (float)it : 0.0f;
    // reading and hashing the files is the first third; the queued imports are the rest
    *fraction = it > 0 ? 0.3f + 0.7f * importing : 0.3f * reading;
    return false;
}

AssetDatabase *AssetDatabase_OpenFinish(AssetOpen *o) {
    if (!o) return NULL;
    if (o->started) Thread_Join(&o->thread);
    AssetDatabase *d = o->database;
    free(o);
    return d;
}

void AssetDatabase_Close(AssetDatabase *database) {
    if (!database) return;
    if (Assets_Current() == database) Assets_SetCurrent(NULL);
    save_cache(database);
    for (int i = 0; i < database->count; i++) free_entry(&database->e[i]);
    free(database->e);
    free(database->tasks);
    free(database->later);
    cJSON_Delete(database->cache);
    free(database);
}

bool        AssetDatabase_IsRuntime(const AssetDatabase *database) { return database && database->runtime; }
const char *AssetDatabase_Root(const AssetDatabase *database) { return database ? database->root : ""; }
int         AssetDatabase_ImportCount(const AssetDatabase *database) { return database ? database->imports : 0; }
int         AssetDatabase_Count(const AssetDatabase *database) { return database ? database->count : 0; }

int AssetDatabase_Poll(AssetDatabase *database) {
    return database && !database->runtime ? scan(database, true) : 0;
}

void AssetDatabase_SetCallback(AssetDatabase *database, AssetChangeFn fn, void *user) {
    if (database) { database->fn = fn; database->user = user; }
}

const AssetInfo *AssetDatabase_At(const AssetDatabase *database, int i) {
    return database && i >= 0 && i < database->count ? &database->e[i].info : NULL;
}

const AssetInfo *AssetDatabase_FindGuid(const AssetDatabase *database, const char *guid) {
    Entry *e = database && guid ? find_guid(database, strip_ref(guid)) : NULL;
    return e ? &e->info : NULL;
}

// A path as the database names it: relative to the root, '/' separated.
static bool rel_of(const AssetDatabase *database, const char *path, char *out, size_t cap) {
    if (!path || !path[0]) return false;
    bool absolute = path[0] == '/' || path[0] == '\\' || (path[0] && path[1] == ':');
    if (absolute) {
        char norm[PATH_UTIL_MAX];
        const char *r = Path_Normalize(path, norm, sizeof norm) ? Path_Under(norm, database->root) : NULL;
        if (!r) return false;
        snprintf(out, cap, "%s", r);
        return true;
    }
    return Path_PackName(path, out, cap);
}

const AssetInfo *AssetDatabase_FindPath(const AssetDatabase *database, const char *path) {
    char rel[PATH_UTIL_MAX];
    if (!database || !rel_of(database, path, rel, sizeof rel)) return NULL;
    Entry *e = find_rel(database, rel);
    return e ? &e->info : NULL;
}

const char *AssetDatabase_RefFor(const AssetDatabase *database, const char *path) {
    static char buf[PATH_UTIL_MAX];
    const AssetInfo *a = AssetDatabase_FindPath(database, path);
    if (a) snprintf(buf, sizeof buf, ASSET_REF_PREFIX "%s", a->guid);
    else snprintf(buf, sizeof buf, "%s", path ? path : "");
    return buf;
}

bool AssetDatabase_Move(AssetDatabase *database, const char *from, const char *to) {
    char a[PATH_UTIL_MAX], b[PATH_UTIL_MAX];
    if (!database || database->runtime || !rel_of(database, from, a, sizeof a) || !rel_of(database, to, b, sizeof b)) return false;
    Entry *e = find_rel(database, a);
    if (!e || strncmp(b, "assets/", 7) != 0 || ends_with(b, ".meta")) {
        Log_Error("Assets: cannot move %s to %s (%s)", a, b, e ? "the new name must be under assets/" : "no such asset");
        return false;
    }
    char src[PATH_UTIL_MAX * 2 + 2], dst[PATH_UTIL_MAX * 2 + 2], dir[PATH_UTIL_MAX * 2 + 2];
    snprintf(src, sizeof src, "%s", full_of(database, a));
    snprintf(dst, sizeof dst, "%s", full_of(database, b));
    if (FileExists(dst)) { Log_Error("Assets: cannot move %s: %s already exists", a, b); return false; }
    Path_Parent(dst, dir, sizeof dir);
    if (!SaveFile_MakeFolder(dir) || rename(src, dst) != 0) { Log_Error("Assets: cannot move %s to %s", a, b); return false; }
    char msrc[PATH_UTIL_MAX * 2 + 8], mdst[PATH_UTIL_MAX * 2 + 8];
    snprintf(msrc, sizeof msrc, "%s.meta", src);
    snprintf(mdst, sizeof mdst, "%s.meta", dst);
    if (rename(msrc, mdst) != 0) {                      // no meta to move: write one
        char meta_rel[PATH_UTIL_MAX + 8];
        snprintf(meta_rel, sizeof meta_rel, "%s.meta", b);
        write_meta(database, meta_rel, e->info.guid, e->info.type);
    }
    char *p = dup_str(b);
    if (!p) return false;
    free(e->path);
    e->info.path = e->path = p;
    e->info.type = AssetImport_TypeOf(b);
    store_record(database, e);
    save_cache(database);
    report(database, ASSET_MOVED, &e->info);
    return true;
}

bool AssetDatabase_Reimport(AssetDatabase *database, const char *path) {
    char rel[PATH_UTIL_MAX], meta_rel[PATH_UTIL_MAX + 8];
    if (!database || database->runtime || !rel_of(database, path, rel, sizeof rel)) return false;
    Entry *e = find_rel(database, rel);
    if (!e) return false;
    snprintf(meta_rel, sizeof meta_rel, "%s.meta", rel);
    refresh(database, e, read_meta(database, meta_rel).settings, true);
    save_cache(database);
    report(database, ASSET_CHANGED, &e->info);
    return e->info.imported;
}

static int cmp_entry(const void *a, const void *b) {
    return strcmp((*(const Entry *const *)a)->path, (*(const Entry *const *)b)->path);
}

char *AssetDatabase_IndexJSON(const AssetDatabase *database) {
    if (!database) return NULL;
    const Entry **order = malloc(sizeof *order * (size_t)(database->count + 1));
    if (!order) return NULL;
    for (int i = 0; i < database->count; i++) order[i] = &database->e[i];
    qsort(order, (size_t)database->count, sizeof *order, cmp_entry);
    cJSON *doc = cJSON_CreateObject();
    cJSON_AddNumberToObject(doc, "version", 1);
    cJSON *list = cJSON_AddArrayToObject(doc, "assets");
    for (int i = 0; i < database->count; i++) {
        cJSON *a = cJSON_CreateObject();
        cJSON_AddStringToObject(a, "guid", order[i]->info.guid);
        cJSON_AddStringToObject(a, "path", order[i]->path);
        cJSON_AddStringToObject(a, "type", Asset_TypeName(order[i]->info.type));
        cJSON_AddItemToArray(list, a);
    }
    free(order);
    char *text = cJSON_PrintUnformatted(doc);
    cJSON_Delete(doc);
    char *out = text ? dup_str(text) : NULL;
    cJSON_free(text);
    return out;
}

// ---------- Resolving references ----------

static AssetDatabase *current;
static bool     current_owned;

void Assets_SetCurrent(AssetDatabase *database) {
    if (current_owned && current && current != database) { AssetDatabase *old = current; current = NULL; AssetDatabase_Close(old); }
    current = database;
    current_owned = false;
}

AssetDatabase *Assets_Current(void) { return current; }

void Assets_Shutdown(void) {
    if (current_owned && current) { AssetDatabase *old = current; current = NULL; AssetDatabase_Close(old); }
    current = NULL;
    current_owned = false;
}

const char *Assets_Resolve(const char *root, const char *name) {
    if (!Asset_IsRef(name)) return name;
    if (current_owned && current && root) {             // one we opened, for another project?
        char norm[PATH_UTIL_MAX];
        if (Path_Normalize(root, norm, sizeof norm) && Path_Compare(norm, current->root) != 0) Assets_Shutdown();
    }
    if (!current) {
        AssetDatabase *database = AssetDatabase_Open(root);
        if (!database) return NULL;
        current = database;
        current_owned = true;
    }
    const AssetInfo *a = AssetDatabase_FindGuid(current, name);
    return a ? a->path : NULL;
}

const char *Assets_Problem(const char *root, const char *name) {
    if (!name || !name[0]) return NULL;
    if (strncmp(name, "gen:", 4) == 0) return NULL;          // a generated model (scene_render.h): made at run time
    const char *path = Assets_Resolve(root, name);
    if (!path) return "no asset has this GUID (deleted, or its .meta file was lost)";
    char full[PATH_UTIL_MAX * 2 + 2];
    bool absolute = path[0] == '/' || path[0] == '\\' || (path[0] && path[1] == ':');
    if (absolute || !root || !root[0]) snprintf(full, sizeof full, "%s", path);
    else snprintf(full, sizeof full, "%s/%s", root, path);
    return VirtualFiles_Exists(full) ? NULL : "no such file";
}
