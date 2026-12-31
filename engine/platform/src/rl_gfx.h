#ifndef RL_GFX_H
#define RL_GFX_H
// Shared by the compatibility layer's drawing files (rl_gfx.c, rl_rlgl.c, rl_texture.c...).
// They keep raylib's rules; the GPU work is eb_render's (engine/include/engine/render.h).
#include "rl_internal.h"
#include "engine/render.h"

// rl_shader.c: raylib's default shader, and what raylib's Shader adds to eb_render's
void rlc_shader_init(void);
void rlc_shader_shutdown(void);
void rlc_shader_roles(Shader s);                 // eb_render's standard uniforms from s.locs
int  rlc_shader_map(unsigned shader, int k);     // the material map texture k reads (SetShaderValue
                                                 // with SHADER_UNIFORM_SAMPLER2D), or -1

// rl_rlgl.c
void rlc_rlgl_init(void);
void rlc_rlgl_reset(void);                       // a new target: the matrix mode is modelview again

// rl_font.c: the built-in font, made on first use
void LoadFontDefault(void);
void UnloadFontDefault(void);

#endif
