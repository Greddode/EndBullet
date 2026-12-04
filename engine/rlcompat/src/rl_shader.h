#ifndef RL_SHADER_H
#define RL_SHADER_H
// Shaders (rl_shader.c), as the mesh drawing in rl_mesh.c uses them.
#include "rl_gfx.h"

#define MAX_UNIFORMS     128
#define MAX_SAMPLERS     12
#define MAX_ATTRS        6
#define SAMPLER_LOC      0x4000           // sampler k has location SAMPLER_LOC + k
#define MAX_SHADER_PIPES 32

typedef struct {
    char name[64];
    sg_uniform_type type;
    int count, offset, size, block;       // offset: into the shader's blob
    int elem, stride;                     // one element's bytes, and from one element to the next
    int twin;                             // the same name in the other HLSL stage's cbuffer, or -1
} Uniform;

typedef struct { uint64_t key; sg_pipeline pip; } ShaderPipe;

typedef struct {
    bool used;
    sg_shader shd;
    Uniform u[MAX_UNIFORMS];
    int nu;
    char samplers[MAX_SAMPLERS][64];
    unsigned sampler_tex[MAX_SAMPLERS];   // SetShaderValueTexture
    sg_shader_stage sampler_stage[MAX_SAMPLERS];
    bool sampler_cube[MAX_SAMPLERS];      // samplerCube / TextureCube
    int sampler_map[MAX_SAMPLERS];        // the material map it samples (SetShaderValue with SHADER_UNIFORM_SAMPLER2D), or -1
    int sampler_reg[MAX_SAMPLERS];        // HLSL: Texture2D at register tN, its SamplerState at sN
    int ns;
    int semantic[MAX_ATTRS];              // sokol attribute i reads raylib attribute semantic[i]
    char sem_name[MAX_ATTRS][32];         // HLSL: its semantic, as written
    int sem_index[MAX_ATTRS];
    int na;
    unsigned char *blob;                  // uniform values, block after block
    int nblocks, block_off[SG_MAX_UNIFORMBLOCK_BINDSLOTS], block_size[SG_MAX_UNIFORMBLOCK_BINDSLOTS];
    sg_shader_stage block_stage[SG_MAX_UNIFORMBLOCK_BINDSLOTS];
    int block_reg[SG_MAX_UNIFORMBLOCK_BINDSLOTS];
    ShaderPipe pipes[MAX_SHADER_PIPES];
    int npipes;
} Shd;

extern const sg_vertex_format RLC_ATTR_FORMATS[MAX_ATTRS];

Shd *rlc_shader(unsigned id);
Shd *rlc_shader_default(int **locs);
unsigned rlc_shader_texture(const Shd *s, int k, unsigned want);   // want, or white of the sampler's kind if it does not fit
void rlc_shader_put(Shd *s, int loc, const void *value, int bytes);   // a uniform's value (bytes: tightly packed)
void rlc_shader_init(void);
void rlc_shader_shutdown(void);

#endif
