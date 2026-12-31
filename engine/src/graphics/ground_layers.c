// The pictures of a terrain's layers (ground_layers.h)
#include "graphics/ground_layers.h"
#include "assets/blocks.h"
#include "assets/material_cache.h"
#include "engine/assets.h"
#include "engine/jobs.h"
#include "engine/log.h"
#include "engine/material.h"
#include "engine/quality.h"
#include "engine/vfs.h"
#include "world/terrain_internal.h"
#include <raymath.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VERSION  1u
#define SMALLEST 64
#define LARGEST  2048
#define PLAIN_ROUGHNESS 0.9f                  // of a layer that is only a picture

enum { COLOUR, NORMAL, ROUGH, OCCLUSION, HEIGHT, SOURCES };

// What one layer is made of
typedef struct {
    bool     on;
    char     full[SOURCES][1024];             // "": none
    int      use[SOURCES];
    unsigned char *file[SOURCES];             // read already: from a pack, which other threads must not read
    size_t   bytes[SOURCES];
    Color    colour;
    float    roughness, normal_strength, occlusion_strength;
    unsigned char *pixels;                    // the colour's, when a texture was given instead of a file
    int      pw, ph;
    uint64_t key, stamp;                      // which files, and in what state
} Recipe;

static char project[1024];

static uint64_t mix(uint64_t h, const void *data, size_t n) {
    const unsigned char *p = data;
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 1099511628211ull;
    return h;
}
#define MIX_START 14695981039346656037ull

static void take(Recipe *r, const char *root, int k, const char *path, int use) {
    if (!path[0]) return;
    const char *rel = Asset_IsRef(path) ? Assets_Resolve(root, path) : path;
    if (!rel || !rel[0]) return;
    const bool absolute = rel[0] == '/' || rel[0] == '\\' || rel[1] == ':';
    if (absolute || !root[0]) snprintf(r->full[k], sizeof r->full[k], "%s", rel);
    else snprintf(r->full[k], sizeof r->full[k], "%s/%s", root, rel);
    r->use[k] = use;
    r->key = mix(mix(mix(r->key, &k, sizeof k), rel, strlen(rel)), &use, sizeof use);
    const uint64_t s = VirtualFiles_Exists(r->full[k]) ? TextureCook_Stamp(r->full[k], use) : 0;
    r->stamp = mix(r->stamp, &s, sizeof s);
}

static Recipe recipe_of(const char *root, const char *path) {
    Recipe r = { .colour = WHITE, .roughness = PLAIN_ROUGHNESS, .normal_strength = 1, .key = MIX_START, .stamp = MIX_START };
    const unsigned version = VERSION;
    r.key = mix(r.key, &version, sizeof version);
    if (!path[0]) return r;
    const char *rel = Asset_IsRef(path) ? Assets_Resolve(root, path) : path;
    if (rel && IsFileExtension(rel, MATERIAL_EXT)) {
        char full[1024];
        SurfaceMaterial m;
        if (!root[0] || rel[0] == '/') snprintf(full, sizeof full, "%s", rel);
        else snprintf(full, sizeof full, "%s/%s", root, rel);
        if (!VirtualFiles_Exists(full) || !Material_Load(&m, full)) return r;
        static const int maps[SOURCES] = { MATMAP_ALBEDO, MATMAP_NORMAL, MATMAP_ROUGH, MATMAP_OCCLUSION, MATMAP_HEIGHT };
        for (int k = 0; k < SOURCES; k++) {
            int use;
            const char *map = MatCache_MapOf(&m, maps[k], &use);
            take(&r, root, k, map, use);
        }
        r.colour = m.albedo;
        r.roughness = m.roughness;
        r.normal_strength = m.normal_strength;
        r.occlusion_strength = m.occlusion_strength;
        const float numbers[6] = { (float)m.albedo.r, (float)m.albedo.g, (float)m.albedo.b, m.roughness, m.normal_strength, m.occlusion_strength };
        r.key = mix(r.key, numbers, sizeof numbers);
        r.on = true;
    } else {
        take(&r, root, COLOUR, path, TEX_COLOR);
        r.on = r.full[COLOUR][0] != 0;
    }
    return r;
}

