#ifndef ENGINE_SPRITE2D_H
#define ENGINE_SPRITE2D_H
#include <stdbool.h>
#include <stdint.h>
#include <raylib.h>
#include "engine/script_bind.h"
#include "engine/ecs.h"
#include "engine/reflect.h"

// 2D: flat pictures (Sprite) and a camera that looks straight at them (Camera2D), in the
// same world as everything 3D. A sprite lies in its entity's XY plane, x right and y up,
// and follows its Transform (position, rotation, scale), so parents, scripts and physics
// move it like any other entity. Scene_Draw (scene_render.h) draws the sprites after the
// models, so a game that draws its scene needs nothing more.
//
// Size in the world is the picture's size in pixels / pixels_per_unit.
//
// Drawing order: by layer, then order, then (with y_sort) higher up first, so what stands
// lower on the screen is in front, then by z, further first.

typedef struct {
    char    texture[128];        // an image file (PNG ...), relative to the project
    Color   tint;
    Vector4 region;              // x, y, width, height in the image's pixels; width 0 = all of it
    Vector2 origin;              // the point of the picture that sits on the entity: 0,0 bottom left, 1,1 top right
    float   pixels_per_unit;
    bool    flip_x, flip_y;
    int32_t layer, order;
    bool    y_sort;
    bool    smooth;              // filtered when scaled; off keeps pixel art sharp
    int32_t columns, rows;       // the picture (or region) cut into a grid of frames
    int32_t frame;               // which one is shown: 0 top left, then along the row
} CSprite;

// Plays a clip of a sprite sheet on its entity's Sprite: each frame it sets the Sprite's
// texture, columns, rows and frame. Entity scripts hear the clip's events as
// on_animation_event(self, name), and on_animation_end(self, clip) when a clip that does
// not loop gets to its end.
typedef struct {
    char  sheet[128];            // a .sheet file, relative to the project
    char  clip[64];              // "" = the sheet's first clip
    float speed;
    bool  playing;
    float time;                  // into the clip, seconds (not saved)
    int32_t position;            // the step of the clip shown, -1 = not begun (not saved)
    char  current[64];           // the clip 'time' belongs to (not saved)
    bool  finished;              // (not saved)
} CSpriteAnimator;

// A camera for 2D: looks along -Z at its entity's x, y, and shows 'height' world units from
// top to bottom (divided by zoom). Its Transform's rotation about z turns the view. A
// Camera2D marked main is used instead of any Camera (Scene_MainCamera).
typedef struct {
    float height, zoom;
    float pixels_per_unit;       // of the art, for pixel_snap
    bool  pixel_snap;            // whole screen pixels per art pixel, and positions kept on the art's pixels
    bool  main;
    Entity follow;               // moves to this entity each frame (none: stays where it is put)
    Vector2 follow_offset;       // from the followed entity to where the camera looks
    float smoothing;             // how quickly it catches up, about 1/seconds; 0 = at once
    Vector4 limits;              // left, bottom, right, top the view stays inside; right <= left = none
    float shake, shake_time, shake_length;       // what is left of a shake (not saved)
    Vector2 shake_offset;                        // (not saved)
} CCamera2D;

// Something further away (factor below 1) or nearer (above 1) than the world it is drawn
// in: it moves across the view that many times as fast as the world. 0 stays fixed on the
// screen. It shifts only how the Sprite or TileMap on the same entity is drawn.
typedef struct { Vector2 factor; } CParallax;

extern EB_DATA const TypeInfo CSpriteType, CCamera2DType, CSpriteAnimatorType, CParallaxType;

// Moves cameras that follow something, and their shakes, on by dt. The game runtime calls this.
void Camera2D_Update(World *world, float dt);
EB_SCRIPT void Camera2D_Shake(World *world, Entity camera, float strength, float seconds);  // strength: world units
// Where a parallax entity is drawn from, seen from a camera at 'camera'
Matrix Parallax_Apply(const World *world, Entity entity, Matrix matrix, Vector2 camera);

