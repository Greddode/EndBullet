#ifndef ENGINE_STRATEGY_H
#define ENGINE_STRATEGY_H
#include <raylib.h>
#include <stdbool.h>
#include "engine/ecs.h"
#include "engine/reflect.h"
#include "engine/script_bind.h"
#include "engine/terrain.h"

// Overhead games (strategy, city builders, tactics): a camera that pans, zooms and turns over the map, what each
// side can see (fog of war), a map of it all, and the game's speed. Selection, orders and placing buildings are
// in Lua (engine/lua/strategy.lua: Selection, Orders, Placement). Nothing here is tied to one kind of game.
// See docs/strategy.md.

// ---------- Overhead camera ----------

// A Camera entity's rig: it looks at 'focus' on the ground from 'distance' away, turned 'yaw' degrees (0: looking
// along -Z, clockwise from above) and tilted 'pitch' degrees down. The rig writes the entity's Transform every
// frame, after the scripts have run, so a script moves the camera by changing focus, yaw or distance.
typedef struct {
    Vector3 focus;             // the ground point in the middle of the view
    float   yaw, pitch, distance;
    float   pan_speed;         // metres a second per metre of distance: farther away pans faster (1: a screenful in about a second)
    float   edge_margin;       // pixels from the view's edge where the mouse pans; 0 turns it off
    float   rotate_speed;      // degrees a second for Q and E; a middle-mouse drag turns by the mouse
    float   zoom_min, zoom_max;// the distance limits
    float   zoom_step;         // distance a wheel notch changes, as a fraction of it
    float   min_x, min_z, max_x, max_z;   // where focus may go; all 0 with 'clamp': the terrain's edges
    bool    enabled;
    bool    keys;              // WASD and the arrow keys pan, Q and E turn
    bool    zoom_to_cursor;    // the wheel zooms toward the point under the mouse, not the middle
    bool    clamp;             // focus stays inside the map
    bool    follow_ground;     // focus.y follows the terrain
} COverheadCamera;

extern EB_DATA const TypeInfo COverheadCameraType;

// What moves the camera this frame (the host's own input fills it: OverheadCamera_Update)
typedef struct {
    float   pan_x, pan_z;      // -1 .. 1: right and up the screen
    float   rotate;            // -1 .. 1 times rotate_speed
    float   yaw_delta;         // degrees, a drag
    float   zoom;              // wheel notches, positive: closer
    bool    has_cursor;        // cursor is the mouse's place in the view, for zooming to it
    Vector2 cursor;            // pixels in the view
    float   view_w, view_h;    // the view's size in pixels (0: 16:9)
} OverheadInput;

// Moves every enabled rig on by dt seconds with 'in', and writes its entity's Transform.
void OverheadCamera_Step(World *world, const Terrain *terrain, float dt, const OverheadInput *in);
// The same with the keyboard and mouse as input, for the host. Does nothing while the UI has the mouse or keyboard
// (a text box) for the parts that need them. view: the game view's size in pixels.
void OverheadCamera_Update(World *world, const Terrain *terrain, float dt, float view_w, float view_h);
// Where a point of the screen looks onto the ground: the terrain if there is one, else the plane at the rig's
// focus height. False if it looks at the sky. Uses the rig if the world has one, else the main camera.
bool OverheadCamera_GroundAtView(const World *world, const Terrain *terrain, float x, float y, float view_w, float view_h, Vector3 *hit);

// Pixels of the game view (x, y: from its top left; width and height of the view) to the ground
EB_SCRIPT bool OverheadCamera_GroundAt(const World *world, const Terrain *terrain, float x, float y, float view_w, float view_h, Vector3 *hit);
// The same for the mouse, in the game view
EB_SCRIPT bool OverheadCamera_CursorGround(const World *world, const Terrain *terrain, Vector3 *hit);
// Moves the camera rig's focus to x, z (a click on the minimap). False without a rig.
EB_SCRIPT bool OverheadCamera_LookAt(World *world, const Terrain *terrain, float x, float z);

// ---------- Fog of war ----------

// A unit that sees: it uncovers the map around it for its team. Sight stops behind hills.
typedef struct {
    int32_t team;              // 0 .. FOG_MAX_TEAMS-1
    float   radius;            // metres; 0: sees nothing (a building that only needs hiding)
    float   eye_height;        // metres above its position the eyes are
    bool    hide_in_fog;       // its Model is not drawn while the viewing team (Fog.SetViewer) cannot see its place
} CVision;

extern EB_DATA const TypeInfo CVisionType;

#define FOG_MAX_TEAMS 8
#define FOG_MAX_CELLS 2048

