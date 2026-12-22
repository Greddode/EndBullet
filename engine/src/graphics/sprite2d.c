// Sprites and the 2D camera (sprite2d.h)
#include "engine/sprite2d.h"
#include "engine/assets.h"
#include "engine/frustum.h"
#include "engine/log.h"
#include "engine/profiler.h"
#include "engine/scene.h"
#include "engine/render.h"
#include "engine/tilemap.h"
#include <float.h>
#include "engine/vfs.h"
#include <raymath.h>
#include <rlgl.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const FieldInfo sprite_fields[] = {
    REFLECT_FIELD(CSprite, texture, FIELD_ASSET, .tooltip = "An image (PNG ...) in the project"),
    REFLECT_FIELD(CSprite, tint, FIELD_COLOR),
    REFLECT_FIELD(CSprite, region, FIELD_VEC4, .tooltip = "x, y, width, height in the image's pixels; width 0 = all of it"),
    REFLECT_FIELD(CSprite, origin, FIELD_VEC2, .tooltip = "Where the entity is in the picture: 0,0 bottom left, 0.5,0 the feet"),
    REFLECT_FIELD(CSprite, pixels_per_unit, FIELD_F32, .min = 1, .max = 1000),
    REFLECT_FIELD(CSprite, flip_x, FIELD_BOOL),
    REFLECT_FIELD(CSprite, flip_y, FIELD_BOOL),
    REFLECT_FIELD(CSprite, layer, FIELD_I32, .tooltip = "Higher layers are drawn over lower ones"),
    REFLECT_FIELD(CSprite, order, FIELD_I32, .tooltip = "Order within the layer"),
    REFLECT_FIELD(CSprite, y_sort, FIELD_BOOL, .tooltip = "In the same layer and order, lower on the screen is in front"),
    REFLECT_FIELD(CSprite, smooth, FIELD_BOOL, .tooltip = "Filtered when scaled; off keeps pixel art sharp"),
    REFLECT_FIELD(CSprite, columns, FIELD_I32, .min = 1, .max = 256, .tooltip = "Frames across the picture"),
    REFLECT_FIELD(CSprite, rows, FIELD_I32, .min = 1, .max = 256, .tooltip = "Frames down the picture"),
    REFLECT_FIELD(CSprite, frame, FIELD_I32, .min = 0, .max = 65535, .tooltip = "The frame shown: 0 is top left, then along the row"),
};
static const CSprite sprite_defaults = { .tint = { 255, 255, 255, 255 }, .origin = { 0.5f, 0.5f }, .pixels_per_unit = 32, .columns = 1, .rows = 1 };
const TypeInfo CSpriteType = REFLECT_NAMED_TYPE(CSprite, "Sprite", sprite_fields, &sprite_defaults,
                                                .tooltip = "A flat picture in the world's XY plane");

static const FieldInfo camera_fields[] = {
    REFLECT_FIELD(CCamera2D, height, FIELD_F32, .min = 0.1f, .max = 10000, .tooltip = "World units from the top of the view to the bottom"),
    REFLECT_FIELD(CCamera2D, zoom, FIELD_F32, .min = 0.05f, .max = 100),
    REFLECT_FIELD(CCamera2D, pixel_snap, FIELD_BOOL, .tooltip = "Sharp pixel art: whole screen pixels per art pixel, no half-pixel positions"),
    REFLECT_FIELD(CCamera2D, pixels_per_unit, FIELD_F32, .min = 1, .max = 1000, .visible_if = "pixel_snap"),
    REFLECT_FIELD(CCamera2D, main, FIELD_BOOL),
    REFLECT_FIELD(CCamera2D, follow, FIELD_ENTITY, .tooltip = "The camera moves to this entity"),
    REFLECT_FIELD(CCamera2D, follow_offset, FIELD_VEC2),
    REFLECT_FIELD(CCamera2D, smoothing, FIELD_F32, .min = 0, .max = 60, .tooltip = "How quickly it catches up; 0 = at once"),
    REFLECT_FIELD(CCamera2D, limits, FIELD_VEC4, .tooltip = "Left, bottom, right, top the view stays inside; all 0 = no limits"),
    REFLECT_FIELD(CCamera2D, shake, FIELD_F32, .flags = FIELD_TRANSIENT | FIELD_HIDDEN),
    REFLECT_FIELD(CCamera2D, shake_time, FIELD_F32, .flags = FIELD_TRANSIENT | FIELD_HIDDEN),
    REFLECT_FIELD(CCamera2D, shake_length, FIELD_F32, .flags = FIELD_TRANSIENT | FIELD_HIDDEN),
    REFLECT_FIELD(CCamera2D, shake_offset, FIELD_VEC2, .flags = FIELD_TRANSIENT | FIELD_HIDDEN),
};
static const CCamera2D camera_defaults = { .height = 11.25f, .zoom = 1, .pixels_per_unit = 32, .main = true };
const TypeInfo CCamera2DType = REFLECT_NAMED_TYPE(CCamera2D, "Camera2D", camera_fields, &camera_defaults,
                                                  .tooltip = "A flat, straight-on view for 2D; the main one is what the game shows");

