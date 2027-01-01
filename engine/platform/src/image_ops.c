// Images on the CPU, part 2: cutting, resizing, turning, colour changes, blur, dithering,
// mipmaps and palettes. Every function changes the image it is given, in its own format.
#include "image_px.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif
#define STBIR_MALLOC(size,c) ((void)(c), RL_MALLOC(size))
#define STBIR_FREE(ptr,c) ((void)(c), RL_FREE(ptr))
#define STB_IMAGE_RESIZE_STATIC
#define STB_IMAGE_RESIZE_IMPLEMENTATION
#include "stb_image_resize2.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#define BLUR_PASSES 4

static bool usable(const Image *im) { return im && im->data && im->width > 0 && im->height > 0 && px_plain(im->format); }

// Run f over the image as 8-bit colours, then store the result back in the image's own format
typedef void (*ColorFn)(Color *colors, size_t count, void *user);
static void through_colors(Image *im, ColorFn f, void *user)
{
    if (!usable(im)) return;
    int format = im->format;
    Color *colors = LoadImageColors(*im);
    f(colors, (size_t)im->width*im->height, user);
    Image tmp = { colors, im->width, im->height, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
    MemFree(im->data);
    *im = tmp;
    ImageFormat(im, format);
}

// ---- flips and turns ----
void ImageFlipVertical(Image *image)
{
    if (!usable(image)) return;
    size_t row = (size_t)image->width*px_bytes(image->format);
    unsigned char *d = (unsigned char *)image->data, *tmp = (unsigned char *)MemAlloc((unsigned int)row);
    for (int y = 0; y < image->height/2; y++)
    {
        unsigned char *a = d + y*row, *b = d + (size_t)(image->height - 1 - y)*row;
        memcpy(tmp, a, row); memcpy(a, b, row); memcpy(b, tmp, row);
    }
    MemFree(tmp);
    image->mipmaps = 1;
}

void ImageFlipHorizontal(Image *image)
{
    if (!usable(image)) return;
    int bpp = px_bytes(image->format);
    unsigned char *d = (unsigned char *)image->data, tmp[16];
    for (int y = 0; y < image->height; y++)
        for (int x = 0; x < image->width/2; x++)
        {
            unsigned char *a = d + ((size_t)y*image->width + x)*bpp, *b = d + ((size_t)y*image->width + image->width - 1 - x)*bpp;
            memcpy(tmp, a, bpp); memcpy(a, b, bpp); memcpy(b, tmp, bpp);
        }
    image->mipmaps = 1;
}

static void quarter_turn(Image *image, bool clockwise)
{
    if (!usable(image)) return;
    int bpp = px_bytes(image->format), w = image->width, h = image->height;
    unsigned char *src = (unsigned char *)image->data, *dst = (unsigned char *)MemAlloc((unsigned int)((size_t)w*h*bpp));
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
        {
            // new image is h wide and w tall
            int nx = clockwise ? h - 1 - y : y, ny = clockwise ? x : w - 1 - x;
            memcpy(dst + ((size_t)ny*h + nx)*bpp, src + ((size_t)y*w + x)*bpp, bpp);
        }
    MemFree(src);
    image->data = dst; image->width = h; image->height = w; image->mipmaps = 1;
}
void ImageRotateCW(Image *image)  { quarter_turn(image, true); }
void ImageRotateCCW(Image *image) { quarter_turn(image, false); }

void ImageRotate(Image *image, int degrees)
{
    if (!usable(image) || degrees == 0) return;
    int format = image->format;
    Color *src = LoadImageColors(*image);
    int w = image->width, h = image->height;
    float rad = (float)degrees*DEG2RAD, c = cosf(rad), s = sinf(rad);
    int nw = (int)(fabsf(w*c) + fabsf(h*s) + 0.001f), nh = (int)(fabsf(w*s) + fabsf(h*c) + 0.001f);
    if (nw < 1) nw = 1;
    if (nh < 1) nh = 1;
    Color *dst = (Color *)MemAlloc((unsigned int)((size_t)nw*nh*sizeof(Color)));
    float cx = w/2.0f, cy = h/2.0f, ncx = nw/2.0f, ncy = nh/2.0f;
    for (int y = 0; y < nh; y++)
        for (int x = 0; x < nw; x++)
        {
            // where in the source does this pixel come from
            float dx = x + 0.5f - ncx, dy = y + 0.5f - ncy;      // pixel centres
            int sx = (int)floorf(cx + dx*c + dy*s), sy = (int)floorf(cy - dx*s + dy*c);
            dst[(size_t)y*nw + x] = (sx >= 0 && sy >= 0 && sx < w && sy < h) ? src[(size_t)sy*w + sx] : (Color){ 0, 0, 0, 0 };
        }
    MemFree(src);
    MemFree(image->data);
    image->data = dst; image->width = nw; image->height = nh; image->mipmaps = 1; image->format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
    ImageFormat(image, format);
}

// ---- cutting and canvas ----
void ImageCrop(Image *image, Rectangle crop)
{
    if (!usable(image)) return;
    int x0 = (int)crop.x, y0 = (int)crop.y, x1 = x0 + (int)crop.width, y1 = y0 + (int)crop.height;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > image->width) x1 = image->width;
    if (y1 > image->height) y1 = image->height;
    if (x1 <= x0 || y1 <= y0) return;
    Image piece = ImageFromImage(*image, (Rectangle){ (float)x0, (float)y0, (float)(x1 - x0), (float)(y1 - y0) });
    if (!piece.data) return;
    MemFree(image->data);
    *image = piece;
}