static void free_recipe(Recipe *r) {
    for (int k = 0; k < SOURCES; k++) { free(r->file[k]); r->file[k] = NULL; }
    free(r->pixels);
    r->pixels = NULL;
}

static unsigned char *read_disk(const char *path, size_t most, size_t *size) {
    FILE *f = fopen(path, "rb");
    long n = -1;
    if (f && fseek(f, 0, SEEK_END) == 0) n = ftell(f);
    if (n > 0 && most && (size_t)n > most) n = (long)most;
    unsigned char *data = n > 0 && fseek(f, 0, SEEK_SET) == 0 ? malloc((size_t)n) : NULL;
    *size = data ? fread(data, 1, (size_t)n, f) : 0;
    if (f) fclose(f);
    return data;
}

// The longer side of a picture file, as large as it may be used
static int side_of(const char *full) {
    size_t n = 0;
    int w = 0, h = 0;
    if (VirtualFiles_IsPacked(full)) {
        unsigned char *f = VirtualFiles_ReadFile(full, &n);
        if (!f || !TextureCook_Size(f, n, &w, &h)) w = h = 0;
        VirtualFiles_Free(f);
    } else for (int whole = 0; whole < 2 && !w; whole++) {                 // the size is nearly always at the start
        unsigned char *f = read_disk(full, whole ? 0 : 65536, &n);
        if (!f || !TextureCook_Size(f, n, &w, &h)) w = h = 0;
        free(f);
    }
    const int max = TextureCook_Settings(full).max_size;
    w = w > h ? w : h;
    return max > 0 && w > max ? max : w;
}

// The size all of them get: the largest one's
static int size_for(const Recipe r[TERRAIN_LAYERS]) {
    int most = SMALLEST, size = SMALLEST;
    for (int i = 0; i < TERRAIN_LAYERS; i++) {
        if (r[i].pixels) { most = r[i].pw > most ? r[i].pw : most; most = r[i].ph > most ? r[i].ph : most; }
        for (int k = 0; k < SOURCES; k++)
            if (r[i].on && r[i].full[k][0]) { const int s = side_of(r[i].full[k]); most = s > most ? s : most; }
    }
    while (size < most && size < LARGEST) size *= 2;
    return size;
}

static unsigned char *source(const Recipe *r, int k, int size) {
    if (k == COLOUR && r->pixels) {
        unsigned char *copy = malloc((size_t)r->pw * (size_t)r->ph * 4);
        Picture p;
        if (!copy) return NULL;
        memcpy(copy, r->pixels, (size_t)r->pw * (size_t)r->ph * 4);
        if (!TextureCook_FromPixels(copy, r->pw, r->ph, TEX_COLOR, (TextureSettings){ size, true }, NULL, &p)) return NULL;
        unsigned char *px = TextureCook_Resize(p.data, p.width, p.height, size);
        free(p.data);
        return px;
    }
    if (!r->full[k][0]) return NULL;
    size_t n = r->bytes[k];
    unsigned char *file = r->file[k] ? r->file[k] : read_disk(r->full[k], 0, &n);
    unsigned char *px = file ? TextureCook_Square(file, n, r->use[k], size) : NULL;
    if (file != r->file[k]) free(file);
    return px;
}

static unsigned char byte_of(float v) { return (unsigned char)(v <= 0 ? 0 : v >= 1 ? 255 : v * 255.0f + 0.5f); }

