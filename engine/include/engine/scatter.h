#ifndef ENGINE_SCATTER_H
#define ENGINE_SCATTER_H
// Scatter: thousands of copies of one model (trees, grass, rocks, props) drawn with
// a few draw calls. A Scatter component names the model and a .scatter file that holds the
// instances (position, turn, size; world space). The instances are not entities, so a forest
// costs memory and a draw call per 128 trees, not a scene full of objects.
//
// Models near the camera are drawn, models beyond cull_distance and outside the view are
// skipped, a chunk (32 m square) at a time. Instances are placed by the editor's scatter
// brush or from Lua (Scatter.fill / Scatter.add), saved with Scatter.save (the editor saves
// them with the scene).
#include "engine/ecs.h"
#include "engine/reflect.h"
#include "engine/script_bind.h"
#include "engine/terrain.h"
#include <raylib.h>
#include <stdbool.h>

// model: the model (path relative to the project); material: a .mat for all its slots, "" = its own
// data: the .scatter file, relative to the project (made when first saved)
// cull_distance: instances further than this are not drawn (0: no limit)
typedef struct {
    char  model[128];
    char  material[128];
    char  data[128];
    float cull_distance;
    char  simpler[128];          // a model with fewer triangles, from simpler_distance on ("": none)
    float simpler_distance;
    float card_distance;         // from here on, flat pictures of the model that turn to the camera (0: never)
    Color tint_a, tint_b;        // each copy gets a colour between these two, times its own
} CScatter;

extern EB_DATA const TypeInfo CScatterType;

typedef struct { float x, y, z, yaw, scale; } ScatterInstance;
typedef struct ScatterSet ScatterSet;

#define SCATTER_CHUNK 32.0f        // metres per side of a culling chunk

// The set a Scatter component uses (loaded when first asked; an empty one if the file is missing).
// root: the project folder ("" or NULL: the one given to Scatter_SetRoot).
ScatterSet *Scatter_Get(const char *root, const char *data_path);
void        Scatter_SetRoot(const char *root);
void        Scatter_FreeAll(void);                                  // forgets every set (a new project)
int         ScatterSet_Count(const ScatterSet *s);
const ScatterInstance *ScatterSet_Items(const ScatterSet *s);
unsigned    ScatterSet_Version(const ScatterSet *s);                // goes up on every change
bool        ScatterSet_Dirty(const ScatterSet *s);
bool        ScatterSet_Save(ScatterSet *s);                         // writes its file; false on failure
int         Scatter_SaveDirty(void);                                // saves every changed set; returns how many

// What a running game changes stays in memory: it is undone when the game stops (the editor's own unsaved copies are as they were).
// ScatterSet_Save in a game keeps the change. For a saved game: the loaded set number i (0 up) if the game changed it; *more: others follow.
void        Scatter_SetPlaying(bool on);
void        Scatter_UndoPlay(void);
ScatterSet *Scatter_PlayChanged(int i, bool *more);

void ScatterSet_Add(ScatterSet *s, ScatterInstance inst);
void ScatterSet_Replace(ScatterSet *s, const ScatterInstance *items, int count);   // all of it (undo)
const char *ScatterSet_Path(const ScatterSet *s);                                  // its file, relative to the project
void ScatterSet_Clear(ScatterSet *s);
int  ScatterSet_Erase(ScatterSet *s, float x, float z, float radius);     // removes the instances within radius (flat); returns how many

// Chunks for drawing: instances sorted by chunk. Valid until the set changes.
typedef struct { int first, count; float min_x, min_y, min_z, max_x, max_y, max_z; } ScatterChunk;
int                 ScatterSet_Chunks(ScatterSet *s, const ScatterChunk **out);
const ScatterInstance *ScatterSet_Sorted(ScatterSet *s);

// Placing by rules. density: instances per 100 square metres. min_spacing: no two closer than this
// (0: none). slope: the steepest ground, degrees. min_height..max_height: the ground heights allowed in metres
// (both 0, or max not above min: any height). Instances
// stand on the terrain t (NULL: at y = 0). Returns how many were added. The same seed gives the same result.
typedef struct {
    float density, min_scale, max_scale, max_slope, min_height, max_height, min_spacing;
    uint32_t seed;
} ScatterRules;
int Scatter_FillRect(ScatterSet *s, const Terrain *terrain, float x1, float z1, float x2, float z2, const ScatterRules *r);
int Scatter_FillCircle(ScatterSet *s, const Terrain *terrain, float cx, float cz, float radius, const ScatterRules *r);

// For Lua: the Scatter component of entity e
EB_SCRIPT int  Scatter_Count(const World *world, Entity entity);
EB_SCRIPT void Scatter_Add(const World *world, Entity entity, Vector3 position, float yaw, float scale);
EB_SCRIPT void Scatter_Clear(const World *world, Entity entity);
EB_SCRIPT int  Scatter_Erase(const World *world, Entity entity, Vector3 centre, float radius);
EB_SCRIPT bool Scatter_Save(const World *world, Entity entity);
// Fills a rectangle (x1, z1)..(x2, z2) of the terrain: density per 100 m2, scale between min and max, ground no
// steeper than max_slope degrees, between min_h and max_h metres, no two closer than spacing.
EB_SCRIPT int  Scatter_Fill(const World *world, const Terrain *terrain, Entity entity, float x1, float z1, float x2, float z2,
                            float density, float min_scale, float max_scale, float max_slope, float min_h, float max_h,
                            float spacing, int seed);
EB_SCRIPT int  Scatter_FillCircle2(const World *world, const Terrain *terrain, Entity entity, Vector3 centre, float radius,
                                   float density, float min_scale, float max_scale, float max_slope, float min_h, float max_h,
                                   float spacing, int seed);
#endif