// ---------- Sprite sheets ----------
// A .sheet file (JSON): a picture cut into a grid, and named clips of its frames.
//   { "texture": "assets/sprites/hero.png", "columns": 4, "rows": 2,
//     "clips": [ { "name": "walk", "frames": [0, 1, 2, 3], "fps": 8, "loop": true,
//                  "events": [ { "at": 1, "name": "step" } ] } ] }
// "at" counts the clip's own steps from 0.

#define SHEET_CLIPS  32
#define SHEET_FRAMES 128
#define SHEET_EVENTS 16

typedef struct { int at; char name[48]; } SpriteEvent;
typedef struct {
    char  name[64];
    int   frames[SHEET_FRAMES], frame_count;
    float fps;
    bool  loop;
    SpriteEvent events[SHEET_EVENTS];
    int   event_count;
} SpriteClip;
typedef struct {
    char texture[128];
    int  columns, rows;
    SpriteClip clips[SHEET_CLIPS];
    int  clip_count;
} SpriteSheet;

bool SpriteSheet_Load(SpriteSheet *sheet, const char *path);    // false (logged) if it cannot be read
bool SpriteSheet_Save(const SpriteSheet *sheet, const char *path);
int  SpriteSheet_Clip(const SpriteSheet *sheet, const char *name);   // "" = the first; -1 if there is none

// What happened on an entity's animator: an event of its clip, or (end) the clip finishing
typedef void (*SpriteEventFn)(Entity entity, const char *name, bool end, void *user);
// Moves every playing SpriteAnimator on by dt and sets its Sprite. The callbacks come after
// all of them have moved, so they may change the world. The game runtime calls this.
void SpriteAnimators_Update(World *world, const char *root, float dt, SpriteEventFn fn, void *user);

// Plays a clip from its start ("" = the sheet's first). Asking for the clip already playing
// changes nothing. False if the entity has no SpriteAnimator.
EB_SCRIPT bool SpriteAnimator_Play(World *world, Entity entity, const char *clip);
EB_SCRIPT bool SpriteAnimator_Finished(const World *world, Entity entity);   // a clip that does not loop is at its end


// The Camera2D that would be used: one marked main if there is one, else any.
// ENTITY_NULL if the world has none. out_camera may be NULL.
Entity Camera2D_Find(const World *world, const CCamera2D **out_camera);
// The view from a Camera2D placed by 'matrix', on a screen screen_w x screen_h pixels
// (0 = unknown: no pixel snapping). An orthographic raylib camera, far enough back that
// everything up to z +90 is in front of it.
#define CAMERA2D_DISTANCE 100.0f
Camera3D Camera2D_View(const CCamera2D *camera, Matrix matrix, int screen_w, int screen_h);

// The sprite's four corners in the world, top left, bottom left, bottom right, top right
// of the picture as drawn, and their texture coordinates. tex_w, tex_h: the image's size.
// snap: a pixel size in world units the position is rounded to, 0 = none.
typedef struct { Vector3 pos[4]; Vector2 uv[4]; } SpriteQuad;
SpriteQuad Sprite_Quad(const CSprite *sprite, Matrix matrix, int tex_w, int tex_h, float snap);

// The corners of e's sprite as it is drawn, for picking and framing. False if it has none
// (no Sprite, or no picture named). With gpu false the image is not loaded: its region, or
// else one world unit, stands for its size.
bool Sprite_EntityQuad(const World *world, Entity entity, const char *root, bool gpu, SpriteQuad *out);

typedef struct { int32_t layer, order; float y, z; Entity entity; } SpriteSortKey;
SpriteSortKey Sprite_SortKey(const CSprite *sprite, Matrix matrix, Entity entity);
int           Sprite_Compare(const void *a, const void *b);    // for qsort: what is drawn first is less

// Draws every entity with a Sprite and a WorldTransform, in the current 3D view, those out
// of sight skipped. root: the project folder. Scene_Draw calls this; returns how many.
int  Sprites_Draw(const World *world, const char *root);
void Sprites_ReloadChanged(void);    // images that changed on disk
void Sprites_Clear(void);            // unloads them all

#endif
