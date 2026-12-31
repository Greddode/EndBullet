#include "engine/export.h"
#include "assets/model_cook.h"
#include "assets/material_cache.h"
#include "assets/texture_cook.h"
#include "engine/asset_deps.h"
#include "engine/jobs.h"
#include "engine/version.h"
#include "engine/vfs.h"
#include "graphics/ground_layers.h"
#include "engine/assets.h"
#include "engine/pack.h"
#include "engine/bjson.h"
#include "engine/savefile.h"
#include "engine/script_language.h"
#include "engine/log.h"
#include "core/path_util.h"
#include "cJSON.h"
#include "engine/plugin.h"
#include <raylib.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <sys/stat.h>
#endif

typedef struct {
    char    *rel;          // path inside the pack
    char    *disk;         // where it is read from
    char     note[8];      // "bjson" when stored in binary form
    uint64_t size, stored;
    bool     source;       // code that is in the game as a library, and not in the pack
} Item;

typedef struct {
    const Project *p;
    ExportOptions *opt;
    char  root[PATH_UTIL_MAX];          // the project folder, normalized
    char  out[PATH_UTIL_MAX];           // out_dir, normalized (never packed)
    Item *items;
    int   count, cap;
    AssetDatabase *assets;                    // the project's assets, imported and up to date
} Job;

ExportOptions ExportOptions_Default(void) {
    ExportOptions o;
    memset(&o, 0, sizeof o);
    o.compress = o.binary_json = o.copy_program = true;
    return o;
}

static void fail(Job *j, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(j->opt->error, sizeof j->opt->error, fmt, ap);
    va_end(ap);
    Log_Error("Export: %s", j->opt->error);
}

static void warn(Job *j, const char *fmt, ...) {
    char msg[768];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    Log_Warning("Export: %s", msg);
    j->opt->warnings++;
}

static char *dup_str(const char *s) {
    size_t n = strlen(s);
    char *d = malloc(n + 1);
    if (d) memcpy(d, s, n + 1);
    return d;
}

static bool ends_with(const char *s, const char *tail) {
    size_t a = strlen(s), b = strlen(tail);
    return a >= b && Path_Compare(s + a - b, tail) == 0;
}

// ---------- The program ----------

const char *Export_GameProgram(const Project *project) {
    static char out[PROJECT_PATH_MAX * 2];
    const char *prog = Project_GetString(project, "game_program", "");
    char buf[PROJECT_PATH_MAX];
    if (prog[0]) {
        snprintf(buf, sizeof buf, "%s", prog);
    } else {
        snprintf(buf, sizeof buf, "%s", Project_GetString(project, "game_module", ""));
        if (!buf[0]) return "";
        size_t n = strlen(buf);
        if (n > 5 && strcmp(buf + n - 5, "_game") == 0) buf[n - 5] = '\0';
    }
#ifdef _WIN32
    const char *slash = strrchr(buf, '/'), *bslash = strrchr(buf, '\\');
    if (bslash > slash) slash = bslash;
    if (!strchr(slash ? slash : buf, '.')) snprintf(buf + strlen(buf), sizeof buf - strlen(buf), ".exe");
#endif
    bool absolute = buf[0] == '/' || buf[0] == '\\' || (buf[0] && buf[1] == ':');
    if (absolute) snprintf(out, sizeof out, "%s", buf);
    else snprintf(out, sizeof out, "%s", Project_Path(project, buf));
    return out;
}

// ---------- Collecting the files ----------

#define SOURCES ".cpp;.cc;.cxx;.h;.hh;.hpp;.hxx;.inl;.rs"

static bool skipped_name(const char *rel) {
    for (const char *s = rel; *s;) {                 // any part starting with '.'
        if (*s == '.') return true;
        const char *slash = strchr(s, '/');
        if (!slash) break;
        s = slash + 1;
    }
    return ends_with(rel, ".tmp") || ends_with(rel, ".bak") || ends_with(rel, "~");
}

static bool add_named(Job *j, const char *rel, const char *full);

