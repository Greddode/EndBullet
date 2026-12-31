// rlgl's texture, clearing and framebuffer-size calls, on eb_platform's raylib functions. Its
// GL object calls (vertex arrays, attribute setup, framebuffers, shader programs and buffers,
// compute, stereo, line width) have no sokol equivalent and are not provided (README.md).
#include "rl_gfx.h"
#include "rlgl.h"
#include <stdlib.h>
#include <string.h>

static Color clear_color = { 0, 0, 0, 255 };

void rlClearColor(unsigned char r, unsigned char g, unsigned char b, unsigned char a) { clear_color = (Color){ r, g, b, a }; }
void rlClearScreenBuffers(void) { ClearBackground(clear_color); }

int rlGetFramebufferWidth(void) { int w; Render_TargetSize(&w, NULL); return w; }
int rlGetFramebufferHeight(void) { int h; Render_TargetSize(NULL, &h); return h; }

// Mipmaps are made from level 0 (mipmapCount above 1 asks for them)
unsigned int rlLoadTexture(const void *data, int width, int height, int format, int mipmapCount) {
    if (!data) {
        Image blank = GenImageColor(width, height, BLANK);
        unsigned id = LoadTextureFromImage(blank).id;
        UnloadImage(blank);
        return id;
    }
    Texture2D t = LoadTextureFromImage((Image){ (void *)data, width, height, 1, format });
    if (t.id && mipmapCount > 1) GenTextureMipmaps(&t);
    return t.id;
}

void rlUpdateTexture(unsigned int id, int offsetX, int offsetY, int width, int height, int format, const void *data) {
    RenderImageInfo t = Render_ImageInfo((RenderImage){ id });
    if (!t.width) return;
    UpdateTextureRec((Texture2D){ id, t.width, t.height, 1, format }, (Rectangle){ (float)offsetX, (float)offsetY, (float)width, (float)height }, data);
}

void rlGenTextureMipmaps(unsigned int id, int width, int height, int format, int *mipmaps) {
    Texture2D t = { id, width, height, 1, format };
    GenTextureMipmaps(&t);
    if (mipmaps) *mipmaps = t.mipmaps;
}

// RGBA8 pixels whatever format is asked (every texture is RGBA8 here)
void *rlReadTexturePixels(unsigned int id, int width, int height, int format) {
    Image img = LoadImageFromTexture((Texture2D){ id, width, height, 1, format });
    return img.data;
}

unsigned char *rlReadScreenPixels(int width, int height) {
    Image img = LoadImageFromScreen();
    if (!img.data || (img.width == width && img.height == height)) return img.data;
    unsigned char *px = calloc((size_t)width * (size_t)height, 4);       // the asked size, from the top-left
    for (int y = 0; px && y < height && y < img.height; y++)
        memcpy(px + (size_t)y * (size_t)width * 4, (unsigned char *)img.data + (size_t)y * (size_t)img.width * 4, (size_t)(width < img.width ? width : img.width) * 4);
    UnloadImage(img);
    return px;
}

// (rlgl.h's own)
const char *rlGetPixelFormatName(unsigned int format)
{
    switch (format)
    {
        case RL_PIXELFORMAT_UNCOMPRESSED_GRAYSCALE: return "GRAYSCALE"; break;         // 8 bit per pixel (no alpha)
        case RL_PIXELFORMAT_UNCOMPRESSED_GRAY_ALPHA: return "GRAY_ALPHA"; break;       // 8*2 bpp (2 channels)
        case RL_PIXELFORMAT_UNCOMPRESSED_R5G6B5: return "R5G6B5"; break;               // 16 bpp
        case RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8: return "R8G8B8"; break;               // 24 bpp
        case RL_PIXELFORMAT_UNCOMPRESSED_R5G5B5A1: return "R5G5B5A1"; break;           // 16 bpp (1 bit alpha)
        case RL_PIXELFORMAT_UNCOMPRESSED_R4G4B4A4: return "R4G4B4A4"; break;           // 16 bpp (4 bit alpha)
        case RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8: return "R8G8B8A8"; break;           // 32 bpp
        case RL_PIXELFORMAT_UNCOMPRESSED_R32: return "R32"; break;                     // 32 bpp (1 channel - float)
        case RL_PIXELFORMAT_UNCOMPRESSED_R32G32B32: return "R32G32B32"; break;         // 32*3 bpp (3 channels - float)
        case RL_PIXELFORMAT_UNCOMPRESSED_R32G32B32A32: return "R32G32B32A32"; break;   // 32*4 bpp (4 channels - float)
        case RL_PIXELFORMAT_UNCOMPRESSED_R16: return "R16"; break;                     // 16 bpp (1 channel - half float)
        case RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16: return "R16G16B16"; break;         // 16*3 bpp (3 channels - half float)
        case RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16: return "R16G16B16A16"; break;   // 16*4 bpp (4 channels - half float)
        case RL_PIXELFORMAT_COMPRESSED_DXT1_RGB: return "DXT1_RGB"; break;             // 4 bpp (no alpha)
        case RL_PIXELFORMAT_COMPRESSED_DXT1_RGBA: return "DXT1_RGBA"; break;           // 4 bpp (1 bit alpha)
        case RL_PIXELFORMAT_COMPRESSED_DXT3_RGBA: return "DXT3_RGBA"; break;           // 8 bpp
        case RL_PIXELFORMAT_COMPRESSED_DXT5_RGBA: return "DXT5_RGBA"; break;           // 8 bpp
        case RL_PIXELFORMAT_COMPRESSED_ETC1_RGB: return "ETC1_RGB"; break;             // 4 bpp
        case RL_PIXELFORMAT_COMPRESSED_ETC2_RGB: return "ETC2_RGB"; break;             // 4 bpp
        case RL_PIXELFORMAT_COMPRESSED_ETC2_EAC_RGBA: return "ETC2_RGBA"; break;       // 8 bpp
        case RL_PIXELFORMAT_COMPRESSED_PVRT_RGB: return "PVRT_RGB"; break;             // 4 bpp
        case RL_PIXELFORMAT_COMPRESSED_PVRT_RGBA: return "PVRT_RGBA"; break;           // 4 bpp
        case RL_PIXELFORMAT_COMPRESSED_ASTC_4x4_RGBA: return "ASTC_4x4_RGBA"; break;   // 8 bpp
        case RL_PIXELFORMAT_COMPRESSED_ASTC_8x8_RGBA: return "ASTC_8x8_RGBA"; break;   // 2 bpp
        default: return "UNKNOWN"; break;
    }
}
