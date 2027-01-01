// Pictures made ready for surfaces (texture_cook.h)
#include "assets/texture_cook.h"
#include "assets/blocks.h"
#include "engine/assets.h"
#include "engine/material.h"
#include "engine/savefile.h"
#include "engine/vfs.h"
#include "cJSON.h"
#include "eb_stb_image.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VERSION 1u
#define LARGEST 16384

// ---------- .dds files ----------
// "DDS ", a 124 byte header, for newer formats 20 bytes more, then the levels. Ours keep a mark and the stamp in the header's
// reserved numbers.

#define DDS_MAGIC 0x20534444u
#define DDS_HEAD  128
#define DDS_MORE  20
#define OUR_MARK  0x31544245u                 // "EBT1"
#define FOURCC(a, b, c, d) ((uint32_t)(a) | (uint32_t)(b) << 8 | (uint32_t)(c) << 16 | (uint32_t)(d) << 24)

static uint32_t u32(const unsigned char *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void put32(unsigned char *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (unsigned char)(v >> (8 * i)); }

typedef struct { int width, height, levels; RenderFormat format; size_t at; bool swap; uint64_t stamp; } DdsHead;   // swap: blue comes first

static bool dds_head(const unsigned char *f, size_t size, DdsHead *h) {
    if (size < DDS_HEAD || u32(f) != DDS_MAGIC || u32(f + 4) != 124) return false;
    *h = (DdsHead){ .height = (int)u32(f + 12), .width = (int)u32(f + 16), .levels = (int)u32(f + 28), .at = DDS_HEAD };
    if (h->width <= 0 || h->height <= 0 || h->width > LARGEST || h->height > LARGEST) return false;
    if (h->levels < 1) h->levels = 1;
    if (h->levels > Blocks_Levels(h->width, h->height)) return false;
    if (u32(f + 112) & 0x200) return false;                             // a cube map
    if (u32(f + 32) == OUR_MARK) h->stamp = (uint64_t)u32(f + 36) | (uint64_t)u32(f + 40) << 32;
    uint32_t flags = u32(f + 80), code = u32(f + 84);
    if (!(flags & 4)) {                                                 // no code: plain pixels
        if (u32(f + 88) != 32) return false;
        h->format = RENDER_FORMAT_RGBA8;
        h->swap = u32(f + 92) == 0x00ff0000u;
        return h->swap || u32(f + 92) == 0x000000ffu;
    }
    switch (code) {
    case FOURCC('D', 'X', 'T', '1'): h->format = RENDER_FORMAT_BC1; return true;
    case FOURCC('D', 'X', 'T', '5'): h->format = RENDER_FORMAT_BC3; return true;
    case FOURCC('A', 'T', 'I', '1'): case FOURCC('B', 'C', '4', 'U'): h->format = RENDER_FORMAT_BC4; return true;
    case FOURCC('A', 'T', 'I', '2'): case FOURCC('B', 'C', '5', 'U'): h->format = RENDER_FORMAT_BC5; return true;
    case FOURCC('D', 'X', '1', '0'): break;
    default: return false;
    }
    if (size < DDS_HEAD + DDS_MORE || u32(f + 128 + 4) != 3 || u32(f + 128 + 12) > 1) return false;     // 2D, one picture
    h->at += DDS_MORE;
    switch (u32(f + 128)) {                                             // DXGI_FORMAT
    case 28: case 29: h->format = RENDER_FORMAT_RGBA8; return true;
    case 87: case 91: h->format = RENDER_FORMAT_RGBA8; return h->swap = true;
    case 71: case 72: h->format = RENDER_FORMAT_BC1; return true;
    case 77: case 78: h->format = RENDER_FORMAT_BC3; return true;
    case 80: h->format = RENDER_FORMAT_BC4; return true;
    case 83: h->format = RENDER_FORMAT_BC5; return true;
    case 98: case 99: h->format = RENDER_FORMAT_BC7; return true;
    default: return false;
    }
}

static void dds_write_head(unsigned char head[DDS_HEAD + DDS_MORE], uint64_t stamp, const Picture *p) {
    memset(head, 0, DDS_HEAD + DDS_MORE);
    bool blocks = Blocks_Is(p->format);
    put32(head, DDS_MAGIC); put32(head + 4, 124);
    put32(head + 8, 0x21007u | (blocks ? 0x80000u : 8u));
    put32(head + 12, (uint32_t)p->height); put32(head + 16, (uint32_t)p->width);
    put32(head + 20, blocks ? (uint32_t)Blocks_LevelSize(p->format, p->width, p->height) : (uint32_t)p->width * 4);
    put32(head + 28, (uint32_t)p->levels);
    put32(head + 32, OUR_MARK); put32(head + 36, (uint32_t)stamp); put32(head + 40, (uint32_t)(stamp >> 32));
    put32(head + 76, 32); put32(head + 80, 4); put32(head + 84, FOURCC('D', 'X', '1', '0'));
    put32(head + 108, p->levels > 1 ? 0x401008u : 0x1000u);
    uint32_t dxgi = p->format == RENDER_FORMAT_BC1 ? 71 : p->format == RENDER_FORMAT_BC3 ? 77 : p->format == RENDER_FORMAT_BC4 ? 80 :
                    p->format == RENDER_FORMAT_BC5 ? 83 : p->format == RENDER_FORMAT_BC7 ? 98 : 28;
    put32(head + 128, dxgi); put32(head + 132, 3); put32(head + 140, 1);
}

// How many levels to leave out so that none is larger than max. The largest one left must still be made of whole blocks
static int levels_out(const DdsHead *h, int max, int *w, int *hh) {
    int out = 0;
    *w = h->width; *hh = h->height;
    while (max > 0 && (*w > max || *hh > max) && out + 1 < h->levels) {
        int nw = *w > 1 ? *w / 2 : 1, nh = *hh > 1 ? *hh / 2 : 1;
        if (Blocks_Is(h->format) && (nw % 4 || nh % 4)) break;
        *w = nw; *hh = nh;
        out++;
    }
    return out;
}

bool TextureCook_Write(const char *path, uint64_t stamp, const Picture *p) {
    char dir[1100], tmp[1140];
    snprintf(dir, sizeof dir, "%s", path);
    char *slash = strrchr(dir, '/');
    if (slash) { *slash = '\0'; if (!SaveFile_MakeFolder(dir)) return false; }
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) return false;
    unsigned char head[DDS_HEAD + DDS_MORE];
    dds_write_head(head, stamp, p);
    bool ok = fwrite(head, 1, sizeof head, f) == sizeof head && fwrite(p->data, 1, p->size, f) == p->size;
    ok = fclose(f) == 0 && ok;
    if (ok) remove(path);                               // Windows' rename does not replace
    if (!ok || rename(tmp, path) != 0) { remove(tmp); return false; }
    return true;
}