Rectangle GetImageAlphaBorder(Image image, float threshold)
{
    Rectangle r = { 0, 0, 0, 0 };
    if (!usable(&image)) return r;
    Color *c = LoadImageColors(image);
    int minx = image.width, miny = image.height, maxx = -1, maxy = -1;
    for (int y = 0; y < image.height; y++)
        for (int x = 0; x < image.width; x++)
            if (c[(size_t)y*image.width + x].a > (unsigned char)(threshold*255.0f))
            {
                if (x < minx) minx = x;
                if (y < miny) miny = y;
                if (x > maxx) maxx = x;
                if (y > maxy) maxy = y;
            }
    MemFree(c);
    if (maxx < 0) return r;
    r = (Rectangle){ (float)minx, (float)miny, (float)(maxx - minx + 1), (float)(maxy - miny + 1) };
    return r;
}

void ImageAlphaCrop(Image *image, float threshold)
{
    if (!usable(image)) return;
    Rectangle b = GetImageAlphaBorder(*image, threshold);
    if (b.width > 0 && b.height > 0) ImageCrop(image, b);
}

void ImageResizeCanvas(Image *image, int newWidth, int newHeight, int offsetX, int offsetY, Color fill)
{
    if (!usable(image) || newWidth < 1 || newHeight < 1) return;
    if (image->width == newWidth && image->height == newHeight && offsetX == 0 && offsetY == 0) return;
    int format = image->format, bpp = px_bytes(format);
    Color *src = LoadImageColors(*image);
    Color *dst = (Color *)MemAlloc((unsigned int)((size_t)newWidth*newHeight*sizeof(Color)));
    for (size_t i = 0; i < (size_t)newWidth*newHeight; i++) dst[i] = fill;
    for (int y = 0; y < image->height; y++)
    {
        int ny = y + offsetY;
        if (ny < 0 || ny >= newHeight) continue;
        for (int x = 0; x < image->width; x++)
        {
            int nx = x + offsetX;
            if (nx >= 0 && nx < newWidth) dst[(size_t)ny*newWidth + nx] = src[(size_t)y*image->width + x];
        }
    }
    (void)bpp;
    MemFree(src);
    MemFree(image->data);
    image->data = dst; image->width = newWidth; image->height = newHeight; image->mipmaps = 1; image->format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
    ImageFormat(image, format);
}

void ImageToPOT(Image *image, Color fill)
{
    if (!usable(image)) return;
    int w = 1, h = 1;
    while (w < image->width) w *= 2;
    while (h < image->height) h *= 2;
    if (w != image->width || h != image->height) ImageResizeCanvas(image, w, h, 0, 0, fill);
}

