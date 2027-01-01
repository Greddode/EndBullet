#ifndef ENGINE_RENDER_H
#define ENGINE_RENDER_H
// eb_render: EndBullet's rendering interface. The engine, the editor and rlcompat (raylib's
// API for games) draw through it; nothing else talks to the GPU API (sokol_gfx: OpenGL 4.3,
// or Direct3D 11 on Windows). See docs/plans/renderer.md.
//
// UNSTABLE: not versioned, no ABI promise. Names and structs may change with any commit.
//
// Conventions are raylib's: column-vector matrices (raymath), OpenGL clip space (eb_render
// adjusts it for Direct3D 11), counter-clockwise front faces, a 2D target's origin top left.
// Handle ids are the ids raylib's types carry: Texture.id is a RenderImage, Mesh.vboId[i] a
// RenderBuffer, Shader.id a RenderShader. Id 0 is "none". Main thread only.
#include <raylib.h>                     // Matrix, Color, Rectangle (math types only)
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

typedef struct { uint32_t id; } RenderImage;    // a texture, cubemap or render target
typedef struct { uint32_t id; } RenderBuffer;   // vertex or index data
typedef struct { uint32_t id; } RenderShader;

// ---------- Lifetime and frame ----------

enum { RENDER_LOG_INFO, RENDER_LOG_WARNING, RENDER_LOG_ERROR };
typedef struct {
    void (*log)(int level, const char *text);   // NULL: stderr
} RenderDesc;

bool Render_Init(const RenderDesc *desc);        // once the window is open (sokol_app)
void Render_Shutdown(void);
void Render_BeginFrame(void);                    // the screen is the target, cleared to black
void Render_EndFrame(void);                      // draws what is left and presents
void Render_Log(int level, const char *fmt, ...);

// ---------- Targets and passes ----------
// A pass begins when something is first drawn into the target. Render_Clear before that is
// the pass's clear; after drawing, it ends the pass so the next one starts cleared. Setting a
// target ends the current pass, and resets the view to identity and the projection to the
// target's pixels (origin top left).

void        Render_SetTarget(RenderImage target);   // {0}: the screen
RenderImage Render_Target(void);
void        Render_TargetSize(int *width, int *height);
void        Render_Clear(Color color);
void        Render_ClearDepth(void);                // clears only the depth: what is drawn next goes in front
                                                    // of everything so far (a first-person weapon)
void        Render_Flush(void);                     // draws what the batch holds
void        Render_BeginNative(void);               // flushes and leaves the pass open for
                                                    // sokol_gfx calls of one's own (the editor's UI)

// ---------- Matrices ----------

void   Render_SetView(Matrix view);
void   Render_SetProjection(Matrix projection);
Matrix Render_View(void);
Matrix Render_Projection(void);
// Moves everything drawn into that target by a part of a pixel (x, y: -1..1 is the whole target), for anti-aliasing over several
// frames. Render_Projection does not show it. ({0}, 0, 0): off
void   Render_SetShift(RenderImage target, float x, float y);

// ---------- State ----------

typedef enum { RENDER_CULL_NONE, RENDER_CULL_BACK, RENDER_CULL_FRONT } RenderCull;

typedef struct {
    bool depth_test, depth_write;    // test: less-or-equal
    bool wire;                       // meshes as lines (Render_Draw only)
    bool depth_beyond;               // with depth_test: only where something nearer is already drawn (what is hidden)
    bool scissor;                    // clip to sx, sy, sw, sh: target pixels, top left
    uint8_t cull;                    // RenderCull
    uint8_t blend;                   // from Render_Blend; 0 is alpha blending
    int sx, sy, sw, sh;
} RenderState;

RenderState Render_GetState(void);   // initially: no depth test, depth write on, back faces culled, alpha blend
void        Render_SetState(RenderState s);