bool TextureCook_Read(const char *path, uint64_t stamp, int max_size, Picture *out) {
    return TextureCook_ReadWhole(path, stamp, max_size, out, NULL);
}

bool TextureCook_ReadWhole(const char *path, uint64_t stamp, int max_size, Picture *out, PictureInfo *whole) {
    memset(out, 0, sizeof *out);
    unsigned char *all = NULL, head[DDS_HEAD + DDS_MORE];
    size_t size = 0;
    FILE *f = NULL;
    if (VirtualFiles_IsPacked(path)) {
        if (!(all = VirtualFiles_ReadFile(path, &size)) || size < sizeof head) { VirtualFiles_Free(all); return false; }
        memcpy(head, all, sizeof head);
    } else {
        long long n = VirtualFiles_FileSize(path);
        if (n < (long long)sizeof head || !(f = fopen(path, "rb"))) return false;
        size = (size_t)n;
        if (fread(head, 1, sizeof head, f) != sizeof head) { fclose(f); return false; }
    }
    DdsHead h;
    bool ok = dds_head(head, size, &h) && !h.swap && (!stamp || h.stamp == stamp);
    if (ok) {
        if (whole) *whole = (PictureInfo){ h.width, h.height, h.levels, h.format };
        int skip = levels_out(&h, max_size, &out->width, &out->height);
        size_t before = Blocks_ChainSize(h.format, h.width, h.height, skip);
        out->levels = h.levels - skip;
        out->format = h.format;
        out->size = Blocks_ChainSize(h.format, out->width, out->height, out->levels);
        ok = size >= h.at + before + out->size && (out->data = malloc(out->size)) != NULL;
        if (ok && all) memcpy(out->data, all + h.at + before, out->size);
        else if (ok) ok = fseek(f, (long)(h.at + before), SEEK_SET) == 0 && fread(out->data, 1, out->size, f) == out->size;
    }
    if (f) fclose(f);
    VirtualFiles_Free(all);
    if (!ok) { free(out->data); memset(out, 0, sizeof *out); }
    return ok;
}