static const FieldInfo parallax_fields[] = {
    REFLECT_FIELD(CParallax, factor, FIELD_VEC2, .tooltip = "How fast it crosses the view: 1 with the world, 0 fixed, 0.5 far away"),
};
static const CParallax parallax_defaults = { { 0.5f, 0.5f } };
const TypeInfo CParallaxType = REFLECT_NAMED_TYPE(CParallax, "Parallax", parallax_fields, &parallax_defaults,
                                                  .tooltip = "Draws the Sprite or TileMap as if nearer or further away");

// ---------- Camera ----------

// Where the middle of the view can be along one axis, so that it stays inside lo..hi
static float inside(float at, float half, float lo, float hi) {
    if (hi - lo <= half * 2) return (lo + hi) * 0.5f;          // the area is smaller than the view
    return at < lo + half ? lo + half : at > hi - half ? hi - half : at;
}

void Camera2D_Update(World *world, float dt) {
    ComponentId id = World_FindComponent(world, "Camera2D");
    if (id == COMPONENT_NONE) return;
    for (Query q = World_Query(world, &id, 1); Query_Next(&q);) {
        CCamera2D *c = q.data[0];
        c->shake_offset = (Vector2){ 0, 0 };
        if (c->shake_time > 0) {
            c->shake_time -= dt;
            float fade = c->shake_time > 0 && c->shake_length > 0 ? c->shake_time / c->shake_length : 0;
            float t = c->shake_time * 47.0f;                   // two sines out of step: jitter without a random source
            c->shake_offset = (Vector2){ sinf(t * 1.7f) * c->shake * fade, cosf(t * 2.3f) * c->shake * fade };
        }
        if (!c->follow || !World_IsAlive(world, c->follow)) continue;
        Vector3 target = Scene_WorldPosition(world, c->follow), at = Scene_WorldPosition(world, q.entity);
        float k = c->smoothing > 0 ? 1 - expf(-c->smoothing * dt) : 1;
        at.x += (target.x + c->follow_offset.x - at.x) * k;
        at.y += (target.y + c->follow_offset.y - at.y) * k;
        Scene_SetWorldPosition(world, q.entity, at);
    }
}

void Camera2D_Shake(World *world, Entity e, float strength, float seconds) {
    CCamera2D *c = World_GetRaw(world, e, World_FindComponent(world, "Camera2D"));
    if (!c || seconds <= 0) return;
    c->shake = strength;
    c->shake_time = c->shake_length = seconds;
}

Matrix Parallax_Apply(const World *world, Entity e, Matrix m, Vector2 camera) {
    ComponentId id = World_FindComponent(world, "Parallax");
    const CParallax *p = id == COMPONENT_NONE ? NULL : World_GetRaw(world, e, id);
    if (p) {
        m.m12 += camera.x * (1 - p->factor.x);
        m.m13 += camera.y * (1 - p->factor.y);
    }
    return m;
}

