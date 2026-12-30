// Thumbnails for the Files panel (thumbs.h).
#include "assets/thumbs.h"
#include "app/editor.h"
#include "assets/files.h"
#include "engine/asset_deps.h"
#include "engine/material.h"
#include "engine/render.h"
#include "sokol_app.h"
#include "sokol_gfx.h"
#include "sokol_nuklear.h"
#include <raymath.h>
#include <rlgl.h>
#include <stdio.h>
#include <string.h>

#define MAX_THUMBS 160                  // well under sokol_nuklear's 256 images

typedef struct {
    char        rel[512];
    RenderImage img;
    snk_image_t snk;
    bool        made, failed;
    long        mtime;
    double      used, checked;
} Thumb;

static Thumb       thumbs[MAX_THUMBS];
static RenderImage scratch;             // models are drawn here, then turned top first

static bool is_model(const char *rel) { return IsFileExtension(rel, ".glb;.gltf;.obj;.fbx;.iqm;.vox;.m3d"); }
static bool is_texture(const char *rel) { return IsFileExtension(rel, ".png;.jpg;.jpeg;.tga;.bmp;.gif;.psd;.hdr"); }

bool Thumbs_Has(const char *rel) { return is_model(rel) || is_texture(rel) || IsFileExtension(rel, ".prefab;" MATERIAL_EXT); }

static void drop(Thumb *t) {
    if (t->made) snk_destroy_image(t->snk);
    Render_FreeImage(t->img);
    memset(t, 0, sizeof *t);
}

void Thumbs_Clear(void) {
    for (int i = 0; i < MAX_THUMBS; i++) drop(&thumbs[i]);
    Render_FreeImage(scratch);
    scratch.id = 0;
}

static Thumb *slot(const char *rel) {
    Thumb *oldest = &thumbs[0];
    for (int i = 0; i < MAX_THUMBS; i++) {
        if (thumbs[i].rel[0] && strcmp(thumbs[i].rel, rel) == 0) return &thumbs[i];
        if (!thumbs[i].rel[0]) { if (oldest->rel[0]) oldest = &thumbs[i]; }
        else if (oldest->rel[0] && thumbs[i].used < oldest->used) oldest = &thumbs[i];
    }
    drop(oldest);
    snprintf(oldest->rel, sizeof oldest->rel, "%s", rel);
    return oldest;
}

bool Thumbs_Get(const char *rel, struct nk_image *out) {
    if (!ed.has_project || !Thumbs_Has(rel)) return false;
    Thumb *t = slot(rel);
    double now = GetTime();
    t->used = now;
    if ((t->made || t->failed) && now - t->checked > 2.0) {          // changed on disk: make it again
        t->checked = now;
        if (GetFileModTime(Project_Path(&ed.project, rel)) != t->mtime) { drop(t); snprintf(t->rel, sizeof t->rel, "%s", rel); t->used = now; }
    }
    if (!t->made) return false;
    *out = (struct nk_image){ .handle = snk_nkhandle(t->snk) };
    return true;
}

// ---------- Making them ----------