// ---- resizing ----
void ImageResize(Image *image, int newWidth, int newHeight)
{
    if (!usable(image) || newWidth < 1 || newHeight < 1) return;
    if (image->width == newWidth && image->height == newHeight) return;
    int format = image->format;
    int layout = format == PIXELFORMAT_UNCOMPRESSED_GRAYSCALE ? 1 : format == PIXELFORMAT_UNCOMPRESSED_GRAY_ALPHA ? 2 :
                 format == PIXELFORMAT_UNCOMPRESSED_R8G8B8 ? 3 : format == PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 ? 4 : 0;
    unsigned char *in = (unsigned char *)image->data;
    Color *colors = NULL;
    if (!layout) { colors = LoadImageColors(*image); in = (unsigned char *)colors; layout = 4; }
    unsigned char *out = (unsigned char *)MemAlloc((unsigned int)((size_t)newWidth*newHeight*layout));
    stbir_resize_uint8_linear(in, image->width, image->height, 0, out, newWidth, newHeight, 0, (stbir_pixel_layout)layout);
    if (colors) MemFree(colors);
    MemFree(image->data);
    image->data = out; image->width = newWidth; image->height = newHeight; image->mipmaps = 1;
    if (image->format != format || layout == 4) { /* was converted to RGBA8 */ }
    if (px_bytes(format) != layout || (format != PIXELFORMAT_UNCOMPRESSED_GRAYSCALE && format != PIXELFORMAT_UNCOMPRESSED_GRAY_ALPHA && format != PIXELFORMAT_UNCOMPRESSED_R8G8B8 && format != PIXELFORMAT_UNCOMPRESSED_R8G8B8A8))
    {
        image->format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
        ImageFormat(image, format);
    }
}

void ImageResizeNN(Image *image, int newWidth, int newHeight)
{
    if (!usable(image) || newWidth < 1 || newHeight < 1) return;
    int bpp = px_bytes(image->format);
    const unsigned char *src = (const unsigned char *)image->data;
    unsigned char *dst = (unsigned char *)MemAlloc((unsigned int)((size_t)newWidth*newHeight*bpp));
    for (int y = 0; y < newHeight; y++)
    {
        int sy = (int)((long long)y*image->height/newHeight);
        for (int x = 0; x < newWidth; x++)
        {
            int sx = (int)((long long)x*image->width/newWidth);
            memcpy(dst + ((size_t)y*newWidth + x)*bpp, src + ((size_t)sy*image->width + sx)*bpp, bpp);
        }
    }
    MemFree(image->data);
    image->data = dst; image->width = newWidth; image->height = newHeight; image->mipmaps = 1;
}

void ImageMipmaps(Image *image)
{
    if (!usable(image)) return;
    int mips = 1, w = image->width, h = image->height;
    while (w > 1 || h > 1) { if (w > 1) w /= 2; if (h > 1) h /= 2; mips++; }
    if (image->mipmaps >= mips) return;
    size_t total = 0;
    w = image->width; h = image->height;
    for (int i = 0; i < mips; i++) { total += (size_t)GetPixelDataSize(w, h, image->format); if (w > 1) w /= 2; if (h > 1) h /= 2; }
    unsigned char *all = (unsigned char *)MemAlloc((unsigned int)total);
    size_t base = (size_t)GetPixelDataSize(image->width, image->height, image->format);
    memcpy(all, image->data, base);
    // each level is made from the one above it
    Image level = ImageCopy((Image){ image->data, image->width, image->height, 1, image->format });
    size_t at = base;
    w = image->width; h = image->height;
    for (int i = 1; i < mips; i++)
    {
        if (w > 1) w /= 2;
        if (h > 1) h /= 2;
        ImageResize(&level, w, h);
        size_t sz = (size_t)GetPixelDataSize(w, h, image->format);
        memcpy(all + at, level.data, sz);
        at += sz;
    }
    UnloadImage(level);
    MemFree(image->data);
    image->data = all; image->mipmaps = mips;
}

// ---- colour changes ----
static void c_tint(Color *c, size_t n, void *u) { Color t = *(Color *)u; for (size_t i = 0; i < n; i++) c[i] = px_tint(c[i], t); }
void ImageColorTint(Image *image, Color color) { through_colors(image, c_tint, &color); }

static void c_invert(Color *c, size_t n, void *u) { (void)u; for (size_t i = 0; i < n; i++) { c[i].r = 255 - c[i].r; c[i].g = 255 - c[i].g; c[i].b = 255 - c[i].b; } }
void ImageColorInvert(Image *image) { through_colors(image, c_invert, NULL); }

void ImageColorGrayscale(Image *image) { ImageFormat(image, PIXELFORMAT_UNCOMPRESSED_GRAYSCALE); }

static void c_contrast(Color *c, size_t n, void *u)
{
    float k = (100.0f + *(int *)u)/100.0f;
    k *= k;
    for (size_t i = 0; i < n; i++)
    {
        unsigned char *ch[3] = { &c[i].r, &c[i].g, &c[i].b };
        for (int j = 0; j < 3; j++)
        {
            float v = ((*ch[j]/255.0f - 0.5f)*k + 0.5f)*255.0f;
            *ch[j] = (unsigned char)(v < 0 ? 0 : (v > 255 ? 255 : v));
        }
    }
}
void ImageColorContrast(Image *image, int contrast)
{
    if (contrast < -100) contrast = -100;
    if (contrast > 100) contrast = 100;
    through_colors(image, c_contrast, &contrast);
}

