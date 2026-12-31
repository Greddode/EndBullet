// Textures and render textures (raylib rtextures, GPU side) on eb_render: a raylib texture id
// is a RenderImage. Every texture is RGBA8 on the GPU, so other formats are converted here.
#include "rl_gfx.h"
#include "eb_platform.h"
#include "rlgl.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>

static RenderImage img(unsigned id) { return (RenderImage){ id }; }

// The image as RGBA8 (a copy to unload), or no data
static Image rgba8(Image image) {
    Image rgba = ImageCopy(image);
    if (rgba.format != PIXELFORMAT_UNCOMPRESSED_R8G8B8A8) ImageFormat(&rgba, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    if (rgba.format != PIXELFORMAT_UNCOMPRESSED_R8G8B8A8) { UnloadImage(rgba); return (Image){ 0 }; }
    return rgba;
}

// --- Cubemaps: six square faces one after another (+X, -X, +Y, -Y, +Z, -Z), as raylib takes
// them; made RGBA8 with one mip level ---

unsigned int rlLoadTextureCubemap(const void *data, int size, int format, int mipmapCount) {
    (void)mipmapCount;
    if (size <= 0) return 0;
    if (!data) return Render_MakeCube(size, NULL).id;
    Image faces = rgba8((Image){ (void *)data, size, size * 6, 1, format });
    if (!faces.data) return 0;
    unsigned id = Render_MakeCube(size, faces.data).id;
    UnloadImage(faces);
    return id;
}

unsigned int rlGetTextureIdDefault(void) { return Render_WhiteImage().id; }

Texture2D LoadTextureFromImage(Image image) {
    Texture2D tex = { 0 };
    if (!image.data || image.width <= 0 || image.height <= 0) { TRACELOG(LOG_WARNING, "IMAGE: Data is not valid to load texture"); return tex; }
    Image rgba = rgba8(image);
    if (!rgba.data) { TRACELOG(LOG_WARNING, "TEXTURE: Format not supported"); return tex; }
    unsigned id = Render_MakeImage(rgba.width, rgba.height, rgba.data).id;
    UnloadImage(rgba);
    if (!id) return tex;
    return (Texture2D){ id, image.width, image.height, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
}

Texture2D LoadTexture(const char *fileName) {
    Image image = LoadImage(fileName);
    Texture2D tex = LoadTextureFromImage(image);
    UnloadImage(image);
    return tex;
}

bool RLC_TextureHandles(unsigned texture, unsigned *view, unsigned *sampler) {
    uint32_t v, s;
    if (!Render_NativeImage(img(texture), &v, &s)) return false;
    *view = v;
    *sampler = s;
    return true;
}

bool IsTextureValid(Texture2D texture) { return Render_ImageValid(img(texture.id)); }
void UnloadTexture(Texture2D texture) { Render_FreeImage(img(texture.id)); }
void rlUnloadTexture(unsigned int id) { Render_FreeImage(img(id)); }

void GenTextureMipmaps(Texture2D *texture) {
    if (Render_GenMipmaps(img(texture->id))) texture->mipmaps = Render_ImageInfo(img(texture->id)).mipmaps;
}

void SetTextureFilter(Texture2D texture, int filter) {
    RenderImageInfo info = Render_ImageInfo(img(texture.id));
    if (!info.width) return;
    RenderSampling s = Render_GetSampling(img(texture.id));
    s.anisotropy = 1;
    switch (filter) {
    case TEXTURE_FILTER_POINT:
        s.min = s.mag = s.mip = RENDER_FILTER_NEAREST;
        break;
    case TEXTURE_FILTER_BILINEAR:
        s.min = s.mag = RENDER_FILTER_LINEAR;
        s.mip = RENDER_FILTER_NEAREST;
        break;
    default:                                     // trilinear and anisotropic
        s.min = s.mag = RENDER_FILTER_LINEAR;
        s.mip = info.mipmaps > 1 ? RENDER_FILTER_LINEAR : RENDER_FILTER_NEAREST;
        if (filter == TEXTURE_FILTER_ANISOTROPIC_4X) s.anisotropy = 4;
        else if (filter == TEXTURE_FILTER_ANISOTROPIC_8X) s.anisotropy = 8;
        else if (filter == TEXTURE_FILTER_ANISOTROPIC_16X) s.anisotropy = 16;
        break;
    }
    Render_SetSampling(img(texture.id), s);
}

static uint8_t to_wrap(int wrap) {
    switch (wrap) {
    case TEXTURE_WRAP_CLAMP: return RENDER_WRAP_CLAMP;
    case TEXTURE_WRAP_MIRROR_REPEAT: case TEXTURE_WRAP_MIRROR_CLAMP: return RENDER_WRAP_MIRROR;
    default: return RENDER_WRAP_REPEAT;
    }
}

void SetTextureWrap(Texture2D texture, int wrap) {
    if (!Render_ImageValid(img(texture.id))) return;
    RenderSampling s = Render_GetSampling(img(texture.id));
    s.wrap_u = s.wrap_v = to_wrap(wrap);
    Render_SetSampling(img(texture.id), s);
}

void rlTextureParameters(unsigned int id, int param, int value) {
    if (!Render_ImageValid(img(id))) return;
    RenderSampling s = Render_GetSampling(img(id));
    uint8_t wrap = value == RL_TEXTURE_WRAP_CLAMP ? RENDER_WRAP_CLAMP : value == RL_TEXTURE_WRAP_REPEAT ? RENDER_WRAP_REPEAT : RENDER_WRAP_MIRROR;
    switch (param) {
    case RL_TEXTURE_WRAP_S: s.wrap_u = wrap; break;
    case RL_TEXTURE_WRAP_T: s.wrap_v = wrap; break;
    case RL_TEXTURE_MAG_FILTER: s.mag = value == RL_TEXTURE_FILTER_NEAREST ? RENDER_FILTER_NEAREST : RENDER_FILTER_LINEAR; break;
    case RL_TEXTURE_MIN_FILTER:
        s.min = (value == RL_TEXTURE_FILTER_NEAREST || value == RL_TEXTURE_FILTER_MIP_NEAREST || value == RL_TEXTURE_FILTER_NEAREST_MIP_LINEAR) ? RENDER_FILTER_NEAREST : RENDER_FILTER_LINEAR;
        s.mip = (value == RL_TEXTURE_FILTER_MIP_LINEAR || value == RL_TEXTURE_FILTER_NEAREST_MIP_LINEAR) ? RENDER_FILTER_LINEAR : RENDER_FILTER_NEAREST;
        break;
    case RL_TEXTURE_FILTER_ANISOTROPIC: s.anisotropy = (uint8_t)(value < 1 ? 1 : value > 16 ? 16 : value); break;
    default: return;
    }
    Render_SetSampling(img(id), s);
}

void UpdateTextureRec(Texture2D texture, Rectangle rec, const void *pixels) {
    if (!Render_ImageValid(img(texture.id)) || !pixels) return;
    int w = (int)rec.width, h = (int)rec.height;
    if (w <= 0 || h <= 0) { TRACELOG(LOG_WARNING, "TEXTURE: [ID %u] Update rectangle is out of bounds", texture.id); return; }
    Image rgba = rgba8((Image){ (void *)pixels, w, h, 1, texture.format ? texture.format : PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 });
    if (!rgba.data) return;
    Render_UpdateImage(img(texture.id), (int)rec.x, (int)rec.y, w, h, rgba.data);
    UnloadImage(rgba);
}

void UpdateTexture(Texture2D texture, const void *pixels) {
    UpdateTextureRec(texture, (Rectangle){ 0, 0, (float)texture.width, (float)texture.height }, pixels);
}

// --- Render textures: the colour texture's id is the render texture's id ---

RenderTexture2D LoadRenderTexture(int width, int height) {
    return LoadRenderTextureEx(width, height, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
}

RenderTexture2D LoadRenderTextureEx(int width, int height, int format) {
    RenderTexture2D rt = { 0 };
    RenderFormat f;
    switch (format) {
    case PIXELFORMAT_UNCOMPRESSED_R8G8B8A8: case PIXELFORMAT_UNCOMPRESSED_R8G8B8: f = RENDER_FORMAT_RGBA8; break;   // 8-bit RGB gets RGBA8
    case PIXELFORMAT_UNCOMPRESSED_GRAYSCALE: f = RENDER_FORMAT_R8; break;
    case PIXELFORMAT_UNCOMPRESSED_R32: f = RENDER_FORMAT_R32F; break;
    case PIXELFORMAT_UNCOMPRESSED_R32G32B32A32: f = RENDER_FORMAT_RGBA32F; break;
    case PIXELFORMAT_UNCOMPRESSED_R16: f = RENDER_FORMAT_R16F; break;
    case PIXELFORMAT_UNCOMPRESSED_R16G16B16A16: f = RENDER_FORMAT_RGBA16F; break;
    default: TRACELOG(LOG_WARNING, "FBO: Render texture format not supported"); return rt;
    }
    unsigned id = Render_MakeTarget(width, height, f).id;
    if (!id) return rt;
    rt.id = id;
    if (format == PIXELFORMAT_UNCOMPRESSED_R8G8B8) format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
    rt.texture = (Texture2D){ id, width, height, 1, format };
    rt.depth = (Texture2D){ 0, width, height, 1, PIXELFORMAT_UNCOMPRESSED_GRAYSCALE };
    return rt;
}

bool IsRenderTextureValid(RenderTexture2D target) { return Render_ImageInfo(img(target.id)).target; }
void UnloadRenderTexture(RenderTexture2D target) { UnloadTexture(target.texture); }

// --- Reading pixels back ---

Image LoadImageFromTexture(Texture2D texture) {
    if (!Render_ImageValid(img(texture.id))) return (Image){ 0 };
    RenderImageInfo info = Render_ImageInfo(img(texture.id));
    unsigned char *px = Render_ReadImage(img(texture.id));
    if (!px) { TRACELOG(LOG_WARNING, "TEXTURE: [ID %u] Cannot read its pixels", texture.id); return (Image){ 0 }; }
    return (Image){ px, info.width, info.height, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
}

Image LoadImageFromScreen(void) {
    int w = GetScreenWidth(), h = GetScreenHeight();
    unsigned char *px = Render_ReadScreen(w, h);
    return px ? (Image){ px, w, h, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 } : (Image){ 0 };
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