static RenderImage texture_thumb(const char *rel) {
    Image im = LoadImage(Project_Path(&ed.project, rel));
    if (!im.data) return (RenderImage){ 0 };
    ImageFormat(&im, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    float k = (float)THUMB_SIZE / (float)(im.width > im.height ? im.width : im.height);
    int w = (int)(im.width * k + 0.5f), h = (int)(im.height * k + 0.5f);
    ImageResize(&im, w < 1 ? 1 : w, h < 1 ? 1 : h);
    static unsigned char px[THUMB_SIZE * THUMB_SIZE * 4];
    memset(px, 0, sizeof px);                                         // clear around it
    int x0 = (THUMB_SIZE - im.width) / 2, y0 = (THUMB_SIZE - im.height) / 2;
    for (int y = 0; y < im.height && y0 + y < THUMB_SIZE; y++)
        memcpy(px + ((y0 + y) * THUMB_SIZE + x0) * 4, (unsigned char *)im.data + y * im.width * 4, (size_t)im.width * 4);
    UnloadImage(im);
    RenderImage img = Render_MakeImage(THUMB_SIZE, THUMB_SIZE, px);
    RenderSampling s = Render_GetSampling(img);
    s.min = s.mag = RENDER_FILTER_LINEAR;
    s.wrap_u = s.wrap_v = RENDER_WRAP_CLAMP;
    Render_SetSampling(img, s);
    return img;
}

// A prefab shows the first model it uses
static const char *model_of(const char *rel) {
    if (is_model(rel)) return rel;
    const char *uses[32];
    int n = AssetDependencies_Uses(Files_Deps(), rel, uses, 32);
    for (int i = 0; i < n && i < 32; i++) if (is_model(uses[i])) return uses[i];
    return NULL;
}

static RenderImage material_thumb(const char *rel) {
    RenderImage img = ed.models ? Render_MakeTarget(THUMB_SIZE, THUMB_SIZE, RENDER_FORMAT_RGBA8) : (RenderImage){ 0 };
    if (img.id && !Material_DrawPreview(ed.models, rel, PREVIEW_BALL, 0, img)) { Render_FreeImage(img); img.id = 0; }
    return img;
}

static RenderImage model_thumb(const char *rel) {
    const char *path = model_of(rel);
    const Model *m = path && ed.models ? ModelCache_Get(ed.models, path) : NULL;
    if (!m) return (RenderImage){ 0 };
    BoundingBox b = ModelCache_Bounds(ed.models, path);
    Vector3 c = Vector3Scale(Vector3Add(b.min, b.max), 0.5f);
    float r = Vector3Length(Vector3Subtract(b.max, b.min)) * 0.5f;
    if (r < 1e-4f) r = 1;
    float fov = 30.0f, dist = r / sinf(fov * 0.5f * DEG2RAD) * 1.05f;
    Camera3D cam = { .position = Vector3Add(c, Vector3Scale(Vector3Normalize((Vector3){ 1, 0.8f, 1.2f }), dist)),
                     .target = c, .up = { 0, 1, 0 }, .fovy = fov, .projection = CAMERA_PERSPECTIVE };
    if (!scratch.id) scratch = Render_MakeTarget(THUMB_SIZE, THUMB_SIZE, RENDER_FORMAT_RGBA8);
    double near = rlGetCullDistanceNear(), far = rlGetCullDistanceFar();
    rlSetClipPlanes(dist * 0.02, dist + r * 4);
    Render_SetTarget(scratch);
    Render_Clear((Color){ 0, 0, 0, 0 });
    RenderState flat = Render_GetState(), deep = flat;
    deep.depth_test = true;
    Render_SetState(deep);
    BeginMode3D(cam);
    DrawModel(*m, (Vector3){ 0 }, 1.0f, WHITE);
    EndMode3D();
    Render_SetState(flat);
    rlSetClipPlanes(near, far);
    RenderImage img = Render_MakeTarget(THUMB_SIZE, THUMB_SIZE, RENDER_FORMAT_RGBA8);
    Render_SetTarget(img);                                            // rows top first, as Nuklear samples
    Render_Clear((Color){ 0, 0, 0, 0 });
    Render_DrawImage(scratch, (Rectangle){ 0, 0, THUMB_SIZE, THUMB_SIZE }, WHITE);
    Render_SetTarget((RenderImage){ 0 });
    RenderSampling s = Render_GetSampling(img);
    s.min = s.mag = RENDER_FILTER_LINEAR;
    Render_SetSampling(img, s);
    return img;
}

void Thumbs_Render(void) {
    if (!ed.has_project) return;
    Thumb *next = NULL;
    double now = GetTime();
    for (int i = 0; i < MAX_THUMBS; i++) {                            // the most recently shown one waiting
        Thumb *t = &thumbs[i];
        if (t->rel[0] && !t->made && !t->failed && now - t->used < 0.5 && (!next || t->used > next->used)) next = t;
    }
    if (!next) return;
    const AssetInfo *a = AssetDatabase_FindPath(ed.assets, next->rel);
    next->mtime = GetFileModTime(Project_Path(&ed.project, next->rel));
    next->checked = now;
    next->img = a && a->error[0] ? (RenderImage){ 0 }
              : is_texture(next->rel) ? texture_thumb(next->rel) : IsFileExtension(next->rel, MATERIAL_EXT) ? material_thumb(next->rel) : model_thumb(next->rel);
    uint32_t view = 0, smp = 0;
    if (!next->img.id || !Render_NativeImage(next->img, &view, &smp)) { Render_FreeImage(next->img); next->img.id = 0; next->failed = true; return; }
    next->snk = snk_make_image(&(snk_image_desc_t){ .texture_view = { view }, .sampler = { smp } });
    next->made = true;
}
