#include "engine/log.h"
#include "world/terrain_internal.h"
#include "engine/render.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

// Terrain overlays (data images draped over the ground) and decals (terrain.h). The numbers and the
// coloured picture are kept on the CPU; the GPU image is made at the first draw and only the part
// that changed is sent after that. The terrain's shader does the draping (terrain.c).

#define MAX_SIZE 4096
#define RAMP_STEPS 256

typedef struct {
    int      w, h;
    float    x, z, sx, sz;
    float   *values;                  // w * h
    uint8_t *rgba;                    // w * h * 4
    Color    lut[RAMP_STEPS];
    float    lo, hi;
    RenderImage image;
    int      dx0, dy0, dx1, dy1;      // the part not yet sent (dx1 < dx0: none)
    bool     whole;                   // the whole picture must be sent (new image or new ramp)
} Overlay;

struct TerrainOverlays {
    Overlay   o[TERRAIN_OVERLAYS];
    float     decal_a[TERRAIN_MAX_DECALS * 4], decal_b[TERRAIN_MAX_DECALS * 4], decal_c[TERRAIN_MAX_DECALS * 4];
    int       decal_n;
    Texture2D decal_image;
};
typedef struct TerrainOverlays TerrainOverlays;

static TerrainOverlays *state(Terrain *t, bool make) {
    if (!t->overlays && make) t->overlays = calloc(1, sizeof *t->overlays);
    return t->overlays;
}

static void ramp_default(Overlay *o) {          // clear at lo, white at hi
    o->lo = 0; o->hi = 1;
    for (int i = 0; i < RAMP_STEPS; i++) o->lut[i] = (Color){ 255, 255, 255, (unsigned char)i };
}

static void overlay_free_one(Overlay *o) {
    free(o->values); free(o->rgba);
    if (o->image.id) Render_FreeImage(o->image);
    memset(o, 0, sizeof *o);
}

void terrain_overlay_free(Terrain *t) {
    if (!t->overlays) return;
    for (int i = 0; i < TERRAIN_OVERLAYS; i++) overlay_free_one(&t->overlays->o[i]);
    free(t->overlays);
    t->overlays = NULL;
}

static Color pick(const Overlay *o, float v) {
    if (v != v) return (Color){ 0, 0, 0, 0 };
    float k = o->hi > o->lo ? (v - o->lo) / (o->hi - o->lo) : 0;
    int i = (int)(k * (RAMP_STEPS - 1) + 0.5f);
    return o->lut[i < 0 ? 0 : i >= RAMP_STEPS ? RAMP_STEPS - 1 : i];
}

static void convert(Overlay *o, int x0, int y0, int x1, int y1) {      // [x0, x1) x [y0, y1)
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) {
            Color c = pick(o, o->values[(size_t)y * (size_t)o->w + (size_t)x]);
            uint8_t *p = o->rgba + ((size_t)y * (size_t)o->w + (size_t)x) * 4;
            p[0] = c.r; p[1] = c.g; p[2] = c.b; p[3] = c.a;
        }
}

static void dirty(Overlay *o, int x0, int y0, int x1, int y1) {
    if (o->dx1 <= o->dx0 || o->dy1 <= o->dy0) { o->dx0 = x0; o->dy0 = y0; o->dx1 = x1; o->dy1 = y1; return; }
    if (x0 < o->dx0) o->dx0 = x0;
    if (y0 < o->dy0) o->dy0 = y0;
    if (x1 > o->dx1) o->dx1 = x1;
    if (y1 > o->dy1) o->dy1 = y1;
}

bool Terrain_SetOverlay(Terrain *t, int slot, int width, int height, float x, float z, float size_x, float size_z) {
    if (!t || slot < 0 || slot >= TERRAIN_OVERLAYS) return false;
    TerrainOverlays *s = state(t, width > 0);
    if (!s) return width <= 0;
    Overlay *o = &s->o[slot];
    if (width <= 0 || height <= 0) { overlay_free_one(o); return true; }
    if (width > MAX_SIZE || height > MAX_SIZE || size_x <= 0 || size_z <= 0) return false;
    float *values = calloc((size_t)width * (size_t)height, sizeof *values);
    uint8_t *rgba = calloc((size_t)width * (size_t)height, 4);
    if (!values || !rgba) { free(values); free(rgba); return false; }
    Overlay old = *o;
    bool had_ramp = old.values != NULL;
    overlay_free_one(o);
    o->w = width; o->h = height; o->x = x; o->z = z; o->sx = size_x; o->sz = size_z;
    o->values = values; o->rgba = rgba;
    if (had_ramp) { memcpy(o->lut, old.lut, sizeof o->lut); o->lo = old.lo; o->hi = old.hi; } else ramp_default(o);
    convert(o, 0, 0, width, height);          // all zeros, through the ramp
    o->whole = true;
    return true;
}

