// Pixel formats: sizes, reading and writing single pixels, and converting whole images.
#include "image_px.h"
#include <math.h>
#include <string.h>
#include <stdlib.h>

// ---- half floats (IEEE 754 binary16) ----
static float half_to_float(unsigned short h)
{
    int sign = (h >> 15) & 1, exp = (h >> 10) & 31, man = h & 1023;
    float v;
    if (exp == 0)       v = ldexpf((float)man, -24);                       // zero and subnormals
    else if (exp == 31) v = man ? NAN : INFINITY;
    else                v = ldexpf((float)(man | 1024), exp - 25);
    return sign ? -v : v;
}

static unsigned short float_to_half(float f)
{
    unsigned int b;
    memcpy(&b, &f, 4);
    unsigned int sign = (b >> 16) & 0x8000u;
    int exp = (int)((b >> 23) & 255) - 127 + 15;
    unsigned int man = b & 0x7fffffu;
    if (((b >> 23) & 255) == 255) return (unsigned short)(sign | 0x7c00u | (man ? 0x200u : 0));   // inf, nan
    if (exp >= 31) return (unsigned short)(sign | 0x7c00u);                                     // too big
    if (exp <= 0)
    {
        if (exp < -10) return (unsigned short)sign;                                              // too small
        man |= 0x800000u;
        unsigned int shift = (unsigned int)(14 - exp);
        return (unsigned short)(sign | ((man + (1u << (shift - 1))) >> shift));
    }
    unsigned int h = sign | ((unsigned int)exp << 10) | (man >> 13);
    if (man & 0x1000u) h++;                                   // round to nearest
    return (unsigned short)h;
}

bool px_plain(int f) { return f >= PIXELFORMAT_UNCOMPRESSED_GRAYSCALE && f <= PIXELFORMAT_UNCOMPRESSED_R16G16B16A16; }

int px_bytes(int f)
{
    static const unsigned char n[] = { 0, 1, 2, 2, 3, 2, 2, 4, 4, 12, 16, 2, 6, 8 };
    return px_plain(f) ? n[f] : 0;
}

int GetPixelDataSize(int width, int height, int format)
{
    size_t bits;
    if (width < 4 && height < 4 && format >= PIXELFORMAT_COMPRESSED_DXT1_RGB && format < PIXELFORMAT_COMPRESSED_ASTC_8x8_RGBA)
        return format < PIXELFORMAT_COMPRESSED_DXT3_RGBA ? 8 : 16;      // a block is the least there is
    switch (format)
    {
        case PIXELFORMAT_COMPRESSED_DXT1_RGB: case PIXELFORMAT_COMPRESSED_DXT1_RGBA:
        case PIXELFORMAT_COMPRESSED_ETC1_RGB: case PIXELFORMAT_COMPRESSED_ETC2_RGB:
        case PIXELFORMAT_COMPRESSED_PVRT_RGB: case PIXELFORMAT_COMPRESSED_PVRT_RGBA: bits = 4; break;
        case PIXELFORMAT_COMPRESSED_DXT3_RGBA: case PIXELFORMAT_COMPRESSED_DXT5_RGBA:
        case PIXELFORMAT_COMPRESSED_ETC2_EAC_RGBA: case PIXELFORMAT_COMPRESSED_ASTC_4x4_RGBA: bits = 8; break;
        case PIXELFORMAT_COMPRESSED_ASTC_8x8_RGBA: bits = 2; break;
        default: bits = (size_t)px_bytes(format)*8; break;
    }
    return (int)((size_t)width*(size_t)height*bits/8);
}

static inline float clamp01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }
static inline unsigned char to8(float v) { return (unsigned char)(clamp01(v)*255.0f + 0.5f); }
static inline unsigned char cut8(float v) { return (unsigned char)(clamp01(v)*255.0f); }
static inline float luma(PxF c) { return c.r*0.299f + c.g*0.587f + c.b*0.114f; }

PxF px_float(Color c) { return (PxF){ c.r/255.0f, c.g/255.0f, c.b/255.0f, c.a/255.0f }; }
Color px_color(PxF c) { return (Color){ to8(c.r), to8(c.g), to8(c.b), to8(c.a) }; }
// float formats give their colour by truncating
static Color px_color_trunc(PxF c) { return (Color){ (unsigned char)(clamp01(c.r)*255.0f), (unsigned char)(clamp01(c.g)*255.0f), (unsigned char)(clamp01(c.b)*255.0f), (unsigned char)(clamp01(c.a)*255.0f) }; }
Color px_color_of(const unsigned char *p, int fmt)
{
    // the 5-bit formats give their channels shifted up, so full intensity reads 248, not 255
    const unsigned short *w = (const unsigned short *)p;
    if (fmt == PIXELFORMAT_UNCOMPRESSED_R5G6B5) return (Color){ (unsigned char)(((w[0] >> 11) & 31) << 3), (unsigned char)(((w[0] >> 5) & 63) << 2), (unsigned char)((w[0] & 31) << 3), 255 };
    if (fmt == PIXELFORMAT_UNCOMPRESSED_R5G5B5A1) return (Color){ (unsigned char)(((w[0] >> 11) & 31) << 3), (unsigned char)(((w[0] >> 6) & 31) << 3), (unsigned char)(((w[0] >> 1) & 31) << 3), (unsigned char)((w[0] & 1) ? 255 : 0) };
    PxF v = px_read(p, fmt); return fmt >= PIXELFORMAT_UNCOMPRESSED_R32 ? px_color_trunc(v) : px_color(v); }

