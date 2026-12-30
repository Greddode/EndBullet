// Colour lookup tables (PostFx.lut): a .cube file, or a picture of the table. Either becomes one strip: a square of red (across)
// and green (down) for each step of blue, side by side.
#include "postfx_internal.h"
#include "engine/log.h"
#include "engine/vfs.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MOST 65                     // colours a side

static unsigned char to8(float v) { return (unsigned char)(!(v > 0) ? 0 : v >= 1 ? 255 : v * 255 + 0.5f); }

unsigned char *postfx_lut_cube(const char *text, int *size, const char **why) {
    int n = 0, at = 0;
    unsigned char *out = NULL;
    *why = "it has no LUT_3D_SIZE";
    for (const char *line = text; line && *line; line = strchr(line, '\n'), line = line ? line + 1 : NULL) {
        while (*line == ' ' || *line == '\t') line++;
        float c[3];
        if (strncmp(line, "LUT_1D_SIZE", 11) == 0) { *why = "it is a one-dimensional table; export a 3D one"; break; }
        if (strncmp(line, "LUT_3D_SIZE", 11) == 0) {
            if (out) { *why = "it holds more than one table"; n = 0; break; }
            n = atoi(line + 11);
            if (n < 2 || n > MOST) { *why = "its size is not 2 to 65"; n = 0; break; }
            out = calloc((size_t)n * (size_t)n * (size_t)n, 4);
            if (!out) return NULL;
            continue;
        }
        if (strncmp(line, "DOMAIN_MIN", 10) == 0 || strncmp(line, "DOMAIN_MAX", 10) == 0) {
            float want = line[8] == 'A' ? 1.0f : 0.0f;                   // (MAX, MIN)
            if (sscanf(line + 10, "%f %f %f", &c[0], &c[1], &c[2]) == 3 && (c[0] != want || c[1] != want || c[2] != want)) {
                *why = "its colours do not run from 0 to 1; export it for display (Rec.709, sRGB) colours"; n = 0; break;
            }
            continue;
        }
        if (!isdigit((unsigned char)*line) && *line != '-' && *line != '.' && *line != '+') continue;
        if (sscanf(line, "%f %f %f", &c[0], &c[1], &c[2]) != 3) continue;
        if (!out) { n = 0; break; }
        if (at < n * n * n) {                                            // red changes fastest, then green, then blue
            int r = at % n, g = at / n % n, b = at / n / n;
            unsigned char *p = out + ((size_t)g * (size_t)(n * n) + (size_t)(b * n + r)) * 4;
            p[0] = to8(c[0]); p[1] = to8(c[1]); p[2] = to8(c[2]); p[3] = 255;
        }
        at++;
    }
    if (out && n && at == n * n * n) { *size = n; return out; }
    if (n) *why = "it does not hold as many colours as it says";
    free(out);
    return NULL;
}

unsigned char *postfx_lut_picture(const unsigned char *rgba, int w, int h, int *size) {
    // A strip (n * n wide, n high), or a square of n squares
    int n = 0;
    if (h >= 2 && h <= MOST && w == h * h) n = h;
    for (int k = 2; !n && k <= MOST; k++) if (w == h && k * k * k == w * h && w % k == 0) n = k;
    if (!n) return NULL;
    unsigned char *out = malloc((size_t)n * (size_t)n * (size_t)n * 4);
    if (!out) return NULL;
    int across = w / n;
    for (int b = 0; b < n; b++)
        for (int g = 0; g < n; g++)
            memcpy(out + ((size_t)g * (size_t)(n * n) + (size_t)(b * n)) * 4,
                   rgba + ((size_t)(b / across * n + g) * (size_t)w + (size_t)(b % across * n)) * 4, (size_t)n * 4);
    *size = n;
    return out;
}

static struct { char path[768]; long mtime; double checked, used; RenderImage image; int size; } tables[4];

RenderImage postfx_lut(const char *root, const char *rel, int *size) {
    RenderImage none = { 0 };
    if (!rel[0]) return none;
    char full[768];
    snprintf(full, sizeof full, "%s%s%s", root, root[0] ? "/" : "", rel);
    int at = -1, oldest = 0;
    for (int i = 0; i < 4; i++) {
        if (strcmp(tables[i].path, full) == 0) at = i;
        if (tables[i].used < tables[oldest].used) oldest = i;
    }
    double now = GetTime();
    if (at < 0) {
        at = oldest;
        Render_FreeImage(tables[at].image);
        memset(&tables[at], 0, sizeof tables[at]);
        snprintf(tables[at].path, sizeof tables[at].path, "%s", full);
        tables[at].mtime = -1;
        tables[at].checked = -1;
    }
    tables[at].used = now;
    *size = tables[at].size;
    if (tables[at].checked >= 0 && now - tables[at].checked < 0.5) return tables[at].image;
    bool first = tables[at].checked < 0;
    tables[at].checked = now;
    long mtime = VirtualFiles_ModTime(full);
    if (!first && mtime == tables[at].mtime) return tables[at].image;
    tables[at].mtime = mtime;
    unsigned char *rgba = NULL;
    int n = 0;
    const char *why = "the file cannot be read";
    if (IsFileExtension(rel, ".cube")) {
        char *text = VirtualFiles_ReadText(full);
        if (text) rgba = postfx_lut_cube(text, &n, &why);
        VirtualFiles_Free(text);
    } else {
        size_t bytes = 0;
        unsigned char *file = VirtualFiles_ReadFile(full, &bytes);
        Image img = file ? LoadImageFromMemory(GetFileExtension(rel), file, (int)bytes) : (Image){ 0 };
        VirtualFiles_Free(file);
        if (img.data) {
            ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
            rgba = postfx_lut_picture(img.data, img.width, img.height, &n);
            why = "a picture of a table is N x N pixels wide and N high (256 x 16, 1024 x 32), or a square (512 x 512)";
        }
        UnloadImage(img);
    }
    if (!rgba) { Log_Warning("PostFx: no colours from %s: %s", rel, why); return tables[at].image; }
    Render_FreeImage(tables[at].image);
    tables[at].image = Render_MakeImage(n * n, n, rgba);
    free(rgba);
    RenderSampling s = Render_GetSampling(tables[at].image);
    s.min = s.mag = RENDER_FILTER_LINEAR;
    s.wrap_u = s.wrap_v = RENDER_WRAP_CLAMP;
    Render_SetSampling(tables[at].image, s);
    *size = tables[at].size = n;
    return tables[at].image;
}

void postfx_lut_unload(void) {
    for (int i = 0; i < 4; i++) { Render_FreeImage(tables[i].image); memset(&tables[i], 0, sizeof tables[i]); }
}