Entity Camera2D_Find(const World *world, const CCamera2D **out_camera) {
    ComponentId ids[] = { World_FindComponent(world, "Camera2D"), World_FindComponent(world, "WorldTransform") };
    if (ids[0] == COMPONENT_NONE || ids[1] == COMPONENT_NONE) return ENTITY_NULL;
    Entity best = ENTITY_NULL;
    const CCamera2D *cam = NULL;
    for (Query q = World_Query((World *)world, ids, 2); Query_Next(&q);) {
        const CCamera2D *c = q.data[0];
        if (best && !(c->main && !cam->main)) continue;
        best = q.entity; cam = c;
    }
    if (out_camera) *out_camera = cam;
    return best;
}

Camera3D Camera2D_View(const CCamera2D *camera, Matrix m, int screen_w, int screen_h) {
    float height = camera->height > 0 ? camera->height : camera_defaults.height;
    height /= camera->zoom > 0 ? camera->zoom : 1;
    float x = m.m12, y = m.m13;
    Vector4 lim = camera->limits;
    float aspect = screen_h > 0 ? (float)screen_w / (float)screen_h : 16.0f / 9.0f;
    if (lim.z > lim.x) x = inside(x, height * aspect * 0.5f, lim.x, lim.z);
    if (lim.w > lim.y) y = inside(y, height * 0.5f, lim.y, lim.w);
    x += camera->shake_offset.x;
    y += camera->shake_offset.y;
    if (camera->pixel_snap && camera->pixels_per_unit > 0 && screen_h > 0) {
        float ppu = camera->pixels_per_unit;
        float scale = floorf((float)screen_h / (height * ppu) + 0.001f);    // screen pixels per art pixel
        if (scale < 1) scale = 1;
        height = (float)screen_h / (scale * ppu);
        x = roundf(x * ppu) / ppu;
        y = roundf(y * ppu) / ppu;
        if (screen_w % 2) x += 0.5f / (scale * ppu);       // an odd size centres between two pixels
        if (screen_h % 2) y += 0.5f / (scale * ppu);
    }
    Vector3 up = { m.m4, m.m5, 0 };
    up = Vector3Length(up) > 1e-5f ? Vector3Normalize(up) : (Vector3){ 0, 1, 0 };
    float z = m.m14;
    return (Camera3D){ { x, y, z + CAMERA2D_DISTANCE }, { x, y, z }, up, height, CAMERA_ORTHOGRAPHIC };
}

// ---------- Geometry and order ----------

SpriteQuad Sprite_Quad(const CSprite *s, Matrix m, int tex_w, int tex_h, float snap) {
    SpriteQuad q = { 0 };
    float rx = 0, ry = 0, rw = (float)tex_w, rh = (float)tex_h;
    if (s->region.z > 0 && s->region.w > 0) { rx = s->region.x; ry = s->region.y; rw = s->region.z; rh = s->region.w; }
    if (s->columns > 1 || s->rows > 1) {                  // one frame of the grid
        int columns = s->columns > 1 ? s->columns : 1, rows = s->rows > 1 ? s->rows : 1;
        int frame = s->frame > 0 ? s->frame % (columns * rows) : 0;
        rw /= (float)columns; rh /= (float)rows;
        rx += (float)(frame % columns) * rw;
        ry += (float)(frame / columns) * rh;
    }
    float ppu = s->pixels_per_unit > 0 ? s->pixels_per_unit : sprite_defaults.pixels_per_unit;
    float w = rw / ppu, h = rh / ppu;
    float left = -s->origin.x * w, bottom = -s->origin.y * h, right = left + w, top = bottom + h;
    if (snap > 0) { m.m12 = roundf(m.m12 / snap) * snap; m.m13 = roundf(m.m13 / snap) * snap; }
    const Vector3 local[4] = { { left, top, 0 }, { left, bottom, 0 }, { right, bottom, 0 }, { right, top, 0 } };
    for (int i = 0; i < 4; i++) q.pos[i] = Vector3Transform(local[i], m);
    float tw = tex_w > 0 ? (float)tex_w : 1, th = tex_h > 0 ? (float)tex_h : 1;
    float u0 = rx / tw, u1 = (rx + rw) / tw, v0 = ry / th, v1 = (ry + rh) / th;
    if (s->flip_x) { float t = u0; u0 = u1; u1 = t; }
    if (s->flip_y) { float t = v0; v0 = v1; v1 = t; }
    q.uv[0] = (Vector2){ u0, v0 }; q.uv[1] = (Vector2){ u0, v1 };
    q.uv[2] = (Vector2){ u1, v1 }; q.uv[3] = (Vector2){ u1, v0 };
    return q;
}