typedef enum {
    RENDER_ZERO, RENDER_ONE, RENDER_SRC_COLOR, RENDER_ONE_MINUS_SRC_COLOR, RENDER_SRC_ALPHA,
    RENDER_ONE_MINUS_SRC_ALPHA, RENDER_DST_ALPHA, RENDER_ONE_MINUS_DST_ALPHA, RENDER_DST_COLOR,
    RENDER_ONE_MINUS_DST_COLOR, RENDER_SRC_ALPHA_SATURATE, RENDER_CONSTANT_COLOR,
    RENDER_ONE_MINUS_CONSTANT_COLOR, RENDER_CONSTANT_ALPHA, RENDER_ONE_MINUS_CONSTANT_ALPHA
} RenderFactor;
typedef enum { RENDER_ADD, RENDER_SUBTRACT, RENDER_REVERSE_SUBTRACT, RENDER_MIN, RENDER_MAX } RenderOp;

typedef struct {
    bool enabled;
    uint8_t src_rgb, dst_rgb, op_rgb, src_alpha, dst_alpha, op_alpha;   // RenderFactor, RenderOp
} RenderBlend;

uint8_t Render_Blend(RenderBlend b);   // the id for RenderState.blend (up to 16 distinct ones)

// ---------- Images ----------
// 2D images are RGBA8 on the GPU. Their pixels stay on the CPU until first drawn, so mipmaps
// and readback right after loading cost no GPU round trip.

typedef enum { RENDER_FILTER_NEAREST, RENDER_FILTER_LINEAR } RenderFilter;
typedef enum { RENDER_WRAP_REPEAT, RENDER_WRAP_CLAMP, RENDER_WRAP_MIRROR } RenderWrap;
typedef enum { RENDER_FORMAT_RGBA8, RENDER_FORMAT_R8, RENDER_FORMAT_R16F, RENDER_FORMAT_R32F,
               RENDER_FORMAT_RGBA16F, RENDER_FORMAT_RGBA32F,
               // compressed pictures, for Render_MakePicture only: 4 x 4 pixels in 8 bytes (BC1, BC4) or 16
               RENDER_FORMAT_BC1, RENDER_FORMAT_BC3, RENDER_FORMAT_BC4, RENDER_FORMAT_BC5, RENDER_FORMAT_BC7 } RenderFormat;

typedef struct {
    uint8_t min, mag, mip;           // RenderFilter
    uint8_t wrap_u, wrap_v;          // RenderWrap
    uint8_t anisotropy;              // 1: off
} RenderSampling;

typedef struct {
    int width, height, mipmaps;
    bool cube, target;
} RenderImageInfo;