bool TextureCook_Info(const char *path, uint64_t stamp, PictureInfo *out) {
    unsigned char head[DDS_HEAD + DDS_MORE];
    memset(head, 0, sizeof head);
    memset(out, 0, sizeof *out);
    size_t size = 0;
    bool ok;
    if (VirtualFiles_IsPacked(path)) {
        unsigned char *all = VirtualFiles_ReadFile(path, &size);
        ok = all && size >= sizeof head;
        if (ok) memcpy(head, all, sizeof head);
        VirtualFiles_Free(all);
    } else {
        FILE *f = fopen(path, "rb");
        ok = f && fread(head, 1, DDS_HEAD, f) == DDS_HEAD;
        if (ok) { size = DDS_HEAD; if (fread(head + DDS_HEAD, 1, DDS_MORE, f) == DDS_MORE) size += DDS_MORE; }
        if (f) fclose(f);
    }
    DdsHead h;
    if (!ok || !dds_head(head, size, &h) || h.swap || (stamp && h.stamp != stamp)) return false;
    *out = (PictureInfo){ h.width, h.height, h.levels, h.format };
    return true;
}

size_t TextureCook_BytesAt(const PictureInfo *info, int max, int *width, int *height) {
    DdsHead h = { .width = info->width, .height = info->height, .levels = info->levels, .format = info->format };
    int w, hh, skip = levels_out(&h, max, &w, &hh);
    if (width) *width = w;
    if (height) *height = hh;
    RenderFormat f = Render_PictureFormatOk(info->format) ? info->format : RENDER_FORMAT_RGBA8;
    return Blocks_ChainSize(f, w, hh, info->levels - skip);
}

bool TextureCook_Fresh(const char *path, uint64_t stamp) {
    unsigned char head[DDS_HEAD + DDS_MORE];
    FILE *f = fopen(path, "rb");
    DdsHead h;
    bool ok = f && fread(head, 1, sizeof head, f) == sizeof head && dds_head(head, sizeof head, &h) && h.stamp == stamp;
    if (f) fclose(f);
    return ok;
}

// ---------- Names, settings, stamps ----------

static uint64_t fnv(uint64_t h, const void *data, size_t n) {
    const unsigned char *p = data;
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 1099511628211ull;
    return h;
}
#define FNV_START 14695981039346656037ull

void TextureCook_CachePath(const char *root, const char *rel, int use, char *out, size_t size) {
    uint64_t h = fnv(fnv(FNV_START, rel, strlen(rel)), &use, sizeof use);
    snprintf(out, size, "%s/%s/textures/%016llx.dds", root, ASSET_CACHE_DIR, (unsigned long long)h);
}

void TextureCook_PackName(const char *path, int use, char *out, size_t size) { snprintf(out, size, "%s.%02x.dds", path, (unsigned)use); }

TextureSettings TextureCook_Settings(const char *full) {
    TextureSettings s = { 0, false };
    char meta[1100];
    snprintf(meta, sizeof meta, "%s.meta", full);
    cJSON *doc = VirtualFiles_Exists(meta) ? VirtualFiles_LoadJSON(meta) : NULL;
    const cJSON *set = cJSON_GetObjectItemCaseSensitive(doc, "settings");
    const cJSON *max = cJSON_GetObjectItemCaseSensitive(set, "max_size");
    if (cJSON_IsNumber(max) && max->valuedouble >= 4) s.max_size = max->valuedouble > LARGEST ? LARGEST : (int)max->valuedouble;
    s.plain = cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(set, "compress"));
    cJSON_Delete(doc);
    return s;
}

uint64_t TextureCook_Stamp(const char *full, int use) {
    unsigned version = VERSION;
    long long size = VirtualFiles_FileSize(full);
    long mtime = VirtualFiles_ModTime(full);
    TextureSettings s = TextureCook_Settings(full);
    int set[3] = { s.max_size, s.plain, use };
    uint64_t h = fnv(fnv(fnv(fnv(FNV_START, &version, sizeof version), &size, sizeof size), &mtime, sizeof mtime), set, sizeof set);
    return h ? h : 1;
}

// ---------- Pixels ----------

static float to_light[256];
static unsigned char from_light[4097];

