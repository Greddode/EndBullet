// Materials and textures for drawing (material_cache.h)
#include "assets/material_cache.h"
#include "engine/assets.h"
#include "engine/vfs.h"
#include "engine/log.h"
#include "engine/quality.h"
#include "engine/thread.h"
#include "assets/blocks.h"
#include "assets/texture_cook.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char full[1024], root[1024];
    long mtime, meta_mtime;
    Texture2D tex;
    int use;                       // -1: an ordinary texture (MatCache_Texture)
    bool making;                   // a thread has it
} TexEntry;
typedef struct { char full[1024]; char root[1024]; long mtime; LoadedMaterial lm; bool ok; } MatEntry;

static TexEntry *texs;
static int       tex_n, tex_cap;
static MatEntry *mats;
static int       mat_n, mat_cap;

// Which entry a path has: found by its hash, as a scene asks for thousands a frame
typedef struct { int *at; int size; } PathTable;           // entry + 1, 0: free
static PathTable tex_table, mat_table;

static uint32_t path_hash(const char *s, int use) {
    uint32_t h = 2166136261u ^ (uint32_t)use;
    for (; *s; s++) h = (h ^ (unsigned char)*s) * 16777619u;
    return h ^ h >> 15;
}
static const char *tex_path(int i, int *use) { *use = texs[i].use; return texs[i].full; }
static const char *mat_path(int i, int *use) { *use = 0; return mats[i].full; }

static int table_find(const PathTable *t, const char *(*path)(int, int *), const char *full, int use) {
    if (!t->size) return -1;
    for (uint32_t k = path_hash(full, use) & (uint32_t)(t->size - 1); t->at[k]; k = (k + 1) & (uint32_t)(t->size - 1)) {
        int u, i = t->at[k] - 1;
        if (strcmp(path(i, &u), full) == 0 && u == use) return i;
    }
    return -1;
}

// After entry n - 1 was added
static void table_add(PathTable *t, const char *(*path)(int, int *), int n) {
    int from = n - 1;
    if (n * 2 > t->size) {
        int size = t->size ? t->size * 2 : 64;
        int *at = calloc((size_t)size, sizeof *at);
        if (!at) return;                                    // (not found again: loaded twice, nothing worse)
        free(t->at);
        *t = (PathTable){ at, size };
        from = 0;
    }
    for (int i = from; i < n; i++) {
        int use;
        const char *full = path(i, &use);
        uint32_t k = path_hash(full, use) & (uint32_t)(t->size - 1);
        while (t->at[k]) k = (k + 1) & (uint32_t)(t->size - 1);
        t->at[k] = i + 1;
    }
}

static bool full_of(const char *root, const char *path, char *out, size_t size) {
    if (!path || !path[0]) return false;
    const char *rel = Asset_IsRef(path) ? Assets_Resolve(root, path) : path;
    if (!rel) return false;
    bool absolute = rel[0] == '/' || rel[0] == '\\' || (rel[0] && rel[1] == ':');
    if (absolute || !root || !root[0]) snprintf(out, size, "%s", rel);
    else snprintf(out, size, "%s/%s", root, rel);
    return true;
}

// ---------- Making pictures ready on other threads ----------

typedef struct Job {
    struct Job *next;
    char  src[1024], out[1100];                // the picture's file; where to keep the result ("": nowhere)
    unsigned char *file, *rgba;                // what was read already (a packed picture), or its pixels
    size_t size;
    int   w, h, use;
    TextureSettings set;
    uint64_t stamp;
    RenderImage image;
    unsigned serial;
    bool  ok;
    Picture pic;
    void (*work)(void *data, atomic_bool *stop);        // MatCache_Run
    void (*finish)(void *data, bool ok);
    void *data;
} Job;

#define MAX_THREADS 8
static struct {
    Mutex lock;
    ConditionVariable work, done;
    Thread thread[MAX_THREADS];
    int threads, left;                         // left: jobs not shown yet
    Job *first, *last, *finished;
    atomic_bool stop;
    unsigned ready;
} J;
static int last_size, last_filter;

