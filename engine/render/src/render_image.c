// Images: textures, cubemaps and render targets (render.h), ids naming slots in a table.
// A new 2D image keeps its pixels on the CPU until first drawn, so mipmaps and readback right
// after loading need no GPU round trip. Every 2D image is RGBA8 on the GPU,
// except pictures (Render_MakePicture), which can be compressed.
#include "render_internal.h"
#include "raymath.h"
#include <stdlib.h>
#include <string.h>

static struct {
    RImage *slots;
    int count, cap;
    uint32_t white, white_cube, white_array;
    unsigned serial;
} T;

RImage *r_image(uint32_t id) {
    if (id == 0 || (int)id > T.count || !T.slots[id - 1].used) return NULL;
    return &T.slots[id - 1];
}

static uint32_t new_slot(void) {
    for (int i = 0; i < T.count; i++) if (!T.slots[i].used) { memset(&T.slots[i], 0, sizeof T.slots[i]); T.slots[i].used = true; T.slots[i].serial = ++T.serial; return (uint32_t)i + 1; }
    if (T.count == T.cap) {
        int cap = T.cap ? T.cap * 2 : 64;
        RImage *s = realloc(T.slots, (size_t)cap * sizeof *s);
        if (!s) return 0;
        T.slots = s;
        T.cap = cap;
    }
    memset(&T.slots[T.count], 0, sizeof T.slots[T.count]);
    T.slots[T.count].used = true;
    T.slots[T.count].serial = ++T.serial;
    return (uint32_t)++T.count;
}

static int mip_count(int w, int h) {
    int n = 1;
    while (w > 1 || h > 1) { w = w > 1 ? w / 2 : 1; h = h > 1 ? h / 2 : 1; n++; }
    return n;
}

static sg_filter to_filter(int f) { return f == RENDER_FILTER_LINEAR ? SG_FILTER_LINEAR : SG_FILTER_NEAREST; }
static sg_wrap to_wrap(int w) { return w == RENDER_WRAP_CLAMP ? SG_WRAP_CLAMP_TO_EDGE : w == RENDER_WRAP_MIRROR ? SG_WRAP_MIRRORED_REPEAT : SG_WRAP_REPEAT; }

static void make_sampler(RImage *t) {
    if (t->sampler.id) sg_destroy_sampler(t->sampler);
    const RenderSampling *s = &t->sampling;
    t->sampler = sg_make_sampler(&(sg_sampler_desc){
        .min_filter = to_filter(s->min), .mag_filter = to_filter(s->mag), .mipmap_filter = to_filter(s->mip),
        .wrap_u = to_wrap(s->wrap_u), .wrap_v = to_wrap(s->wrap_v),
        .max_anisotropy = s->anisotropy > 1 ? s->anisotropy : 1,
    });
}