// Both pictures of a layer. Any thread
static bool cook(const Recipe *r, int size, atomic_bool *stop, Picture out[2]) {
    const size_t n = (size_t)size * (size_t)size;
    unsigned char *a = source(r, COLOUR, size), *b = malloc(n * 4);
    memset(out, 0, 2 * sizeof *out);
    if (!a && !r->full[COLOUR][0] && (a = malloc(n * 4))) memset(a, 255, n * 4);           // a material without a picture
    if (!a || !b) { free(a); free(b); return false; }
    unsigned char *normal = source(r, NORMAL, size), *rough = source(r, ROUGH, size), *high = source(r, HEIGHT, size);
    const bool packed = rough && (r->use[ROUGH] & TEX_USE) == TEX_DATA;
    unsigned char *open = packed ? NULL : source(r, OCCLUSION, size);
    // Heights: spread so that every layer's lie around the middle, whatever the picture's brightness
    double sum = 0, square = 0;
    for (size_t i = 0; i < n; i++) {
        const unsigned char *c = a + i * 4;
        const float h = high ? (float)high[i * 4] : 0.3f * (float)c[0] + 0.59f * (float)c[1] + 0.11f * (float)c[2];
        sum += h; square += (double)h * h;
    }
    const float mean = (float)(sum / (double)n), spread = (float)sqrt(fmax(square / (double)n - (sum / (double)n) * (sum / (double)n), 0.0));
    const float scale = 0.2f / fmaxf(spread, 6.0f);
    for (size_t i = 0; i < n; i++) {
        unsigned char *c = a + i * 4, *d = b + i * 4;
        const float h = high ? (float)high[i * 4] : 0.3f * (float)c[0] + 0.59f * (float)c[1] + 0.11f * (float)c[2];
        c[3] = byte_of(Clamp(0.5f + (h - mean) * scale, 0.08f, 1.0f));
        c[0] = (unsigned char)(c[0] * r->colour.r / 255); c[1] = (unsigned char)(c[1] * r->colour.g / 255); c[2] = (unsigned char)(c[2] * r->colour.b / 255);
        float x = 0, y = 0;
        if (normal) {
            x = (float)normal[i * 4] / 127.5f - 1; y = (float)normal[i * 4 + 1] / 127.5f - 1;
            const float z = sqrtf(fmaxf(1 - x * x - y * y, 0.01f));
            x *= r->normal_strength; y *= r->normal_strength;
            const float len = sqrtf(x * x + y * y + z * z);
            x /= len; y /= len;
        }
        const float shut = packed ? (float)rough[i * 4] / 255.0f : open ? (float)open[i * 4] / 255.0f : 1.0f;
        d[0] = byte_of(x * 0.5f + 0.5f);
        d[1] = byte_of(y * 0.5f + 0.5f);
        d[2] = byte_of(r->roughness * (rough ? (float)rough[i * 4 + (packed ? 1 : 0)] / 255.0f : 1.0f));
        d[3] = byte_of(1 + (shut - 1) * r->occlusion_strength);
    }
    free(normal); free(rough); free(high); free(open);
    bool ok = TextureCook_FromPixels(a, size, size, TEX_DATA, (TextureSettings){ 0, false }, stop, &out[0]);
    if (!ok) { free(b); return false; }
    ok = TextureCook_FromPixels(b, size, size, TEX_DATA, (TextureSettings){ 0, false }, stop, &out[1]);
    if (!ok) { free(out[0].data); out[0].data = NULL; }
    return ok;
}

static void kept_at(const char *root, const Recipe *r, int size, int k, char *out, size_t cap) {
    char name[64];
    snprintf(name, sizeof name, "ground-%016llx-%d%c", (unsigned long long)r->key, size, k ? 'b' : 'a');
    TextureCook_CachePath(root, name, 0, out, cap);
}
static void pack_name(const Recipe *r, int size, int k, char *out, size_t cap) {
    snprintf(out, cap, "ground/%016llx_%d%c.dds", (unsigned long long)r->key, size, k ? 'b' : 'a');
}

// ---------- The sets in use ----------

typedef struct {
    uint64_t id;                              // the layers' paths and textures
    uint64_t state, making;                   // their files' state as shown, and as being made
    unsigned serial;                          // of what is being made: older results are dropped
    int      left, size;                      // layers not ready yet
    bool     wanted[TERRAIN_LAYERS];
    Picture  pic[TERRAIN_LAYERS][2];
    GroundImages shown;
    bool     ready;
    double   checked, used;
    int      cap;                             // the quality setting it was made for
    char     path[TERRAIN_LAYERS][TERRAIN_PATH_MAX];
} Set;

static Set **sets;
static int set_n, set_cap;
static unsigned serials;

typedef struct {
    Recipe r;
    Picture pic[2];
    char file[2][1100];
    int layer, size;
    unsigned serial;
    bool ok, keep;
} Work;