static void do_job(Job *j) {
    if (j->work) { j->work(j->data, &J.stop); return; }
    unsigned char *file = j->file;
    size_t size = j->size;
    if (j->rgba) {
        j->ok = TextureCook_FromPixels(j->rgba, j->w, j->h, j->use, j->set, &J.stop, &j->pic);
        j->rgba = NULL;
    } else {
        FILE *f = file ? NULL : fopen(j->src, "rb");
        long n = -1;
        if (f && fseek(f, 0, SEEK_END) == 0) n = ftell(f);
        if (n > 0 && fseek(f, 0, SEEK_SET) == 0 && (file = malloc((size_t)n))) size = fread(file, 1, (size_t)n, f);
        if (f) fclose(f);
        j->ok = file && TextureCook_Make(file, size, j->use, j->set, &J.stop, &j->pic);
        free(file);
        j->file = NULL;
    }
    if (j->ok && j->out[0] && !TextureCook_Write(j->out, j->stamp, &j->pic)) j->out[0] = '\0';
}

static void worker(void *arg) {
    (void)arg;
    Mutex_Lock(&J.lock);
    for (;;) {
        while (!J.first && !atomic_load(&J.stop)) ConditionVariable_Wait(&J.work, &J.lock);
        if (atomic_load(&J.stop)) break;
        Job *j = J.first;
        J.first = j->next;
        if (!J.first) J.last = NULL;
        Mutex_Unlock(&J.lock);
        do_job(j);
        Mutex_Lock(&J.lock);
        j->next = J.finished;
        J.finished = j;
        ConditionVariable_Broadcast(&J.done);
    }
    Mutex_Unlock(&J.lock);
}

static void free_job(Job *j) { if (j->finish) j->finish(j->data, false); free(j->file); free(j->rgba); free(j->pic.data); free(j); }

static void add_job(Job *j) {
    TextureCook_Init();
    if (!J.threads) {
        Mutex_Init(&J.lock);
        ConditionVariable_Init(&J.work);
        ConditionVariable_Init(&J.done);
        atomic_store(&J.stop, false);
        int want = Thread_CpuCount() / 2;                     // the other half stays free for the frame
        want = want < 1 ? 1 : want > MAX_THREADS ? MAX_THREADS : want;
        while (J.threads < want && Thread_Create(&J.thread[J.threads], worker, NULL)) J.threads++;
    }
    j->serial = Render_ImageSerial(j->image);
    j->next = NULL;
    J.left++;
    if (!J.threads) { do_job(j); j->next = J.finished; J.finished = j; return; }
    Mutex_Lock(&J.lock);
    if (J.last) J.last->next = j; else J.first = j;
    J.last = j;
    ConditionVariable_Signal(&J.work);
    Mutex_Unlock(&J.lock);
}

static void stop_jobs(void) {
    if (J.threads) {
        Mutex_Lock(&J.lock);
        atomic_store(&J.stop, true);
        ConditionVariable_Broadcast(&J.work);
        Mutex_Unlock(&J.lock);
        for (int i = 0; i < J.threads; i++) Thread_Join(&J.thread[i]);
        Mutex_Destroy(&J.lock);
        ConditionVariable_Destroy(&J.work);
        ConditionVariable_Destroy(&J.done);
    }
    Job *lists[] = { J.first, J.finished };
    for (int k = 0; k < 2; k++) for (Job *j = lists[k], *n; j; j = n) { n = j->next; free_job(j); }
    J.first = J.last = J.finished = NULL;
    J.threads = J.left = 0;
}

// A picture into an image, without the levels above the quality setting's size. Cards that cannot read it get plain pixels
static bool show(RenderImage image, const Picture *p, int max) {
    int w = p->width, h = p->height, levels = p->levels;
    const unsigned char *data = p->data;
    size_t size = p->size;
    bool blocks = Blocks_Is(p->format);
    while (max > 0 && (w > max || h > max) && levels > 1 && (!blocks || ((w / 2) % 4 == 0 && (h / 2) % 4 == 0 && w > 1 && h > 1))) {
        size_t n = Blocks_LevelSize(p->format, w, h);
        data += n; size -= n; levels--;
        w = w > 1 ? w / 2 : 1; h = h > 1 ? h / 2 : 1;
    }
    if (Render_PictureFormatOk(p->format)) return Render_ReplacePicture(image, w, h, levels, p->format, data, size);
    size_t all = Blocks_ChainSize(RENDER_FORMAT_RGBA8, w, h, levels);
    unsigned char *px = malloc(all), *to = px;
    bool ok = px != NULL;
    for (int i = 0, lw = w, lh = h; ok && i < levels; i++, lw = lw > 1 ? lw / 2 : 1, lh = lh > 1 ? lh / 2 : 1) {
        ok = Blocks_Decode(p->format, data, lw, lh, to);
        data += Blocks_LevelSize(p->format, lw, lh);
        to += (size_t)lw * (size_t)lh * 4;
    }
    ok = ok && Render_ReplacePicture(image, w, h, levels, RENDER_FORMAT_RGBA8, px, all);
    free(px);
    return ok;
}