static bool add_item(Job *j, const char *disk) {
    char full[PATH_UTIL_MAX], rel[PACK_PATH_MAX];
    if (!Path_Normalize(disk, full, sizeof full)) { warn(j, "path too long, left out: %s", disk); return true; }
    if (j->out[0] && Path_Under(full, j->out)) return true;         // the export's own output
    const char *r = Path_Under(full, j->root);
    if (!r || !Path_PackName(r, rel, sizeof rel)) { warn(j, "%s is outside the project, left out", disk); return true; }
    if (skipped_name(rel)) return true;
    if (strcmp(rel, ASSET_INDEX_FILE) == 0) { warn(j, "%s is made by the export; the project's own is left out", rel); return true; }
    if (ends_with(rel, ".meta")) {                   // an asset's meta: the index replaces it
        char asset[PACK_PATH_MAX];
        snprintf(asset, sizeof asset, "%.*s", (int)(strlen(rel) - 5), rel);
        if (AssetDatabase_FindPath(j->assets, asset)) return true;
    }
    return add_named(j, rel, full);
}

// A file under its pack name 'rel', from 'full' on disk (no checks: add_item does those)
static bool add_named(Job *j, const char *rel, const char *full) {
    for (int i = 0; i < j->count; i++)
        if (Path_Compare(j->items[i].rel, rel) == 0) return true;
    if (j->count == j->cap) {
        int cap = j->cap ? j->cap * 2 : 128;
        Item *it = realloc(j->items, sizeof *it * (size_t)cap);
        if (!it) { fail(j, "out of memory"); return false; }
        j->items = it;
        j->cap = cap;
    }
    Item it = { 0 };
    it.rel = dup_str(rel);
    it.disk = dup_str(full);
    it.source = IsFileExtension(rel, SOURCES);
    if (!it.rel || !it.disk) { free(it.rel); free(it.disk); fail(j, "out of memory"); return false; }
    j->items[j->count++] = it;
    return true;
}

// A file or a whole folder (relative to the project).
static bool add_tree(Job *j, const char *rel, bool must_exist) {
    const char *full = Project_Path(j->p, rel);
    if (DirectoryExists(full)) {
        FilePathList files = LoadDirectoryFilesEx(full, NULL, true);
        bool ok = true;
        for (unsigned i = 0; i < files.count && ok; i++) ok = add_item(j, files.paths[i]);
        UnloadDirectoryFiles(files);
        return ok;
    }
    if (FileExists(full)) return add_item(j, full);
    if (must_exist) warn(j, "\"%s\" (in export_include) does not exist", rel);
    return true;
}

// A model's cooked file (model_cook.h), when it is current, goes in next to it as
// "<model>.ebm", with its textures, so the game loads it without parsing the source.
static bool add_cooked(Job *j, const char *rel) {
    char cook[PATH_UTIL_MAX * 2], name[PACK_PATH_MAX * 2];
    ModelCook_CachePath(j->root, rel, cook, sizeof cook);
    uint64_t have = ModelCook_FileStamp(cook);
    if (!have || have != ModelCook_Stamp(j->root, rel, j->assets)) return true;   // not cooked yet: the source still works
    snprintf(name, sizeof name, "%s%s", rel, MODEL_COOK_EXT);
    if (!add_named(j, name, cook)) return false;
    static char tex[256][1100];
    int n = ModelCook_Textures(cook, tex, 256);
    char dir[PACK_PATH_MAX];
    snprintf(dir, sizeof dir, "%s", rel);
    char *slash = strrchr(dir, '/');
    if (slash) *slash = '\0'; else dir[0] = '\0';
    for (int i = 0; i < n; i++) {
        snprintf(name, sizeof name, "%s%s%s", dir, dir[0] ? "/" : "", GetFileName(tex[i]));
        if (!add_named(j, name, tex[i])) return false;
    }
    return true;
}

