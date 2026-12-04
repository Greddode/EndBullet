// Textures and render textures (raylib rtextures, GPU side) on sokol_gfx. A raylib texture id
// names a slot in a table. New textures keep their pixels on the CPU until first drawn, so
// GenTextureMipmaps and LoadImageFromTexture right after loading need no GPU readback.
// Every texture is RGBA8 on the GPU.
#include "rl_gfx.h"
#include "rlcompat.h"
#include "rlgl.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>

static struct {
    RlcTexture *slots;
    int count, cap;
    unsigned white;
} T;

RlcTexture *rlc_texture(unsigned id) {
    if (id == 0 || (int)id > T.count || !T.slots[id - 1].used) return NULL;
    return &T.slots[id - 1];
}

static unsigned new_slot(void) {
    for (int i = 0; i < T.count; i++) if (!T.slots[i].used) { memset(&T.slots[i], 0, sizeof T.slots[i]); T.slots[i].used = true; return (unsigned)i + 1; }
    if (T.count == T.cap) {
        int cap = T.cap ? T.cap * 2 : 64;
        RlcTexture *s = realloc(T.slots, (size_t)cap * sizeof *s);
        if (!s) return 0;
        T.slots = s;
        T.cap = cap;
    }
    memset(&T.slots[T.count], 0, sizeof T.slots[T.count]);
    T.slots[T.count].used = true;
    return (unsigned)++T.count;
}

static int mip_count(int w, int h) {
    int n = 1;
    while (w > 1 || h > 1) { w = w > 1 ? w / 2 : 1; h = h > 1 ? h / 2 : 1; n++; }
    return n;
}

static void make_sampler(RlcTexture *t) {
    if (t->sampler.id) sg_destroy_sampler(t->sampler);
    t->sampler = sg_make_sampler(&(sg_sampler_desc){
        .min_filter = t->min_filter, .mag_filter = t->mag_filter, .mipmap_filter = t->mip_filter,
        .wrap_u = t->wrap_u, .wrap_v = t->wrap_v,
        .max_anisotropy = t->anisotropy > 1 ? (uint32_t)t->anisotropy : 1,
    });
}

static void release_gpu(RlcTexture *t) {
    if (t->view.id) sg_destroy_view(t->view);
    if (t->color_att.id) sg_destroy_view(t->color_att);
    if (t->depth_att.id) sg_destroy_view(t->depth_att);
    if (t->image.id) sg_destroy_image(t->image);
    if (t->depth.id) sg_destroy_image(t->depth);
    t->view = t->color_att = t->depth_att = (sg_view){ 0 };
    t->image = t->depth = (sg_image){ 0 };
}

// Box-filters one RGBA8 level into the next
static void halve(const unsigned char *src, int w, int h, unsigned char *dst) {
    int dw = w > 1 ? w / 2 : 1, dh = h > 1 ? h / 2 : 1;
    for (int y = 0; y < dh; y++)
        for (int x = 0; x < dw; x++)
            for (int c = 0; c < 4; c++) {
                int x0 = x * 2 < w ? x * 2 : w - 1, x1 = x * 2 + 1 < w ? x * 2 + 1 : w - 1;
                int y0 = y * 2 < h ? y * 2 : h - 1, y1 = y * 2 + 1 < h ? y * 2 + 1 : h - 1;
                int sum = src[(y0 * w + x0) * 4 + c] + src[(y0 * w + x1) * 4 + c] +
                          src[(y1 * w + x0) * 4 + c] + src[(y1 * w + x1) * 4 + c];
                dst[(y * dw + x) * 4 + c] = (unsigned char)((sum + 2) / 4);
            }
}

bool rlc_texture_ready(unsigned id) {
    RlcTexture *t = rlc_texture(id);
    if (!t) return false;
    if (t->pending) {
        int levels = t->want_mipmaps ? mip_count(t->width, t->height) : 1;
        size_t total = 0;
        for (int i = 0, w = t->width, h = t->height; i < levels; i++, w = w > 1 ? w / 2 : 1, h = h > 1 ? h / 2 : 1)
            total += (size_t)w * (size_t)h * 4;
        unsigned char *data = t->pending;
        if (levels > 1 && (data = malloc(total))) {
            memcpy(data, t->pending, (size_t)t->width * (size_t)t->height * 4);
            unsigned char *src = data;
            for (int i = 1, w = t->width, h = t->height; i < levels; i++) {
                unsigned char *dst = src + (size_t)w * (size_t)h * 4;
                halve(src, w, h, dst);
                src = dst;
                w = w > 1 ? w / 2 : 1;
                h = h > 1 ? h / 2 : 1;
            }
        } else if (!data) {
            data = t->pending;
            levels = 1;
            total = (size_t)t->width * (size_t)t->height * 4;
        } else {
            total = (size_t)t->width * (size_t)t->height * 4;
        }
        release_gpu(t);
        t->image = sg_make_image(&(sg_image_desc){
            .width = t->width, .height = t->height, .num_mipmaps = levels,
            .pixel_format = SG_PIXELFORMAT_RGBA8, .data = { data, total } });
        t->view = sg_make_view(&(sg_view_desc){ .texture.image = t->image });
        t->mipmaps = levels;
        if (data != t->pending) free(data);
        free(t->pending);
        t->pending = NULL;
    }
    if (!t->sampler.id) make_sampler(t);
    return t->view.id != 0;
}

// The texture's pixels as RGBA8 (the caller frees them), from the CPU copy or the GPU
static unsigned char *read_pixels(const RlcTexture *t) {
    size_t size = (size_t)t->width * (size_t)t->height * 4;
    unsigned char *px = malloc(size);
    if (!px) return NULL;
    if (t->cube || (t->format && t->format != SG_PIXELFORMAT_RGBA8)) { free(px); return NULL; }   // only 2D RGBA8 reads back
    if (t->pending) memcpy(px, t->pending, size);
    else if (!rlc_platform_read_texture(t->image, t->width, t->height, px)) { free(px); return NULL; }
    return px;
}

