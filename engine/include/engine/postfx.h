#ifndef ENGINE_POSTFX_H
#define ENGINE_POSTFX_H
// Post-processing: a PostFx component on any entity (the main camera's, else the first found)
// sets how the finished picture is treated: exposure, tone mapping, bloom, vignette, ambient
// occlusion, depth of field, and
// the distance fog the lit shaders apply. That fixed set is the built-in part.
//
// On top of it, a PostEffect component (any entity) adds one more pass to a chain that runs on
// the finished picture, in order (its `order`, then creation): colour grading, blur, sharpen,
// pixelate, chromatic aberration, film grain, or a Custom shader of your own (a text file; see
// PostEffect_ShaderHelp). The chain needs no PostFx: with only effects, the picture is
// not tone mapped.
//
// Ambient occlusion is worked out in the middle of Scene_Draw, when the solid models are drawn and
// water, glass and particles are not, so it lies under those. A Custom effect can read how far
// each pixel is with scene_depth(uv).
//
// Screen reflections are drawn by the lit shaders, from the picture of the frame before.
//
// The scene is drawn into a high-range (16-bit float) image, then PostFx_End runs the
// passes and writes the result to the target PostFx_Begin was called on. Fog is not a
// pass: Scene_Lighting hands it to the lit shaders (terrain, models), so it needs no
// extra image and works the same with every backend.
#include "engine/ecs.h"
#include "engine/reflect.h"
#include "engine/render.h"
#include <raylib.h>

typedef enum { TONEMAP_NONE, TONEMAP_REINHARD, TONEMAP_ACES, TONEMAP_FILMIC } Tonemap;
// Smooth edges. The scene's own image has no multisampling, so this takes its place.
//   Auto      Edges, or None with a flat (orthographic) camera, whose sprites should stay crisp
//   Edges     finds edges in the finished picture and softens them: cheap
//   Temporal  puts together several frames, each drawn a part of a pixel further: also calms fine detail that flickers
typedef enum { ANTIALIAS_AUTO, ANTIALIAS_NONE, ANTIALIAS_EDGES, ANTIALIAS_TEMPORAL } Antialiasing;

typedef struct {
    bool    enabled;              // off: as if the component were not there
    float   exposure;             // multiplies the picture before bloom and tone mapping
    int32_t tonemap;              // Tonemap
    int32_t antialiasing;         // Antialiasing
    bool    bloom;
    float   bloom_threshold;      // how bright (0..) a pixel must be to glow
    float   bloom_softness;       // 0..1: how gently the threshold fades in
    float   bloom_intensity;
    int32_t bloom_levels;         // 1..6: more levels, a wider glow
    bool    vignette;
    float   vignette_intensity;   // 0..1: how dark the corners get
    float   vignette_smoothness;  // 0..1: how far in the darkening reaches
    bool    fog;
    bool    fog_sky_color;        // the Sky's colour; else fog_color
    Color   fog_color;
    float   fog_density;          // exponential: 0.001 is a light haze over a kilometre
    float   fog_start;            // metres before the fog begins
    bool    occlusion;            // ambient occlusion: creases and where things touch get darker
    float   occlusion_radius;     // metres
    float   occlusion_intensity;
    bool    focus;                // depth of field: what is not at the focus distance is blurred
    Entity  focus_on;             // the focus follows this entity; ENTITY_NULL: focus_distance
    float   focus_distance;       // metres from the camera
    float   focus_range;          // metres around the focus that stay sharp
    float   focus_falloff;        // metres from there to the full blur
    float   focus_blur;           // the full blur's radius, in pixels of a 1080-line picture
    bool    screen_reflections;   // smooth surfaces reflect what is on the screen
    float   reflection_reach;     // metres a reflected ray goes
    bool    sun_rays;             // light shafts from the Directional light past what stands before it
    float   sun_rays_intensity;
    float   sun_rays_length;      // 0..1: of the way to the sun on the screen
    bool    motion_blur;          // the camera's and moving models' motion, smeared
    float   motion_blur_amount;   // 0..1: how much of a frame's motion shows (0.5: a film camera's shutter)
    bool    mist;                 // volumetric fog (mist.h): light shows in the air. The nearer part of the scene; fog is for the far part
    Color   mist_color;
    float   mist_density;         // 0.02: a light mist; 0.2: a few metres of sight
    float   mist_light;           // how strongly the sun, the sky and lamps light it
    float   mist_glow;            // -0.9..0.9: 0 scatters evenly, more: brighter towards a light
    float   mist_ground;          // world height it lies on
    float   mist_height;          // metres above that in which it thins out; 0: the same at every height
    float   mist_distance;        // metres from the camera it is drawn for
    float   mist_patches;         // 0..1: how uneven it is
    float   mist_drift;           // metres a second the patches move
    bool    auto_exposure;        // the picture adapts: dark places get brighter, bright ones darker (exposure still multiplies it)
    float   auto_exposure_level;  // 0..1: the brightness the middle of the picture is brought to
    float   auto_exposure_min;    // it multiplies the picture by at least and at most this
    float   auto_exposure_max;
    float   auto_exposure_speed;  // how fast: 1 takes about 3 seconds from dark to light, and longer the other way
    char    lut[256];             // colour lookup table: a .cube file or a picture of one, applied after tone mapping
    float   lut_amount;           // 0..1
    bool    flares;               // lens flares: the sun, and lamps whose Light has a Flare
    float   flares_intensity;
    float   flares_ghosts;        // the discs across the picture
    float   flares_streak;        // a line of light to both sides, as wide film lenses give
} CPostFx;