static void c_bright(Color *c, size_t n, void *u)
{
    int b = *(int *)u;
    for (size_t i = 0; i < n; i++)
    {
        unsigned char *ch[3] = { &c[i].r, &c[i].g, &c[i].b };
        for (int j = 0; j < 3; j++) { int v = *ch[j] + b; *ch[j] = (unsigned char)(v < 0 ? 0 : (v > 255 ? 255 : v)); }
    }
}
void ImageColorBrightness(Image *image, int brightness)
{
    if (brightness < -255) brightness = -255;
    if (brightness > 255) brightness = 255;
    through_colors(image, c_bright, &brightness);
}

static void c_replace(Color *c, size_t n, void *u)
{
    Color *pair = (Color *)u;
    for (size_t i = 0; i < n; i++) if (c[i].r == pair[0].r && c[i].g == pair[0].g && c[i].b == pair[0].b && c[i].a == pair[0].a) c[i] = pair[1];
}
void ImageColorReplace(Image *image, Color color, Color replace) { Color pair[2] = { color, replace }; through_colors(image, c_replace, pair); }

// ---- alpha ----
static void c_aclear(Color *c, size_t n, void *u)
{
    struct { Color color; float threshold; } *a = u;
    for (size_t i = 0; i < n; i++) if (c[i].a <= (unsigned char)(a->threshold*255.0f)) c[i] = a->color;
}
void ImageAlphaClear(Image *image, Color color, float threshold)
{
    struct { Color color; float threshold; } a = { color, threshold };
    through_colors(image, c_aclear, &a);
}

static void c_premul(Color *c, size_t n, void *u)
{
    (void)u;
    for (size_t i = 0; i < n; i++)
    {
        float a = c[i].a/255.0f;
        c[i].r = (unsigned char)(c[i].r*a); c[i].g = (unsigned char)(c[i].g*a); c[i].b = (unsigned char)(c[i].b*a);
    }
}
void ImageAlphaPremultiply(Image *image) { through_colors(image, c_premul, NULL); }