// Every Model path a scene file names.
static bool add_scene_models(Job *j, int index) {
    char name[PACK_PATH_MAX];                     // add_item may move the list: keep a copy
    snprintf(name, sizeof name, "%s", j->items[index].rel);
    int n = 0;
    unsigned char *data = LoadFileData(j->items[index].disk, &n);
    cJSON *doc = data ? BinaryJson_Parse(data, (size_t)n) : NULL;
    if (data) UnloadFileData(data);
    if (!doc) { warn(j, "%s is not valid JSON", name); return true; }
    bool ok = true;
    const cJSON *e;
    cJSON_ArrayForEach(e, cJSON_GetObjectItemCaseSensitive(doc, "entities")) {
        const cJSON *model = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(e, "components"), "Model");
        const cJSON *path = cJSON_GetObjectItemCaseSensitive(model, "path");
        if (!cJSON_IsString(path) || !path->valuestring[0]) continue;
        const char *named = path->valuestring;
        if (Asset_IsRef(named)) {
            const AssetInfo *a = AssetDatabase_FindGuid(j->assets, named);
            if (!a) { warn(j, "%s names the unknown asset \"%s\"", name, named); continue; }
            named = a->path;
        }
        char rel[PACK_PATH_MAX];
        if (!Path_PackName(named, rel, sizeof rel)) {
            warn(j, "%s names \"%s\", which is not inside the project; left out", name, path->valuestring);
            continue;
        }
        const char *full = Project_Path(j->p, rel);
        if (!FileExists(full)) { warn(j, "%s names the missing model \"%s\"", name, rel); continue; }
        if (!(ok = add_item(j, full) && add_cooked(j, rel))) break;
    }
    cJSON_Delete(doc);
    return ok;
}

// ---------- Pictures of surfaces, compressed (texture_cook.h) ----------

typedef struct { char rel[PACK_PATH_MAX], file[PATH_UTIL_MAX * 2]; int use; uint64_t stamp; bool ok; } Surface;
typedef struct { Job *j; Surface *at; int count, cap; } Surfaces;

static bool add_surface(Surfaces *s, const char *path, int use, bool only_ready) {
    char rel[PACK_PATH_MAX];
    if (Asset_IsRef(path)) {
        const AssetInfo *a = AssetDatabase_FindGuid(s->j->assets, path);
        path = a ? a->path : "";
    }
    if (!path[0] || !Path_PackName(path, rel, sizeof rel)) return true;
    for (int i = 0; i < s->count; i++) if (s->at[i].use == use && strcmp(s->at[i].rel, rel) == 0) return true;
    char full[PATH_UTIL_MAX * 2];
    snprintf(full, sizeof full, "%s/%s", s->j->root, rel);
    if (!FileExists(full)) return true;
    Surface it = { .use = use, .stamp = TextureCook_Stamp(full, use) };
    snprintf(it.rel, sizeof it.rel, "%s", rel);
    TextureCook_CachePath(s->j->root, rel, use, it.file, sizeof it.file);
    it.ok = TextureCook_Fresh(it.file, it.stamp);
    if (!it.ok && only_ready) return true;
    if (s->count == s->cap) {
        int cap = s->cap ? s->cap * 2 : 64;
        Surface *more = realloc(s->at, sizeof *more * (size_t)cap);
        if (!more) { fail(s->j, "out of memory"); return false; }
        s->at = more;
        s->cap = cap;
    }
    s->at[s->count++] = it;
    return true;
}

static void make_surfaces(void *data, int begin, int end, int thread) {
    Surfaces *s = data;
    (void)thread;
    for (int i = begin; i < end; i++) {
        Surface *it = &s->at[i];
        if (it->ok) continue;
        char full[PATH_UTIL_MAX * 2];
        snprintf(full, sizeof full, "%s/%s", s->j->root, it->rel);
        int n = 0, w = 0, h = 0;
        unsigned char *file = LoadFileData(full, &n);
        Picture p = { 0 };
        if (file && n > 0 && TextureCook_Size(file, (size_t)n, &w, &h) && (w > TEXTURE_COOK_SMALL || h > TEXTURE_COOK_SMALL))
            it->ok = TextureCook_Make(file, (size_t)n, it->use, TextureCook_Settings(full), NULL, &p) && TextureCook_Write(it->file, it->stamp, &p);
        free(p.data);
        UnloadFileData(file);
    }
}

// Is the picture read by materials only? (A terrain or a script may name it without the graph knowing: see docs/materials.md)
static bool only_materials(const AssetDependencies *deps, const char *rel) {
    const char *users[64];
    int n = AssetDependencies_UsedBy(deps, rel, users, 64);
    if (n < 1 || n > 64) return false;
    for (int i = 0; i < n; i++) if (!ends_with(users[i], MATERIAL_EXT)) return false;
    return true;
}

