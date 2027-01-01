#ifndef ENGINE_QUALITY_H
#define ENGINE_QUALITY_H
// Graphics quality: how much of what a scene asks for is drawn, so one game runs on weak and strong computers. A scene
// is made with everything it should have at its best; a level takes things away.
//
// There are four levels, Low, Medium, High and Ultra. A project says what each one means and which one a new player starts
// with on Windows and on Linux (assets/quality.json, edited in the Project panel). Without that file every game starts at
// Ultra, which leaves nothing out. A player's own choice is kept with the key bindings (graphics.cfg).
//
// Headless-safe: nothing here touches the GPU. The renderer looks at Quality_Now() as it draws.
#include "engine/reflect.h"
#include "engine/script_bind.h"
#include <stdbool.h>
#include <stdint.h>

#define QUALITY_FILE "assets/quality.json"

typedef enum { QUALITY_LOW, QUALITY_MEDIUM, QUALITY_HIGH, QUALITY_ULTRA, QUALITY_LEVELS } QualityLevel;

typedef struct {
    float   render_scale;         // 0.25..1: the 3D picture is drawn at this part of the window's width and height, then stretched (the UI stays sharp)
    int32_t shadow_size;          // 512..4096: pixels across each of the sun's shadow maps
    int32_t shadow_cascades;      // 0..3: at most this many maps; 0: the sun casts no shadow
    float   shadow_distance;      // times the Light's own
    int32_t lamp_shadows;         // 0..16: shadow maps for lamps (a spot light takes one, a point light six)
    float   draw_distance;        // times the project's, the models' and the ModelLods' distances
    bool    relief;               // materials' height maps
    bool    bloom;                // the rest: whether a PostFx may use them
    bool    occlusion;
    bool    screen_reflections;
    bool    sun_rays;
    bool    focus;
    bool    motion_blur;
    bool    mist;
    bool    flares;
    int32_t antialiasing;         // 0: none, 1: at most Edges, 2: Temporal too
    int32_t texture_size;         // 0..8192: materials' pictures are at most this many pixels wide and high; 0: as large as they are
    int32_t texture_filter;       // 1..16: how many reads keep a surface sharp that is seen at a slant (floors, roads)
    float   grass;                // 0..1: this share of the tufts of Grass
    bool    texture_streaming;    // materials' pictures are sharp only as far as what shows them needs (material_cache.h)
    int32_t texture_budget;       // 0..16384: MB of picture memory streaming keeps to, the farthest pictures made smaller first; 0: no limit
} GraphicsQuality;
extern EB_DATA const TypeInfo GraphicsQualityType;      // defaults: everything (as Ultra is at first)

// A project's levels
typedef struct {
    GraphicsQuality level[QUALITY_LEVELS];
    int32_t windows, linux_;      // QualityLevel a new player starts with
} QualityLevels;
void Quality_Defaults(QualityLevels *q);                       // the engine's own four, both platforms at Ultra
bool Quality_Load(QualityLevels *q, const char *path);         // a quality.json; false, and the defaults, if there is none
bool Quality_Save(const QualityLevels *q, const char *path);

const GraphicsQuality *Quality_Now(void);                      // what is in force; never NULL
// The levels of the game that starts (path: its quality.json), then the player's choice from cfg ("" or NULL: not kept).
void Quality_Start(const char *path, const char *cfg);
void Quality_Stop(void);                                       // the game ends: keeps the choice, and everything is drawn again
void Quality_Use(const GraphicsQuality *q);                    // draw with this (NULL: everything); the editor's own view

// For the game's options menu. "Low", "Medium", "High", "Ultra", or "Custom" when a setting was changed by itself
EB_SCRIPT const char *Quality_Level(void);
EB_SCRIPT bool  Quality_SetLevel(const char *name);            // false: no such level
// One setting by its name: "render_scale", "shadow_size", "shadow_cascades", "shadow_distance", "lamp_shadows", "draw_distance", and
// 0 or 1 for "relief", "bloom", "occlusion", "screen_reflections", "sun_rays", "focus", "motion_blur", "mist", "flares". "antialiasing" is 0, 1 or 2, "texture_size" pixels (0: no limit), "texture_filter" 1 to 16, "grass" 0 to 1, "texture_streaming" 0 or 1, "texture_budget" MB (0: no limit). Get gives 0 for an unknown name
EB_SCRIPT float Quality_Get(const char *name);
EB_SCRIPT bool  Quality_Set(const char *name, float value);    // false: no such setting. Values out of range are brought into it
EB_SCRIPT void  Quality_Reset(void);                           // back to the level this computer starts with

#endif