void Terrain_SetOverlayRamp(Terrain *t, int slot, const Color *colors, int count, float lo, float hi) {
    if (!t || slot < 0 || slot >= TERRAIN_OVERLAYS || !colors || count < 1) return;
    TerrainOverlays *s = state(t, true);
    if (!s) return;
    Overlay *o = &s->o[slot];
    o->lo = lo; o->hi = hi;
    for (int i = 0; i < RAMP_STEPS; i++) {
        float k = count > 1 ? (float)i / (RAMP_STEPS - 1) * (float)(count - 1) : 0;
        int a = (int)k;
        if (a >= count - 1) a = count - 2 < 0 ? 0 : count - 2;
        float f = count > 1 ? k - (float)a : 0;
        Color c0 = colors[a], c1 = colors[count > 1 ? a + 1 : a];
        o->lut[i] = (Color){ (unsigned char)(c0.r + (c1.r - c0.r) * f + 0.5f), (unsigned char)(c0.g + (c1.g - c0.g) * f + 0.5f),
                             (unsigned char)(c0.b + (c1.b - c0.b) * f + 0.5f), (unsigned char)(c0.a + (c1.a - c0.a) * f + 0.5f) };
    }
    if (o->values) { convert(o, 0, 0, o->w, o->h); o->whole = true; }
}

void Terrain_UpdateOverlay(Terrain *t, int slot, int x, int y, int w, int h, const float *values) {
    if (!t || !t->overlays || slot < 0 || slot >= TERRAIN_OVERLAYS || !values) return;
    Overlay *o = &t->overlays->o[slot];
    if (!o->values) return;
    for (int row = 0; row < h; row++) {
        int gy = y + row;
        if (gy < 0 || gy >= o->h) continue;
        int from = x < 0 ? -x : 0, to = x + w > o->w ? o->w - x : w;
        if (from >= to) continue;
        memcpy(o->values + (size_t)gy * (size_t)o->w + (size_t)(x + from), values + (size_t)row * (size_t)w + (size_t)from, sizeof(float) * (size_t)(to - from));
    }
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y, x1 = x + w > o->w ? o->w : x + w, y1 = y + h > o->h ? o->h : y + h;
    if (x1 <= x0 || y1 <= y0) return;
    convert(o, x0, y0, x1, y1);
    dirty(o, x0, y0, x1, y1);
}

float Terrain_OverlayAt(const Terrain *t, int slot, float x, float z) {
    if (!t || !t->overlays || slot < 0 || slot >= TERRAIN_OVERLAYS) return NAN;
    const Overlay *o = &t->overlays->o[slot];
    if (!o->values) return NAN;
    float u = (x - o->x) / o->sx, v = (z - o->z) / o->sz;
    if (u < 0 || v < 0 || u >= 1 || v >= 1) return NAN;
    return o->values[(size_t)(v * (float)o->h) * (size_t)o->w + (size_t)(u * (float)o->w)];
}

static void decal_put(TerrainOverlays *s, int i, const TerrainDecal *d) {
    float *a = s->decal_a + i * 4, *b = s->decal_b + i * 4, *c = s->decal_c + i * 4;
    a[0] = d->center.x; a[1] = d->center.y; a[2] = fmaxf(d->size.x, 0.001f); a[3] = fmaxf(d->size.y, 0.001f);
    b[0] = cosf(d->angle); b[1] = sinf(d->angle); b[2] = (float)d->shape; b[3] = d->thickness < 0.01f ? 0.01f : d->thickness > 1 ? 1 : d->thickness;
    c[0] = d->color.r / 255.0f; c[1] = d->color.g / 255.0f; c[2] = d->color.b / 255.0f; c[3] = d->color.a / 255.0f;
}