SpriteSortKey Sprite_SortKey(const CSprite *s, Matrix m, Entity e) {
    return (SpriteSortKey){ s->layer, s->order, s->y_sort ? m.m13 : 0, m.m14, e };
}

int Sprite_Compare(const void *a, const void *b) {
    const SpriteSortKey *x = a, *y = b;
    if (x->layer != y->layer) return x->layer < y->layer ? -1 : 1;
    if (x->order != y->order) return x->order < y->order ? -1 : 1;
    if (x->y != y->y) return x->y > y->y ? -1 : 1;          // higher up first
    if (x->z != y->z) return x->z < y->z ? -1 : 1;          // further first
    if (x->entity != y->entity) return x->entity < y->entity ? -1 : 1;
    return 0;
}

// ---------- Images ----------
// Their own cache, not the materials': the same image may be wanted sharp here and
// filtered on a model.

typedef struct { char name[128], full[1200]; long mtime; bool smooth; Texture2D tex; } SpriteImage;
static SpriteImage *images;
static int          image_n, image_cap;
static char         image_root[1024];

static void load_image(SpriteImage *e) {
    if (e->tex.id) UnloadTexture(e->tex);
    e->tex = (Texture2D){ 0 };
    e->mtime = VirtualFiles_ModTime(e->full);
    if (!VirtualFiles_Exists(e->full)) { Log_Warning("Sprite: there is no image %s", e->full); return; }
    e->tex = LoadTexture(e->full);
    if (!e->tex.id) { Log_Warning("Sprite: cannot load %s", e->full); return; }
    SetTextureFilter(e->tex, e->smooth ? TEXTURE_FILTER_BILINEAR : TEXTURE_FILTER_POINT);
    SetTextureWrap(e->tex, TEXTURE_WRAP_CLAMP);
}

static Texture2D sprite_image(const char *root, const char *name, bool smooth) {
    if (strcmp(image_root, root) != 0) {                  // another project: its own images
        Sprites_Clear();
        snprintf(image_root, sizeof image_root, "%s", root);
    }
    for (int i = 0; i < image_n; i++)
        if (images[i].smooth == smooth && strcmp(images[i].name, name) == 0) return images[i].tex;
    if (image_n == image_cap) {
        int cap = image_cap ? image_cap * 2 : 32;
        SpriteImage *grown = realloc(images, sizeof *images * (size_t)cap);
        if (!grown) return (Texture2D){ 0 };
        images = grown; image_cap = cap;
    }
    SpriteImage *e = &images[image_n++];
    memset(e, 0, sizeof *e);
    snprintf(e->name, sizeof e->name, "%s", name);
    e->smooth = smooth;
    const char *rel = Asset_IsRef(name) ? Assets_Resolve(root, name) : name;
    if (!rel) { Log_Warning("Sprite: unknown asset %s", name); return e->tex; }
    bool absolute = rel[0] == '/' || rel[0] == '\\' || (rel[0] && rel[1] == ':');
    if (absolute || !root[0]) snprintf(e->full, sizeof e->full, "%s", rel);
    else snprintf(e->full, sizeof e->full, "%s/%s", root, rel);
    load_image(e);
    return e->tex;
}

void Sprites_ReloadChanged(void) {
    for (int i = 0; i < image_n; i++)
        if (images[i].full[0] && VirtualFiles_ModTime(images[i].full) != images[i].mtime) load_image(&images[i]);
}

void Sprites_Clear(void) {
    for (int i = 0; i < image_n; i++) if (images[i].tex.id) UnloadTexture(images[i].tex);
    free(images);
    images = NULL;
    image_n = image_cap = 0;
}