extern EB_DATA const TypeInfo CPostFxType;

// An effect area: with this beside them, an entity's PostFx and PostEffect only apply while the camera is in the box, coming in
// over `blend` metres. Numbers and colours are mixed with those of the scene's PostFx (or of the areas under it); what cannot
// be mixed (which entity is in focus) changes half-way.
typedef struct {
    Vector3 size;                 // metres, around the entity, turned and scaled with it
    float   blend;
    int32_t order;                // where areas overlap the higher one lies over the lower
} CPostFxArea;

extern EB_DATA const TypeInfo CPostFxAreaType;

// 0..1: how much of what is on this entity applies now (1 if it has no PostFxArea)
float PostFx_AreaWeight(const World *world, Entity entity);
// Where the eye is for areas, if it is not the scene's main camera (the editor's own view). NULL: the main camera
void PostFx_LookFrom(const Vector3 *eye);

typedef enum {
    POSTEFFECT_GRADE,        // saturation, contrast, brightness, tint
    POSTEFFECT_BLUR,         // radius in pixels
    POSTEFFECT_SHARPEN,      // amount of edge contrast
    POSTEFFECT_PIXELATE,     // radius = the size of a block in pixels
    POSTEFFECT_CHROMATIC,    // radius = the colour fringe in pixels, growing to the corners
    POSTEFFECT_GRAIN,        // film grain; radius = grain size in pixels
    POSTEFFECT_CUSTOM,       // `shader`: a file with `float4 effect(float2 uv)`
    POSTEFFECT_KINDS
} PostEffectKind;

// One pass of the chain. An entity with this (and no PostFx) is enough.
typedef struct {
    bool    enabled;
    int32_t kind;            // PostEffectKind
    int32_t order;           // lower runs first; equal: the older entity first
    float   amount;          // 0..1: how much of the effect replaces the picture (1: all of it)
    float   radius;          // pixels (meaning depends on kind)
    float   saturation;      // Grade: 1 = unchanged
    float   contrast;        // Grade
    float   brightness;      // Grade: added, -1..1
    Color   tint;            // Grade: multiplies the colour
    char    shader[256];     // Custom: path of the shader file in the project
    float   params[4];       // Custom: the file's p.x p.y p.z p.w
} CPostEffect;

extern EB_DATA const TypeInfo CPostEffectType;

// The PostEffects that apply, in the order they run (at most max; returns how many).
// Entities with the component switched off, and areas the eye is not in, are left out.
int PostFx_Chain(const World *world, Entity *out, int max);
// Where Custom shader paths are relative to (the project folder). Set it before PostFx_Begin.
void PostFx_SetRoot(const char *root);
// What a Custom shader file is written as (for the editor's help and the docs)
const char *PostEffect_ShaderHelp(void);

// The scene's PostFx (NULL if none, or it is switched off), without the areas'
const CPostFx *PostFx_Find(const World *world);
// Whether p changes the picture itself (tone mapping, exposure, bloom, vignette,
// occlusion, focus, reflections, sun rays, motion blur, mist): the image-space passes. Fog alone needs none.
bool PostFx_NeedsPasses(const CPostFx *p);

// Hands the fog (colour, density, start) to the shaders; with no PostFx, or its fog off,
// leaves what the caller set. Scene_Lighting calls this after the sky.
void PostFx_ApplyFog(const World *world);

// Around a frame's 3D drawing. Begin first, before the target is cleared or anything is
// drawn: it sends the scene to a high-range image (returns true), or does nothing and
// returns false when w has no passes to run (no PostFx that changes the picture, and no PostEffect). End (only if Begin returned true) runs the
// passes and draws the result into the target Begin was called on, whose depth is then
// clear: what is drawn after (tool gizmos, a HUD) lands over the processed picture.
bool PostFx_Begin(const World *world);
void PostFx_End(void);
// The picture of the solid things, before water and anything see-through, with each pixel's distance in metres in its alpha (the
// sky: 60000). For draw hooks (hooks.h) from DRAW_AFTER_SOLIDS on. Asking makes the next frames keep it: id 0 until then, and
// where there is no such picture (a reflection probe, a preview). Its texture rows lie as the target's do.
RenderImage PostFx_Behind(void);
// Off: no depth of field and motion blur, whatever the component says (the editor's own camera is not the game's)
void PostFx_AllowLens(bool allow);
// Bytes the effects' scratch images hold right now. They are shared between effects, and one that goes unused for
// about 90 frames is freed, so this falls to nothing when the effects are switched off
size_t PostFx_ScratchBytes(void);
// Frees the images and shaders (the GPU is about to go)
void PostFx_Unload(void);

// The tone curves, on the CPU (the shader's twin; tests and tools use them)
float PostFx_Tonemap(int32_t kind, float x);
#endif