void Terrain_SetDecals(Terrain *t, const TerrainDecal *decals, int count) {
    if (!t) return;
    TerrainOverlays *s = state(t, count > 0);
    if (!s) return;
    if (count > TERRAIN_MAX_DECALS) { Log_Warning("Terrain: at most %d decals; %d were given, the rest are not drawn", TERRAIN_MAX_DECALS, count); count = TERRAIN_MAX_DECALS; }
    if (count < 0) count = 0;
    s->decal_n = count;
    for (int i = 0; i < count; i++) decal_put(s, i, &decals[i]);
}

void Terrain_SetDecal(Terrain *t, int index, Vector2 center, Vector2 size, float angle, int shape, Color color, float thickness) {
    TerrainOverlays *s = t ? state(t, true) : NULL;
    if (s && index >= TERRAIN_MAX_DECALS) Log_Warning("Terrain: at most %d decals; number %d is not drawn", TERRAIN_MAX_DECALS, index + 1);
    if (!s || index < 0 || index >= TERRAIN_MAX_DECALS || index > s->decal_n) return;
    TerrainDecal d = { center, size, angle, shape, color, thickness };
    decal_put(s, index, &d);
    if (index == s->decal_n) s->decal_n++;
}

int Terrain_DecalCount(const Terrain *t) { return t && t->overlays ? t->overlays->decal_n : 0; }

void Terrain_ClearDecals(Terrain *t) {
    if (t && t->overlays) t->overlays->decal_n = 0;
}

void Terrain_SetOverlayColors(Terrain *t, int slot, Color low, Color mid, Color high, float lo, float hi) {
    Color c[3] = { low, mid, high };
    Terrain_SetOverlayRamp(t, slot, c, 3, lo, hi);
}

void Terrain_FillOverlay(Terrain *t, int slot, float value) {
    if (!t || !t->overlays || slot < 0 || slot >= TERRAIN_OVERLAYS || !t->overlays->o[slot].values) return;
    Overlay *o = &t->overlays->o[slot];
    for (size_t i = 0; i < (size_t)o->w * (size_t)o->h; i++) o->values[i] = value;
    convert(o, 0, 0, o->w, o->h);
    dirty(o, 0, 0, o->w, o->h);
}

void Terrain_PaintOverlay(Terrain *t, int slot, float x, float z, float radius, float value) {
    if (!t || !t->overlays || slot < 0 || slot >= TERRAIN_OVERLAYS || !t->overlays->o[slot].values) return;
    Overlay *o = &t->overlays->o[slot];
    float cw = o->sx / (float)o->w, ch = o->sz / (float)o->h;
    int x0 = (int)floorf((x - radius - o->x) / cw), x1 = (int)ceilf((x + radius - o->x) / cw);
    int y0 = (int)floorf((z - radius - o->z) / ch), y1 = (int)ceilf((z + radius - o->z) / ch);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > o->w) x1 = o->w;
    if (y1 > o->h) y1 = o->h;
    if (x1 <= x0 || y1 <= y0) return;
    for (int gy = y0; gy < y1; gy++)
        for (int gx = x0; gx < x1; gx++) {
            float dx = o->x + ((float)gx + 0.5f) * cw - x, dz = o->z + ((float)gy + 0.5f) * ch - z;
            if (dx * dx + dz * dz <= radius * radius) o->values[(size_t)gy * (size_t)o->w + (size_t)gx] = value;
        }
    convert(o, x0, y0, x1, y1);
    dirty(o, x0, y0, x1, y1);
}

void Terrain_SetDecalImage(Terrain *t, Texture2D image) {
    TerrainOverlays *s = t ? state(t, true) : NULL;
    if (s) s->decal_image = image;
}

// ---------- In a saved game ----------
// For each overlay whether it is there, then its place, ramp and numbers; the decals. The decals' picture is the game's to set again.