// The pictures materials use, made ready for the graphics card, as "<picture>.<use>.dds" next to them, and any other that the
// project had ready already (a terrain's layers). With "export_texture_sources": false in the project, pictures
// that only materials use are then left out themselves.
static bool add_surfaces(Job *j) {
    Surfaces s = { .j = j };
    bool ok = true;
    for (int i = 0; i < j->count && ok; i++) {
        SurfaceMaterial m;
        if (!ends_with(j->items[i].rel, MATERIAL_EXT) || !Material_Load(&m, j->items[i].disk)) continue;
        for (int k = 0; k < MATMAPS && ok; k++) {
            int use;
            const char *path = MatCache_MapOf(&m, k, &use);
            ok = add_surface(&s, path, use, false);
        }
    }
    const int wanted = s.count;
    for (int i = 0; i < AssetDatabase_Count(j->assets) && ok; i++) {
        const AssetInfo *a = AssetDatabase_At(j->assets, i);
        if (a->type != ASSET_TEXTURE) continue;
        for (int use = 0; use < TEX_LAYOUT * PACKED_LAYOUTS && ok; use++) {
            char file[PATH_UTIL_MAX * 2];
            TextureCook_CachePath(j->root, a->path, use, file, sizeof file);
            if (FileExists(file)) ok = add_surface(&s, a->path, use, true);
        }
    }
    TextureCook_Init();
    if (ok && wanted) Jobs_ParallelFor(wanted, 1, make_surfaces, &s);
    AssetDependencies *deps = ok && cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive((const cJSON *)j->p->doc, "export_texture_sources")) ? AssetDependencies_Build(j->root, j->assets) : NULL;
    for (int i = 0; i < s.count && ok; i++) {
        if (!s.at[i].ok) continue;
        char name[PACK_PATH_MAX * 2];
        TextureCook_PackName(s.at[i].rel, s.at[i].use, name, sizeof name);
        ok = add_named(j, name, s.at[i].file);
        bool whole = deps != NULL;                       // every use of it is ready
        for (int k = 0; k < s.count && whole; k++) whole = s.at[k].ok || strcmp(s.at[k].rel, s.at[i].rel) != 0;
        if (!whole || !only_materials(deps, s.at[i].rel)) continue;
        for (int k = 0; k < j->count; k++)
            if (strcmp(j->items[k].rel, s.at[i].rel) == 0) {
                free(j->items[k].rel);
                free(j->items[k].disk);
                j->items[k] = j->items[--j->count];
                break;
            }
    }
    AssetDependencies_Free(deps);
    free(s.at);
    return ok;
}

static bool add_ground_picture(void *data, const char *name, const char *file) { return add_named(data, name, file); }

// The pictures of every terrain's layers (ground_layers.h)
static bool add_grounds(Job *j) {
    const int count = j->count;
    bool ok = true;
    for (int i = 0; i < count && ok; i++) {
        if (!ends_with(j->items[i].rel, ".terrain")) continue;
        cJSON *doc = VirtualFiles_LoadJSON(j->items[i].disk);
        const char *path[TERRAIN_LAYERS] = { 0 };
        int n = 0;
        const cJSON *layer;
        cJSON_ArrayForEach(layer, cJSON_GetObjectItemCaseSensitive(doc, "layers")) {
            const cJSON *t = cJSON_GetObjectItemCaseSensitive(layer, "texture");
            if (n < TERRAIN_LAYERS) path[n++] = cJSON_IsString(t) ? t->valuestring : "";
        }
        ok = GroundLayers_Export(j->root, path, add_ground_picture, j);
        cJSON_Delete(doc);
    }
    return ok;
}

static int cmp_item(const void *a, const void *b) {
    return strcmp(((const Item *)a)->rel, ((const Item *)b)->rel);
}

