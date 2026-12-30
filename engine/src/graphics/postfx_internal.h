#ifndef ENGINE_POSTFX_INTERNAL_H
#define ENGINE_POSTFX_INTERNAL_H
// Between postfx.c (the frame and its passes) and postfx_depth.c (the passes that read how far
// away things are: ambient occlusion, depth of field).
#include "engine/postfx.h"
#include "engine/render.h"

// A full-target quad of src through sh (postfx.c)
void postfx_quad(RenderShader sh, RenderImage src, uint8_t blend);

// Called by scene_render.c. Solids: the solid models and the ground are drawn, water and
// see-through things are not. ViewModels: just before the depth is cleared for first-person arms.
// Both do nothing outside PostFx_Begin/End.
void PostFx_Solids(const World *world);
void PostFx_ViewModels(void);

typedef struct { RenderImage scene; int w, h; RenderFormat format; Matrix projection; } DepthFrame;

// The distance of every pixel in metres (red; the sky is DEPTH_FX_SKY), read from the scene's depth
RenderImage DepthFx_Distance(const DepthFrame *f);
// Marks what is in the depth now as first-person arms: distance -1, which no effect touches
void DepthFx_MaskViewModels(const DepthFrame *f);
// Darkens the scene image's creases. Leaves another target set.
void DepthFx_Occlusion(const DepthFrame *f, const CPostFx *fx);
// The scene image with what is out of focus blurred (id 0: could not); focus: metres
RenderImage DepthFx_Focus(const DepthFrame *f, const CPostFx *fx, float focus);
void DepthFx_FreeImages(void);
void DepthFx_Unload(void);
#endif
