#ifndef ENGINE_POSTFX_INTERNAL_H
#define ENGINE_POSTFX_INTERNAL_H
// Between postfx.c (the frame and its passes) and postfx_depth.c (the passes that read how far
// away things are: ambient occlusion, depth of field).
#include "engine/postfx.h"
#include "engine/render.h"
#include "engine/scene_render.h"

// A full-target quad of src through sh (postfx.c)
void postfx_quad(RenderShader sh, RenderImage src, uint8_t blend);
// The same over part of the target only: pixels from the corner where v is 0 (width 0: all of it)
void postfx_quad_in(RenderShader sh, RenderImage src, uint8_t blend, Rectangle part);

// Called by scene_render.c. Solids: the solid models and the ground are drawn, water and
// see-through things are not. ViewModels: just before the depth is cleared for first-person arms.
// Both do nothing outside PostFx_Begin/End.
void PostFx_Solids(const World *world, ModelCache *models);
void PostFx_ViewModels(void);
// The distance of what is drawn so far (id 0: this is not the frame's scene); the target and camera stay
RenderImage postfx_distance_now(const World *world);

// What applies where the eye is (postfx_area.c). Between two areas the picture is made with both curves and both tables
typedef struct {
    CPostFx fx;
    int32_t tonemap2;
    float   tonemap_t;               // how much of tonemap2
    char    lut2[256];
    float   lut2_amount;
    float   auto_strength;           // 0..1
} PostLook;
bool postfx_look(const World *world, PostLook *look);     // false: there is no PostFx, and look is what leaves the picture alone
void postfx_lay_over(PostLook *look, const CPostFx *area, float weight);

// postfx_lut.c: the table in a file, a strip of size squares side by side (id 0: none)
RenderImage postfx_lut(const char *root, const char *path, int *size);
void postfx_lut_unload(void);
unsigned char *postfx_lut_cube(const char *text, int *size, const char **why);                       // RGBA8 strip (free it); NULL: why not
unsigned char *postfx_lut_picture(const unsigned char *rgba, int w, int h, int *size);

typedef struct { RenderImage scene; int w, h; RenderFormat format; Matrix projection; } DepthFrame;

// The distance of every pixel in metres (red; the sky is DEPTH_FX_SKY), read from the scene's depth
RenderImage DepthFx_Distance(const DepthFrame *f);
// Marks what is in the depth now as first-person arms: distance -1, which no effect touches
void DepthFx_MaskViewModels(const DepthFrame *f);
// A copy of the scene image with the distance in its alpha
RenderImage DepthFx_Behind(const DepthFrame *f);
// Darkens the scene image's creases. Leaves another target set.
void DepthFx_Occlusion(const DepthFrame *f, const CPostFx *fx);
// image with what is out of focus blurred (id 0: could not); focus: metres
RenderImage DepthFx_Focus(const DepthFrame *f, const CPostFx *fx, RenderImage image, float focus);
// The last frame's picture for reflections: the scene image and its distance, into the atlas (environment.h)
void DepthFx_Keep(const DepthFrame *f, Matrix view_projection);
// Volumetric fog, laid on the scene image
void DepthFx_Mist(const DepthFrame *f, const CPostFx *fx, Matrix view, const World *world);
// mist.c: its light (colour) and what comes through it (alpha) into target, w x h; false: there is none
bool mist_draw(const DepthFrame *f, const CPostFx *fx, RenderImage target, int w, int h, RenderImage distance, Matrix view, const World *world);
void mist_unload(void);
// Shafts of the sun's light, added to image; to_sun: towards it
void DepthFx_SunRays(const DepthFrame *f, const CPostFx *fx, RenderImage image, Matrix view, Vector3 to_sun, Vector3 color);
// How each pixel moved since the frame seen with before (that frame's view and projection), for the two below; false: could not
bool DepthFx_Velocity(const DepthFrame *f, Matrix view, Matrix before, const World *world, ModelCache *models);
// image smeared along that
RenderImage DepthFx_Motion(const DepthFrame *f, const CPostFx *fx, RenderImage image);
// Temporal anti-aliasing: image, drawn with everything moved by shift, laid over what the frames before left. moved: DepthFx_Velocity
// knows how it got here; else the picture starts anew. The result is the next frame's: do not draw onto it
RenderImage DepthFx_Resolve(const DepthFrame *f, RenderImage image, Vector2 shift, bool moved);

// scene_render.c: every model in view that moved since the last call, drawn with s: nowMvp and beforeMvp are its matrices
// in the two frames. Remembers where everything is for the next call. forget: only remembers.
void scene_draw_moved(const World *world, ModelCache *c, RenderShader s, Matrix now, Matrix before, bool forget);
// postfx_flare.c: the light of all flares, to be added to the picture (id 0: none)
RenderImage postfx_flares(const DepthFrame *f, const CPostFx *fx, RenderImage distance, Matrix view, const World *world);
void postfx_flares_free_images(void);
void postfx_flares_unload(void);

// Takes the frame's scratch images back (see the pool in postfx_depth.c); call once a frame, after the last pass
void DepthFx_EndFrame(void);
size_t DepthFx_ScratchBytes(void);
void DepthFx_FreeImages(void);
void DepthFx_Unload(void);
#endif