static bool collect(Job *j) {
    if (!add_item(j, Project_Path(j->p, PROJECT_FILE))) return false;
    static const char *folders[] = { "scenes", "terrain", "assets" };
    for (size_t i = 0; i < sizeof folders / sizeof *folders; i++)
        if (!add_tree(j, folders[i], false)) return false;
    const cJSON *inc = cJSON_GetObjectItemCaseSensitive((const cJSON *)j->p->doc, "export_include");
    const cJSON *v;
    cJSON_ArrayForEach(v, inc) {
        char rel[PACK_PATH_MAX];
        if (!cJSON_IsString(v) || !Path_PackName(v->valuestring, rel, sizeof rel)) {
            warn(j, "export_include: entries must be paths inside the project");
            continue;
        }
        if (!add_tree(j, rel, true)) return false;
    }
    int scenes = j->count;                         // models named by scenes (adds to the list)
    for (int i = 0; i < scenes; i++)
        if (ends_with(j->items[i].rel, ".scene") && !add_scene_models(j, i)) return false;

    // Assets that failed to import, and the files models read (wherever they are in the project).
    for (int i = 0; i < AssetDatabase_Count(j->assets); i++) {
        const AssetInfo *a = AssetDatabase_At(j->assets, i);
        if (a->error[0]) warn(j, "the asset %s %s: %s", a->path, a->imported ? "is incomplete" : "did not import", a->error);
        for (int d = 0; d < a->dep_count; d++) {
            const char *full = Project_Path(j->p, a->deps[d]);
            if (!FileExists(full)) { warn(j, "%s needs the missing file %s", a->path, a->deps[d]); continue; }
            if (!add_item(j, full)) return false;
        }
    }

    if (!add_grounds(j) || !add_surfaces(j)) return false;
    if (j->p->main_terrain[0] && !FileExists(Project_Path(j->p, j->p->main_terrain)))
        warn(j, "the main terrain %s does not exist", j->p->main_terrain);
    const char *scene = Project_GetString(j->p, "main_scene", "");
    if (scene[0] && !FileExists(Project_Path(j->p, scene))) warn(j, "the main scene %s does not exist", scene);
    qsort(j->items, (size_t)j->count, sizeof *j->items, cmp_item);
    return true;
}

// ---------- Writing ----------

static bool is_json_name(const char *rel) {
    return strcmp(rel, PROJECT_FILE) == 0 || ends_with(rel, ".json") || ends_with(rel, ".scene") || ends_with(rel, ".terrain") ||
           ends_with(rel, ".prefab") || ends_with(rel, ".sheet") || ends_with(rel, ".timeline") ||
           ends_with(rel, ".tileset") || ends_with(rel, ".tilemap");
}

static bool already_compressed(const char *rel) {
    static const char *exts[] = { ".png", ".jpg", ".jpeg", ".ogg", ".mp3", ".flac", ".qoa", ".qoi",
                                  ".zip", ".gz", ".pak", ".ktx2", ".basis", ".webp", ".dds" };
    for (size_t i = 0; i < sizeof exts / sizeof *exts; i++)
        if (ends_with(rel, exts[i])) return true;
    return false;
}

static bool pack_item(Job *j, PackWriter *w, Item *it) {
    FILE *f = fopen(it->disk, "rb");
    long n = -1;
    if (f && fseek(f, 0, SEEK_END) == 0) n = ftell(f);
    unsigned char *data = n >= 0 && fseek(f, 0, SEEK_SET) == 0 ? malloc((size_t)n + 1) : NULL;
    bool ok = data && fread(data, 1, (size_t)n, f) == (size_t)n;
    if (f) fclose(f);
    if (!ok) { free(data); fail(j, "cannot read %s", it->disk); return false; }
    if (strcmp(it->rel, PROJECT_FILE) == 0 && !Plugin_Listed(j->p)) {      // an older project: the exported copy lists the plugins it uses
        size_t start = (size_t)n >= 3 && memcmp(data, "\xEF\xBB\xBF", 3) == 0 ? 3 : 0;
        cJSON *doc = cJSON_ParseWithLength((const char *)data + start, (size_t)n - start);
        if (cJSON_IsObject(doc)) {
            const char *used[16];
            int nused = Plugin_Detect(j->p, used, 16);
            cJSON *list = cJSON_CreateArray();
            for (int i = 0; i < nused; i++) cJSON_AddItemToArray(list, cJSON_CreateString(used[i]));
            cJSON_AddItemToObject(doc, "plugins", list);
            char *text = cJSON_Print(doc);
            if (text) { free(data); data = (unsigned char *)text; n = (long)strlen(text); }
        }
        cJSON_Delete(doc);
    }
    it->size = (uint64_t)n;
    bool compress = j->opt->compress && !already_compressed(it->rel);

    if (j->opt->binary_json && is_json_name(it->rel) && !BinaryJson_Is(data, (size_t)n)) {
        size_t start = (size_t)n >= 3 && memcmp(data, "\xEF\xBB\xBF", 3) == 0 ? 3 : 0;
        size_t k = start;
        while (k < (size_t)n && (data[k] == ' ' || data[k] == '\t' || data[k] == '\r' || data[k] == '\n')) k++;
        bool looks_json = k < (size_t)n && (data[k] == '{' || data[k] == '[');
        cJSON *doc = looks_json ? cJSON_ParseWithLength((const char *)data + start, (size_t)n - start) : NULL;
        if (doc) {
            size_t bn = 0;
            void *bin = BinaryJson_Encode(doc, &bn);
            cJSON_Delete(doc);
            if (!bin) { free(data); fail(j, "could not convert %s", it->rel); return false; }
            ok = PackWriter_AddData(w, it->rel, bin, bn, compress);
            BinaryJson_Free(bin);
            free(data);
            if (!ok) fail(j, "%s", PackWriter_Error(w));
            else snprintf(it->note, sizeof it->note, "bjson");
            return ok;
        }
        if (!ends_with(it->rel, ".terrain"))                // an old binary .terrain is fine as is
            warn(j, "%s is not valid JSON; stored as it is", it->rel);
    }
    ok = PackWriter_AddData(w, it->rel, data, (size_t)n, compress);
    free(data);
    if (!ok) fail(j, "%s", PackWriter_Error(w));
    return ok;
}

