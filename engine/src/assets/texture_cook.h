#ifndef ENGINE_TEXTURE_COOK_H
#define ENGINE_TEXTURE_COOK_H
// Pictures made ready for a surface: turned to the channels the shader reads, capped in size, with their mipmaps, compressed
// (blocks.h) and kept as a .dds file, so later loads read a file the graphics card takes as it is. Private to the engine.
//
// WHERE. In a project: <project>/.ebcache/textures/<hash of the path and use>.dds, used while its stamp (the source's size, time
// and import settings) still matches. In an exported pack: next to the picture, as "<picture>.<use>.dds".
#include "engine/render.h"
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// What a picture is for, plus what has to be done to its channels
enum {
    TEX_COLOR,                   // a colour people look at: mipmaps averaged as light, holes kept as wide in the distance
    TEX_DATA,                    // numbers in any channels
    TEX_GREY,                    // numbers in the red channel
    TEX_NORMAL,                  // directions: x and y are kept, the shader works out z
    TEX_USE = 3,
    TEX_FLIP_GREEN = 4,          // a normal map whose green is down (DirectX)
    TEX_INVERT = 8,              // smoothness, to be roughness
    TEX_LAYOUT = 16,             // times a PackedLayout (material.h): to occlusion, roughness, metallic
};

// Pictures no larger than this are shown as they are: they need no other thread and no file of their own
#define TEXTURE_COOK_SMALL 256

typedef struct { int width, height, levels; RenderFormat format; unsigned char *data; size_t size; } Picture;   // free data
typedef struct { int width, height, levels; RenderFormat format; } PictureInfo;      // a picture file's whole size, before any levels are left out
typedef struct { int max_size; bool plain; } TextureSettings;      // the picture's .meta file: 0: no cap; plain: not compressed

TextureSettings TextureCook_Settings(const char *full);            // of the picture at this path (its .meta next to it)
void     TextureCook_Init(void);                                    // once, before TextureCook_Make runs on other threads
// From a picture file in memory (what stb_image reads, or .dds). Any thread. False when it cannot be read, or cancel became true
bool     TextureCook_Make(const unsigned char *file, size_t size, int use, TextureSettings s, atomic_bool *cancel, Picture *out);
// The same from RGBA8 pixels (malloc'd: they are freed)
bool     TextureCook_FromPixels(unsigned char *rgba, int w, int h, int use, TextureSettings s, atomic_bool *cancel, Picture *out);
bool     TextureCook_Size(const unsigned char *file, size_t size, int *w, int *h);      // without decoding it

// A picture file's pixels for a use, at size x size (free them). NULL when it cannot be read
unsigned char *TextureCook_Square(const unsigned char *file, size_t bytes, int use, int size);

unsigned char *TextureCook_Resize(const unsigned char *rgba, int w, int h, int size);      // to size x size, blended (free it)

void     TextureCook_CachePath(const char *root, const char *rel, int use, char *out, size_t size);
void     TextureCook_PackName(const char *path, int use, char *out, size_t size);
uint64_t TextureCook_Stamp(const char *full, int use);
bool     TextureCook_Write(const char *path, uint64_t stamp, const Picture *p);
// stamp 0: any. max_size: leaves out the mipmaps that are larger (0: none)
bool     TextureCook_Read(const char *path, uint64_t stamp, int max_size, Picture *out);
bool     TextureCook_ReadWhole(const char *path, uint64_t stamp, int max_size, Picture *out, PictureInfo *whole);      // and what the file holds (may be NULL)
// A finished file's size, its levels and format, read from the header alone. stamp 0: any. False when it is not ours or not there
bool     TextureCook_Info(const char *path, uint64_t stamp, PictureInfo *out);
// What the picture takes on the graphics card when no level is larger than max (0: none left out): its size then (either may be NULL)
// and the bytes of all its levels. Pictures the card cannot take as blocks count as RGBA8, as they are kept then
size_t   TextureCook_BytesAt(const PictureInfo *info, int max, int *width, int *height);
bool     TextureCook_Fresh(const char *path, uint64_t stamp);        // a finished file with this stamp is there
#endif
