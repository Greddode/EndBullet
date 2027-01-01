// Images on the CPU, part 1: loading and saving files (through stb_image and stb_image_write),
// copying, cutting out a piece, and plain and checked fills.
#include "image_px.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif
#define STB_IMAGE_STATIC                    // private copies: the engine has its own (eb_stbi_*)
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

// a file type may be given with or without its dot, in any case
static bool type_is(const char *type, const char *name)
{
    if (!type) return false;
    if (*type == '.') type++;
    for (; *name; name++, type++) if (tolower_ascii(*type) != *name) return false;
    return *type == 0;
}

static Image from_stb8(unsigned char *pix, int w, int h, int comps)
{
    static const int fmt[] = { 0, PIXELFORMAT_UNCOMPRESSED_GRAYSCALE, PIXELFORMAT_UNCOMPRESSED_GRAY_ALPHA,
                               PIXELFORMAT_UNCOMPRESSED_R8G8B8, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
    Image im = { 0 };
    if (!pix || comps < 1 || comps > 4) { if (pix) stbi_image_free(pix); return im; }
    size_t bytes = (size_t)w*h*comps;
    im.data = MemAlloc((unsigned int)bytes);
    memcpy(im.data, pix, bytes);
    stbi_image_free(pix);
    im.width = w; im.height = h; im.mipmaps = 1; im.format = fmt[comps];
    return im;
}

Image LoadImageFromMemory(const char *fileType, const unsigned char *fileData, int dataSize)
{
    Image im = { 0 };
    if (!fileData || dataSize <= 0) { TRACELOG(LOG_WARNING, "IMAGE: Invalid file data"); return im; }
    int w = 0, h = 0, comps = 0;
    if (type_is(fileType, "hdr"))
    {
        float *pix = stbi_loadf_from_memory(fileData, dataSize, &w, &h, &comps, 0);
        if (pix)
        {
            im.data = MemAlloc((unsigned int)((size_t)w*h*comps*sizeof(float)));
            memcpy(im.data, pix, (size_t)w*h*comps*sizeof(float));
            stbi_image_free(pix);
            im.width = w; im.height = h; im.mipmaps = 1;
            im.format = comps == 1 ? PIXELFORMAT_UNCOMPRESSED_R32 : comps == 3 ? PIXELFORMAT_UNCOMPRESSED_R32G32B32 : PIXELFORMAT_UNCOMPRESSED_R32G32B32A32;
            if (comps == 2) { MemFree(im.data); im.data = NULL; im.width = im.height = im.mipmaps = im.format = 0; }
        }
        return im;
    }
    if (!(type_is(fileType, "png") || type_is(fileType, "bmp") || type_is(fileType, "tga") || type_is(fileType, "jpg") ||
          type_is(fileType, "jpeg") || type_is(fileType, "gif") || type_is(fileType, "pic") || type_is(fileType, "psd") ||
          type_is(fileType, "ppm") || type_is(fileType, "pgm")))
    {
        TRACELOG(LOG_WARNING, "IMAGE: Data format not supported");
        return im;
    }
    unsigned char *pix8 = stbi_load_from_memory(fileData, dataSize, &w, &h, &comps, 0);
    im = from_stb8(pix8, w, h, comps);
    if (im.data) TRACELOG(LOG_INFO, "IMAGE: Data loaded successfully (%ix%i | %i bpp)", im.width, im.height, px_bytes(im.format)*8);
    else TRACELOG(LOG_WARNING, "IMAGE: Failed to load image data: %s", stbi_failure_reason());
    return im;
}

Image LoadImage(const char *fileName)
{
    Image im = { 0 };
    int size = 0;
    unsigned char *file = LoadFileData(fileName, &size);
    if (!file) return im;
    im = LoadImageFromMemory(GetFileExtension(fileName), file, size);
    UnloadFileData(file);
    return im;
}

Image LoadImageRaw(const char *fileName, int width, int height, int format, int headerSize)
{
    Image im = { 0 };
    int size = 0;
    unsigned char *file = LoadFileData(fileName, &size);
    if (!file) return im;
    if (headerSize < 0) headerSize = 0;
    int need = GetPixelDataSize(width, height, format);
    if (need > 0 && size - headerSize >= need)       // the file must hold every pixel
    {
        im.data = MemAlloc((unsigned int)need);
        memcpy(im.data, file + headerSize, (size_t)need);
        im.width = width; im.height = height; im.mipmaps = 1; im.format = format;
    }
    UnloadFileData(file);
    return im;
}

Image LoadImageAnimFromMemory(const char *fileType, const unsigned char *fileData, int dataSize, int *frames)
{
    Image im = { 0 };
    int count = 0;
    if (type_is(fileType, "gif") && fileData && dataSize > 0)
    {
        int *delays = NULL, w = 0, h = 0, z = 0, comps = 0;
        unsigned char *pix = stbi_load_gif_from_memory(fileData, dataSize, &delays, &w, &h, &z, &comps, 4);
        if (pix)
        {
            // the frames sit one below the other, each as tall as the image says
            size_t bytes = (size_t)w*h*z*4;
            im.data = MemAlloc((unsigned int)bytes);
            memcpy(im.data, pix, bytes);
            im.width = w; im.height = h; im.mipmaps = 1; im.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
            count = z;
            stbi_image_free(pix);
            free(delays);
        }
    }
    else
    {
        im = LoadImageFromMemory(fileType, fileData, dataSize);
        if (im.data) count = 1;
    }
    if (frames) *frames = count;
    return im;
}

Image LoadImageAnim(const char *fileName, int *frames)
{
    Image im = { 0 };
    int size = 0;
    if (frames) *frames = 0;
    unsigned char *file = LoadFileData(fileName, &size);
    if (!file) return im;
    im = LoadImageAnimFromMemory(GetFileExtension(fileName), file, size, frames);
    UnloadFileData(file);
    return im;
}

// ---- saving ----
typedef struct { unsigned char *data; int size; } Blob;

static void blob_add(void *ctx, void *data, int size)
{
    Blob *b = (Blob *)ctx;
    b->data = (unsigned char *)realloc(b->data, (size_t)(b->size + size));
    memcpy(b->data + b->size, data, (size_t)size);
    b->size += size;
}

// the picture as 8-bit samples a file can hold: grey, grey+alpha, RGB or RGBA (others become RGBA)
static unsigned char *samples8(Image image, int *comps, bool *owned)
{
    *owned = false;
    switch (image.format)
    {
        case PIXELFORMAT_UNCOMPRESSED_GRAYSCALE: *comps = 1; return (unsigned char *)image.data;
        case PIXELFORMAT_UNCOMPRESSED_GRAY_ALPHA: *comps = 2; return (unsigned char *)image.data;
        case PIXELFORMAT_UNCOMPRESSED_R8G8B8: *comps = 3; return (unsigned char *)image.data;
        case PIXELFORMAT_UNCOMPRESSED_R8G8B8A8: *comps = 4; return (unsigned char *)image.data;
    }
    if (!px_plain(image.format)) return NULL;
    Color *colors = LoadImageColors(image);
    *comps = 4;
    *owned = true;
    return (unsigned char *)colors;
}

static unsigned char *encode(Image image, const char *type, int *outSize)
{
    *outSize = 0;
    if (!IsImageValid(image)) return NULL;
    int comps = 0;
    bool owned;
    unsigned char *px = samples8(image, &comps, &owned);
    if (!px) return NULL;
    Blob b = { 0 };
    int ok = 0, w = image.width, h = image.height;
    if (type_is(type, "png"))      ok = stbi_write_png_to_func(blob_add, &b, w, h, comps, px, w*comps);
    else if (type_is(type, "bmp")) ok = stbi_write_bmp_to_func(blob_add, &b, w, h, comps, px);
    else if (type_is(type, "tga")) ok = stbi_write_tga_to_func(blob_add, &b, w, h, comps, px);
    else if (type_is(type, "jpg") || type_is(type, "jpeg")) ok = stbi_write_jpg_to_func(blob_add, &b, w, h, comps, px, 90);
    if (owned) MemFree(px);
    if (!ok || !b.data) { free(b.data); return NULL; }
    unsigned char *out = (unsigned char *)MemAlloc((unsigned int)b.size);
    memcpy(out, b.data, (size_t)b.size);
    free(b.data);
    *outSize = b.size;
    return out;
}

unsigned char *ExportImageToMemory(Image image, const char *fileType, int *fileSize)
{
    unsigned char *out = type_is(fileType, "png") ? encode(image, fileType, fileSize) : NULL;   // only PNG is built in memory
    if (!out) *fileSize = 0;
    if (!out) TRACELOG(LOG_WARNING, "IMAGE: Export to memory failed");
    return out;
}

bool ExportImage(Image image, const char *fileName)
{
    const char *ext = GetFileExtension(fileName);
    if (ext && type_is(ext, "h")) return ExportImageAsCode(image, fileName);
    if (ext && type_is(ext, "raw"))
    {
        int size = GetPixelDataSize(image.width, image.height, image.format);
        return IsImageValid(image) && SaveFileData(fileName, image.data, size);
    }
    int size = 0;
    unsigned char *file = encode(image, ext, &size);
    if (!file) { TRACELOG(LOG_WARNING, "IMAGE: Image export failed: %s", fileName); return false; }
    bool ok = SaveFileData(fileName, file, size);
    MemFree(file);
    return ok;
}

bool ExportImageAsCode(Image image, const char *fileName)
{
    if (!IsImageValid(image) || !fileName) return false;
    int size = GetPixelDataSize(image.width, image.height, image.format);
    // the array is named after the file
    char name[256] = "image";
    const char *base = GetFileNameWithoutExt(fileName);
    if (base && *base) { snprintf(name, sizeof name, "%s", base); for (char *p = name; *p; p++) if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9'))) *p = '_'; }
    size_t cap = (size_t)size*6 + 1024;
    char *text = (char *)MemAlloc((unsigned int)cap);
    size_t n = (size_t)snprintf(text, cap, "// Image data exported by EndBullet\n// Size: %d x %d, format code %d, %d bytes\n\n#define %s_WIDTH    %d\n#define %s_HEIGHT   %d\n#define %s_FORMAT   %d\n\nstatic unsigned char %s_DATA[%d] = {",
                                image.width, image.height, image.format, size, name, image.width, name, image.height, name, image.format, name, size);
    const unsigned char *d = (const unsigned char *)image.data;
    for (int i = 0; i < size; i++) n += (size_t)snprintf(text + n, cap - n, "%s0x%02x,", (i % 20 == 0) ? "\n    " : " ", d[i]);
    snprintf(text + n, cap - n, "\n};\n");
    bool ok = SaveFileText(fileName, text);
    MemFree(text);
    return ok;
}

void TakeScreenshot(const char *fileName)
{
    Image shot = LoadImageFromScreen();
    if (!shot.data) return;
    char path[MAX_FILEPATH_LENGTH];
    snprintf(path, sizeof path, "%s/%s", GetWorkingDirectory(), GetFileName(fileName));
    if (ExportImage(shot, path)) TRACELOG(LOG_INFO, "SYSTEM: [%s] Screenshot taken successfully", path);
    else TRACELOG(LOG_WARNING, "SYSTEM: [%s] Screenshot could not be saved", path);
    UnloadImage(shot);
}

// ---- copies and pieces ----
Image ImageCopy(Image image)
{
    Image c = { 0 };
    if (!image.data || image.width < 1 || image.height < 1) return c;
    size_t total = 0;
    int w = image.width, h = image.height;
    for (int level = 0; level < (image.mipmaps > 0 ? image.mipmaps : 1); level++)
    {
        total += (size_t)GetPixelDataSize(w, h, image.format);
        if (w > 1) w /= 2;
        if (h > 1) h /= 2;
    }
    c.data = MemAlloc((unsigned int)total);
    memcpy(c.data, image.data, total);
    c.width = image.width; c.height = image.height; c.mipmaps = image.mipmaps; c.format = image.format;
    return c;
}

Image ImageFromImage(Image image, Rectangle rec)
{
    Image out = { 0 };
    if (!image.data || !px_plain(image.format)) return out;
    int x0 = (int)rec.x, y0 = (int)rec.y, w = (int)rec.width, h = (int)rec.height;
    if (w < 1 || h < 1 || x0 < 0 || y0 < 0 || x0 + w > image.width || y0 + h > image.height) return out;   // a piece must lie inside
    int bpp = px_bytes(image.format);
    out.data = MemAlloc((unsigned int)((size_t)w*h*bpp));
    out.width = w; out.height = h; out.mipmaps = 1; out.format = image.format;
    const unsigned char *src = (const unsigned char *)image.data;
    unsigned char *dst = (unsigned char *)out.data;
    for (int y = 0; y < h; y++)
    {
        int sy = y0 + y;
        for (int x = 0; x < w; x++)
        {
            int sx = x0 + x;
            unsigned char *o = dst + ((size_t)y*w + x)*bpp;
            if (sx >= 0 && sy >= 0 && sx < image.width && sy < image.height) memcpy(o, src + ((size_t)sy*image.width + sx)*bpp, (size_t)bpp);
            else memset(o, 0, (size_t)bpp);
        }
    }
    return out;
}

// ---- plain and checked fills ----
Image GenImageColor(int width, int height, Color color)
{
    Image im = { 0 };
    if (width < 1 || height < 1) return im;
    Color *px = (Color *)MemAlloc((unsigned int)((size_t)width*height*sizeof(Color)));
    for (size_t i = 0; i < (size_t)width*height; i++) px[i] = color;
    im.data = px; im.width = width; im.height = height; im.mipmaps = 1; im.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
    return im;
}

Image GenImageChecked(int width, int height, int checksX, int checksY, Color col1, Color col2)
{
    Image im = { 0 };
    if (width < 1 || height < 1 || checksX < 1 || checksY < 1) return im;
    Color *px = (Color *)MemAlloc((unsigned int)((size_t)width*height*sizeof(Color)));
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++)
            px[(size_t)y*width + x] = (((x/checksX) + (y/checksY)) & 1) == 0 ? col1 : col2;
    im.data = px; im.width = width; im.height = height; im.mipmaps = 1; im.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
    return im;
}
