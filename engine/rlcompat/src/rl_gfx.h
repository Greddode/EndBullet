#ifndef RL_GFX_H
#define RL_GFX_H
// Shared by the compatibility layer's drawing files (rl_gfx.c, rl_rlgl.c, rl_texture.c...).
#include "rl_internal.h"
#include "sokol_gfx.h"

// --- rl_texture.c: raylib texture ids name slots in a table of sokol images ---
typedef struct {
    bool used;
    int width, height, mipmaps;
    sg_image image;
    sg_view view;                       // for sampling
    sg_sampler sampler;                 // made again when the filter or wrap changes
    sg_filter min_filter, mag_filter, mip_filter;
    sg_wrap wrap_u, wrap_v;
    int anisotropy;
    unsigned char *pending;             // RGBA8 pixels not on the GPU yet (see rlc_texture_ready)
    bool want_mipmaps;
    bool cube;                          // a cubemap (six RGBA8 faces, on the GPU from the start)
    // render targets
    bool target;
    sg_pixel_format format;             // a render texture's colour format (0: RGBA8)
    sg_image depth;
    sg_view color_att, depth_att;
} RlcTexture;

RlcTexture *rlc_texture(unsigned id);           // NULL for an unknown id
bool rlc_texture_ready(unsigned id);            // puts pending pixels on the GPU
unsigned rlc_white_cube(void);                 // a white cubemap, for cube samplers given none
unsigned rlc_white_texture(void);               // the 1x1 white texture (rlGetTextureIdDefault)
void rlc_textures_init(void);
void rlc_textures_shutdown(void);

// --- rl_gfx.c: the render pass for the screen or the bound render texture ---
typedef struct {
    int width, height, sample_count;
    sg_pixel_format color, depth;
    bool flipped;                               // D3D11 render texture: drawn upside down (see rl_gfx.c)
} RlcTarget;

void rlc_pass_ensure(void);                     // begins the current target's pass if needed
RlcTarget rlc_pass_target(void);
Matrix rlc_clip(Matrix m, RlcTarget t);          // a projection (or mvp) for the backend's clip space

// --- rl_rlgl.c: the immediate-mode batch (raylib's rlgl) ---
void rlc_batch_init(void);
void rlc_batch_shutdown(void);
bool rlc_batch_pending(void);                   // vertices waiting to be drawn
void rlc_batch_frame_end(void);                 // after sg_commit: the transient buffers are free again
Matrix rlc_matrix_mvp(void);                    // modelview * projection, as raylib multiplies
bool rlc_state_depth_test(void);
bool rlc_state_depth_write(void);
int rlc_state_cull(void);                        // 0: none, 1: back faces, 2: front faces
bool rlc_state_wire(void);

// rl_blend.c: the current blend state, as a small id for pipeline keys
int rlc_blend_id(void);
sg_blend_state rlc_blend(int id);

// --- rl_mesh.c: meshes and shaders ---
void rlc_mesh_init(void);
void rlc_mesh_shutdown(void);
sg_buffer rlc_mesh_default_attr(int semantic);   // a one-value buffer for a missing attribute
void rlc_mesh_frame_end(void);                  // after sg_commit: the streamed buffers are free again

// rl_font.c: the built-in font, made on first use
void LoadFontDefault(void);
void UnloadFontDefault(void);

// rl_sokol.c: GL only for now
void rlc_platform_wire(bool on);                // polygon fill mode lines
bool rlc_platform_read_texture(sg_image img, int w, int h, unsigned char *rgba);
bool rlc_platform_read_screen(int w, int h, unsigned char *rgba);   // top row first

#endif