bool Sprite_EntityQuad(const World *world, Entity e, const char *root, bool gpu, SpriteQuad *out) {
    const CSprite *s = World_GetRaw(world, e, World_FindComponent(world, "Sprite"));
    const CWorldTransform *wt = World_GetRaw(world, e, World_FindComponent(world, "WorldTransform"));
    if (!s || !wt || !s->texture[0]) return false;
    int w = (int)(s->pixels_per_unit > 0 ? s->pixels_per_unit : sprite_defaults.pixels_per_unit), h = w;
    if (gpu) {
        Texture2D tex = sprite_image(root ? root : "", s->texture, s->smooth);
        if (tex.id) { w = tex.width; h = tex.height; }
    }
    *out = Sprite_Quad(s, wt->matrix, w, h, 0);
    return true;
}

// ---------- Drawing ----------

// a sprite (quad), or one chunk of a tile map
typedef struct {
    SpriteSortKey key; const CSprite *sprite; Texture2D tex; SpriteQuad quad;
    const TileChunk *chunk; const CTileMap *map; const TileSet *set; Matrix matrix;
} SpriteItem;

static int item_compare(const void *a, const void *b) {
    return Sprite_Compare(&((const SpriteItem *)a)->key, &((const SpriteItem *)b)->key);
}

static SpriteItem *items;                                 // kept between frames
static uint32_t    item_cap, item_n;

static SpriteItem *add_item(void) {
    if (item_n == item_cap) {
        uint32_t cap = item_cap ? item_cap * 2 : 256;
        SpriteItem *grown = realloc(items, sizeof *items * cap);
        if (!grown) return NULL;
        items = grown; item_cap = cap;
    }
    return &items[item_n++];
}

static bool quad_seen(const Frustum *view, const Vector3 pos[4]) {
    BoundingBox box = { pos[0], pos[0] };
    for (int i = 1; i < 4; i++) { box.min = Vector3Min(box.min, pos[i]); box.max = Vector3Max(box.max, pos[i]); }
    return Frustum_SeesBox(view, box);
}

static void add_tile_maps(const World *world, const char *root, const Frustum *view, float snap, Vector2 eye) {
    ComponentId ids[] = { World_FindComponent(world, "TileMap"), World_FindComponent(world, "WorldTransform") };
    if (ids[0] == COMPONENT_NONE || ids[1] == COMPONENT_NONE || !World_ComponentCount(world, ids[0])) return;
    TileMaps_SetRoot(root);
    for (Query q = World_Query((World *)world, ids, 2); Query_Next(&q);) {
        const CTileMap *map = q.data[0];
        const TileSet *set = TileMaps_Set(map->tileset);
        const TileData *data = TileMaps_Data(map->map);
        if (!set || !data || !set->texture[0] || !map->tint.a || map->cell <= 0) continue;
        Texture2D tex = sprite_image(root, set->texture, set->smooth);
        if (!tex.id) continue;
        Matrix m = Parallax_Apply(world, q.entity, ((const CWorldTransform *)q.data[1])->matrix, eye);
        if (snap > 0) { m.m12 = roundf(m.m12 / snap) * snap; m.m13 = roundf(m.m13 / snap) * snap; }
        float span = TILE_CHUNK * map->cell;
        for (int i = 0; i < data->chunk_count; i++) {
            const TileChunk *c = data->chunks[i];
            float x = (float)c->x * span, y = (float)c->y * span;
            Vector3 corners[4] = { { x, y, 0 }, { x + span, y, 0 }, { x + span, y + span, 0 }, { x, y + span, 0 } };
            for (int k = 0; k < 4; k++) corners[k] = Vector3Transform(corners[k], m);
            if (!quad_seen(view, corners)) continue;
            SpriteItem *item = add_item();
            if (!item) return;
            *item = (SpriteItem){ .key = { map->layer, map->order, FLT_MAX, m.m14, q.entity }, .tex = tex,
                                  .chunk = c, .map = map, .set = set, .matrix = m };
        }
    }
}

static void draw_quad(Texture2D tex, Color c, const Vector3 pos[4], const Vector2 uv[4]) {
    rlCheckRenderBatchLimit(4);
    rlSetTexture(tex.id);
    rlBegin(RL_QUADS);
    rlColor4ub(c.r, c.g, c.b, c.a);
    for (int k = 0; k < 4; k++) {
        rlTexCoord2f(uv[k].x, uv[k].y);
        rlVertex3f(pos[k].x, pos[k].y, pos[k].z);
    }
    rlEnd();
}