PxF px_read(const unsigned char *p, int format)
{
    const unsigned short *w = (const unsigned short *)p;
    const float *f = (const float *)p;
    PxF c = { 0, 0, 0, 1 };
    switch (format)
    {
        case PIXELFORMAT_UNCOMPRESSED_GRAYSCALE: c.r = c.g = c.b = p[0]/255.0f; break;
        case PIXELFORMAT_UNCOMPRESSED_GRAY_ALPHA: c.r = c.g = c.b = p[0]/255.0f; c.a = p[1]/255.0f; break;
        case PIXELFORMAT_UNCOMPRESSED_R5G6B5:
            c.r = ((w[0] >> 11) & 31)*(1.0f/31.0f); c.g = ((w[0] >> 5) & 63)*(1.0f/63.0f); c.b = (w[0] & 31)*(1.0f/31.0f); break;
        case PIXELFORMAT_UNCOMPRESSED_R8G8B8: c.r = p[0]/255.0f; c.g = p[1]/255.0f; c.b = p[2]/255.0f; break;
        case PIXELFORMAT_UNCOMPRESSED_R5G5B5A1:
            c.r = ((w[0] >> 11) & 31)*(1.0f/31.0f); c.g = ((w[0] >> 6) & 31)*(1.0f/31.0f); c.b = ((w[0] >> 1) & 31)*(1.0f/31.0f); c.a = (float)(w[0] & 1); break;
        case PIXELFORMAT_UNCOMPRESSED_R4G4B4A4:
            c.r = ((w[0] >> 12) & 15)*(1.0f/15.0f); c.g = ((w[0] >> 8) & 15)*(1.0f/15.0f); c.b = ((w[0] >> 4) & 15)*(1.0f/15.0f); c.a = (w[0] & 15)*(1.0f/15.0f); break;
        case PIXELFORMAT_UNCOMPRESSED_R8G8B8A8: c = (PxF){ p[0]/255.0f, p[1]/255.0f, p[2]/255.0f, p[3]/255.0f }; break;
        case PIXELFORMAT_UNCOMPRESSED_R32: c.r = f[0]; break;
        case PIXELFORMAT_UNCOMPRESSED_R32G32B32: c.r = f[0]; c.g = f[1]; c.b = f[2]; break;
        case PIXELFORMAT_UNCOMPRESSED_R32G32B32A32: c = (PxF){ f[0], f[1], f[2], f[3] }; break;
        case PIXELFORMAT_UNCOMPRESSED_R16: c.r = half_to_float(w[0]); break;
        case PIXELFORMAT_UNCOMPRESSED_R16G16B16: c.r = half_to_float(w[0]); c.g = half_to_float(w[1]); c.b = half_to_float(w[2]); break;
        case PIXELFORMAT_UNCOMPRESSED_R16G16B16A16:
            c = (PxF){ half_to_float(w[0]), half_to_float(w[1]), half_to_float(w[2]), half_to_float(w[3]) }; break;
    }
    return c;
}