RenderImage     Render_MakeImage(int width, int height, const void *rgba);   // copies; nearest, repeat
// A picture with its mipmaps, largest first and one after another: RGBA8, or compressed where Render_PictureFormatOk. Copies; trilinear,
// repeat. Its pixels cannot be changed. width and height must be multiples of 4 for a compressed one
RenderImage     Render_MakePicture(int width, int height, int levels, RenderFormat format, const void *data, size_t size);
// Puts another picture into an image made by Render_MakePicture: whatever shows it shows the new one. False: nothing changed
bool            Render_ReplacePicture(RenderImage image, int width, int height, int levels, RenderFormat format, const void *data, size_t size);
bool            Render_PictureFormatOk(RenderFormat format);
// Pictures of one size and format in one image: a shader's sampler2DArray (HLSL: Texture2DArray), read with the picture's number as
// third coordinate. data: the first level of all of them, then the second level of all, and so on. Copies; trilinear, repeat
RenderImage     Render_MakeArray(int width, int height, int count, int levels, RenderFormat format, const void *data, size_t size);
RenderImage     Render_MakeDataImage(int width, int height, const float *rgba);   // RGBA32F numbers for shaders to read (a shader's sampler2D named data..., read with texelFetch, not filtered, in either stage); nearest, clamp
void            Render_UpdateDataImage(RenderImage image, const float *rgba);   // a data image's new numbers, all of them (the size stays); changes what later draws read, like a storage buffer written by the CPU
RenderImage     Render_MakeCube(int size, const void *rgba);   // six faces one after another (+X -X +Y -Y +Z -Z); NULL: blank
RenderImage     Render_MakeTarget(int width, int height, RenderFormat format);   // with a depth buffer; nearest, clamp
RenderImage     Render_TargetDepth(RenderImage target);        // a target's depth buffer, to read in a shader while another target is drawn (a sampler2D named data..., red = 0 near to 1 far, not linear); freed with the target
bool            Render_TargetFormatOk(RenderFormat format);
void            Render_FreeImage(RenderImage image);
bool            Render_ImageValid(RenderImage image);
unsigned        Render_ImageSerial(RenderImage image);         // a number no other image ever has (ids are used again); 0: no such image
RenderImageInfo Render_ImageInfo(RenderImage image);
RenderImage     Render_WhiteImage(void);                       // 1x1 white
RenderSampling  Render_GetSampling(RenderImage image);
void            Render_SetSampling(RenderImage image, RenderSampling s);
bool            Render_GenMipmaps(RenderImage image);          // a 2D image, not a target
bool            Render_UpdateImage(RenderImage image, int x, int y, int w, int h, const void *rgba);
unsigned char  *Render_ReadImage(RenderImage image);           // RGBA8 rows, top first (free them); 2D RGBA8 only
unsigned char  *Render_ReadScreen(int width, int height);      // the back buffer, top first, opaque (free them)
// Draws an image into the current target's pixels (its own projection, no depth test). The
// image's rows are taken as they lie in memory: a render target appears upside down, which is
// how sampler-based UIs (Nuklear) want it.
void            Render_DrawImage(RenderImage image, Rectangle dest, Color tint);
// The image's sokol_gfx view and sampler ids (sg_view, sg_sampler), for UI code that draws it
// with sokol itself. False for an unknown image.
bool            Render_NativeImage(RenderImage image, uint32_t *view, uint32_t *sampler);

// ---------- Buffers ----------
// Index buffers hold uint16. A buffer changed after it was made keeps a CPU copy that streams
// to the GPU each time it is drawn (skinned meshes, terrain edits).

RenderBuffer Render_MakeBuffer(const void *data, int size, bool index);
void         Render_UpdateBuffer(RenderBuffer b, const void *data, int size, int offset);
void         Render_FreeBuffer(RenderBuffer b);

// ---------- Shaders ----------
// Source is GLSL 330 on OpenGL. With Direct3D 11 (RLC_HLSL is defined) it is HLSL shader
// model 5, entry point main: uniforms in cbuffers with a register(bN); vertex inputs are
// struct members named as below, with any semantic; each `Texture2D name : register(tN)` is
// sampled with `SamplerState name_smp : register(sN)`, N from 0 to 13 (there are 14; maps named ...shadowMap
// share the first one's: sample them all with it); matrices are column-major (mul(m, v) is GLSL's
// m * v), no packoffset, no row_major; put SV_Position last in the vertex output.
//
// Vertex inputs by name: vertexPosition (vec3), vertexTexCoord (vec2), vertexNormal (vec3),
// vertexColor (normalized ubyte4), vertexTangent (vec4), vertexTexCoord2 (vec2). Uniforms:
// float, int (and bool), vectors of them, mat4, arrays of these; sampler2D / samplerCube
// (Texture2D / TextureCube). Values are kept with the shader and applied at each draw.

#define RENDER_MAX_IMAGES   16
#define RENDER_IMAGE_LOC    0x4000      // a texture's location: RENDER_IMAGE_LOC + its index

typedef enum { RENDER_ATTR_POSITION, RENDER_ATTR_TEXCOORD, RENDER_ATTR_NORMAL, RENDER_ATTR_COLOR,
               RENDER_ATTR_TANGENT, RENDER_ATTR_TEXCOORD2, RENDER_ATTR_BONES, RENDER_ATTR_WEIGHTS, RENDER_ATTR_COUNT } RenderAttr;
