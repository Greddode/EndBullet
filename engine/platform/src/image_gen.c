// Generated images: gradients, noise, cells, and a picture of 1s and 0s from text.
#include "image_px.h"
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

// stb_perlin (vendored in external/, public domain or MIT)
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif
#define STB_PERLIN_IMPLEMENTATION
#include "stb_perlin.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

static Image blank_rgba(int w, int h, Color **px)
{
    Image im = { 0 };
    if (w < 1 || h < 1) return im;
    *px = (Color *)MemAlloc((unsigned int)((size_t)w*h*sizeof(Color)));
    im.data = *px; im.width = w; im.height = h; im.mipmaps = 1; im.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
    return im;
}

static Color mix(Color a, Color b, float t)
{
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return (Color){ (unsigned char)(a.r*(1 - t) + b.r*t), (unsigned char)(a.g*(1 - t) + b.g*t),
                    (unsigned char)(a.b*(1 - t) + b.b*t), (unsigned char)(a.a*(1 - t) + b.a*t) };
}

Image GenImageGradientLinear(int width, int height, int direction, Color start, Color end)
{
    Color *px;
    Image im = blank_rgba(width, height, &px);
    if (!im.data) return im;
    // the gradient runs along (dx, dy); 0 degrees is straight down
    float rad = (float)direction*DEG2RAD, dx = sinf(rad), dy = cosf(rad);
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++)
        {
            float cx = x - (width - 1)*0.5f, cy = y - (height - 1)*0.5f;
            float extent = fabsf((width - 1)*dx) + fabsf((height - 1)*dy);
            float t = extent > 0.0f ? 0.5f + (cx*dx + cy*dy)/extent : 0.0f;
            Color m = mix(start, end, t);
            // the ends meet the colours exactly, the steps between are rounded
            float k = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
            m = (Color){ (unsigned char)(start.r + (end.r - start.r)*k + 0.5f), (unsigned char)(start.g + (end.g - start.g)*k + 0.5f),
                         (unsigned char)(start.b + (end.b - start.b)*k + 0.5f), (unsigned char)(start.a + (end.a - start.a)*k + 0.5f) };
            px[(size_t)y*width + x] = m;
        }
    return im;
}

Image GenImageGradientRadial(int width, int height, float density, Color inner, Color outer)
{
    Color *px;
    Image im = blank_rgba(width, height, &px);
    if (!im.data) return im;
    float radius = (width < height ? width : height)/2.0f, cx = width/2.0f, cy = height/2.0f;
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++)
        {
            float d = hypotf(x - cx, y - cy);
            float t = (d - radius*density)/(radius*(1.0f - density));
            px[(size_t)y*width + x] = mix(inner, outer, t);
        }
    return im;
}

Image GenImageGradientSquare(int width, int height, float density, Color inner, Color outer)
{
    Color *px;
    Image im = blank_rgba(width, height, &px);
    if (!im.data) return im;
    // the rings are rectangles: each axis is measured against its own half size
    float rx = width/2.0f, ry = height/2.0f, cx = rx, cy = ry;
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++)
        {
            float d = fmaxf(fabsf(x - cx)/rx, fabsf(y - cy)/ry);
            px[(size_t)y*width + x] = mix(inner, outer, (d - density)/(1.0f - density));
        }
    return im;
}

Image GenImageWhiteNoise(int width, int height, float factor)
{
    Color *px;
    Image im = blank_rgba(width, height, &px);
    if (!im.data) return im;
    for (size_t i = 0; i < (size_t)width*height; i++) px[i] = GetRandomValue(0, 99) < (int)(factor*100.0f) ? WHITE : BLACK;
    return im;
}

Image GenImagePerlinNoise(int width, int height, int offsetX, int offsetY, float scale)
{
    Color *px;
    Image im = blank_rgba(width, height, &px);
    if (!im.data) return im;
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++)
        {
            float nx = (x + offsetX)*(scale/width), ny = (y + offsetY)*(scale/height);
            float p = stb_perlin_fbm_noise3(nx, ny, 1.0f, 2.0f, 0.5f, 6);   // -1..1
            if (p < -1.0f) p = -1.0f;
            if (p > 1.0f) p = 1.0f;
            unsigned char v = (unsigned char)((p + 1.0f)/2.0f*255.0f);
            px[(size_t)y*width + x] = (Color){ v, v, v, 255 };
        }
    return im;
}

Image GenImageCellular(int width, int height, int tileSize)
{
    Image im = { 0 };
    if (width < 1 || height < 1 || tileSize < 1) return im;
    int perRow = width/tileSize, perCol = height/tileSize;
    if (perRow < 1) perRow = 1;
    if (perCol < 1) perCol = 1;
    Vector2 *seeds = (Vector2 *)MemAlloc((unsigned int)((size_t)perRow*perCol*sizeof(Vector2)));
    for (int i = 0; i < perRow*perCol; i++)
    {
        seeds[i].y = (float)((i/perRow)*tileSize + GetRandomValue(0, tileSize - 1));
        seeds[i].x = (float)((i%perRow)*tileSize + GetRandomValue(0, tileSize - 1));
    }
    unsigned char *px = (unsigned char *)MemAlloc((unsigned int)((size_t)width*height));
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++)
        {
            int tx = x/tileSize, ty = y/tileSize;
            float best = FLT_MAX;
            for (int j = -1; j <= 1; j++)
                for (int i = -1; i <= 1; i++)
                {
                    int nx = tx + i, ny = ty + j;
                    if (nx < 0 || ny < 0 || nx >= perRow || ny >= perCol) continue;
                    Vector2 s = seeds[ny*perRow + nx];
                    float d = hypotf(x - s.x, y - s.y);
                    if (d < best) best = d;
                }
            int v = (int)(best*256.0f/tileSize);
            px[(size_t)y*width + x] = (unsigned char)(v > 255 ? 255 : v);
        }
    MemFree(seeds);
    im.data = px; im.width = width; im.height = height; im.mipmaps = 1; im.format = PIXELFORMAT_UNCOMPRESSED_GRAYSCALE;
    return im;
}

// each character is a pixel: '1' and any other digit light, everything else dark
Image GenImageText(int width, int height, const char *text)
{
    Image im = { 0 };
    if (width < 1 || height < 1 || !text) return im;
    size_t n = (size_t)width*height, len = strlen(text);
    unsigned char *px = (unsigned char *)MemAlloc((unsigned int)n);
    for (size_t i = 0; i < n; i++) px[i] = (i < len && text[i] != '0' && text[i] != ' ' && text[i] != '\n') ? 255 : 0;
    im.data = px; im.width = width; im.height = height; im.mipmaps = 1; im.format = PIXELFORMAT_UNCOMPRESSED_GRAYSCALE;
    return im;
}