void MatCache_Sampling(RenderImage image) {
    RenderSampling s = Render_GetSampling(image);
    int f = Quality_Now()->texture_filter;
    if (s.anisotropy == (f < 1 ? 1 : f)) return;
    s.anisotropy = (uint8_t)(f < 1 ? 1 : f);
    Render_SetSampling(image, s);
}

bool MatCache_Busy(void) { return J.left > 0; }
int MatCache_Left(void) { return J.left; }
unsigned MatCache_Ready(void) { return J.ready; }

static TexEntry *entry_with(unsigned id) {
    for (int i = 0; id && i < tex_n; i++) if (texs[i].use >= 0 && texs[i].tex.id == id) return &texs[i];
    return NULL;
}

// Shows finished pictures, at most about 'most' bytes of them (a frame should not wait for a whole level's)
static void show_ready(size_t most) {
    size_t sent = 0;
    while (J.left > 0 && sent < most) {
        if (J.threads) Mutex_Lock(&J.lock);
        Job *j = J.finished;
        if (j) J.finished = j->next;
        if (J.threads) Mutex_Unlock(&J.lock);
        if (!j) break;
        J.left--;
        J.ready++;
        if (j->finish) {
            void (*finish)(void *, bool) = j->finish;
            j->finish = NULL;
            finish(j->data, true);
            free_job(j);
            continue;
        }
        if (Render_ImageSerial(j->image) == j->serial && j->serial) {
            TexEntry *e = entry_with(j->image.id);
            if (e) e->making = false;
            const bool shown = j->ok && show(j->image, &j->pic, Quality_Now()->texture_size);
            if (!j->ok) Log_Warning("Material: cannot read the picture %s", j->src);
            else if (!shown) Log_Warning("Material: the graphics card does not take %s", j->src);
            if (shown && e) { RenderImageInfo info = Render_ImageInfo(j->image); e->tex.width = info.width; e->tex.height = info.height; e->tex.mipmaps = info.mipmaps; }
            MatCache_Sampling(j->image);
            sent += j->pic.size;
        }
        free_job(j);
    }
}

void MatCache_Wait(void) {
    while (J.left > 0) {
        if (J.threads) {
            Mutex_Lock(&J.lock);
            while (!J.finished) ConditionVariable_Wait(&J.done, &J.lock);
            Mutex_Unlock(&J.lock);
        }
        show_ready((size_t)-1);
    }
}

void MatCache_Run(void (*work)(void *, atomic_bool *), void (*done)(void *, bool), void *data) {
    Job *j = calloc(1, sizeof *j);
    if (!j) { done(data, false); return; }
    j->work = work; j->finish = done; j->data = data;
    add_job(j);
}

void MatCache_Compress(unsigned char *rgba, int w, int h, int use, const char *path, RenderImage image) {
    Job *j = calloc(1, sizeof *j);
    if (!j) { free(rgba); return; }
    snprintf(j->out, sizeof j->out, "%s", path);
    snprintf(j->src, sizeof j->src, "%s", path);
    j->rgba = rgba; j->w = w; j->h = h; j->use = use; j->stamp = 1; j->image = image;
    add_job(j);
}

// ---------- Textures ----------

#define SMALL TEXTURE_COOK_SMALL

static long meta_time(const char *full) {
    char meta[1100];
    snprintf(meta, sizeof meta, "%s.meta", full);
    return VirtualFiles_ModTime(meta);
}