void TextureCook_Init(void) {
    if (to_light[255] > 0) return;
    for (int i = 0; i <= 4096; i++) {
        float x = (float)i / 4096.0f;
        from_light[i] = (unsigned char)(255.0f * (x <= 0.0031308f ? 12.92f * x : 1.055f * powf(x, 1 / 2.4f) - 0.055f) + 0.5f);
    }
    for (int i = 0; i < 256; i++) {
        float x = (float)i / 255.0f;
        to_light[i] = x <= 0.04045f ? x / 12.92f : powf((x + 0.055f) / 1.055f, 2.4f);
    }
}

bool TextureCook_Size(const unsigned char *file, size_t size, int *w, int *h) {
    DdsHead d;
    int c;
    if (dds_head(file, size, &d)) { *w = d.width; *h = d.height; return true; }
    return size < 0x7fffffff && stbi_info_from_memory(file, (int)size, w, h, &c) != 0;
}

static void turn_channels(unsigned char *px, size_t n, int use) {
    int layout = use / TEX_LAYOUT;
    for (size_t i = 0; i < n; i++, px += 4) {
        unsigned char r = px[0], g = px[1], b = px[2], a = px[3];
        switch (layout) {
        case PACKED_UNITY_MASK:     px[0] = g; px[1] = (unsigned char)(255 - a); px[2] = r; px[3] = 255; break;
        case PACKED_UNITY_METALLIC: px[0] = 255; px[1] = (unsigned char)(255 - a); px[2] = r; px[3] = 255; break;
        case PACKED_RMO:            px[0] = b; px[1] = r; px[2] = g; px[3] = 255; break;
        case PACKED_MRO:            px[0] = b; px[1] = g; px[2] = r; px[3] = 255; break;
        default: break;
        }
        if (use & TEX_INVERT) for (int c = 0; c < 3; c++) px[c] = (unsigned char)(255 - px[c]);
        if (use & TEX_FLIP_GREEN) px[1] = (unsigned char)(255 - px[1]);
    }
}

// Leaves, fences: nearly every pixel is either there or not
static bool has_holes(const unsigned char *px, size_t n) {
    size_t none = 0, between = 0;
    for (size_t i = 0; i < n; i++) { unsigned char a = px[i * 4 + 3]; none += a < 16; between += a >= 16 && a < 240; }
    return none > n / 200 && between < n / 3;
}

static float covered(const unsigned char *px, size_t n, float scale) {
    size_t on = 0;
    for (size_t i = 0; i < n; i++) on += (float)px[i * 4 + 3] * scale >= 127.5f;
    return (float)on / (float)n;
}

// One level into the next, half as large
static void halve(const unsigned char *src, int w, int h, unsigned char *dst, int kind, bool holes) {
    int dw = w > 1 ? w / 2 : 1, dh = h > 1 ? h / 2 : 1;
    for (int y = 0; y < dh; y++)
        for (int x = 0; x < dw; x++, dst += 4) {
            int x0 = x * 2 < w ? x * 2 : w - 1, x1 = x * 2 + 1 < w ? x * 2 + 1 : w - 1;
            int y0 = y * 2 < h ? y * 2 : h - 1, y1 = y * 2 + 1 < h ? y * 2 + 1 : h - 1;
            const unsigned char *p[4] = { src + ((size_t)y0 * (size_t)w + (size_t)x0) * 4, src + ((size_t)y0 * (size_t)w + (size_t)x1) * 4,
                                          src + ((size_t)y1 * (size_t)w + (size_t)x0) * 4, src + ((size_t)y1 * (size_t)w + (size_t)x1) * 4 };
            dst[3] = (unsigned char)((p[0][3] + p[1][3] + p[2][3] + p[3][3] + 2) / 4);
            if (kind == TEX_NORMAL) {
                float v[3] = { 0 };
                for (int i = 0; i < 4; i++) for (int c = 0; c < 3; c++) v[c] += (float)p[i][c] - 127.5f;
                float len = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
                for (int c = 0; c < 3; c++) dst[c] = (unsigned char)(len > 1e-3f ? 127.5f + 127.5f * v[c] / len + 0.5f : c == 2 ? 255 : 128);
            } else if (kind == TEX_COLOR) {
                float weight[4], all = 0;
                for (int i = 0; i < 4; i++) { weight[i] = holes ? (float)p[i][3] + 0.01f : 1.0f; all += weight[i]; }     // the colour of what is not there does not count
                for (int c = 0; c < 3; c++) {
                    float v = 0;
                    for (int i = 0; i < 4; i++) v += to_light[p[i][c]] * weight[i];
                    dst[c] = from_light[(int)(v / all * 4096.0f + 0.5f)];
                }
            } else for (int c = 0; c < 3; c++) dst[c] = (unsigned char)((p[0][c] + p[1][c] + p[2][c] + p[3][c] + 2) / 4);
        }
}