static void release_gpu(RImage *t) {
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

bool r_image_ready(uint32_t id) {
    RImage *t = r_image(id);
    if (!t) return false;
    if (t->pending && t->data) {
        release_gpu(t);
        t->image = sg_make_image(&(sg_image_desc){ .width = t->width, .height = t->height, .num_mipmaps = 1,
            .pixel_format = SG_PIXELFORMAT_RGBA32F, .data = { t->pending, (size_t)t->width * (size_t)t->height * 16 } });
        t->view = sg_make_view(&(sg_view_desc){ .texture.image = t->image });
        t->mipmaps = 1;
        free(t->pending);
        t->pending = NULL;
    }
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
        } else {
            if (!data) data = t->pending;
            levels = 1;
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

// The image's pixels as RGBA8 (the caller frees them), from the CPU copy or the GPU
static unsigned char *read_pixels(const RImage *t) {
    if (t->cube || t->array || t->data || ((t->target || t->picture) && t->format != SG_PIXELFORMAT_RGBA8)) return NULL;   // only 2D RGBA8 reads back
    size_t size = (size_t)t->width * (size_t)t->height * 4;
    unsigned char *px = malloc(size);
    if (!px) return NULL;
    if (t->pending) memcpy(px, t->pending, size);
    else if (!r_gpu_read_texture(t->image, t->width, t->height, px)) { free(px); return NULL; }
    return px;
}

void r_images_init(void) {
    static const unsigned char white[4] = { 255, 255, 255, 255 };
    T.white = Render_MakeImage(1, 1, white).id;
}

void r_images_shutdown(void) {
    for (int i = 0; i < T.count; i++) free(T.slots[i].pending);
    free(T.slots);
    memset(&T, 0, sizeof T);                    // sg_shutdown frees the GPU objects
}

uint32_t r_white(void) { return T.white; }
RenderImage Render_WhiteImage(void) { return (RenderImage){ T.white }; }

uint32_t r_white_cube(void) {
    if (r_image(T.white_cube) && r_image(T.white_cube)->cube) return T.white_cube;
    unsigned char white[6 * 4];
    memset(white, 255, sizeof white);
    return T.white_cube = Render_MakeCube(1, white).id;
}

uint32_t r_white_array(void) {
    if (r_image(T.white_array) && r_image(T.white_array)->array) return T.white_array;
    const unsigned char white[4] = { 255, 255, 255, 255 };
    return T.white_array = Render_MakeArray(1, 1, 1, 1, RENDER_FORMAT_RGBA8, white, 4).id;
}

// --- Making and freeing ---

RenderImage Render_MakeImage(int width, int height, const void *rgba) {
    if (width <= 0 || height <= 0) return (RenderImage){ 0 };
    size_t size = (size_t)width * (size_t)height * 4;
    unsigned char *px = malloc(size);
    if (!px) return (RenderImage){ 0 };
    if (rgba) memcpy(px, rgba, size);
    else memset(px, 0, size);
    uint32_t id = new_slot();
    if (!id) { free(px); return (RenderImage){ 0 }; }
    RImage *t = r_image(id);
    t->width = width;
    t->height = height;
    t->mipmaps = 1;
    t->pending = px;
    t->sampling = (RenderSampling){ .wrap_u = RENDER_WRAP_REPEAT, .wrap_v = RENDER_WRAP_REPEAT, .anisotropy = 1 };
    return (RenderImage){ id };
}

static sg_pixel_format picture_format(RenderFormat f) {
    switch (f) {
    case RENDER_FORMAT_RGBA8: return SG_PIXELFORMAT_RGBA8;
    case RENDER_FORMAT_BC1: return SG_PIXELFORMAT_BC1_RGBA;
    case RENDER_FORMAT_BC3: return SG_PIXELFORMAT_BC3_RGBA;
    case RENDER_FORMAT_BC4: return SG_PIXELFORMAT_BC4_R;
    case RENDER_FORMAT_BC5: return SG_PIXELFORMAT_BC5_RG;
    case RENDER_FORMAT_BC7: return SG_PIXELFORMAT_BC7_RGBA;
    default: return _SG_PIXELFORMAT_DEFAULT;
    }
}

bool Render_PictureFormatOk(RenderFormat f) {
    sg_pixel_format fmt = picture_format(f);
    return fmt != _SG_PIXELFORMAT_DEFAULT && sg_isvalid() && sg_query_pixelformat(fmt).filter;
}

bool Render_ReplacePicture(RenderImage image, int width, int height, int levels, RenderFormat format, const void *data, size_t size) {
    RImage *t = r_image(image.id);
    if (!t || !t->picture || !data || width <= 0 || height <= 0 || levels < 1 || levels > mip_count(width, height)) return false;
    if (width > sg_query_limits().max_image_size_2d || height > sg_query_limits().max_image_size_2d) {
        R_LOG(RENDER_LOG_WARNING, "RENDER: %d x %d is larger than this graphics card takes", width, height);
        return false;
    }
    sg_pixel_format fmt = picture_format(format);
    if (!Render_PictureFormatOk(format) || (fmt != SG_PIXELFORMAT_RGBA8 && (width % 4 || height % 4))) return false;
    size_t want = 0;
    for (int i = 0, w = width, h = height; i < levels; i++, w = w > 1 ? w / 2 : 1, h = h > 1 ? h / 2 : 1) want += (size_t)sg_query_surface_pitch(fmt, w, h, 1);
    if (size < want) return false;
    r_batch_flush();                            // what is batched keeps the old picture
    release_gpu(t);
    t->image = sg_make_image(&(sg_image_desc){ .width = width, .height = height, .num_mipmaps = levels, .pixel_format = fmt, .data = { data, want } });
    t->view = sg_make_view(&(sg_view_desc){ .texture.image = t->image });
    t->width = width;
    t->height = height;
    t->mipmaps = levels;
    t->format = fmt;
    return true;
}

RenderImage Render_MakePicture(int width, int height, int levels, RenderFormat format, const void *data, size_t size) {
    uint32_t id = new_slot();
    if (!id) return (RenderImage){ 0 };
    RImage *t = r_image(id);
    t->picture = true;
    t->sampling = (RenderSampling){ RENDER_FILTER_LINEAR, RENDER_FILTER_LINEAR, RENDER_FILTER_LINEAR, RENDER_WRAP_REPEAT, RENDER_WRAP_REPEAT, 1 };
    if (!Render_ReplacePicture((RenderImage){ id }, width, height, levels, format, data, size)) { memset(t, 0, sizeof *t); return (RenderImage){ 0 }; }
    return (RenderImage){ id };
}

RenderImage Render_MakeDataImage(int width, int height, const float *rgba) {
    if (width <= 0 || height <= 0) return (RenderImage){ 0 };
    size_t size = (size_t)width * (size_t)height * 16;
    unsigned char *px = malloc(size);
    if (!px) return (RenderImage){ 0 };
    if (rgba) memcpy(px, rgba, size); else memset(px, 0, size);
    uint32_t id = new_slot();
    if (!id) { free(px); return (RenderImage){ 0 }; }
    RImage *t = r_image(id);
    t->width = width;
    t->height = height;
    t->mipmaps = 1;
    t->data = true;
    t->pending = px;
    t->sampling = (RenderSampling){ .wrap_u = RENDER_WRAP_CLAMP, .wrap_v = RENDER_WRAP_CLAMP, .anisotropy = 1 };
    return (RenderImage){ id };
}

void Render_UpdateDataImage(RenderImage image, const float *rgba) {
    RImage *t = r_image(image.id);
    if (!t || !t->data || !rgba) return;
    r_batch_flush();                            // draws already recorded keep the old numbers
    size_t size = (size_t)t->width * (size_t)t->height * 16;
    unsigned char *px = t->pending ? t->pending : malloc(size);
    if (!px) return;
    memcpy(px, rgba, size);
    if (px != t->pending) { release_gpu(t); t->pending = px; }
}

RenderImage Render_MakeCube(int size, const void *rgba) {
    if (size <= 0) return (RenderImage){ 0 };
    size_t bytes = (size_t)size * (size_t)size * 4 * 6;
    unsigned char *blank = rgba ? NULL : calloc(1, bytes);
    if (!rgba && !blank) return (RenderImage){ 0 };
    uint32_t id = new_slot();
    RImage *t = id ? r_image(id) : NULL;
    if (t) {
        t->width = t->height = size;
        t->mipmaps = 1;
        t->cube = true;
        t->sampling = (RenderSampling){ RENDER_FILTER_LINEAR, RENDER_FILTER_LINEAR, RENDER_FILTER_NEAREST, RENDER_WRAP_CLAMP, RENDER_WRAP_CLAMP, 1 };
        t->image = sg_make_image(&(sg_image_desc){ .type = SG_IMAGETYPE_CUBE, .width = size, .height = size, .num_slices = 6,
                                                   .pixel_format = SG_PIXELFORMAT_RGBA8, .data = { rgba ? rgba : blank, bytes } });
        t->view = sg_make_view(&(sg_view_desc){ .texture.image = t->image });
        make_sampler(t);
    }
    free(blank);
    return (RenderImage){ id };
}

RenderImage Render_MakeArray(int width, int height, int count, int levels, RenderFormat format, const void *data, size_t size) {
    sg_limits most = sg_query_limits();
    if (!data || width <= 0 || height <= 0 || count < 1 || levels < 1 || levels > mip_count(width, height) || width > most.max_image_size_array || height > most.max_image_size_array ||
        count > most.max_image_array_layers) return (RenderImage){ 0 };
    sg_pixel_format fmt = picture_format(format);
    if (!Render_PictureFormatOk(format) || (fmt != SG_PIXELFORMAT_RGBA8 && (width % 4 || height % 4))) return (RenderImage){ 0 };
    size_t want = 0;
    for (int i = 0, w = width, h = height; i < levels; i++, w = w > 1 ? w / 2 : 1, h = h > 1 ? h / 2 : 1) want += (size_t)sg_query_surface_pitch(fmt, w, h, 1) * (size_t)count;
    uint32_t id = size < want ? 0 : new_slot();
    RImage *t = id ? r_image(id) : NULL;
    if (!t) return (RenderImage){ 0 };
    t->width = width;
    t->height = height;
    t->mipmaps = levels;
    t->array = true;
    t->format = fmt;
    t->sampling = (RenderSampling){ RENDER_FILTER_LINEAR, RENDER_FILTER_LINEAR, RENDER_FILTER_LINEAR, RENDER_WRAP_REPEAT, RENDER_WRAP_REPEAT, 1 };
    t->image = sg_make_image(&(sg_image_desc){ .type = SG_IMAGETYPE_ARRAY, .width = width, .height = height, .num_slices = count, .num_mipmaps = levels, .pixel_format = fmt, .data = { data, want } });
    t->view = sg_make_view(&(sg_view_desc){ .texture.image = t->image });
    make_sampler(t);
    return (RenderImage){ id };
}

static sg_pixel_format target_format(RenderFormat f) {
    switch (f) {
    case RENDER_FORMAT_RGBA8: return SG_PIXELFORMAT_RGBA8;
    case RENDER_FORMAT_R8: return SG_PIXELFORMAT_R8;
    case RENDER_FORMAT_R16F: return SG_PIXELFORMAT_R16F;
    case RENDER_FORMAT_R32F: return SG_PIXELFORMAT_R32F;
    case RENDER_FORMAT_RGBA16F: return SG_PIXELFORMAT_RGBA16F;
    case RENDER_FORMAT_RGBA32F: return SG_PIXELFORMAT_RGBA32F;
    default: return _SG_PIXELFORMAT_DEFAULT;
    }
}

bool Render_TargetFormatOk(RenderFormat f) {
    sg_pixel_format fmt = target_format(f);
    return fmt != _SG_PIXELFORMAT_DEFAULT && sg_query_pixelformat(fmt).render;
}

RenderImage Render_MakeTarget(int width, int height, RenderFormat format) {
    if (width <= 0 || height <= 0) return (RenderImage){ 0 };
    if (!Render_TargetFormatOk(format)) { R_LOG(RENDER_LOG_WARNING, "RENDER: Render target format not supported"); return (RenderImage){ 0 }; }
    sg_pixel_format fmt = target_format(format);
    uint32_t id = new_slot();
    if (!id) return (RenderImage){ 0 };
    RImage *t = r_image(id);
    t->width = width;
    t->height = height;
    t->mipmaps = 1;
    t->target = true;
    t->format = fmt;
    t->sampling = (RenderSampling){ .wrap_u = RENDER_WRAP_CLAMP, .wrap_v = RENDER_WRAP_CLAMP, .anisotropy = 1 };
    t->image = sg_make_image(&(sg_image_desc){ .usage.color_attachment = true, .width = width, .height = height,
                                               .pixel_format = fmt, .sample_count = 1 });
    t->depth = sg_make_image(&(sg_image_desc){ .usage.depth_stencil_attachment = true, .width = width, .height = height,
                                               .pixel_format = SG_PIXELFORMAT_DEPTH, .sample_count = 1 });
    t->view = sg_make_view(&(sg_view_desc){ .texture.image = t->image });
    t->color_att = sg_make_view(&(sg_view_desc){ .color_attachment.image = t->image });
    t->depth_att = sg_make_view(&(sg_view_desc){ .depth_stencil_attachment.image = t->depth });
    make_sampler(t);
    return (RenderImage){ id };
}

RenderImage Render_TargetDepth(RenderImage target) {
    RImage *t = r_image(target.id);
    if (!t || !t->target || !t->depth.id) return (RenderImage){ 0 };
    if (t->depth_image) return (RenderImage){ t->depth_image };
    uint32_t id = new_slot();                   // (may move the table)
    if (!id) return (RenderImage){ 0 };
    t = r_image(target.id);
    RImage *d = r_image(id);
    d->width = t->width;
    d->height = t->height;
    d->mipmaps = 1;
    d->data = true;
    d->sampling = (RenderSampling){ .wrap_u = RENDER_WRAP_CLAMP, .wrap_v = RENDER_WRAP_CLAMP, .anisotropy = 1 };
    d->view = sg_make_view(&(sg_view_desc){ .texture.image = t->depth });   // only the view is its own
    t->depth_image = id;
    return (RenderImage){ id };
}

void Render_FreeImage(RenderImage image) {
    RImage *t = r_image(image.id);
    if (!t || image.id == T.white) return;
    if (t->depth_image) Render_FreeImage((RenderImage){ t->depth_image });
    if (Render_Target().id == image.id) Render_SetTarget((RenderImage){ 0 });
    r_batch_flush();                            // it may be waiting to be drawn
    release_gpu(t);
    if (t->sampler.id) sg_destroy_sampler(t->sampler);
    free(t->pending);
    memset(t, 0, sizeof *t);
}

unsigned Render_ImageSerial(RenderImage image) { RImage *t = r_image(image.id); return t ? t->serial : 0; }
bool Render_ImageValid(RenderImage image) { return r_image(image.id) != NULL; }

RenderImageInfo Render_ImageInfo(RenderImage image) {
    RImage *t = r_image(image.id);
    if (!t) return (RenderImageInfo){ 0 };
    return (RenderImageInfo){ t->width, t->height, t->mipmaps, t->cube, t->target };
}

// --- Sampling, mipmaps, pixels ---

RenderSampling Render_GetSampling(RenderImage image) {
    RImage *t = r_image(image.id);
    return t ? t->sampling : (RenderSampling){ 0 };
}

void Render_SetSampling(RenderImage image, RenderSampling s) {
    RImage *t = r_image(image.id);
    if (!t) return;
    r_batch_flush();                            // what is batched keeps the old sampling
    t->sampling = s;
    make_sampler(t);
}

bool Render_GenMipmaps(RenderImage image) {
    RImage *t = r_image(image.id);
    if (!t || t->target || t->cube || t->array || t->picture) return false;
    if (!t->pending) {
        r_batch_flush();
        t->pending = read_pixels(t);
        if (!t->pending) { R_LOG(RENDER_LOG_WARNING, "RENDER: [ID %u] Cannot read it back for mipmaps", image.id); return false; }
    }
    t->want_mipmaps = true;
    t->mipmaps = mip_count(t->width, t->height);
    return true;
}

// The new pixels wait on the CPU like a new image's (mipmaps are made again); a rectangle
// reads the rest back first when they are on the GPU
bool Render_UpdateImage(RenderImage image, int x0, int y0, int w, int h, const void *rgba) {
    RImage *t = r_image(image.id);
    if (!t || !rgba) return false;
    if (t->target || t->cube || t->array || t->picture) { R_LOG(RENDER_LOG_WARNING, "RENDER: [ID %u] A render target's, picture's or cubemap's pixels cannot be updated", image.id); return false; }
    if (x0 < 0 || y0 < 0 || w <= 0 || h <= 0 || x0 + w > t->width || y0 + h > t->height) {
        R_LOG(RENDER_LOG_WARNING, "RENDER: [ID %u] Update rectangle is out of bounds", image.id);
        return false;
    }
    r_batch_flush();                            // draws already recorded keep the old pixels
    bool whole = x0 == 0 && y0 == 0 && w == t->width && h == t->height;
    unsigned char *px = t->pending ? t->pending : whole ? malloc((size_t)w * (size_t)h * 4) : read_pixels(t);
    if (!px) { R_LOG(RENDER_LOG_WARNING, "RENDER: [ID %u] Cannot read its pixels", image.id); return false; }
    for (int y = 0; y < h; y++)
        memcpy(px + ((size_t)(y0 + y) * (size_t)t->width + (size_t)x0) * 4, (const unsigned char *)rgba + (size_t)y * (size_t)w * 4, (size_t)w * 4);
    if (px != t->pending) {
        release_gpu(t);
        t->pending = px;
        t->want_mipmaps = t->want_mipmaps || t->mipmaps > 1;
    }
    return true;
}

unsigned char *Render_ReadImage(RenderImage image) {
    RImage *t = r_image(image.id);
    if (!t) return NULL;
    r_batch_flush();
    return read_pixels(t);
}

unsigned char *Render_ReadScreen(int w, int h) {
    if (w <= 0 || h <= 0) return NULL;
    unsigned char *px = malloc((size_t)w * (size_t)h * 4);
    if (!px) return NULL;
    r_batch_flush();
    if (!r_gpu_read_screen(w, h, px)) { free(px); return NULL; }
    return px;
}

bool Render_NativeImage(RenderImage image, uint32_t *view, uint32_t *sampler) {
    if (!r_image_ready(image.id)) return false;
    RImage *t = r_image(image.id);
    if (view) *view = t->view.id;
    if (sampler) *sampler = t->sampler.id;
    return true;
}

void Render_DrawImage(RenderImage image, Rectangle d, Color c) {
    Matrix view = Render_View(), projection = Render_Projection();
    RenderState st = Render_GetState(), flat = st;
    int w, h;
    Render_TargetSize(&w, &h);
    flat.depth_test = false;
    flat.cull = RENDER_CULL_NONE;
    Render_SetState(flat);
    Render_SetView(MatrixIdentity());
    Render_SetProjection(MatrixOrtho(0, w, h, 0, 0.0, 1.0));
    float x0 = d.x, y0 = d.y, x1 = d.x + d.width, y1 = d.y + d.height;
    RenderVertex v[6] = {
        { x0, y0, 0, 0, 0, c.r, c.g, c.b, c.a }, { x0, y1, 0, 0, 1, c.r, c.g, c.b, c.a }, { x1, y1, 0, 1, 1, c.r, c.g, c.b, c.a },
        { x0, y0, 0, 0, 0, c.r, c.g, c.b, c.a }, { x1, y1, 0, 1, 1, c.r, c.g, c.b, c.a }, { x1, y0, 0, 1, 0, c.r, c.g, c.b, c.a },
    };
    Render_Vertices(RENDER_TRIANGLES, image, v, 6);
    Render_SetView(view);
    Render_SetProjection(projection);
    Render_SetState(st);
}