// A surface's picture, from the file that was made of it, or made now or on another thread
static void load_surface(TexEntry *e) {
    e->mtime = VirtualFiles_ModTime(e->full);
    e->meta_mtime = meta_time(e->full);
    RenderImage image = { e->tex.id };
    char path[1100] = "";
    Picture p = { 0 };
    int max = Quality_Now()->texture_size;
    uint64_t stamp = 0;
    bool here = VirtualFiles_Exists(e->full), packed = VirtualFiles_IsPacked(e->full), have;
    TextureCook_PackName(e->full, e->use, path, sizeof path);
    have = VirtualFiles_IsPacked(path) && TextureCook_Read(path, 0, max, &p);
    path[0] = '\0';
    if (!have && !here) {
        if (image.id) UnloadTexture(e->tex);
        e->tex = (Texture2D){ 0 };
        return;
    }
    if (!have && !packed && e->root[0] && !VirtualFiles_IsPacked(e->root)) {
        size_t n = strlen(e->root);
        const char *rel = strncmp(e->full, e->root, n) == 0 && e->full[n] == '/' ? e->full + n + 1 : e->full;
        TextureCook_CachePath(e->root, rel, e->use, path, sizeof path);
        stamp = TextureCook_Stamp(e->full, e->use);
        have = TextureCook_Read(path, stamp, max, &p);
    }
    bool later = false;
    unsigned char *file = NULL;
    size_t size = 0;
    if (!have) {
        int w = 0, h = 0;
        TextureSettings set = TextureCook_Settings(e->full);
        file = VirtualFiles_ReadFile(e->full, &size);
        if (!file || !TextureCook_Size(file, size, &w, &h)) w = h = 0;
        if (w > SMALL || h > SMALL) later = true;
        else if (w) {
            TextureCook_Init();
            set.plain = true;
            have = TextureCook_Make(file, size, e->use, set, NULL, &p);
        }
        if (!later && !have) Log_Warning("Material: cannot load texture %s", e->full);
    }
    static const unsigned char plain[4][4] = { { 160, 160, 160, 255 }, { 128, 128, 128, 255 }, { 200, 200, 200, 255 }, { 128, 128, 255, 255 } };
    const unsigned char orm[4] = { 255, 200, 0, 255 }, *px = e->use == TEX_DATA || e->use >= TEX_LAYOUT ? orm : plain[e->use & TEX_USE];
    if (!image.id) image = Render_MakePicture(1, 1, 1, RENDER_FORMAT_RGBA8, px, 4);
    if (have && !show(image, &p, max)) Log_Warning("Material: the graphics card does not take %s", e->full);
    free(p.data);
    if (!have && !later) { Render_FreeImage(image); image.id = 0; }
    if (image.id) MatCache_Sampling(image);
    RenderImageInfo info = Render_ImageInfo(image);
    e->tex = (Texture2D){ image.id, info.width, info.height, info.mipmaps, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
    if (later && image.id) {
        Job *j = calloc(1, sizeof *j);
        if (j) {
            snprintf(j->src, sizeof j->src, "%s", e->full);
            snprintf(j->out, sizeof j->out, "%s", path);
            if (packed && (j->file = malloc(size))) { memcpy(j->file, file, size); j->size = size; }
            j->use = e->use; j->stamp = stamp; j->image = image;
            j->set = TextureCook_Settings(e->full);
            e->making = true;
            add_job(j);
        }
    }
    VirtualFiles_Free(file);
}

unsigned char *MatCache_Pixels(unsigned id, int *w, int *h) {
    TexEntry *e = entry_with(id);
    if (!e) return NULL;
    char path[1100];
    Picture p = { 0 };
    TextureCook_PackName(e->full, e->use, path, sizeof path);
    bool have = VirtualFiles_IsPacked(path) && TextureCook_Read(path, 0, SMALL, &p);
    if (!have && e->root[0]) {
        size_t n = strlen(e->root);
        TextureCook_CachePath(e->root, strncmp(e->full, e->root, n) == 0 && e->full[n] == '/' ? e->full + n + 1 : e->full, e->use, path, sizeof path);
        have = TextureCook_Read(path, 0, SMALL, &p);
    }
    unsigned char *px = have ? malloc((size_t)p.width * (size_t)p.height * 4) : NULL;
    if (px && !Blocks_Decode(p.format, p.data, p.width, p.height, px)) { free(px); px = NULL; }
    *w = p.width; *h = p.height;
    free(p.data);
    return px;
}

void MatCache_Frame(void) {
    const GraphicsQuality *q = Quality_Now();
    if (q->texture_size != last_size) {
        last_size = q->texture_size;
        for (int i = 0; i < tex_n; i++) if (texs[i].use >= 0 && !texs[i].making) load_surface(&texs[i]);
    }
    if (q->texture_filter != last_filter) {
        last_filter = q->texture_filter;
        for (int i = 0; i < tex_n; i++) if (texs[i].use >= 0 && texs[i].tex.id) MatCache_Sampling((RenderImage){ texs[i].tex.id });
    }
    show_ready(48u << 20);
}

static void load_tex(TexEntry *e) {
    if (e->use >= 0) { load_surface(e); return; }
    if (e->tex.id) UnloadTexture(e->tex);
    e->tex = (Texture2D){ 0 };
    e->mtime = VirtualFiles_ModTime(e->full);
    if (!VirtualFiles_Exists(e->full)) return;
    if (IsFileExtension(e->full, ".dds")) {
        size_t size = 0;
        Picture p = { 0 };
        unsigned char *file = VirtualFiles_ReadFile(e->full, &size);
        TextureCook_Init();
        if (file && TextureCook_Make(file, size, TEX_COLOR, (TextureSettings){ 0, true }, NULL, &p)) {
            unsigned id = Render_MakePicture(p.width, p.height, p.levels, p.format, p.data, p.size).id;
            e->tex = (Texture2D){ id, p.width, p.height, p.levels, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
        }
        free(p.data);
        VirtualFiles_Free(file);
        if (!e->tex.id) Log_Warning("Material: cannot load texture %s", e->full);
        return;
    }
    e->tex = LoadTexture(e->full);
    if (!e->tex.id) { Log_Warning("Material: cannot load texture %s", e->full); return; }
    GenTextureMipmaps(&e->tex);
    SetTextureFilter(e->tex, TEXTURE_FILTER_TRILINEAR);
    SetTextureWrap(e->tex, TEXTURE_WRAP_REPEAT);
}

static Texture2D texture(const char *root, const char *path, int use) {
    char full[1024];
    if (!full_of(root, path, full, sizeof full)) return (Texture2D){ 0 };
    int have = table_find(&tex_table, tex_path, full, use);
    if (have >= 0) return texs[have].tex;
    if (tex_n == tex_cap) {
        int cap = tex_cap ? tex_cap * 2 : 32;
        TexEntry *grown = realloc(texs, sizeof *texs * (size_t)cap);
        if (!grown) return (Texture2D){ 0 };
        texs = grown; tex_cap = cap;
    }
    TexEntry *e = &texs[tex_n++];
    memset(e, 0, sizeof *e);
    snprintf(e->full, sizeof e->full, "%s", full);
    snprintf(e->root, sizeof e->root, "%s", root ? root : "");
    e->use = use;
    table_add(&tex_table, tex_path, tex_n);
    load_tex(e);
    return e->tex;
}

Texture2D MatCache_Texture(const char *root, const char *path) { return texture(root, path, -1); }
Texture2D MatCache_Surface(const char *root, const char *path, int use) { return texture(root, path, use); }

const char *MatCache_MapOf(const SurfaceMaterial *m, int map, int *use) {
    const bool packed = m->packed_map[0] != 0;
    const int layout = m->packed_layout > 0 && m->packed_layout < PACKED_LAYOUTS ? TEX_DATA + m->packed_layout * TEX_LAYOUT : TEX_DATA;
    *use = TEX_GREY;
    switch (map) {
    case MATMAP_ALBEDO: *use = TEX_COLOR; return m->albedo_map;
    case MATMAP_ROUGH: *use = packed ? layout : m->roughness_inverted ? TEX_GREY + TEX_INVERT : TEX_GREY; return packed ? m->packed_map : m->roughness_map;
    case MATMAP_NORMAL: *use = m->normal_directx ? TEX_NORMAL + TEX_FLIP_GREEN : TEX_NORMAL; return m->normal_map;
    case MATMAP_METALLIC: if (packed) *use = layout; return packed ? m->packed_map : m->metallic_map;
    case MATMAP_OCCLUSION: if (packed) *use = layout; return packed ? m->packed_map : m->occlusion_map;
    case MATMAP_EMISSION: *use = TEX_COLOR; return m->emission_map;
    case MATMAP_HEIGHT: return m->height_map;
    case MATMAP_DETAIL: *use = TEX_DATA; return m->detail_map;
    case MATMAP_DETAIL_NORMAL: *use = m->normal_directx ? TEX_NORMAL + TEX_FLIP_GREEN : TEX_NORMAL; return m->detail_normal_map;
    default: {
        const char *user[] = { m->map0, m->map1, m->map2, m->map3 };
        *use = TEX_DATA;                       // its own shader may read any channel
        return map >= MATMAP_USER && map < MATMAPS ? user[map - MATMAP_USER] : "";
    }
    }
}

static void find_maps(MatEntry *e) {
    Texture2D *to[MATMAPS] = { &e->lm.albedo, &e->lm.rough, &e->lm.normal, &e->lm.metallic, &e->lm.occlusion, &e->lm.emission, &e->lm.height, &e->lm.detail, &e->lm.detail_normal,
                               &e->lm.map[0], &e->lm.map[1], &e->lm.map[2], &e->lm.map[3] };
    for (int i = 0; i < MATMAPS; i++) {
        int use;
        const char *path = MatCache_MapOf(&e->lm.m, i, &use);
        *to[i] = MatCache_Surface(e->root, path, use);
    }
}

static void load_mat(MatEntry *e) {
    e->mtime = VirtualFiles_ModTime(e->full);
    e->ok = VirtualFiles_Exists(e->full) && Material_Load(&e->lm.m, e->full);
    if (!e->ok) Material_Defaults(&e->lm.m);
    find_maps(e);
}

static MatEntry *mat_entry(const char *root, const char *path, bool *fresh) {
    char full[1024];
    *fresh = false;
    if (!full_of(root, path, full, sizeof full)) return NULL;
    int have = table_find(&mat_table, mat_path, full, 0);
    if (have >= 0) return &mats[have];
    if (mat_n == mat_cap) {
        int cap = mat_cap ? mat_cap * 2 : 16;
        MatEntry *grown = realloc(mats, sizeof *mats * (size_t)cap);
        if (!grown) return NULL;
        mats = grown; mat_cap = cap;
    }
    MatEntry *e = &mats[mat_n++];
    memset(e, 0, sizeof *e);
    snprintf(e->full, sizeof e->full, "%s", full);
    snprintf(e->root, sizeof e->root, "%s", root ? root : "");
    table_add(&mat_table, mat_path, mat_n);
    load_mat(e);
    *fresh = true;
    return e;
}

const LoadedMaterial *MatCache_Material(const char *root, const char *path) {
    bool fresh;
    MatEntry *e = mat_entry(root, path, &fresh);
    if (e && !e->ok && fresh) Log_Warning("Material: cannot read %s", e->full);
    return e && e->ok ? &e->lm : NULL;
}

void Material_Show(const char *root, const char *path, const SurfaceMaterial *m) {
    bool fresh;
    MatEntry *e = mat_entry(root, path, &fresh);
    if (!e) return;
    e->lm.m = *m;
    e->ok = true;
    find_maps(e);
}

void MatCache_ReloadChanged(void) {
    for (int i = 0; i < tex_n; i++)
        if (!texs[i].making && (VirtualFiles_ModTime(texs[i].full) != texs[i].mtime || (texs[i].use >= 0 && meta_time(texs[i].full) != texs[i].meta_mtime))) load_tex(&texs[i]);
    for (int i = 0; i < mat_n; i++)
        if (VirtualFiles_ModTime(mats[i].full) != mats[i].mtime) load_mat(&mats[i]);
    for (int i = 0; i < mat_n; i++) find_maps(&mats[i]);        // a texture reloaded: its new id
}

void MatCache_Clear(void) {
    stop_jobs();
    for (int i = 0; i < tex_n; i++) if (texs[i].tex.id) UnloadTexture(texs[i].tex);
    free(texs); free(mats);
    free(tex_table.at); free(mat_table.at);
    tex_table = mat_table = (PathTable){ 0 };
    texs = NULL; mats = NULL;
    tex_n = tex_cap = mat_n = mat_cap = 0;
}

int  Material_PicturesLeft(void) { return MatCache_Left(); }
void Material_WaitForPictures(void) { MatCache_Wait(); }