static void draw_chunk(const SpriteItem *it) {
    const TileSet *set = it->set;
    float cell = it->map->cell;
    float du = 1.0f / (float)set->columns, dv = 1.0f / (float)set->rows;
    float iu = 0.02f / (float)it->tex.width, iv = 0.02f / (float)it->tex.height;   // a hair inside: no neighbour bleeds in
    for (int j = 0; j < TILE_CHUNK; j++) {
        for (int i = 0; i < TILE_CHUNK; i++) {
            int tile = it->chunk->cells[j * TILE_CHUNK + i] - 1;
            if (tile < 0 || tile >= set->columns * set->rows) continue;
            float x = (float)(it->chunk->x * TILE_CHUNK + i) * cell, y = (float)(it->chunk->y * TILE_CHUNK + j) * cell;
            float u = (float)(tile % set->columns) * du, v = (float)(tile / set->columns) * dv;
            Vector3 pos[4] = { { x, y + cell, 0 }, { x, y, 0 }, { x + cell, y, 0 }, { x + cell, y + cell, 0 } };
            for (int k = 0; k < 4; k++) pos[k] = Vector3Transform(pos[k], it->matrix);
            Vector2 uv[4] = { { u + iu, v + iv }, { u + iu, v + dv - iv }, { u + du - iu, v + dv - iv }, { u + du - iu, v + iv } };
            draw_quad(it->tex, it->map->tint, pos, uv);
        }
    }
}

int Sprites_Draw(const World *world, const char *root) {
    ComponentId ids[] = { World_FindComponent(world, "Sprite"), World_FindComponent(world, "WorldTransform") };
    ComponentId map_id = World_FindComponent(world, "TileMap");
    bool sprites = ids[0] != COMPONENT_NONE && ids[1] != COMPONENT_NONE && World_ComponentCount(world, ids[0]);
    if (!sprites && (map_id == COMPONENT_NONE || !World_ComponentCount(world, map_id))) return 0;
    PROFILE_ZONE(z, "Sprites");
    Profiler_Begin(z);
    if (!root) root = "";
    const CCamera2D *cam = NULL;
    float snap = Camera2D_Find(world, &cam) && cam->pixel_snap && cam->pixels_per_unit > 0 ? 1 / cam->pixels_per_unit : 0;
    Frustum view = Frustum_Current();
    item_n = 0;
    // where the view is, for parallax: the camera drawing now
    Matrix eye_matrix = MatrixInvert(Render_View());
    Vector2 eye = { eye_matrix.m12, eye_matrix.m13 };
    add_tile_maps(world, root, &view, snap, eye);
    if (sprites) {
        for (Query q = World_Query((World *)world, ids, 2); Query_Next(&q);) {
            const CSprite *s = q.data[0];
            const Matrix m = Parallax_Apply(world, q.entity, ((const CWorldTransform *)q.data[1])->matrix, eye);
            if (!s->texture[0] || !s->tint.a) continue;
            Texture2D tex = sprite_image(root, s->texture, s->smooth);
            if (!tex.id) continue;
            SpriteQuad quad = Sprite_Quad(s, m, tex.width, tex.height, snap);
            if (!quad_seen(&view, quad.pos)) continue;
            SpriteItem *item = add_item();
            if (!item) break;
            *item = (SpriteItem){ .key = Sprite_SortKey(s, m, q.entity), .sprite = s, .tex = tex, .quad = quad };
        }
    }
    qsort(items, item_n, sizeof *items, item_compare);
    rlDrawRenderBatchActive();
    rlDisableDepthMask();                                 // they are sorted: the order decides
    rlDisableBackfaceCulling();                           // a mirrored one (negative scale) still shows
    for (uint32_t i = 0; i < item_n; i++) {
        const SpriteItem *it = &items[i];
        if (it->chunk) draw_chunk(it);
        else draw_quad(it->tex, it->sprite->tint, it->quad.pos, it->quad.uv);
    }
    rlSetTexture(0);
    rlDrawRenderBatchActive();
    rlEnableBackfaceCulling();
    rlEnableDepthMask();
    Profiler_End(z);
    return (int)item_n;
}