// The asset index (assets.h), so the shipped game resolves "guid:" references.
static bool pack_index(Job *j, PackWriter *w) {
    char *text = AssetDatabase_IndexJSON(j->assets);
    if (!text) { fail(j, "out of memory"); return false; }
    bool ok;
    cJSON *doc = j->opt->binary_json ? cJSON_Parse(text) : NULL;
    if (doc) {
        size_t bn = 0;
        void *bin = BinaryJson_Encode(doc, &bn);
        cJSON_Delete(doc);
        ok = bin && PackWriter_AddData(w, ASSET_INDEX_FILE, bin, bn, j->opt->compress);
        BinaryJson_Free(bin);
    } else {
        ok = PackWriter_AddData(w, ASSET_INDEX_FILE, text, strlen(text), j->opt->compress);
    }
    free(text);
    if (!ok) fail(j, "could not add %s: %s", ASSET_INDEX_FILE, PackWriter_Error(w));
    return ok;
}

// The list of what went in, next to the pack (read back from the finished pack).
static void write_listing(Job *j, const char *path) {
    Pack *pk = Pack_Open(j->opt->pak_path);
    if (!pk) { fail(j, "the pack just written does not open: %s", j->opt->pak_path); return; }
    FILE *f = fopen(path, "w");
    if (f) {
        fprintf(f, "Export of \"%s\" %s, made with EndBullet %s\n", j->p->name, j->p->version, EB_VERSION_STRING);
        fprintf(f, "pack: %s (%d files)\n\n", GetFileName(j->opt->pak_path), Pack_Count(pk));
        fprintf(f, "%12s %12s  %-5s  %s\n", "bytes", "stored", "form", "path");
    }
    j->opt->bytes_in = j->opt->bytes_stored = 0;
    for (int i = 0; i < Pack_Count(pk); i++) {
        uint64_t size, stored;
        Pack_EntrySize(pk, i, &size, &stored);
        const char *note = "";
        for (int k = 0; k < j->count; k++)
            if (strcmp(j->items[k].rel, Pack_EntryPath(pk, i)) == 0) { note = j->items[k].note; break; }
        j->opt->bytes_in += size;
        j->opt->bytes_stored += stored;
        if (f) fprintf(f, "%12llu %12llu  %-5s  %s\n", (unsigned long long)size, (unsigned long long)stored, note, Pack_EntryPath(pk, i));
    }
    j->opt->files = Pack_Count(pk);
    if (f) {
        fprintf(f, "\n%12llu %12llu  total\n", (unsigned long long)j->opt->bytes_in, (unsigned long long)j->opt->bytes_stored);
        fclose(f);
    } else {
        warn(j, "could not write the list %s", path);
    }
    Pack_Close(pk);
}