static void do_work(void *data, atomic_bool *stop) {
    Work *w = data;
    if (w->keep) {
        w->ok = TextureCook_Read(w->file[0], w->r.stamp, 0, &w->pic[0]);
        if (w->ok && !(w->ok = TextureCook_Read(w->file[1], w->r.stamp, 0, &w->pic[1]))) { free(w->pic[0].data); w->pic[0].data = NULL; }
        if (w->ok) return;
    }
    w->ok = cook(&w->r, w->size, stop, w->pic);
    if (w->ok && w->keep) for (int k = 0; k < 2; k++) TextureCook_Write(w->file[k], w->r.stamp, &w->pic[k]);
}

static void free_pictures(Set *s) {
    for (int i = 0; i < TERRAIN_LAYERS; i++) for (int k = 0; k < 2; k++) { free(s->pic[i][k].data); s->pic[i][k] = (Picture){ 0 }; }
}
static void free_images(GroundImages *g) {
    for (int k = 0; k < 2; k++) if (g->image[k].id) Render_FreeImage(g->image[k]);
    *g = (GroundImages){ 0 };
}

// The k-th pictures of all layers as one image, without the levels above the quality setting's size
static RenderImage array_of(const Set *s, const int *layer, int count, int k) {
    const Picture *first = &s->pic[layer[0]][k];
    const int cap = Quality_Now()->texture_size;
    int skip = 0;
    while (cap > 0 && first->width >> skip > cap && first->width >> skip > 4) skip++;
    const int w = first->width >> skip, levels = first->levels - skip;
    const bool raw = !Render_PictureFormatOk(first->format);
    const RenderFormat format = raw ? RENDER_FORMAT_RGBA8 : first->format;
    const size_t all = Blocks_ChainSize(format, w, w, levels) * (size_t)count;
    unsigned char *data = malloc(all), *to = data;
    bool ok = data != NULL;
    size_t from = Blocks_ChainSize(first->format, first->width, first->height, skip);
    for (int l = 0; l < levels; l++) {
        const int side = w >> l > 0 ? w >> l : 1;
        const size_t have = Blocks_LevelSize(first->format, side, side), want = Blocks_LevelSize(format, side, side);
        for (int i = 0; i < count && ok; i++, to += want) {
            const unsigned char *src = s->pic[layer[i]][k].data + from;
            if (!raw) memcpy(to, src, want);
            else ok = Blocks_Decode(first->format, src, side, side, to);
        }
        from += have;
    }
    RenderImage image = ok ? Render_MakeArray(w, w, count, levels, format, data, all) : (RenderImage){ 0 };
    free(data);
    return image;
}

static void show(Set *s) {
    GroundImages g = { 0 };
    int layer[TERRAIN_LAYERS] = { 0 }, count = 0;
    for (int i = 0; i < TERRAIN_LAYERS; i++) if (s->wanted[i] && s->pic[i][0].data && s->pic[i][1].data) { layer[count] = i; g.slice[i] = ++count; }
    if (count) for (int k = 0; k < 2; k++) {
        g.image[k] = array_of(s, layer, count, k);
        if (!g.image[k].id) { Log_Warning("Terrain: the graphics card does not take the layers' pictures"); free_images(&g); break; }
        MatCache_Sampling(g.image[k]);
    }
    free_images(&s->shown);
    s->shown = g;
    s->state = s->making;
    s->ready = true;
    free_pictures(s);
}

static void work_done(void *data, bool ok) {
    Work *w = data;
    Set *s = NULL;
    for (int i = 0; i < set_n && ok; i++) if (sets[i]->serial == w->serial) s = sets[i];
    if (s) {
        if (w->ok) for (int k = 0; k < 2; k++) { s->pic[w->layer][k] = w->pic[k]; w->pic[k].data = NULL; }
        else Log_Warning("Terrain: cannot make the pictures of layer %d (%s)", w->layer + 1, s->path[w->layer]);
        if (--s->left == 0) show(s);
    }
    for (int k = 0; k < 2; k++) free(w->pic[k].data);
    free_recipe(&w->r);
    free(w);
}

static uint64_t state_of(const Recipe r[TERRAIN_LAYERS]) {
    uint64_t h = MIX_START;
    for (int i = 0; i < TERRAIN_LAYERS; i++) h = mix(mix(h, &r[i].key, sizeof r[i].key), &r[i].stamp, sizeof r[i].stamp);
    return h;
}