// Another size, blended between the four nearest pixels (only ever a few pixels' difference: to whole blocks)
static unsigned char *stretch(const unsigned char *px, int w, int h, int nw, int nh) {
    unsigned char *out = malloc((size_t)nw * (size_t)nh * 4);
    for (int y = 0; out && y < nh; y++)
        for (int x = 0; x < nw; x++) {
            float fx = ((float)x + 0.5f) * (float)w / (float)nw - 0.5f, fy = ((float)y + 0.5f) * (float)h / (float)nh - 0.5f;
            fx = fx < 0 ? 0 : fx; fy = fy < 0 ? 0 : fy;
            int x0 = (int)fx, y0 = (int)fy, x1 = x0 + 1 < w ? x0 + 1 : w - 1, y1 = y0 + 1 < h ? y0 + 1 : h - 1;
            float tx = fx - (float)x0, ty = fy - (float)y0;
            for (int c = 0; c < 4; c++) {
                #define AT(X, Y) (float)px[((size_t)(Y) * (size_t)w + (size_t)(X)) * 4 + (size_t)c]
                float v = (AT(x0, y0) * (1 - tx) + AT(x1, y0) * tx) * (1 - ty) + (AT(x0, y1) * (1 - tx) + AT(x1, y1) * tx) * ty;
                #undef AT
                out[((size_t)y * (size_t)nw + (size_t)x) * 4 + (size_t)c] = (unsigned char)(v + 0.5f);
            }
        }
    return out;
}

static bool stopped(atomic_bool *cancel) { return cancel && atomic_load(cancel); }

// The picture's first level as RGBA8 (free it), or a .dds that can go to the graphics card as it is, in *ready
static unsigned char *decode(const unsigned char *file, size_t size, int use, TextureSettings s, int *w, int *h, Picture *ready) {
    DdsHead d;
    if (!dds_head(file, size, &d)) {
        int c;
        return size < 0x7fffffff ? stbi_load_from_memory(file, (int)size, w, h, &c, 4) : NULL;
    }
    size_t all = Blocks_ChainSize(d.format, d.width, d.height, d.levels);
    if (size < d.at + all) return NULL;
    bool as_it_is = use <= TEX_USE && Blocks_Is(d.format) && (d.levels > 1 || (d.width <= 4 && d.height <= 4)) && !(d.width % 4) && !(d.height % 4) && !s.plain;
    if (use == TEX_NORMAL && d.format == RENDER_FORMAT_BC3) as_it_is = false;
    if (as_it_is) {
        int skip = levels_out(&d, s.max_size, &ready->width, &ready->height);
        size_t before = Blocks_ChainSize(d.format, d.width, d.height, skip);
        ready->levels = d.levels - skip;
        ready->format = d.format;
        ready->size = all - before;
        if ((ready->data = malloc(ready->size))) memcpy(ready->data, file + d.at + before, ready->size);
        return NULL;
    }
    unsigned char *px = malloc((size_t)d.width * (size_t)d.height * 4);
    if (!px || !Blocks_Decode(d.format, file + d.at, d.width, d.height, px)) { free(px); return NULL; }
    size_t n = (size_t)d.width * (size_t)d.height;
    if (d.swap) for (size_t i = 0; i < n; i++) { unsigned char t = px[i * 4]; px[i * 4] = px[i * 4 + 2]; px[i * 4 + 2] = t; }
    if (d.format == RENDER_FORMAT_BC5)                                  // the third part of a direction, for the mipmaps
        for (size_t i = 0; i < n; i++) {
            float x = (float)px[i * 4] / 127.5f - 1, y = (float)px[i * 4 + 1] / 127.5f - 1, z = 1 - x * x - y * y;
            px[i * 4 + 2] = (unsigned char)(127.5f + 127.5f * sqrtf(z > 0 ? z : 0));
        }
    *w = d.width; *h = d.height;
    return px;
}

bool TextureCook_Make(const unsigned char *file, size_t size, int use, TextureSettings s, atomic_bool *cancel, Picture *out) {
    memset(out, 0, sizeof *out);
    int w = 0, h = 0;
    unsigned char *px = decode(file, size, use, s, &w, &h, out);
    if (out->data) return true;
    if (!px || w > LARGEST || h > LARGEST) { free(px); return false; }
    return TextureCook_FromPixels(px, w, h, use, s, cancel, out);
}