static bool copy_file(Job *j, const char *src, const char *dst, bool executable) {
    char tmp[PATH_UTIL_MAX + 8];
    snprintf(tmp, sizeof tmp, "%s.tmp", dst);
    FILE *in = fopen(src, "rb");
    if (!in) { fail(j, "cannot open %s", src); return false; }
    FILE *out = fopen(tmp, "wb");
    if (!out) { fclose(in); fail(j, "cannot write %s", tmp); return false; }
    char buf[1 << 16];
    size_t n;
    bool ok = true;
    while (ok && (n = fread(buf, 1, sizeof buf, in)) > 0) ok = fwrite(buf, 1, n, out) == n;
    ok = ok && !ferror(in);
    fclose(in);
    ok = (fclose(out) == 0) && ok;
    if (!ok) { remove(tmp); fail(j, "copying %s failed (disk full?)", src); return false; }
#ifndef _WIN32
    if (executable) chmod(tmp, 0755);
#else
    (void)executable;
#endif
    if (rename(tmp, dst) != 0) {
        remove(dst);                                   // Windows: rename() will not replace a file
        if (rename(tmp, dst) != 0) { remove(tmp); fail(j, "could not rename %s", tmp); return false; }
    }
    return true;
}

static bool copy_program(Job *j, const char *program, const char *out_dir, const char *stem) {
    const char *ext = GetFileExtension(GetFileName(program));   // ".exe", or NULL
    snprintf(j->opt->program_path, sizeof j->opt->program_path, "%s/%s%s", out_dir, stem, ext ? ext : "");
    if (!copy_file(j, program, j->opt->program_path, true)) { j->opt->program_path[0] = '\0'; return false; }
#ifdef _WIN32
    // the libraries it may need (raylib.dll, ...), from its own folder
    FilePathList dlls = LoadDirectoryFilesEx(GetDirectoryPath(program), ".dll", false);
    bool ok = true;
    for (unsigned i = 0; i < dlls.count && ok; i++) {
        char dst[PATH_UTIL_MAX];
        snprintf(dst, sizeof dst, "%s/%s", out_dir, GetFileName(dlls.paths[i]));
        ok = copy_file(j, dlls.paths[i], dst, false);
    }
    UnloadDirectoryFiles(dlls);
    if (!ok) return false;
#endif
    return true;
}

// The libraries of the script languages the game's files are in (script_language.h), each with its
// license, next to the program. One left there by an earlier export goes when it is not used any more.
static bool copy_runtimes(Job *j, const char *out_dir) {
    for (int i = 0; i < Script_RuntimeCount(); i++) {
        const ScriptRuntime *runtime = Script_RuntimeAt(i);
        const char *first = NULL;
        for (int k = 0; k < j->count && !first; k++)
            if (Script_RuntimeOf(j->items[k].rel) == runtime) first = j->items[k].rel;
        char source[PATH_UTIL_MAX], license[PATH_UTIL_MAX], library[PATH_UTIL_MAX], notice[PATH_UTIL_MAX];
        snprintf(source, sizeof source, "%s", runtime->native ? Script_NativeLibrary(runtime, j->p->root) : Script_RuntimeLibrary(runtime));
        snprintf(library, sizeof library, "%s/%s", out_dir, Script_RuntimeFileName(runtime));
        snprintf(notice, sizeof notice, "%.*s-license.txt", (int)(strlen(library) - strlen(GetFileExtension(library))), library);
        if (!first) {
            if (FileExists(library)) remove(library);
            if (FileExists(notice)) remove(notice);
            continue;
        }
        if (runtime->native) {                       // the build leaves a smaller one too
            char ship[PATH_UTIL_MAX];
            snprintf(ship, sizeof ship, "%s/ship/%s", GetDirectoryPath(source), GetFileName(source));
            if (FileExists(ship) && FileExists(source) && GetFileModTime(ship) + 10 >= GetFileModTime(source)) snprintf(source, sizeof source, "%s", ship);
        }
        if (runtime->native && !FileExists(source)) { fail(j, "the %s scripts are not built (%s, and there is no %s)", runtime->name, first, source); return false; }
        if (!source[0]) { fail(j, "%s needs the %s runtime, which is not installed: install it from Edit > Plugin Store in the editor (%s)", first, runtime->name, Script_RuntimeFileName(runtime)); return false; }
        if (!copy_file(j, source, library, false)) return false;
        snprintf(license, sizeof license, "%.*s-license.txt", (int)(strlen(source) - strlen(GetFileExtension(source))), source);
        if (FileExists(license) && !copy_file(j, license, notice, false)) return false;
        size_t n = strlen(j->opt->runtimes);
        snprintf(j->opt->runtimes + n, sizeof j->opt->runtimes - n, "%s%s", n ? ", " : "", runtime->name);
    }
    return true;
}