bool terrain_overlay_write(const Terrain *t, TerrainBytes *out) {
    const TerrainOverlays *s = t->overlays;
    bool any = s && s->decal_n > 0;
    for (int i = 0; i < TERRAIN_OVERLAYS; i++) {
        const Overlay *o = s && s->o[i].values ? &s->o[i] : NULL;
        const uint8_t there = o != NULL;
        terrain_put(out, &there, 1);
        if (!o) continue;
        any = true;
        const int32_t side[2] = { o->w, o->h };
        const float place[6] = { o->x, o->z, o->sx, o->sz, o->lo, o->hi };
        terrain_put(out, side, sizeof side);
        terrain_put(out, place, sizeof place);
        terrain_put(out, o->lut, sizeof o->lut);
        terrain_put(out, o->values, sizeof *o->values * (size_t)o->w * (size_t)o->h);
    }
    const int32_t decals = s ? s->decal_n : 0;
    terrain_put(out, &decals, sizeof decals);
    if (decals) {
        const size_t size = sizeof(float) * 4 * (size_t)decals;
        terrain_put(out, s->decal_a, size);
        terrain_put(out, s->decal_b, size);
        terrain_put(out, s->decal_c, size);
    }
    return any;
}

bool terrain_overlay_read(Terrain *t, ByteReader *in) {
    for (int i = 0; i < TERRAIN_OVERLAYS; i++) {
        if (!Bytes_U8(in)) continue;
        int32_t side[2] = { 0 };
        float place[6] = { 0 };
        Bytes_Get(in, side, sizeof side);
        Bytes_Get(in, place, sizeof place);
        if (!in->ok || side[0] < 1 || side[1] < 1 || side[0] > MAX_SIZE || side[1] > MAX_SIZE ||
            !Terrain_SetOverlay(t, i, side[0], side[1], place[0], place[1], place[2], place[3])) return false;
        Overlay *o = &t->overlays->o[i];
        o->lo = place[4]; o->hi = place[5];
        Bytes_Get(in, o->lut, sizeof o->lut);
        Bytes_Get(in, o->values, (int)(sizeof *o->values * (size_t)o->w * (size_t)o->h));
        if (!in->ok) return false;
        convert(o, 0, 0, o->w, o->h);
        o->whole = true;
    }
    int32_t decals = 0;
    Bytes_Get(in, &decals, sizeof decals);
    if (!in->ok || decals < 0 || decals > TERRAIN_MAX_DECALS) return false;
    if (!decals) return true;
    TerrainOverlays *s = state(t, true);
    if (!s) return false;
    const int size = (int)sizeof(float) * 4 * decals;
    Bytes_Get(in, s->decal_a, size);
    Bytes_Get(in, s->decal_b, size);
    Bytes_Get(in, s->decal_c, size);
    if (in->ok) s->decal_n = decals;
    return in->ok;
}

bool terrain_overlay_prepare(Terrain *t, TerrainOverlayDraw *out) {
    TerrainOverlays *s = t->overlays;
    if (!s) return false;
    memset(out, 0, sizeof *out);
    bool any = false;
    for (int i = 0; i < TERRAIN_OVERLAYS; i++) {
        Overlay *o = &s->o[i];
        if (!o->values) continue;
        if (!o->image.id) {
            o->image = Render_MakeImage(o->w, o->h, o->rgba);
            if (!o->image.id) continue;
            RenderSampling sm = Render_GetSampling(o->image);
            sm.min = sm.mag = RENDER_FILTER_LINEAR;
            sm.wrap_u = sm.wrap_v = RENDER_WRAP_CLAMP;
            Render_SetSampling(o->image, sm);
            o->whole = false;
            o->dx1 = o->dx0;
        } else if (o->whole) {
            Render_UpdateImage(o->image, 0, 0, o->w, o->h, o->rgba);
            o->whole = false;
            o->dx1 = o->dx0;
        } else if (o->dx1 > o->dx0 && o->dy1 > o->dy0) {
            // sokol sends a whole image or nothing, so a changed part costs one upload of the picture (4 MB at 1024 x 1024), at most once a frame
            Render_UpdateImage(o->image, 0, 0, o->w, o->h, o->rgba);
            o->dx1 = o->dx0;
        }
        out->image[i] = o->image;
        out->rect[i * 4 + 0] = o->x; out->rect[i * 4 + 1] = o->z;
        out->rect[i * 4 + 2] = 1.0f / o->sx; out->rect[i * 4 + 3] = 1.0f / o->sz;
        out->on[i] = 1;
        any = true;
    }
    out->on[2] = (float)s->decal_n;
    out->decal_image.id = s->decal_image.id;
    out->decal_a = s->decal_a; out->decal_b = s->decal_b; out->decal_c = s->decal_c;
    return any || s->decal_n > 0;
}