void px_write(unsigned char *p, int format, PxF c)
{
    unsigned short *w = (unsigned short *)p;
    float *f = (float *)p;
    switch (format)
    {
        case PIXELFORMAT_UNCOMPRESSED_GRAYSCALE: p[0] = (unsigned char)(clamp01(luma(c))*255.0f); break;
        case PIXELFORMAT_UNCOMPRESSED_GRAY_ALPHA: p[0] = (unsigned char)(clamp01(luma(c))*255.0f); p[1] = cut8(c.a); break;
        case PIXELFORMAT_UNCOMPRESSED_R5G6B5:
            w[0] = (unsigned short)(((unsigned)roundf(clamp01(c.r)*31) << 11) | ((unsigned)roundf(clamp01(c.g)*63) << 5) | (unsigned)roundf(clamp01(c.b)*31)); break;
        case PIXELFORMAT_UNCOMPRESSED_R8G8B8: p[0] = cut8(c.r); p[1] = cut8(c.g); p[2] = cut8(c.b); break;
        case PIXELFORMAT_UNCOMPRESSED_R5G5B5A1:
            w[0] = (unsigned short)(((unsigned)roundf(clamp01(c.r)*31) << 11) | ((unsigned)roundf(clamp01(c.g)*31) << 6) |
                                    ((unsigned)roundf(clamp01(c.b)*31) << 1) | (c.a*255.0f > 50.0f ? 1u : 0u)); break;
        case PIXELFORMAT_UNCOMPRESSED_R4G4B4A4:
            w[0] = (unsigned short)(((unsigned)roundf(clamp01(c.r)*15) << 12) | ((unsigned)roundf(clamp01(c.g)*15) << 8) |
                                    ((unsigned)roundf(clamp01(c.b)*15) << 4) | (unsigned)roundf(clamp01(c.a)*15)); break;
        case PIXELFORMAT_UNCOMPRESSED_R8G8B8A8: p[0] = cut8(c.r); p[1] = cut8(c.g); p[2] = cut8(c.b); p[3] = cut8(c.a); break;
        case PIXELFORMAT_UNCOMPRESSED_R32: f[0] = luma(c); break;
        case PIXELFORMAT_UNCOMPRESSED_R32G32B32: f[0] = c.r; f[1] = c.g; f[2] = c.b; break;
        case PIXELFORMAT_UNCOMPRESSED_R32G32B32A32: f[0] = c.r; f[1] = c.g; f[2] = c.b; f[3] = c.a; break;
        case PIXELFORMAT_UNCOMPRESSED_R16: w[0] = float_to_half(luma(c)); break;
        case PIXELFORMAT_UNCOMPRESSED_R16G16B16: w[0] = float_to_half(c.r); w[1] = float_to_half(c.g); w[2] = float_to_half(c.b); break;
        case PIXELFORMAT_UNCOMPRESSED_R16G16B16A16:
            w[0] = float_to_half(c.r); w[1] = float_to_half(c.g); w[2] = float_to_half(c.b); w[3] = float_to_half(c.a); break;
    }
}

Color GetPixelColor(const void *src, int format)
{
    if (!px_plain(format)) return (Color){ 0, 0, 0, 0 };
    PxF v = px_read((const unsigned char *)src, format);
    if (format == PIXELFORMAT_UNCOMPRESSED_R32 || format == PIXELFORMAT_UNCOMPRESSED_R16) v.g = v.b = v.r;   // one channel reads as grey
    return px_color_trunc(v);
}
void SetPixelColor(void *dst, Color color, int format) { px_write((unsigned char *)dst, format, px_float(color)); }

// ---- whole images ----
bool IsImageValid(Image image)
{
    return image.data != NULL && image.width > 0 && image.height > 0 && image.mipmaps > 0 && image.format > 0;
}

void UnloadImage(Image image) { MemFree(image.data); }

Color GetImageColor(Image image, int x, int y)
{
    Color c = { 0 };
    if (!image.data || x < 0 || y < 0 || x >= image.width || y >= image.height || !px_plain(image.format)) return c;
    return px_color_of((const unsigned char *)image.data + ((size_t)y*image.width + x)*px_bytes(image.format), image.format);
}

Color *LoadImageColors(Image image)
{
    if (image.width < 1 || image.height < 1 || !image.data || !px_plain(image.format)) return NULL;
    size_t n = (size_t)image.width*image.height;
    Color *out = (Color *)MemAlloc((unsigned int)(n*sizeof(Color)));
    const unsigned char *src = (const unsigned char *)image.data;
    int step = px_bytes(image.format);
    for (size_t i = 0; i < n; i++) out[i] = px_color_of(src + i*step, image.format);
    return out;
}

void UnloadImageColors(Color *colors) { MemFree(colors); }

void ImageFormat(Image *image, int newFormat)
{
    if (!image || !image->data || image->width < 1 || image->height < 1) return;
    if (!px_plain(image->format) || !px_plain(newFormat) || image->format == newFormat) return;
    size_t n = (size_t)image->width*image->height;
    int from = px_bytes(image->format), to = px_bytes(newFormat);
    unsigned char *src = (unsigned char *)image->data;
    unsigned char *dst = (unsigned char *)MemAlloc((unsigned int)(n*to));
    for (size_t i = 0; i < n; i++) px_write(dst + i*to, newFormat, px_read(src + i*from, image->format));
    MemFree(src);
    image->data = dst;
    image->format = newFormat;
    image->mipmaps = 1;
}

Color px_over(Color d, Color s)
{
    if (s.a == 255) return s;
    if (s.a == 0) return d;
    float sa = s.a/255.0f, da = d.a/255.0f;
    float oa = sa + da*(1.0f - sa);
    if (oa <= 0.0f) return (Color){ 0, 0, 0, 0 };
    Color o;
    o.r = to8((s.r/255.0f*sa + d.r/255.0f*da*(1.0f - sa))/oa);
    o.g = to8((s.g/255.0f*sa + d.g/255.0f*da*(1.0f - sa))/oa);
    o.b = to8((s.b/255.0f*sa + d.b/255.0f*da*(1.0f - sa))/oa);
    o.a = to8(oa);
    return o;
}

Color px_tint(Color c, Color t)
{
    return (Color){ (unsigned char)(c.r*t.r/255), (unsigned char)(c.g*t.g/255), (unsigned char)(c.b*t.b/255), (unsigned char)(c.a*t.a/255) };
}