// An exported game's pack has them made, of one size
static int packed_size(const char *root, const Recipe r[TERRAIN_LAYERS]) {
    for (int size = LARGEST; size >= SMALLEST; size /= 2) {
        bool all = true, any = false;
        for (int i = 0; i < TERRAIN_LAYERS && all; i++) for (int k = 0; k < 2 && all && r[i].on; k++) {
            char name[80], full[1200];
            pack_name(&r[i], size, k, name, sizeof name);
            snprintf(full, sizeof full, "%s%s%s", root, root[0] ? "/" : "", name);
            all = VirtualFiles_IsPacked(full);
            any = true;
        }
        if (all && any) return size;
    }
    return 0;
}

static void make(Set *s, Recipe r[TERRAIN_LAYERS]) {
    free_pictures(s);
    s->serial = ++serials;
    s->left = 0;
    s->cap = Quality_Now()->texture_size;
    const int packed = packed_size(project, r);
    bool plain = true;                        // are all of them files? (a texture's own pixels have none to keep a result by)
    for (int i = 0; i < TERRAIN_LAYERS; i++) { s->wanted[i] = r[i].on; plain = plain && !r[i].pixels; s->left += r[i].on; }
    s->size = packed && plain ? packed : size_for(r);
    if (!s->left) { show(s); return; }
    for (int i = 0; i < TERRAIN_LAYERS; i++) {
        if (!r[i].on) continue;
        if (packed && plain) {
            for (int k = 0; k < 2; k++) {
                char name[80], full[1200];
                pack_name(&r[i], packed, k, name, sizeof name);
                snprintf(full, sizeof full, "%s%s%s", project, project[0] ? "/" : "", name);
                TextureCook_Read(full, 0, 0, &s->pic[i][k]);
            }
            s->left--;
            continue;
        }
        Work *w = calloc(1, sizeof *w);
        if (!w) { s->wanted[i] = false; s->left--; continue; }
        w->r = r[i];
        r[i].pixels = NULL;
        w->layer = i; w->size = s->size; w->serial = s->serial;
        w->keep = !w->r.pixels && project[0] && !VirtualFiles_IsPacked(project);
        for (int k = 0; k < SOURCES; k++) {
            if (!w->r.full[k][0] || !VirtualFiles_IsPacked(w->r.full[k])) continue;
            size_t n = 0;
            unsigned char *f = VirtualFiles_ReadFile(w->r.full[k], &n);
            if (f && n && (w->r.file[k] = malloc(n))) { memcpy(w->r.file[k], f, n); w->r.bytes[k] = n; }
            VirtualFiles_Free(f);
            w->keep = false;
        }
        for (int k = 0; k < 2; k++) kept_at(project, &w->r, w->size, k, w->file[k], sizeof w->file[k]);
        MatCache_Run(do_work, work_done, w);
    }
    if (packed && plain) show(s);
}

static void check(Set *s, const Terrain *t) {
    Recipe r[TERRAIN_LAYERS];
    s->checked = GetTime();
    for (int i = 0; i < TERRAIN_LAYERS; i++) {
        r[i] = recipe_of(project, t->layer_path[i]);
        if (t->layer_path[i][0] || !t->layer_tex[i].id) continue;
        r[i].on = true;                       // a texture made by the game
        r[i].key = mix(r[i].key, &t->layer_tex[i].id, sizeof t->layer_tex[i].id);
        r[i].stamp = Render_ImageSerial((RenderImage){ t->layer_tex[i].id });
    }
    const uint64_t state = state_of(r);
    if (state == s->making && s->cap == Quality_Now()->texture_size) return;
    s->making = state;
    for (int i = 0; i < TERRAIN_LAYERS; i++) {
        if (t->layer_path[i][0] || !t->layer_tex[i].id) continue;
        const RenderImageInfo info = Render_ImageInfo((RenderImage){ t->layer_tex[i].id });
        r[i].pixels = Render_ReadImage((RenderImage){ t->layer_tex[i].id });
        r[i].pw = info.width; r[i].ph = info.height;
        r[i].on = r[i].pixels != NULL;
    }
    make(s, r);
    for (int i = 0; i < TERRAIN_LAYERS; i++) free_recipe(&r[i]);
}

static void drop(int i) {
    free_pictures(sets[i]);
    free_images(&sets[i]->shown);
    free(sets[i]);
    sets[i] = sets[--set_n];
}