void ImageAlphaMask(Image *image, Image alphaMask)
{
    if (!usable(image) || !usable(&alphaMask)) return;
    if (image->width != alphaMask.width || image->height != alphaMask.height)
    {
        TRACELOG(LOG_WARNING, "IMAGE: Alpha mask must be same size as image");
        return;
    }
    if (image->format >= PIXELFORMAT_COMPRESSED_DXT1_RGB) { TRACELOG(LOG_WARNING, "IMAGE: Alpha mask can not be applied to compressed data formats"); return; }
    Image mask = ImageCopy(alphaMask);
    if (mask.format != PIXELFORMAT_UNCOMPRESSED_GRAYSCALE) ImageFormat(&mask, PIXELFORMAT_UNCOMPRESSED_GRAYSCALE);
    // the result keeps a full 8-bit alpha, so it is always RGBA8
    ImageFormat(image, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    const unsigned char *m = (const unsigned char *)mask.data;
    size_t n = (size_t)image->width*image->height;
    for (size_t i = 0; i < n; i++) ((unsigned char *)image->data)[i*4 + 3] = m[i];
    UnloadImage(mask);
}

Image ImageFromChannel(Image image, int selectedChannel)
{
    Image out = { 0 };
    if (!usable(&image)) return out;
    if (selectedChannel < 0) selectedChannel = 0;
    if (selectedChannel > 3) selectedChannel = 3;
    Color *c = LoadImageColors(image);
    size_t n = (size_t)image.width*image.height;
    unsigned char *g = (unsigned char *)MemAlloc((unsigned int)n);
    for (size_t i = 0; i < n; i++)
        g[i] = selectedChannel == 0 ? c[i].r : selectedChannel == 1 ? c[i].g : selectedChannel == 2 ? c[i].b : c[i].a;
    MemFree(c);
    out.data = g; out.width = image.width; out.height = image.height; out.mipmaps = 1; out.format = PIXELFORMAT_UNCOMPRESSED_GRAYSCALE;
    return out;
}

// ---- blur and convolution ----
void ImageBlurGaussian(Image *image, int blurSize)
{
    if (!usable(image) || blurSize < 1) return;
    int format = image->format, w = image->width, h = image->height;
    Color *px = LoadImageColors(*image);
    float *ping = (float *)MemAlloc((unsigned int)((size_t)w*h*4*sizeof(float)));
    float *pong = (float *)MemAlloc((unsigned int)((size_t)w*h*4*sizeof(float)));
    for (size_t i = 0; i < (size_t)w*h; i++) { ping[i*4] = px[i].r; ping[i*4 + 1] = px[i].g; ping[i*4 + 2] = px[i].b; ping[i*4 + 3] = px[i].a; }
    for (int pass = 0; pass < BLUR_PASSES; pass++)
    {
        // horizontal box blur with a running sum, then vertical
        for (int y = 0; y < h; y++)
            for (int ch = 0; ch < 4; ch++)
            {
                float sum = 0; int cnt = 0;
                for (int x = 0; x <= blurSize && x < w; x++) { sum += ping[((size_t)y*w + x)*4 + ch]; cnt++; }
                for (int x = 0; x < w; x++)
                {
                    pong[((size_t)y*w + x)*4 + ch] = sum/cnt;
                    int add = x + blurSize + 1, rem = x - blurSize;
                    if (add < w) { sum += ping[((size_t)y*w + add)*4 + ch]; cnt++; }
                    if (rem >= 0) { sum -= ping[((size_t)y*w + rem)*4 + ch]; cnt--; }
                }
            }
        for (int x = 0; x < w; x++)
            for (int ch = 0; ch < 4; ch++)
            {
                float sum = 0; int cnt = 0;
                for (int y = 0; y <= blurSize && y < h; y++) { sum += pong[((size_t)y*w + x)*4 + ch]; cnt++; }
                for (int y = 0; y < h; y++)
                {
                    ping[((size_t)y*w + x)*4 + ch] = sum/cnt;
                    int add = y + blurSize + 1, rem = y - blurSize;
                    if (add < h) { sum += pong[((size_t)add*w + x)*4 + ch]; cnt++; }
                    if (rem >= 0) { sum -= pong[((size_t)rem*w + x)*4 + ch]; cnt--; }
                }
            }
    }
    for (size_t i = 0; i < (size_t)w*h; i++) px[i] = (Color){ (unsigned char)ping[i*4], (unsigned char)ping[i*4 + 1], (unsigned char)ping[i*4 + 2], (unsigned char)ping[i*4 + 3] };
    MemFree(ping); MemFree(pong);
    Image tmp = { px, w, h, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
    MemFree(image->data);
    *image = tmp;
    ImageFormat(image, format);
}

void ImageKernelConvolution(Image *image, const float *kernel, int kernelSize)
{
    if (!usable(image) || !kernel || kernelSize < 1) return;
    int format = image->format, w = image->width, h = image->height;
    // the kernel is square: kernelSize values on a side; it is scaled to add up to one
    float sum = 0;
    for (int i = 0; i < kernelSize*kernelSize; i++) sum += kernel[i];
    float scale = sum != 0.0f ? 1.0f/sum : 1.0f;
    Color *src = LoadImageColors(*image);
    Color *dst = (Color *)MemAlloc((unsigned int)((size_t)w*h*sizeof(Color)));
    int r = kernelSize/2;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
        {
            float acc[4] = { 0, 0, 0, 0 };
            for (int ky = 0; ky < kernelSize; ky++)
                for (int kx = 0; kx < kernelSize; kx++)
                {
                    int sx = x + kx - r, sy = y + ky - r;
                    if (sx < 0) sx = 0;
                    if (sy < 0) sy = 0;
                    if (sx >= w) sx = w - 1;
                    if (sy >= h) sy = h - 1;
                    Color p = src[(size_t)sy*w + sx];
                    float k = kernel[ky*kernelSize + kx]*scale;
                    acc[0] += p.r*k; acc[1] += p.g*k; acc[2] += p.b*k; acc[3] += p.a*k;
                }
            unsigned char o[4];
            for (int j = 0; j < 4; j++) o[j] = (unsigned char)(acc[j] < 0 ? 0 : (acc[j] > 255 ? 255 : acc[j]));
            dst[(size_t)y*w + x] = (Color){ o[0], o[1], o[2], o[3] };
        }
    MemFree(src);
    MemFree(image->data);
    Image tmp = { dst, w, h, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
    *image = tmp;
    ImageFormat(image, format);
}

// ---- dithering: Floyd-Steinberg error spreading down to fewer bits per channel ----
void ImageDither(Image *image, int rBpp, int gBpp, int bBpp, int aBpp)
{
    if (!usable(image)) return;
    if (image->format >= PIXELFORMAT_UNCOMPRESSED_R5G6B5 && image->format <= PIXELFORMAT_UNCOMPRESSED_R4G4B4A4) { TRACELOG(LOG_WARNING, "IMAGE: Compressed data formats can not be dithered"); return; }
    if (rBpp + gBpp + bBpp + aBpp > 16) { TRACELOG(LOG_WARNING, "IMAGE: Unsupported dithering bpps (%ibpp), only 16bpp or lower modes supported", rBpp + gBpp + bBpp + aBpp); return; }
    int w = image->width, h = image->height;
    Color *px = LoadImageColors(*image);
    MemFree(image->data);
    int newFormat = (rBpp == 4 && gBpp == 4 && bBpp == 4 && aBpp == 4) ? PIXELFORMAT_UNCOMPRESSED_R4G4B4A4 :
                    (rBpp == 5 && gBpp == 6 && bBpp == 5 && aBpp == 0) ? PIXELFORMAT_UNCOMPRESSED_R5G6B5 :
                    (rBpp == 5 && gBpp == 5 && bBpp == 5 && aBpp == 1) ? PIXELFORMAT_UNCOMPRESSED_R5G5B5A1 :
                    (aBpp > 0) ? PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 : PIXELFORMAT_UNCOMPRESSED_R8G8B8;   // other splits stay in 8 bits a channel
    int bits[4] = { rBpp, gBpp, bBpp, aBpp };
    // working copy in floats per channel
    float *fl = (float *)MemAlloc((unsigned int)((size_t)w*h*4*sizeof(float)));
    for (size_t i = 0; i < (size_t)w*h; i++) { fl[i*4] = px[i].r; fl[i*4 + 1] = px[i].g; fl[i*4 + 2] = px[i].b; fl[i*4 + 3] = px[i].a; }
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
        {
            float *p = fl + ((size_t)y*w + x)*4;
            for (int ch = 0; ch < 4; ch++)
            {
                int levels = (1 << bits[ch]) - 1;
                float old = p[ch] < 0 ? 0 : (p[ch] > 255 ? 255 : p[ch]);
                float q = levels > 0 ? roundf(old/255.0f*levels)/levels*255.0f : 0.0f;
                float err = old - q;
                p[ch] = q;
                if (x + 1 < w) p[4 + ch] += err*7.0f/16.0f;
                if (y + 1 < h)
                {
                    if (x > 0) p[(size_t)w*4 - 4 + ch] += err*3.0f/16.0f;
                    p[(size_t)w*4 + ch] += err*5.0f/16.0f;
                    if (x + 1 < w) p[(size_t)w*4 + 4 + ch] += err*1.0f/16.0f;
                }
            }
        }
    for (size_t i = 0; i < (size_t)w*h; i++) px[i] = (Color){ (unsigned char)fl[i*4], (unsigned char)fl[i*4 + 1], (unsigned char)fl[i*4 + 2], (unsigned char)fl[i*4 + 3] };
    MemFree(fl);
    Image tmp = { px, w, h, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
    *image = tmp;
    ImageFormat(image, newFormat);
}

// ---- palettes ----
Color *LoadImagePalette(Image image, int maxPaletteSize, int *colorCount)
{
    if (colorCount) *colorCount = 0;
    if (!usable(&image) || maxPaletteSize < 1) return NULL;
    Color *colors = LoadImageColors(image);
    Color *palette = (Color *)MemAlloc((unsigned int)((size_t)maxPaletteSize*sizeof(Color)));
    int count = 0;
    size_t n = (size_t)image.width*image.height;
    for (size_t i = 0; i < n; i++)
    {
        if (colors[i].a == 0) continue;               // see-through pixels are not part of the palette
        bool known = false;
        for (int j = 0; j < count && !known; j++) known = palette[j].r == colors[i].r && palette[j].g == colors[i].g && palette[j].b == colors[i].b && palette[j].a == colors[i].a;
        if (known) continue;
        if (count >= maxPaletteSize) { TRACELOG(LOG_WARNING, "IMAGE: Palette is bigger than %i colors", maxPaletteSize); break; }
        palette[count++] = colors[i];
    }
    MemFree(colors);
    if (colorCount) *colorCount = count;
    return palette;
}

void UnloadImagePalette(Color *colors) { MemFree(colors); }