bool Export_Project(const Project *project, const char *out_dir, const char *game_exe, ExportOptions *opt) {
    ExportOptions local = ExportOptions_Default();
    if (!opt) opt = &local;
    opt->files = opt->warnings = 0;
    opt->bytes_in = opt->bytes_stored = 0;
    opt->pak_path[0] = opt->program_path[0] = opt->error[0] = opt->runtimes[0] = '\0';
    Job job = { .p = project, .opt = opt };
    Job *j = &job;
    if (!project || !project->root[0] || !project->doc) { fail(j, "no project open"); return false; }
    if (!out_dir || !out_dir[0]) { fail(j, "no output folder given"); return false; }
    if (!Path_Normalize(project->root, j->root, sizeof j->root) || !Path_Normalize(out_dir, j->out, sizeof j->out)) {
        fail(j, "path too long");
        return false;
    }
    if (Path_Under(j->root, j->out)) { fail(j, "the output folder %s holds the project; pick another", out_dir); return false; }

    char program[PATH_UTIL_MAX];
    snprintf(program, sizeof program, "%s", game_exe ? game_exe : Export_GameProgram(project));
    char stem[256];
    snprintf(stem, sizeof stem, "%s", opt->program_name[0] ? opt->program_name : program[0] ? GetFileNameWithoutExt(program) : "");
    if (!stem[0]) {                                   // no program named: the project's name
        size_t k = 0;
        for (const char *s = project->name; *s && k < sizeof stem - 1; s++)
            if ((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '-' || *s == '_')
                stem[k++] = *s;
            else if (*s == ' ' && k) stem[k++] = '_';
        stem[k] = '\0';
        if (!stem[0]) snprintf(stem, sizeof stem, "game");
    }
    if (opt->copy_program && (!program[0] || !FileExists(program) || DirectoryExists(program))) {
        fail(j, "the game program \"%s\" was not found. \"Build now\" only builds the module Play loads; Export builds the program for you from the Export button (or build the target of that name, or set \"game_program\" in project.json)",
             program[0] ? program : "(none: no game_program or game_module in project.json)");
        return false;
    }
    if (!SaveFile_MakeFolder(out_dir)) { fail(j, "cannot make the folder %s", out_dir); return false; }

    Log_Info("Export: \"%s\" to %s", project->name, out_dir);
    j->assets = AssetDatabase_Open(project->root);               // imports anything new or changed
    if (!j->assets) { fail(j, "out of memory"); return false; }
    bool ok = collect(j);
    if (ok) {
        snprintf(opt->pak_path, sizeof opt->pak_path, "%s/%s.pak", out_dir, stem);
        PackWriter *w = PackWriter_Begin(opt->pak_path);
        if (!w) { fail(j, "cannot write %s", opt->pak_path); ok = false; }
        for (int i = 0; ok && i < j->count; i++) if (!j->items[i].source) ok = pack_item(j, w, &j->items[i]);
        if (ok) ok = pack_index(j, w);
        if (ok) {
            ok = PackWriter_Finish(w);
            if (!ok) fail(j, "could not finish %s", opt->pak_path);
        } else if (w) {
            PackWriter_Abort(w);
        }
        if (!ok) opt->pak_path[0] = '\0';
    }
    if (ok) {
        char listing[PATH_UTIL_MAX];
        snprintf(listing, sizeof listing, "%s/%s.export.txt", out_dir, stem);
        write_listing(j, listing);
        ok = opt->error[0] == '\0';
    }
    if (ok && opt->copy_program) ok = copy_program(j, program, out_dir, stem) && copy_runtimes(j, out_dir);

    for (int i = 0; i < j->count; i++) { free(j->items[i].rel); free(j->items[i].disk); }
    free(j->items);
    AssetDatabase_Close(j->assets);
    if (ok)
        Log_Info("Export: done: %d files, %llu bytes packed into %llu (%s)%s%s%s%s, %d warning%s",
                 opt->files, (unsigned long long)opt->bytes_in, (unsigned long long)opt->bytes_stored,
                 opt->pak_path, opt->program_path[0] ? ", program " : "", opt->program_path,
                 opt->runtimes[0] ? ", with the runtime of " : "", opt->runtimes,
                 opt->warnings, opt->warnings == 1 ? "" : "s");
    return ok;
}