unsigned char *TextureCook_Square(const unsigned char *file, size_t bytes, int use, int size) {
    Picture p;
    if (!TextureCook_Make(file, bytes, use, (TextureSettings){ size, true }, NULL, &p)) return NULL;
    if (p.width == size && p.height == size) return p.data;                 // (its smaller levels stay behind it)
    unsigned char *px = stretch(p.data, p.width, p.height, size, size);
    free(p.data);
    return px;
}

unsigned char *TextureCook_Resize(const unsigned char *rgba, int w, int h, int size) { return stretch(rgba, w, h, size, size); }

bool TextureCook_FromPixels(unsigned char *px, int w, int h, int use, TextureSettings s, atomic_bool *cancel, Picture *out) {
    memset(out, 0, sizeof *out);
    int kind = use & TEX_USE;
    size_t n = (size_t)w * (size_t)h;
    if (use > TEX_USE) turn_channels(px, n, use);
    bool holes = kind == TEX_COLOR && has_holes(px, n);
    float cover = holes ? covered(px, n, 1) : 0;
    while (s.max_size > 0 && (w > s.max_size || h > s.max_size)) {        // capped: only the smaller ones are kept
        int nw = w > 1 ? w / 2 : 1, nh = h > 1 ? h / 2 : 1;
        unsigned char *half = malloc((size_t)nw * (size_t)nh * 4);
        if (!half) { free(px); return false; }
        halve(px, w, h, half, kind, holes);
        free(px);
        px = half; w = nw; h = nh;
    }
    bool blocks = !s.plain;
    if (blocks && (w % 4 || h % 4)) {
        int nw = w < 4 ? 4 : (w + 2) / 4 * 4, nh = h < 4 ? 4 : (h + 2) / 4 * 4;
        unsigned char *to = stretch(px, w, h, nw, nh);
        free(px);
        if (!(px = to)) return false;
        w = nw; h = nh;
    }
    out->width = w; out->height = h;
    out->levels = Blocks_Levels(w, h);
    out->format = !blocks ? RENDER_FORMAT_RGBA8 : kind == TEX_NORMAL ? RENDER_FORMAT_BC5 : kind == TEX_GREY ? RENDER_FORMAT_BC4 : RENDER_FORMAT_BC7;
    out->size = Blocks_ChainSize(out->format, w, h, out->levels);
    unsigned char *next = malloc((size_t)(w > 1 ? w / 2 : 1) * (size_t)(h > 1 ? h / 2 : 1) * 4 + 4), *to = out->data = malloc(out->size);
    bool ok = next && to;
    for (int level = 0; ok && level < out->levels; level++) {
        unsigned char *level_px = px, *scaled = NULL;
        if (holes && level) {                                             // averaging eats thin leaves: grow the alpha until as much is there as before
            float lo = 0.25f, hi = 8;
            size_t count = (size_t)w * (size_t)h;
            for (int i = 0; i < 10; i++) { float mid = (lo + hi) * 0.5f; if (covered(px, count, mid) < cover) lo = mid; else hi = mid; }
            if ((scaled = malloc(count * 4))) {
                memcpy(scaled, px, count * 4);
                for (size_t i = 0; i < count; i++) { float a = (float)px[i * 4 + 3] * hi; scaled[i * 4 + 3] = (unsigned char)(a > 254.5f ? 255 : a + 0.5f); }
                level_px = scaled;
            }
        }
        if (!blocks) memcpy(to, level_px, (size_t)w * (size_t)h * 4);
        else for (int y = 0; y < h && ok; y += 64) {                      // in strips, to stop soon when asked
            Blocks_Encode(out->format, level_px + (size_t)y * (size_t)w * 4, w, h - y < 64 ? h - y : 64, to + Blocks_LevelSize(out->format, w, y));
            ok = !stopped(cancel);
        }
        free(scaled);
        to += Blocks_LevelSize(out->format, w, h);
        if (level + 1 == out->levels) break;
        halve(px, w, h, next, kind, holes);
        unsigned char *t = px; px = next; next = t;
        w = w > 1 ? w / 2 : 1; h = h > 1 ? h / 2 : 1;
    }
    free(px);
    free(next);
    if (!ok) { free(out->data); memset(out, 0, sizeof *out); }
    return ok;
}
