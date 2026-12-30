#ifndef RENDER_INTERNAL_H
#define RENDER_INTERNAL_H
// Shared by eb_render's files (see engine/include/engine/render.h).
#include "engine/render.h"
#include "sokol_gfx.h"
#include "render_gpu.h"

#define R_LOG(level, ...) Render_Log(level, __VA_ARGS__)

// --- render.c: the target and its pass, state, matrices ---
typedef struct {
    int width, height, sample_count;
    sg_pixel_format color, depth;
    bool flipped;                       // D3D11 render target: drawn upside down (see r_clip)
} RTarget;

RTarget r_target(void);
void    r_pass_ensure(void);            // begins the current target's pass if needed
Matrix  r_clip(Matrix m, RTarget t);     // a projection (or mvp) for the backend's clip space
const RenderState *r_state(void);

// --- render_image.c ---
typedef struct {
    bool used;
    unsigned serial;                    // no other image had it
    int width, height, mipmaps;
    sg_image image;
    sg_view view;                       // for sampling
    sg_sampler sampler;                 // made again when the sampling changes
    RenderSampling sampling;
    unsigned char *pending;             // RGBA8 pixels not on the GPU yet (see r_image_ready)
    bool want_mipmaps;
    bool cube, array;                   // array: Render_MakeArray
    bool data;                          // RGBA32F numbers (Render_MakeDataImage)
    bool target;
    bool picture;                       // Render_MakePicture: made once, maybe compressed
    sg_pixel_format format;             // a target's colour format, or a picture's
    sg_image depth;
    sg_view color_att, depth_att;
    uint32_t depth_image;               // the image that Render_TargetDepth gave out for it, or 0
} RImage;

RImage  *r_image(uint32_t id);          // NULL for an unknown id
bool     r_image_ready(uint32_t id);    // puts pending pixels on the GPU
uint32_t r_white(void);
uint32_t r_white_cube(void);
uint32_t r_white_array(void);
void     r_images_init(void);
void     r_images_shutdown(void);

// --- render_buffer.c ---
typedef struct {
    bool used;
    sg_buffer buf;
    int size;
    unsigned char *shadow;              // CPU copy of a buffer changed after it was made
} RBuf;

RBuf     *r_buffer(uint32_t id);
sg_buffer r_bindable(RBuf *b);          // the buffer, or a stream of its CPU copy
sg_buffer r_default_attr(int attr);     // one value, stepped per instance, for a missing attribute
void      r_buffers_init(void);
void      r_buffers_shutdown(void);
void      r_buffers_frame_end(void);    // after sg_commit: the streams are free again

// --- render_shader.c ---
#define R_MAX_UNIFORMS 128
#define R_MAX_PIPES    64

typedef struct {
    char name[64];
    sg_uniform_type type;
    int count, offset, size, block;     // offset: into the shader's blob
    int elem, stride;                   // one element's bytes, and from one element to the next
    int twin;                           // the same name in the other HLSL stage's cbuffer, or -1
} RUniform;

typedef struct { uint64_t key; sg_pipeline pip; } RPipe;

typedef struct {
    bool used;
    sg_shader shd;
    RUniform u[R_MAX_UNIFORMS];
    int nu;
    char images[RENDER_MAX_IMAGES][64];
    uint32_t image_val[RENDER_MAX_IMAGES];        // Render_SetUniformImage
    sg_shader_stage image_stage[RENDER_MAX_IMAGES];
    bool image_cube[RENDER_MAX_IMAGES], image_array[RENDER_MAX_IMAGES];
    bool image_data[RENDER_MAX_IMAGES];           // a sampler named data...: unfiltered float numbers
    int image_reg[RENDER_MAX_IMAGES];             // HLSL: Texture2D at register tN
    int image_smp_reg[RENDER_MAX_IMAGES];         // and its SamplerState, NAME_smp, at sN (the same N if it has none)
    int ni;
    int image_smp[RENDER_MAX_IMAGES];             // the sampler slot each image uses: there are fewer (SG_MAX_SAMPLER_BINDSLOTS) than images,
    int nsmp;                                     // so the shadow maps, which are all read the same way, share one
    int attr[RENDER_ATTR_COUNT];                  // sokol attribute i reads RenderAttr attr[i]
    char sem_name[RENDER_ATTR_COUNT][32];         // HLSL: its semantic, as written
    int sem_index[RENDER_ATTR_COUNT];
    int na;
    unsigned char *blob;                          // uniform values, block after block
    int nblocks, block_off[SG_MAX_UNIFORMBLOCK_BINDSLOTS], block_size[SG_MAX_UNIFORMBLOCK_BINDSLOTS];
    sg_shader_stage block_stage[SG_MAX_UNIFORMBLOCK_BINDSLOTS];
    int block_reg[SG_MAX_UNIFORMBLOCK_BINDSLOTS];
    int role[RENDER_ROLE_COUNT];
    RPipe pipes[R_MAX_PIPES];
    int npipes;
} RShader;

extern const sg_vertex_format R_ATTR_FORMATS[RENDER_ATTR_COUNT];
RShader *r_shader(uint32_t id);
uint32_t r_shader_image(const RShader *s, int k, uint32_t want);   // want, or white of the texture's kind
void     r_shader_put(RShader *s, int loc, const void *value, int bytes);
void     r_shaders_shutdown(void);

// --- render_draw.c ---
// The pipeline for a shader, state and target. batch: the batch's interleaved vertices (see
// render_batch.c); missing: attributes read from r_default_attr (bits by RenderAttr).
sg_pipeline r_pipeline(RShader *s, const RenderState *st, RTarget t, bool batch, bool lines, unsigned missing, bool indexed, unsigned per_instance);
// Sets the matrix roles, and applies the shader's uniform blocks
// Far from the origin a model's position and the view's translation are both big, and their sum
// (what the mvp holds) loses millimetres to centimetres. Returns true and fills model_out and
// view_out so the camera sits at the origin: the view keeps its rotation only, the model's
// translation becomes its position minus the camera's, worked out in double. Returns false near
// the origin or for a view that is not a camera (not a plain rotation and translation).
bool   r_view_eye(Matrix view, double eye[3]);       // the camera's position, if it is far enough out to matter
Matrix r_view_without_eye(Matrix view);              // the view's rotation alone
bool r_camera_relative(Matrix model, Matrix view, Matrix *model_out, Matrix *view_out);
void r_apply_uniforms(RShader *s, Matrix model, Matrix view, Matrix projection, RTarget t);

// --- render_blend.c ---
sg_blend_state r_blend(int id);
void r_blends_init(void);

// --- render_batch.c ---
void r_batch_init(void);
void r_batch_shutdown(void);
bool r_batch_pending(void);
void r_batch_flush(void);
void r_batch_dirty(void);               // matrices or state changed: the next vertices start a command
void r_batch_frame_end(void);

#endif