void rlc_textures_init(void) {
    unsigned char white[4] = { 255, 255, 255, 255 };
    Image img = { white, 1, 1, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
    T.white = LoadTextureFromImage(img).id;
}

void rlc_textures_shutdown(void) {
    for (int i = 0; i < T.count; i++) free(T.slots[i].pending);
    free(T.slots);
    memset(&T, 0, sizeof T);
}

unsigned rlc_white_texture(void) { return T.white; }

unsigned rlc_white_cube(void) {
    static unsigned id;
    if (rlc_texture(id) && rlc_texture(id)->cube) return id;
    unsigned char white[6 * 4];
    memset(white, 255, sizeof white);
    return id = rlLoadTextureCubemap(white, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8, 1);
}

// --- Cubemaps: six square faces one after another (+X, -X, +Y, -Y, +Z, -Z), as raylib takes
// them; made RGBA8 with one mip level ---

unsigned int rlLoadTextureCubemap(const void *data, int size, int format, int mipmapCount) {
    (void)mipmapCount;
    if (size <= 0) return 0;
    Image faces = data ? ImageCopy((Image){ (void *)data, size, size * 6, 1, format }) : GenImageColor(size, size * 6, BLANK);
    if (faces.format != PIXELFORMAT_UNCOMPRESSED_R8G8B8A8) ImageFormat(&faces, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    if (!faces.data || faces.format != PIXELFORMAT_UNCOMPRESSED_R8G8B8A8) { UnloadImage(faces); return 0; }
    unsigned id = new_slot();
    RlcTexture *t = id ? rlc_texture(id) : NULL;
    if (t) {
        t->width = t->height = size;
        t->mipmaps = 1;
        t->cube = true;
        t->min_filter = t->mag_filter = SG_FILTER_LINEAR;
        t->mip_filter = SG_FILTER_NEAREST;
        t->wrap_u = t->wrap_v = SG_WRAP_CLAMP_TO_EDGE;
        t->image = sg_make_image(&(sg_image_desc){ .type = SG_IMAGETYPE_CUBE, .width = size, .height = size, .num_slices = 6,
                                                   .pixel_format = SG_PIXELFORMAT_RGBA8,
                                                   .data = { faces.data, (size_t)size * (size_t)size * 4 * 6 } });
        t->view = sg_make_view(&(sg_view_desc){ .texture.image = t->image });
        make_sampler(t);
    }
    UnloadImage(faces);
    return id;
}

unsigned int rlGetTextureIdDefault(void) { return T.white; }

Texture2D LoadTextureFromImage(Image image) {
    Texture2D tex = { 0 };
    if (!image.data || image.width <= 0 || image.height <= 0) { TRACELOG(LOG_WARNING, "IMAGE: Data is not valid to load texture"); return tex; }
    Image rgba = ImageCopy(image);
    if (rgba.format != PIXELFORMAT_UNCOMPRESSED_R8G8B8A8) ImageFormat(&rgba, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    if (rgba.format != PIXELFORMAT_UNCOMPRESSED_R8G8B8A8) { UnloadImage(rgba); TRACELOG(LOG_WARNING, "TEXTURE: Format not supported"); return tex; }
    unsigned id = new_slot();
    if (!id) { UnloadImage(rgba); return tex; }
    RlcTexture *t = rlc_texture(id);
    t->width = rgba.width;
    t->height = rgba.height;
    t->mipmaps = 1;
    t->pending = rgba.data;                      // the copy is ours now
    t->min_filter = t->mag_filter = t->mip_filter = SG_FILTER_NEAREST;
    t->wrap_u = t->wrap_v = SG_WRAP_REPEAT;
    return (Texture2D){ id, t->width, t->height, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
}

Texture2D LoadTexture(const char *fileName) {
    Image img = LoadImage(fileName);
    Texture2D tex = LoadTextureFromImage(img);
    UnloadImage(img);
    return tex;
}

bool RLC_TextureHandles(unsigned texture, unsigned *view, unsigned *sampler) {
    if (!rlc_texture_ready(texture)) return false;
    RlcTexture *t = rlc_texture(texture);
    *view = t->view.id;
    *sampler = t->sampler.id;
    return true;
}

bool IsTextureValid(Texture2D texture) { return rlc_texture(texture.id) != NULL; }

void UnloadTexture(Texture2D texture) {
    RlcTexture *t = rlc_texture(texture.id);
    if (!t || texture.id == T.white) return;
    rlDrawRenderBatchActive();                   // it may be waiting to be drawn
    release_gpu(t);
    if (t->sampler.id) sg_destroy_sampler(t->sampler);
    free(t->pending);
    memset(t, 0, sizeof *t);
}

void rlUnloadTexture(unsigned int id) { UnloadTexture((Texture2D){ .id = id }); }

void GenTextureMipmaps(Texture2D *texture) {
    RlcTexture *t = rlc_texture(texture->id);
    if (!t || t->target || t->cube) return;          // (a cubemap keeps its one level)
    if (!t->pending) {
        rlDrawRenderBatchActive();
        t->pending = read_pixels(t);
        if (!t->pending) { TRACELOG(LOG_WARNING, "TEXTURE: [ID %u] Cannot read it back for mipmaps", texture->id); return; }
    }
    t->want_mipmaps = true;
    texture->mipmaps = t->mipmaps = mip_count(t->width, t->height);
}

void SetTextureFilter(Texture2D texture, int filter) {
    RlcTexture *t = rlc_texture(texture.id);
    if (!t) return;
    bool mips = t->mipmaps > 1 || t->want_mipmaps;
    t->anisotropy = 1;
    switch (filter) {
    case TEXTURE_FILTER_POINT:
        t->min_filter = t->mag_filter = t->mip_filter = SG_FILTER_NEAREST;
        break;
    case TEXTURE_FILTER_BILINEAR:
        t->min_filter = t->mag_filter = SG_FILTER_LINEAR;
        t->mip_filter = SG_FILTER_NEAREST;
        break;
    default:                                     // trilinear and anisotropic
        t->min_filter = t->mag_filter = SG_FILTER_LINEAR;
        t->mip_filter = mips ? SG_FILTER_LINEAR : SG_FILTER_NEAREST;
        if (filter == TEXTURE_FILTER_ANISOTROPIC_4X) t->anisotropy = 4;
        else if (filter == TEXTURE_FILTER_ANISOTROPIC_8X) t->anisotropy = 8;
        else if (filter == TEXTURE_FILTER_ANISOTROPIC_16X) t->anisotropy = 16;
        break;
    }
    rlDrawRenderBatchActive();
    make_sampler(t);
}

static sg_wrap to_wrap(int wrap) {
    switch (wrap) {
    case TEXTURE_WRAP_CLAMP: return SG_WRAP_CLAMP_TO_EDGE;
    case TEXTURE_WRAP_MIRROR_REPEAT: return SG_WRAP_MIRRORED_REPEAT;
    case TEXTURE_WRAP_MIRROR_CLAMP: return SG_WRAP_MIRRORED_REPEAT;
    default: return SG_WRAP_REPEAT;
    }
}

void SetTextureWrap(Texture2D texture, int wrap) {
    RlcTexture *t = rlc_texture(texture.id);
    if (!t) return;
    t->wrap_u = t->wrap_v = to_wrap(wrap);
    rlDrawRenderBatchActive();
    make_sampler(t);
}

void rlTextureParameters(unsigned int id, int param, int value) {
    RlcTexture *t = rlc_texture(id);
    if (!t) return;
    switch (param) {
    case RL_TEXTURE_WRAP_S: t->wrap_u = value == RL_TEXTURE_WRAP_CLAMP ? SG_WRAP_CLAMP_TO_EDGE : value == RL_TEXTURE_WRAP_REPEAT ? SG_WRAP_REPEAT : SG_WRAP_MIRRORED_REPEAT; break;
    case RL_TEXTURE_WRAP_T: t->wrap_v = value == RL_TEXTURE_WRAP_CLAMP ? SG_WRAP_CLAMP_TO_EDGE : value == RL_TEXTURE_WRAP_REPEAT ? SG_WRAP_REPEAT : SG_WRAP_MIRRORED_REPEAT; break;
    case RL_TEXTURE_MAG_FILTER: t->mag_filter = value == RL_TEXTURE_FILTER_NEAREST ? SG_FILTER_NEAREST : SG_FILTER_LINEAR; break;
    case RL_TEXTURE_MIN_FILTER:
        t->min_filter = (value == RL_TEXTURE_FILTER_NEAREST || value == RL_TEXTURE_FILTER_MIP_NEAREST || value == RL_TEXTURE_FILTER_NEAREST_MIP_LINEAR) ? SG_FILTER_NEAREST : SG_FILTER_LINEAR;
        t->mip_filter = (value == RL_TEXTURE_FILTER_MIP_LINEAR || value == RL_TEXTURE_FILTER_NEAREST_MIP_LINEAR) ? SG_FILTER_LINEAR : SG_FILTER_NEAREST;
        break;
    case RL_TEXTURE_FILTER_ANISOTROPIC: t->anisotropy = value; break;
    default: return;
    }
    rlDrawRenderBatchActive();
    make_sampler(t);
}

// --- Updating pixels: the new ones wait on the CPU like a new texture's (mipmaps are made
// again); a rectangle reads the rest back first when they are on the GPU ---

void UpdateTextureRec(Texture2D texture, Rectangle rec, const void *pixels) {
    RlcTexture *t = rlc_texture(texture.id);
    if (!t || !pixels) return;
    if (t->target || t->cube) { TRACELOG(LOG_WARNING, "TEXTURE: [ID %u] A render texture's or cubemap's pixels cannot be updated", texture.id); return; }
    int x0 = (int)rec.x, y0 = (int)rec.y, w = (int)rec.width, h = (int)rec.height;
    if (x0 < 0 || y0 < 0 || w <= 0 || h <= 0 || x0 + w > t->width || y0 + h > t->height) {
        TRACELOG(LOG_WARNING, "TEXTURE: [ID %u] Update rectangle is out of bounds", texture.id);
        return;
    }
    Image src = { (void *)pixels, w, h, 1, texture.format ? texture.format : PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
    Image rgba = ImageCopy(src);
    if (rgba.format != PIXELFORMAT_UNCOMPRESSED_R8G8B8A8) ImageFormat(&rgba, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    if (!rgba.data || rgba.format != PIXELFORMAT_UNCOMPRESSED_R8G8B8A8) { UnloadImage(rgba); return; }
    rlDrawRenderBatchActive();                   // draws already recorded keep the old pixels
    bool whole = x0 == 0 && y0 == 0 && w == t->width && h == t->height;
    unsigned char *px = t->pending ? t->pending : whole ? malloc((size_t)w * (size_t)h * 4) : read_pixels(t);
    if (!px) { UnloadImage(rgba); TRACELOG(LOG_WARNING, "TEXTURE: [ID %u] Cannot read its pixels", texture.id); return; }
    for (int y = 0; y < h; y++)
        memcpy(px + ((size_t)(y0 + y) * (size_t)t->width + (size_t)x0) * 4, (unsigned char *)rgba.data + (size_t)y * (size_t)w * 4, (size_t)w * 4);
    UnloadImage(rgba);
    if (px != t->pending) {
        release_gpu(t);
        t->pending = px;
        t->want_mipmaps = t->want_mipmaps || t->mipmaps > 1;
    }
}

void UpdateTexture(Texture2D texture, const void *pixels) {
    UpdateTextureRec(texture, (Rectangle){ 0, 0, (float)texture.width, (float)texture.height }, pixels);
}

// --- Render textures: the colour texture's id is the render texture's id ---

RenderTexture2D LoadRenderTexture(int width, int height) {
    return LoadRenderTextureEx(width, height, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
}

// The GPU format a render texture of a raylib pixel format gets (8-bit RGB gets RGBA8)
static sg_pixel_format target_format(int format) {
    switch (format) {
    case PIXELFORMAT_UNCOMPRESSED_R8G8B8A8: case PIXELFORMAT_UNCOMPRESSED_R8G8B8: return SG_PIXELFORMAT_RGBA8;
    case PIXELFORMAT_UNCOMPRESSED_GRAYSCALE: return SG_PIXELFORMAT_R8;
    case PIXELFORMAT_UNCOMPRESSED_R32: return SG_PIXELFORMAT_R32F;
    case PIXELFORMAT_UNCOMPRESSED_R32G32B32A32: return SG_PIXELFORMAT_RGBA32F;
    case PIXELFORMAT_UNCOMPRESSED_R16: return SG_PIXELFORMAT_R16F;
    case PIXELFORMAT_UNCOMPRESSED_R16G16B16A16: return SG_PIXELFORMAT_RGBA16F;
    default: return _SG_PIXELFORMAT_DEFAULT;
    }
}

RenderTexture2D LoadRenderTextureEx(int width, int height, int format) {
    RenderTexture2D rt = { 0 };
    sg_pixel_format fmt = target_format(format);
    if (fmt == _SG_PIXELFORMAT_DEFAULT || !sg_query_pixelformat(fmt).render) {
        TRACELOG(LOG_WARNING, "FBO: Render texture format not supported");
        return rt;
    }
    unsigned id = width > 0 && height > 0 ? new_slot() : 0;
    if (!id) return rt;
    RlcTexture *t = rlc_texture(id);
    t->width = width;
    t->height = height;
    t->mipmaps = 1;
    t->target = true;
    t->format = fmt;
    t->min_filter = t->mag_filter = t->mip_filter = SG_FILTER_NEAREST;
    t->wrap_u = t->wrap_v = SG_WRAP_CLAMP_TO_EDGE;
    t->image = sg_make_image(&(sg_image_desc){ .usage.color_attachment = true, .width = width, .height = height,
                                               .pixel_format = fmt, .sample_count = 1 });
    t->depth = sg_make_image(&(sg_image_desc){ .usage.depth_stencil_attachment = true, .width = width, .height = height,
                                               .pixel_format = SG_PIXELFORMAT_DEPTH, .sample_count = 1 });
    t->view = sg_make_view(&(sg_view_desc){ .texture.image = t->image });
    t->color_att = sg_make_view(&(sg_view_desc){ .color_attachment.image = t->image });
    t->depth_att = sg_make_view(&(sg_view_desc){ .depth_stencil_attachment.image = t->depth });
    make_sampler(t);
    rt.id = id;
    if (format == PIXELFORMAT_UNCOMPRESSED_R8G8B8) format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
    rt.texture = (Texture2D){ id, width, height, 1, format };
    rt.depth = (Texture2D){ 0, width, height, 1, PIXELFORMAT_UNCOMPRESSED_GRAYSCALE };
    return rt;
}

bool IsRenderTextureValid(RenderTexture2D target) { RlcTexture *t = rlc_texture(target.id); return t && t->target; }
void UnloadRenderTexture(RenderTexture2D target) { UnloadTexture(target.texture); }

// --- Reading pixels back ---

Image LoadImageFromTexture(Texture2D texture) {
    Image img = { 0 };
    RlcTexture *t = rlc_texture(texture.id);
    if (!t) return img;
    rlDrawRenderBatchActive();
    unsigned char *px = read_pixels(t);
    if (!px) { TRACELOG(LOG_WARNING, "TEXTURE: [ID %u] Cannot read its pixels", texture.id); return img; }
    return (Image){ px, t->width, t->height, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
}

Image LoadImageFromScreen(void) {
    Image img = { 0 };
    int w = GetScreenWidth(), h = GetScreenHeight();
    unsigned char *px = malloc((size_t)w * (size_t)h * 4);
    if (!px) return img;
    rlDrawRenderBatchActive();
    if (!rlc_platform_read_screen(w, h, px)) { free(px); return img; }
    return (Image){ px, w, h, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
}

// --- Drawing (raylib rtextures.c, zlib licence) ---

void DrawTexture(Texture2D texture, int posX, int posY, Color tint) {
    DrawTextureEx(texture, (Vector2){ (float)posX, (float)posY }, 0.0f, 1.0f, tint);
}

void DrawTextureV(Texture2D texture, Vector2 position, Color tint) { DrawTextureEx(texture, position, 0, 1.0f, tint); }

void DrawTextureEx(Texture2D texture, Vector2 position, float rotation, float scale, Color tint) {
    Rectangle source = { 0.0f, 0.0f, (float)texture.width, (float)texture.height };
    Rectangle dest = { position.x, position.y, (float)texture.width * scale, (float)texture.height * scale };
    DrawTexturePro(texture, source, dest, (Vector2){ 0.0f, 0.0f }, rotation, tint);
}

void DrawTextureRec(Texture2D texture, Rectangle source, Vector2 position, Color tint) {
    Rectangle dest = { position.x, position.y, fabsf(source.width), fabsf(source.height) };
    DrawTexturePro(texture, source, dest, (Vector2){ 0.0f, 0.0f }, 0.0f, tint);
}

void DrawTexturePro(Texture2D texture, Rectangle source, Rectangle dest, Vector2 origin, float rotation, Color tint) {
    if (texture.id == 0) return;
    float width = (float)texture.width, height = (float)texture.height;
    bool flipX = false;
    if (source.width < 0) { flipX = true; source.width *= -1; }
    if (source.height < 0) source.y -= source.height;
    if (dest.width < 0) dest.width *= -1;
    if (dest.height < 0) dest.height *= -1;

    Vector2 topLeft, topRight, bottomLeft, bottomRight;
    if (rotation == 0.0f) {
        float x = dest.x - origin.x, y = dest.y - origin.y;
        topLeft = (Vector2){ x, y };
        topRight = (Vector2){ x + dest.width, y };
        bottomLeft = (Vector2){ x, y + dest.height };
        bottomRight = (Vector2){ x + dest.width, y + dest.height };
    } else {
        float sinRotation = sinf(rotation * DEG2RAD), cosRotation = cosf(rotation * DEG2RAD);
        float x = dest.x, y = dest.y, dx = -origin.x, dy = -origin.y;
        topLeft.x = x + dx * cosRotation - dy * sinRotation;
        topLeft.y = y + dx * sinRotation + dy * cosRotation;
        topRight.x = x + (dx + dest.width) * cosRotation - dy * sinRotation;
        topRight.y = y + (dx + dest.width) * sinRotation + dy * cosRotation;
        bottomLeft.x = x + dx * cosRotation - (dy + dest.height) * sinRotation;
        bottomLeft.y = y + dx * sinRotation + (dy + dest.height) * cosRotation;
        bottomRight.x = x + (dx + dest.width) * cosRotation - (dy + dest.height) * sinRotation;
        bottomRight.y = y + (dx + dest.width) * sinRotation + (dy + dest.height) * cosRotation;
    }

    rlSetTexture(texture.id);
    rlBegin(RL_QUADS);
    rlColor4ub(tint.r, tint.g, tint.b, tint.a);
    rlNormal3f(0.0f, 0.0f, 1.0f);
    // Top-left, bottom-left, bottom-right, top-right
    if (flipX) rlTexCoord2f((source.x + source.width) / width, source.y / height);
    else rlTexCoord2f(source.x / width, source.y / height);
    rlVertex2f(topLeft.x, topLeft.y);
    if (flipX) rlTexCoord2f((source.x + source.width) / width, (source.y + source.height) / height);
    else rlTexCoord2f(source.x / width, (source.y + source.height) / height);
    rlVertex2f(bottomLeft.x, bottomLeft.y);
    if (flipX) rlTexCoord2f(source.x / width, (source.y + source.height) / height);
    else rlTexCoord2f((source.x + source.width) / width, (source.y + source.height) / height);
    rlVertex2f(bottomRight.x, bottomRight.y);
    if (flipX) rlTexCoord2f(source.x / width, source.y / height);
    else rlTexCoord2f((source.x + source.width) / width, source.y / height);
    rlVertex2f(topRight.x, topRight.y);
    rlEnd();
    rlSetTexture(0);
}

// Draw a texture (or part of it) that stretches or shrinks nicely using n-patch info
void DrawTextureNPatch(Texture2D texture, NPatchInfo nPatchInfo, Rectangle dstrec, Vector2 origin, float rotation, Color tint)
{
    if (texture.id > 0)
    {
        float width = (float)texture.width;
        float height = (float)texture.height;

        float patchWidth = ((int)dstrec.width <= 0)? 0.0f : dstrec.width;
        float patchHeight = ((int)dstrec.height <= 0)? 0.0f : dstrec.height;

        if (nPatchInfo.source.width < 0) nPatchInfo.source.x -= nPatchInfo.source.width;
        if (nPatchInfo.source.height < 0) nPatchInfo.source.y -= nPatchInfo.source.height;
        if (nPatchInfo.layout == NPATCH_THREE_PATCH_HORIZONTAL) patchHeight = nPatchInfo.source.height;
        if (nPatchInfo.layout == NPATCH_THREE_PATCH_VERTICAL) patchWidth = nPatchInfo.source.width;

        bool drawCenter = true;
        bool drawMiddle = true;
        float leftBorder = (float)nPatchInfo.left;
        float topBorder = (float)nPatchInfo.top;
        float rightBorder = (float)nPatchInfo.right;
        float bottomBorder = (float)nPatchInfo.bottom;

        // Adjust the lateral (left and right) border widths in case patchWidth < texture.width
        if (patchWidth <= (leftBorder + rightBorder) && nPatchInfo.layout != NPATCH_THREE_PATCH_VERTICAL)
        {
            drawCenter = false;
            leftBorder = (leftBorder/(leftBorder + rightBorder))*patchWidth;
            rightBorder = patchWidth - leftBorder;
        }

        // Adjust the lateral (top and bottom) border heights in case patchHeight < texture.height
        if (patchHeight <= (topBorder + bottomBorder) && nPatchInfo.layout != NPATCH_THREE_PATCH_HORIZONTAL)
        {
            drawMiddle = false;
            topBorder = (topBorder/(topBorder + bottomBorder))*patchHeight;
            bottomBorder = patchHeight - topBorder;
        }

        Vector2 vertA = { 0 };
        Vector2 vertB = { 0 };
        Vector2 vertC = { 0 };
        Vector2 vertD = { 0 };
        vertA.x = 0.0f;                             // Outer left
        vertA.y = 0.0f;                             // Outer top
        vertB.x = leftBorder;                       // Inner left
        vertB.y = topBorder;                        // Inner top
        vertC.x = patchWidth  - rightBorder;        // Inner right
        vertC.y = patchHeight - bottomBorder;       // Inner bottom
        vertD.x = patchWidth;                       // Outer right
        vertD.y = patchHeight;                      // Outer bottom

        Vector2 coordA = { 0 };
        Vector2 coordB = { 0 };
        Vector2 coordC = { 0 };
        Vector2 coordD = { 0 };
        coordA.x = nPatchInfo.source.x/width;
        coordA.y = nPatchInfo.source.y/height;
        coordB.x = (nPatchInfo.source.x + leftBorder)/width;
        coordB.y = (nPatchInfo.source.y + topBorder)/height;
        coordC.x = (nPatchInfo.source.x + nPatchInfo.source.width  - rightBorder)/width;
        coordC.y = (nPatchInfo.source.y + nPatchInfo.source.height - bottomBorder)/height;
        coordD.x = (nPatchInfo.source.x + nPatchInfo.source.width)/width;
        coordD.y = (nPatchInfo.source.y + nPatchInfo.source.height)/height;

        rlSetTexture(texture.id);

        rlPushMatrix();
            rlTranslatef(dstrec.x, dstrec.y, 0.0f);
            rlRotatef(rotation, 0.0f, 0.0f, 1.0f);
            rlTranslatef(-origin.x, -origin.y, 0.0f);

            rlBegin(RL_QUADS);
                rlColor4ub(tint.r, tint.g, tint.b, tint.a);
                rlNormal3f(0.0f, 0.0f, 1.0f);               // Normal vector pointing towards viewer

                if (nPatchInfo.layout == NPATCH_NINE_PATCH)
                {
                    // ------------------------------------------------------------
                    // TOP-LEFT QUAD
                    rlTexCoord2f(coordA.x, coordB.y); rlVertex2f(vertA.x, vertB.y);  // Bottom-left corner for texture and quad
                    rlTexCoord2f(coordB.x, coordB.y); rlVertex2f(vertB.x, vertB.y);  // Bottom-right corner for texture and quad
                    rlTexCoord2f(coordB.x, coordA.y); rlVertex2f(vertB.x, vertA.y);  // Top-right corner for texture and quad
                    rlTexCoord2f(coordA.x, coordA.y); rlVertex2f(vertA.x, vertA.y);  // Top-left corner for texture and quad
                    if (drawCenter)
                    {
                        // TOP-CENTER QUAD
                        rlTexCoord2f(coordB.x, coordB.y); rlVertex2f(vertB.x, vertB.y);  // Bottom-left corner for texture and quad
                        rlTexCoord2f(coordC.x, coordB.y); rlVertex2f(vertC.x, vertB.y);  // Bottom-right corner for texture and quad
                        rlTexCoord2f(coordC.x, coordA.y); rlVertex2f(vertC.x, vertA.y);  // Top-right corner for texture and quad
                        rlTexCoord2f(coordB.x, coordA.y); rlVertex2f(vertB.x, vertA.y);  // Top-left corner for texture and quad
                    }
                    // TOP-RIGHT QUAD
                    rlTexCoord2f(coordC.x, coordB.y); rlVertex2f(vertC.x, vertB.y);  // Bottom-left corner for texture and quad
                    rlTexCoord2f(coordD.x, coordB.y); rlVertex2f(vertD.x, vertB.y);  // Bottom-right corner for texture and quad
                    rlTexCoord2f(coordD.x, coordA.y); rlVertex2f(vertD.x, vertA.y);  // Top-right corner for texture and quad
                    rlTexCoord2f(coordC.x, coordA.y); rlVertex2f(vertC.x, vertA.y);  // Top-left corner for texture and quad
                    if (drawMiddle)
                    {
                        // ------------------------------------------------------------
                        // MIDDLE-LEFT QUAD
                        rlTexCoord2f(coordA.x, coordC.y); rlVertex2f(vertA.x, vertC.y);  // Bottom-left corner for texture and quad
                        rlTexCoord2f(coordB.x, coordC.y); rlVertex2f(vertB.x, vertC.y);  // Bottom-right corner for texture and quad
                        rlTexCoord2f(coordB.x, coordB.y); rlVertex2f(vertB.x, vertB.y);  // Top-right corner for texture and quad
                        rlTexCoord2f(coordA.x, coordB.y); rlVertex2f(vertA.x, vertB.y);  // Top-left corner for texture and quad
                        if (drawCenter)
                        {
                            // MIDDLE-CENTER QUAD
                            rlTexCoord2f(coordB.x, coordC.y); rlVertex2f(vertB.x, vertC.y);  // Bottom-left corner for texture and quad
                            rlTexCoord2f(coordC.x, coordC.y); rlVertex2f(vertC.x, vertC.y);  // Bottom-right corner for texture and quad
                            rlTexCoord2f(coordC.x, coordB.y); rlVertex2f(vertC.x, vertB.y);  // Top-right corner for texture and quad
                            rlTexCoord2f(coordB.x, coordB.y); rlVertex2f(vertB.x, vertB.y);  // Top-left corner for texture and quad
                        }

                        // MIDDLE-RIGHT QUAD
                        rlTexCoord2f(coordC.x, coordC.y); rlVertex2f(vertC.x, vertC.y);  // Bottom-left corner for texture and quad
                        rlTexCoord2f(coordD.x, coordC.y); rlVertex2f(vertD.x, vertC.y);  // Bottom-right corner for texture and quad
                        rlTexCoord2f(coordD.x, coordB.y); rlVertex2f(vertD.x, vertB.y);  // Top-right corner for texture and quad
                        rlTexCoord2f(coordC.x, coordB.y); rlVertex2f(vertC.x, vertB.y);  // Top-left corner for texture and quad
                    }

                    // ------------------------------------------------------------
                    // BOTTOM-LEFT QUAD
                    rlTexCoord2f(coordA.x, coordD.y); rlVertex2f(vertA.x, vertD.y);  // Bottom-left corner for texture and quad
                    rlTexCoord2f(coordB.x, coordD.y); rlVertex2f(vertB.x, vertD.y);  // Bottom-right corner for texture and quad
                    rlTexCoord2f(coordB.x, coordC.y); rlVertex2f(vertB.x, vertC.y);  // Top-right corner for texture and quad
                    rlTexCoord2f(coordA.x, coordC.y); rlVertex2f(vertA.x, vertC.y);  // Top-left corner for texture and quad
                    if (drawCenter)
                    {
                        // BOTTOM-CENTER QUAD
                        rlTexCoord2f(coordB.x, coordD.y); rlVertex2f(vertB.x, vertD.y);  // Bottom-left corner for texture and quad
                        rlTexCoord2f(coordC.x, coordD.y); rlVertex2f(vertC.x, vertD.y);  // Bottom-right corner for texture and quad
                        rlTexCoord2f(coordC.x, coordC.y); rlVertex2f(vertC.x, vertC.y);  // Top-right corner for texture and quad
                        rlTexCoord2f(coordB.x, coordC.y); rlVertex2f(vertB.x, vertC.y);  // Top-left corner for texture and quad
                    }

                    // BOTTOM-RIGHT QUAD
                    rlTexCoord2f(coordC.x, coordD.y); rlVertex2f(vertC.x, vertD.y);  // Bottom-left corner for texture and quad
                    rlTexCoord2f(coordD.x, coordD.y); rlVertex2f(vertD.x, vertD.y);  // Bottom-right corner for texture and quad
                    rlTexCoord2f(coordD.x, coordC.y); rlVertex2f(vertD.x, vertC.y);  // Top-right corner for texture and quad
                    rlTexCoord2f(coordC.x, coordC.y); rlVertex2f(vertC.x, vertC.y);  // Top-left corner for texture and quad
                }
                else if (nPatchInfo.layout == NPATCH_THREE_PATCH_VERTICAL)
                {
                    // TOP QUAD
                    // -----------------------------------------------------------
                    // Texture coords                 Vertices
                    rlTexCoord2f(coordA.x, coordB.y); rlVertex2f(vertA.x, vertB.y);  // Bottom-left corner for texture and quad
                    rlTexCoord2f(coordD.x, coordB.y); rlVertex2f(vertD.x, vertB.y);  // Bottom-right corner for texture and quad
                    rlTexCoord2f(coordD.x, coordA.y); rlVertex2f(vertD.x, vertA.y);  // Top-right corner for texture and quad
                    rlTexCoord2f(coordA.x, coordA.y); rlVertex2f(vertA.x, vertA.y);  // Top-left corner for texture and quad
                    if (drawCenter)
                    {
                        // MIDDLE QUAD
                        // -----------------------------------------------------------
                        // Texture coords                 Vertices
                        rlTexCoord2f(coordA.x, coordC.y); rlVertex2f(vertA.x, vertC.y);  // Bottom-left corner for texture and quad
                        rlTexCoord2f(coordD.x, coordC.y); rlVertex2f(vertD.x, vertC.y);  // Bottom-right corner for texture and quad
                        rlTexCoord2f(coordD.x, coordB.y); rlVertex2f(vertD.x, vertB.y);  // Top-right corner for texture and quad
                        rlTexCoord2f(coordA.x, coordB.y); rlVertex2f(vertA.x, vertB.y);  // Top-left corner for texture and quad
                    }
                    // BOTTOM QUAD
                    // -----------------------------------------------------------
                    // Texture coords                 Vertices
                    rlTexCoord2f(coordA.x, coordD.y); rlVertex2f(vertA.x, vertD.y);  // Bottom-left corner for texture and quad
                    rlTexCoord2f(coordD.x, coordD.y); rlVertex2f(vertD.x, vertD.y);  // Bottom-right corner for texture and quad
                    rlTexCoord2f(coordD.x, coordC.y); rlVertex2f(vertD.x, vertC.y);  // Top-right corner for texture and quad
                    rlTexCoord2f(coordA.x, coordC.y); rlVertex2f(vertA.x, vertC.y);  // Top-left corner for texture and quad
                }
                else if (nPatchInfo.layout == NPATCH_THREE_PATCH_HORIZONTAL)
                {
                    // LEFT QUAD
                    // -----------------------------------------------------------
                    // Texture coords                 Vertices
                    rlTexCoord2f(coordA.x, coordD.y); rlVertex2f(vertA.x, vertD.y);  // Bottom-left corner for texture and quad
                    rlTexCoord2f(coordB.x, coordD.y); rlVertex2f(vertB.x, vertD.y);  // Bottom-right corner for texture and quad
                    rlTexCoord2f(coordB.x, coordA.y); rlVertex2f(vertB.x, vertA.y);  // Top-right corner for texture and quad
                    rlTexCoord2f(coordA.x, coordA.y); rlVertex2f(vertA.x, vertA.y);  // Top-left corner for texture and quad
                    if (drawCenter)
                    {
                        // CENTER QUAD
                        // -----------------------------------------------------------
                        // Texture coords                 Vertices
                        rlTexCoord2f(coordB.x, coordD.y); rlVertex2f(vertB.x, vertD.y);  // Bottom-left corner for texture and quad
                        rlTexCoord2f(coordC.x, coordD.y); rlVertex2f(vertC.x, vertD.y);  // Bottom-right corner for texture and quad
                        rlTexCoord2f(coordC.x, coordA.y); rlVertex2f(vertC.x, vertA.y);  // Top-right corner for texture and quad
                        rlTexCoord2f(coordB.x, coordA.y); rlVertex2f(vertB.x, vertA.y);  // Top-left corner for texture and quad
                    }
                    // RIGHT QUAD
                    // -----------------------------------------------------------
                    // Texture coords                 Vertices
                    rlTexCoord2f(coordC.x, coordD.y); rlVertex2f(vertC.x, vertD.y);  // Bottom-left corner for texture and quad
                    rlTexCoord2f(coordD.x, coordD.y); rlVertex2f(vertD.x, vertD.y);  // Bottom-right corner for texture and quad
                    rlTexCoord2f(coordD.x, coordA.y); rlVertex2f(vertD.x, vertA.y);  // Top-right corner for texture and quad
                    rlTexCoord2f(coordC.x, coordA.y); rlVertex2f(vertC.x, vertA.y);  // Top-left corner for texture and quad
                }
            rlEnd();
        rlPopMatrix();

        rlSetTexture(0);
    }
}

// Load cubemap from image, multiple image cubemap layouts supported
TextureCubemap LoadTextureCubemap(Image image, int layout)
{
    TextureCubemap cubemap = { 0 };

    if (layout == CUBEMAP_LAYOUT_AUTO_DETECT) // Try to automatically guess layout type
    {
        // Check image width/height to determine the type of cubemap provided
        if (image.width > image.height)
        {
            if ((image.width/6) == image.height) { layout = CUBEMAP_LAYOUT_LINE_HORIZONTAL; cubemap.width = image.width/6; }
            else if ((image.width/4) == (image.height/3)) { layout = CUBEMAP_LAYOUT_CROSS_FOUR_BY_THREE; cubemap.width = image.width/4; }
        }
        else if (image.height > image.width)
        {
            if ((image.height/6) == image.width) { layout = CUBEMAP_LAYOUT_LINE_VERTICAL; cubemap.width = image.height/6; }
            else if ((image.width/3) == (image.height/4)) { layout = CUBEMAP_LAYOUT_CROSS_THREE_BY_FOUR; cubemap.width = image.width/3; }
        }
    }
    else
    {
        if (layout == CUBEMAP_LAYOUT_LINE_VERTICAL) cubemap.width = image.height/6;
        if (layout == CUBEMAP_LAYOUT_LINE_HORIZONTAL) cubemap.width = image.width/6;
        if (layout == CUBEMAP_LAYOUT_CROSS_THREE_BY_FOUR) cubemap.width = image.width/3;
        if (layout == CUBEMAP_LAYOUT_CROSS_FOUR_BY_THREE) cubemap.width = image.width/4;
    }

    cubemap.height = cubemap.width;

    // Layout provided or already auto-detected
    if (layout != CUBEMAP_LAYOUT_AUTO_DETECT)
    {
        int size = cubemap.width;

        Image faces = { 0 };                // Vertical column image
        Rectangle faceRecs[6] = { 0 };      // Face source rectangles

        for (int i = 0; i < 6; i++) faceRecs[i] = (Rectangle){ 0, 0, (float)size, (float)size };

        if (layout == CUBEMAP_LAYOUT_LINE_VERTICAL)
        {
            faces = ImageCopy(image);       // Image data already follows expected convention
        }
        /*else if (layout == CUBEMAP_LAYOUT_PANORAMA)
        {
            // TODO: Implement panorama by converting image to square faces...
            // REF: https://github.com/denivip/panorama/blob/master/panorama.cpp
        } */
        else
        {
            if (layout == CUBEMAP_LAYOUT_LINE_HORIZONTAL) for (int i = 0; i < 6; i++) faceRecs[i].x = (float)size*i;
            else if (layout == CUBEMAP_LAYOUT_CROSS_THREE_BY_FOUR)
            {
                faceRecs[0].x = (float)size; faceRecs[0].y = (float)size;
                faceRecs[1].x = (float)size; faceRecs[1].y = (float)size*3;
                faceRecs[2].x = (float)size; faceRecs[2].y = 0;
                faceRecs[3].x = (float)size; faceRecs[3].y = (float)size*2;
                faceRecs[4].x = 0; faceRecs[4].y = (float)size;
                faceRecs[5].x = (float)size*2; faceRecs[5].y = (float)size;
            }
            else if (layout == CUBEMAP_LAYOUT_CROSS_FOUR_BY_THREE)
            {
                faceRecs[0].x = (float)size*2; faceRecs[0].y = (float)size;
                faceRecs[1].x = 0; faceRecs[1].y = (float)size;
                faceRecs[2].x = (float)size; faceRecs[2].y = 0;
                faceRecs[3].x = (float)size; faceRecs[3].y = (float)size*2;
                faceRecs[4].x = (float)size; faceRecs[4].y = (float)size;
                faceRecs[5].x = (float)size*3; faceRecs[5].y = (float)size;
            }

            // Convert image data to 6 faces in a vertical column, that's the optimum layout for loading
            // NOTE: Image formatting does not work with compressed textures
            faces = GenImageColor(size, size*6, MAGENTA);
            ImageFormat(&faces, image.format);

            Image mipmapped = ImageCopy(image);
            if (image.mipmaps > 1)
            {
                ImageMipmaps(&mipmapped);
                ImageMipmaps(&faces);
            }

            for (int i = 0; i < 6; i++) ImageDrawImagePro(&faces, mipmapped, faceRecs[i], (Rectangle){ 0, (float)size*i, (float)size, (float)size }, (Vector2){ 0 }, 0.0f, WHITE);

            UnloadImage(mipmapped);
        }

        // NOTE: Cubemap data is expected to be provided as 6 images in a single data array,
        // one after the other (that's a vertical image), following convention: +X, -X, +Y, -Y, +Z, -Z
        cubemap.id = rlLoadTextureCubemap(faces.data, size, faces.format, faces.mipmaps);

        if (cubemap.id != 0)
        {
            cubemap.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;   // as rlLoadTextureCubemap keeps it
            cubemap.mipmaps = 1;
        }
        else TRACELOG(LOG_WARNING, "IMAGE: Failed to load cubemap image");

        UnloadImage(faces);
    }
    else TRACELOG(LOG_WARNING, "IMAGE: Failed to detect cubemap image layout");

    return cubemap;
}