#define RENDER_MESH_ATTRS RENDER_ATTR_BONES   // the attributes every mesh has (raylib's Mesh.vboId[0..5]); bones and weights are Mesh.vboId[7] and [8], when it is skinned on the GPU

// Uniforms each draw sets, found by these names unless set otherwise: mvp, matView,
// matProjection, matModel, matNormal, colDiffuse, (none), texture0 (the main texture)
typedef enum { RENDER_ROLE_MVP, RENDER_ROLE_VIEW, RENDER_ROLE_PROJECTION, RENDER_ROLE_MODEL,
               RENDER_ROLE_NORMAL, RENDER_ROLE_DIFFUSE, RENDER_ROLE_SPECULAR, RENDER_ROLE_TEXTURE,
               RENDER_ROLE_COUNT } RenderRole;

RenderShader Render_LoadShader(const char *vs, const char *fs);   // {0} on failure (logged)
void         Render_FreeShader(RenderShader s);
bool         Render_ShaderValid(RenderShader s);
int          Render_ShaderLocation(RenderShader s, const char *name);   // -1 if absent
bool         Render_ShaderHasAttr(RenderShader s, RenderAttr a);
void         Render_SetUniform(RenderShader s, int loc, const void *value, int bytes);   // tightly packed
void         Render_SetUniformImage(RenderShader s, int loc, RenderImage image);
void         Render_SetRole(RenderShader s, RenderRole role, int loc);   // -1: none
int          Render_Role(RenderShader s, RenderRole role);

// ---------- Drawing ----------

typedef struct {
    RenderShader shader;
    RenderBuffer attrs[RENDER_ATTR_COUNT];   // by attribute; a missing one reads a constant
                                             // (0, normal 0 0 1, colour white, tangent 1 0 0 1)
    RenderBuffer indices;                    // {0}: not indexed
    int count;                               // indices, or vertices
    int instances;                           // how many times to draw it (0: once); the shader reads gl_InstanceID /
                                             // SV_InstanceID and picks its own matrix from a uniform array
    uint32_t instance_attrs;                 // bit (1 << RenderAttr) for each attribute whose buffer holds one value per instance (a
                                             // per-instance buffer: tint, offset, a matrix in rows over several attributes); read with the
                                             // same names as a mesh's attributes. Needs instances > 1
    Matrix model;
    const float *diffuse, *specular;         // RGBA 0..1 for those roles; NULL leaves them
    RenderImage images[RENDER_MAX_IMAGES];   // per texture index; {0}: what the shader was
                                             // given (Render_SetUniformImage), else white
} RenderDraw;

// A mesh, with the current view, projection, target and state
void Render_Draw(const RenderDraw *d);

// What Render_Draw was given, counted by phase (a number 0..7 the caller sets; 0 at the start). For finding out where a frame's
// drawing goes: draw calls and triangles (copies counted).
typedef struct { long draws, triangles; } RenderPhaseStats;
void             Render_SetPhase(int phase);
RenderPhaseStats Render_PhaseStats(int phase);
void             Render_ResetPhaseStats(void);

// The immediate batch: lines and triangles in the current view, projection and state,
// recorded and drawn in order with the meshes (on flush, before a mesh, at the pass's end).
typedef struct { float x, y, z, u, v; uint8_t r, g, b, a; } RenderVertex;
typedef enum { RENDER_LINES, RENDER_TRIANGLES } RenderPrim;

void     Render_Vertices(RenderPrim prim, RenderImage image, const RenderVertex *v, int n);   // {0} image: white
void     Render_SetBatchShader(RenderShader s);   // {0}: the built-in one (texture * vertex colour)
uint32_t Render_FlushCount(void);                 // goes up each time the batch is drawn

#endif