// Makes the fog: a grid of width x height cells over the rectangle (x, z, size_x, size_z), unexplored for every team
// (teams 1 .. FOG_MAX_TEAMS). Heights come from the terrain, so run Fog.RefreshHeights after it changes.
EB_SCRIPT bool  Fog_Setup(const Terrain *terrain, int width, int height, float x, float z, float size_x, float size_z, int teams);
EB_SCRIPT void  Fog_Clear(World *world);                        // no fog at all: hidden models are seen again, and its overlay leaves the ground at the next Fog_Step
void            Fog_ClearGround(Terrain *terrain);               // ... or now
EB_SCRIPT bool  Fog_Active(void);
EB_SCRIPT void  Fog_RefreshHeights(const Terrain *terrain);
// Every Vision's sight is worked out this often (seconds, default 0.2); 0: only when Fog.Update is called
EB_SCRIPT void  Fog_SetInterval(float seconds);
EB_SCRIPT void  Fog_Update(World *world);                       // the teams' sight now: what was seen stays explored
// Uncovers a circle by hand for this frame's sight (Fog.Update starts again from what Vision components see)
EB_SCRIPT void  Fog_Reveal(int team, float x, float z, float radius, float eye_height);
EB_SCRIPT int   Fog_StateAt(int team, float x, float z);        // 0 unexplored, 1 explored, 2 in sight; -1: no fog there
EB_SCRIPT bool  Fog_Visible(int team, float x, float z);
EB_SCRIPT bool  Fog_Explored(int team, float x, float z);       // seen once, now or before
EB_SCRIPT void  Fog_ExploreAll(int team, bool explored);        // the whole map (a cheat, a scouting reward), or back to dark
EB_SCRIPT void  Fog_SetViewer(int team);                        // whose eyes the screen shows: Vision.hide_in_fog models of other teams hide; -1: nobody's
EB_SCRIPT int   Fog_Viewer(void);
// Shows the viewer's fog on the terrain as overlay 'slot' (0 or 1); -1 takes it off. The overlay is the fog's own grid.
EB_SCRIPT bool  Fog_Show(Terrain *terrain, int slot);
// A team's explored cells for a save file, and back. The text is run-length coded; valid until the next call.
EB_SCRIPT const char *Fog_Dump(int team);
// A Fog.Setup later in the same frame, or the first one when there is no fog yet, starts with it (a saved game is read before
// its level's scripts start).
EB_SCRIPT bool  Fog_Restore(int team, const char *text);
// Fog belongs to its level. The runtime sets it aside with a parked level (Take; NULL: there was none), puts it back, and
// clears it when another level is loaded or the game stops. As bytes for a saved game: the running fog with NULL.
typedef struct FogKept FogKept;
FogKept       *Fog_Take(World *world);                 // after the level is parked: what is still in the world is not hidden any more
void           Fog_Put(FogKept *kept);
void           Fog_FreeKept(FogKept *kept);
unsigned char *Fog_ToBytes(const FogKept *kept, size_t *size);      // free it
FogKept       *Fog_FromBytes(const void *bytes, size_t size);
// For the minimap: the cells (width x height, rows from z up) of the viewer's fog, 0 / 1 / 2 as StateAt
const unsigned char *Fog_Cells(int team, int *width, int *height, float *x, float *z, float *size_x, float *size_z);
int   Fog_Changes(void);                                        // counts up whenever a cell changed: a texture made from the cells is out of date

// Called by the runtime every frame
void  Fog_Step(World *world, Terrain *terrain, float dt);

// ---------- Selecting ----------

// Something the player can pick (Selection, in Lua). Put it on the unit's root entity.
typedef struct {
    int32_t team;              // whose it is: a player selects only their own team's with a click or box (Selection.enable{ team })
    float   radius;            // metres: the ring drawn under it when selected
    char    type[48];          // what it is, for "select all of this type" (double-click); empty: its Content id, else its model file
} CSelectable;

extern EB_DATA const TypeInfo CSelectableType;

// ---------- Minimap ----------

// The ground seen from above, baked into a picture for the Minimap widget (gui.h) to draw. Colours follow the
// height, shaded by the slope; 'size' pixels a side (up to 1024).
EB_SCRIPT bool  Minimap_Bake(const Terrain *terrain, int size, float x, float z, float size_x, float size_z);
EB_SCRIPT void  Minimap_Clear(void);
// A small round marker the minimap draws for an entity: its place, colour, and whether fog hides it
typedef struct {
    Color   color;
    float   size;              // pixels
    int32_t team;              // whose it is (fog hides other teams' icons the viewer cannot see)
    bool    hide_in_fog;
    bool    square;
} CMapIcon;

extern EB_DATA const TypeInfo CMapIconType;

// For the widget
const Image *Minimap_Image(int *version);                       // the baked picture, and a number that changes with it
bool  Minimap_Rect(float *x, float *z, float *size_x, float *size_z);

// The game view's size in pixels (what UI.entities_in_rect and the mouse use); the window's when it is all of it
EB_SCRIPT void Strategy_ViewSize(float *width, float *height);

// ---------- Game speed ----------

// How fast the game runs: the scripts, physics, navigation, timers and the Clock all get the time times this.
// The UI, the camera rig and the sound settings keep real time, so a paused game can still be looked around
// and given orders in. Not saved. 0 pauses; up to 16.
EB_SCRIPT void  GameSpeed_Set(float speed);
EB_SCRIPT float GameSpeed_Get(void);
EB_SCRIPT void  GameSpeed_Pause(bool paused);                   // pauses, keeping the speed to come back to
EB_SCRIPT bool  GameSpeed_Paused(void);
EB_SCRIPT float GameSpeed_Scale(void);                          // what the frame's time is multiplied by: 0 paused, else the speed
EB_SCRIPT double GameSpeed_RealTime(void);                      // seconds of real time since the game started: keeps counting while paused (double clicks, key repeats)
EB_SCRIPT void  GameSpeed_Step(void);                           // while paused: the next frame runs once at the normal 1/60 s step
// For the runtime: starts a frame of real time dt and returns the game's dt (scaled); GameSpeed_FrameScale is what it
// was multiplied by, for a host that passes dt on (a game's own update(dt) is given the scaled one)
float GameSpeed_Begin(float dt);
float GameSpeed_FrameScale(void);
void  GameSpeed_Reset(void);                                     // normal speed, not paused: the runtime does it when a game stops

// Registers the components of this file (Scene_Register does it)
void Strategy_Register(World *world);

#endif