static Set *set_with(uint64_t id) {
    for (int i = 0; i < set_n; i++) if (sets[i]->id == id) return sets[i];
    return NULL;
}

GroundImages GroundLayers_Of(const Terrain *terrain) {
    Terrain *t = (Terrain *)terrain;          // (it only remembers which pictures it last had)
    uint64_t id = mix(MIX_START, project, strlen(project));
    bool any = false;
    for (int i = 0; i < TERRAIN_LAYERS; i++) {
        const unsigned tex = t->layer_path[i][0] ? 0 : t->layer_tex[i].id;
        id = mix(mix(id, t->layer_path[i], strlen(t->layer_path[i]) + 1), &tex, sizeof tex);
        any = any || tex || t->layer_path[i][0];
    }
    if (!any) return (GroundImages){ 0 };
    const double now = GetTime();
    Set *s = set_with(id);
    if (!s) {
        for (int i = set_n - 1; i >= 0; i--) if (now - sets[i]->used > 10) drop(i);
        if (set_n == set_cap) {
            Set **more = realloc(sets, sizeof *sets * (size_t)(set_cap + 8));
            if (!more) return (GroundImages){ 0 };
            sets = more;
            set_cap += 8;
        }
        if (!(s = calloc(1, sizeof *s))) return (GroundImages){ 0 };
        s->id = id;
        memcpy(s->path, t->layer_path, sizeof s->path);
        sets[set_n++] = s;
        check(s, t);
    } else if (now - s->checked > 1 && !s->left) check(s, t);
    s->used = now;
    if (!s->ready) {
        Set *before = set_with(t->ground_pictures);
        if (!before) return (GroundImages){ 0 };
        before->used = now;
        return before->shown;
    }
    t->ground_pictures = id;
    for (int k = 0; k < 2; k++) if (s->shown.image[k].id) MatCache_Sampling(s->shown.image[k]);
    return s->shown;
}

void GroundLayers_SetRoot(const char *root) { snprintf(project, sizeof project, "%s", root ? root : ""); }

void GroundLayers_Clear(void) {
    while (set_n) drop(set_n - 1);
    free(sets);
    sets = NULL;
    set_cap = 0;
}

// ---------- Export ----------

typedef struct { const char *root; Recipe r[TERRAIN_LAYERS]; int size; bool ok[TERRAIN_LAYERS]; } Cooking;

static void cook_layers(void *data, int begin, int end, int thread) {
    Cooking *c = data;
    (void)thread;
    for (int i = begin; i < end; i++) {
        if (!c->r[i].on) continue;
        char file[2][1100];
        Picture pic[2];
        for (int k = 0; k < 2; k++) kept_at(c->root, &c->r[i], c->size, k, file[k], sizeof file[k]);
        c->ok[i] = TextureCook_Fresh(file[0], c->r[i].stamp) && TextureCook_Fresh(file[1], c->r[i].stamp);
        if (c->ok[i] || !cook(&c->r[i], c->size, NULL, pic)) continue;
        c->ok[i] = TextureCook_Write(file[0], c->r[i].stamp, &pic[0]) && TextureCook_Write(file[1], c->r[i].stamp, &pic[1]);
        free(pic[0].data); free(pic[1].data);
    }
}

bool GroundLayers_Export(const char *root, const char *const path[TERRAIN_LAYERS], bool (*add)(void *, const char *, const char *), void *data) {
    Cooking *c = calloc(1, sizeof *c);
    if (!c) return true;                      // (the game then makes them itself)
    bool ok = true;
    c->root = root;
    for (int i = 0; i < TERRAIN_LAYERS; i++) c->r[i] = recipe_of(root, path[i] ? path[i] : "");
    c->size = size_for(c->r);
    TextureCook_Init();
    Jobs_ParallelFor(TERRAIN_LAYERS, 1, cook_layers, c);
    for (int i = 0; i < TERRAIN_LAYERS; i++) for (int k = 0; k < 2 && ok && c->ok[i]; k++) {
        char name[80], file[1100];
        pack_name(&c->r[i], c->size, k, name, sizeof name);
        kept_at(root, &c->r[i], c->size, k, file, sizeof file);
        ok = add(data, name, file);
    }
    free(c);
    return ok;
}
