#ifndef ENGINE_NAVMESH_H
#define ENGINE_NAVMESH_H
// Navigation: where an agent can walk, and the way from one place to another.
//
//  - BAKING reads the physics world (physics.h): from above, rays find every floor in a grid of
//    cells; a floor is kept when it is not too steep and an agent-sized capsule fits over it.
//    Neighbouring floors are linked when an agent can step or walk between them (no wall in
//    between, no drop higher than a step; a ramp as steep as max_slope counts). Colliders on
//    layers outside 'mask' are left out, so put characters on a layer of their own. The result is
//    a NavigationMesh, saved as a ".navmesh" file next to the scene and loaded with the game.
//  - QUERIES: NavigationMesh_FindPath (A* over the floors, then straightened so agents cut corners
//    where the ground allows), NavigationMesh_Nearest (snap a point onto the mesh), NavigationMesh_Walkable
//    (is the straight line walkable).
//  - NavSurface: a component that holds the bake settings and the box to bake, and names the
//    file. The editor's Bake button uses it; the game loads the file when it starts.
//  - NavAgent: a component that walks its entity to a target along the path (Navigation_SetTarget, or
//    Navigation.set_target from Lua). With a CharacterController it steers the controller (collision,
//    slopes, gravity stay the controller's); without one it moves the entity's Transform
//    itself. Give agents a scene root. When it arrives or cannot reach the target it calls the
//    script's on_nav_arrived / on_nav_failed and emits the event "nav.arrived" / "nav.failed".
//
// A NavigationMesh is read-only after baking but its path queries use scratch memory inside it: one
// thread at a time per mesh. Units are metres; +Y is up.
#include <stdbool.h>
#include <stdint.h>
#include <raylib.h>
#include "engine/ecs.h"
#include "engine/reflect.h"
#include "engine/script_bind.h"
#include "engine/physics.h"

typedef struct NavigationMesh NavigationMesh;

typedef struct {
    Vector3  min, max;        // the box to bake (world space)
    float    cell;            // metres per cell: smaller finds narrower gaps and costs more (0.5)
    float    agent_radius;    // 0.4
    float    agent_height;    // 1.8
    float    step_height;     // 0.4: the highest step an agent walks up or down
    float    max_slope;       // radians: steeper ground is not walkable (0.8 = about 46 degrees)
    uint32_t mask;            // the physics layers that count as ground and obstacles
} NavigationBakeSettings;

NavigationBakeSettings NavBakeSettings_Default(void);

// Bakes the physics world (synced: Physics_Sync). NULL if the box is empty or too large (more than
// 4 million cells) or nothing walkable was found.
NavigationMesh *NavigationMesh_Bake(const PhysicsWorld *physics, const NavigationBakeSettings *s);
void     NavigationMesh_Free(NavigationMesh *navigation_mesh);
bool     NavigationMesh_Save(const NavigationMesh *navigation_mesh, const char *path);
NavigationMesh *NavigationMesh_Load(const char *path);               // from a pack or the disk; NULL (logged) if unreadable
// The same as bytes (free them), for a saved game. 'name' is only for what is logged.
unsigned char  *NavigationMesh_ToBytes(const NavigationMesh *navigation_mesh, size_t *size);
NavigationMesh *NavigationMesh_FromBytes(const void *bytes, size_t size, const char *name);
// Is it the mesh its level's NavSurface names, as Navigation_LoadScene read it? One that was baked or loaded while the game ran is not.
bool     NavigationMesh_FromLevel(const NavigationMesh *navigation_mesh);
void     NavigationMesh_SetFromLevel(NavigationMesh *navigation_mesh);
NavigationBakeSettings NavigationMesh_Settings(const NavigationMesh *navigation_mesh);
int      NavigationMesh_SpanCount(const NavigationMesh *navigation_mesh);         // walkable floors
int      NavigationMesh_LinkCount(const NavigationMesh *navigation_mesh);         // links between them

// The point of the mesh nearest to p within max_dist (0: a few cells' reach). False if there is none.
bool NavigationMesh_Nearest(const NavigationMesh *navigation_mesh, Vector3 p, float max_dist, Vector3 *out);
// Is p over (or up to 1.2 m under) a cell of the mesh that nothing blocks?
bool NavigationMesh_Contains(const NavigationMesh *navigation_mesh, Vector3 p);
// The floor's height at p, evenly sloped between cells. False if p is not on or beside the mesh.
bool NavigationMesh_HeightAt(const NavigationMesh *navigation_mesh, Vector3 p, float *y);
// A path from 'from' to 'to' written to out (up to max points), the first and last snapped onto the
// mesh. Returns the point count, 0 if there is no path. A target that cannot be reached ends at the
// closest point the search got to when 'partial' is true.
int  NavigationMesh_FindPath(const NavigationMesh *navigation_mesh, Vector3 from, Vector3 to, bool partial, Vector3 *out, int max);
// How much work the last FindPath did: the number of floor spans it looked at
int NavigationMesh_LastSearchSize(const NavigationMesh *navigation_mesh);
// Can an agent walk the straight line from a to b?
bool NavigationMesh_Walkable(const NavigationMesh *navigation_mesh, Vector3 a, Vector3 b);

// The box the mesh covers (the baked area), the floor points of its outer column on one side (0: +x, 1: -x, 2: +z,
// 3: -z; up to max of them, returns how many) and the largest rise between neighbouring floors that counts as walkable.
void  NavigationMesh_Bounds(const NavigationMesh *navigation_mesh, Vector3 *min, Vector3 *max);
int   NavigationMesh_Border(const NavigationMesh *navigation_mesh, int side, Vector3 *out, int max);
float NavigationMesh_MaxRise(const NavigationMesh *navigation_mesh);

// ---------- Blocked cells (moving obstacles) ----------
// Blocking is a runtime layer over the baked mesh and is never saved: walls that open, crates that
// get pushed, a parked cart. Paths avoid blocked cells and the targets snap to free ones. A cell
// counts when an agent standing on it would touch the shape (the shape grows by the agent's
// radius and height). NavObstacle components feed this each frame (Navigation_Update).
typedef enum { NAV_BLOCK_BOX, NAV_BLOCK_CYLINDER } NavBlockShape;
typedef struct {
    int        shape;            // NavBlockShape
    Vector3    center;           // world space
    Quaternion rotation;
    Vector3    half;             // box: half extents. cylinder: x = radius, y = half height
    float      margin;           // extra clearance in metres
} NavBlock;
void     NavigationMesh_ClearBlocked(NavigationMesh *navigation_mesh);                 // unblocks everything; counts as a change
int      NavigationMesh_Block(NavigationMesh *navigation_mesh, const NavBlock *b);     // blocks the cells it touches; returns how many are new
int      NavigationMesh_Unblock(NavigationMesh *navigation_mesh, const NavBlock *b);   // takes back one Block of the same shape (cells several obstacles hold stay blocked)
// Makes the blocked layer hold exactly these obstacles (keys[i] names list[i]: the same key is the same obstacle), changing only what came or went.
// Returns the number of obstacles added or removed.
int      NavigationMesh_SetBlocks(NavigationMesh *navigation_mesh, const NavBlock *list, const uint64_t *keys, int n);
// Did the blocked layer change since `version` near the walk from `from` through pts? (agents keep a path an obstacle did not touch)
bool     NavigationMesh_ChangedAlong(const NavigationMesh *navigation_mesh, uint32_t version, Vector3 from, const Vector3 *pts, int n);
bool     NavigationMesh_IsBlocked(const NavigationMesh *navigation_mesh, Vector3 p);   // is the cell under p blocked?
int      NavigationMesh_BlockedCount(const NavigationMesh *navigation_mesh);
uint32_t NavigationMesh_BlockVersion(const NavigationMesh *navigation_mesh);           // changes whenever the blocked set changes
// What the blocked layer was built from, so a caller can skip rebuilding it when nothing moved (0: never built)
uint64_t NavigationMesh_BlockSignature(const NavigationMesh *navigation_mesh);
void     NavigationMesh_SetBlockSignature(NavigationMesh *navigation_mesh, uint64_t sig);
// The blocked cells drawn as red squares (debug view; inside BeginMode3D)
void NavigationMesh_DrawBlocked(const NavigationMesh *navigation_mesh, Color c);

// The mesh drawn as lines and squares (debug view; inside BeginMode3D)
void NavigationMesh_DrawDebug(const NavigationMesh *navigation_mesh, Color floor, Color links);

bool NavigationMesh_NearEdge(const NavigationMesh *navigation_mesh, Vector3 p);   // a wall, an obstacle or the mesh's end beside the span under p

// ---------- Flow fields ----------
// One search from a target, for a whole squad: every agent reads the way to go from where it stands, so a thousand agents
// cost one search instead of a thousand. Made for the mesh as it is now: NavFlow_Current says when it is out of date
// (an obstacle moved).
typedef struct NavFlow NavFlow;
NavFlow *NavFlow_Build(const NavigationMesh *navigation_mesh, Vector3 target);       // NULL if the target is off the mesh. Only starts the search: see NavFlow_Advance
int      NavFlow_Advance(NavFlow *flow, const NavigationMesh *navigation_mesh, int max_spans);   // searches on, returns the spans it looked at (the cost); a field is usable for the spans it has reached
bool     NavFlow_Done(const NavFlow *flow);
bool     NavFlow_Reaches(const NavFlow *flow, const NavigationMesh *navigation_mesh, Vector3 from);   // is the span under `from` final yet?
void     NavFlow_Free(NavFlow *flow);
bool     NavFlow_Direction(const NavFlow *flow, const NavigationMesh *navigation_mesh, Vector3 from, Vector3 *dir);   // a flat unit vector (zero at the goal); false if unreachable
bool     NavFlow_Current(const NavFlow *flow, const NavigationMesh *navigation_mesh);
int      NavFlow_Spans(const NavFlow *flow);                                          // spans the search looked at (a cost to budget)

// ---------- Components ----------

// "NavSurface": data = the .navmesh file, relative to the project
typedef struct {
    char     data[128];
    Vector3  center, size;
    float    cell, agent_radius, agent_height, step_height;
    float    max_slope;       // degrees
    uint32_t mask;
    bool     show;            // draw the mesh in the editor
} CNavSurface;

// "NavObstacle": blocks the navigation mesh where it stands, wherever it moves. Agents path around it
// and walk a new way when it moves into their path. Give it a shape; it follows its entity's transform
// (position, rotation and scale).
typedef struct {
    int32_t  shape;           // NavBlockShape
    Vector3  size;            // box: full extents. cylinder: x = diameter, y = height
    Vector3  offset;          // centre of the shape, in the entity's own space
    float    margin;          // extra clearance
    bool     enabled;         // a door that is open stops blocking
    bool     show;            // draw it in the editor and in debug views
} CNavObstacle;

typedef enum { NAV_IDLE, NAV_MOVING, NAV_ARRIVED, NAV_FAILED } NavigationState;
#define NAV_AGENT_PATH 32

// "NavAgent": speed in m/s. Set target/has_target (or Navigation_SetTarget) to send it somewhere.
typedef struct {
    float    speed;
    float    stopping_distance;   // arrives when this close (flat distance to the target)
    float    turn_speed;          // degrees per second; 0 = faces the way it moves at once
    bool     face_move;           // turn to face the way it walks
    bool     partial;             // when the target cannot be reached, walk to the nearest point
    int32_t  group;               // 0: finds its own path. Else the squad it walks with: Navigation_SetGroupTarget sends them all along one flow field
    float    radius;              // > 0: agents with a radius push each other apart instead of overlapping (metres)
    Vector2  slot;                // its place in the squad's formation: x to the side, y ahead of the squad's target
    // State (not saved)
    Vector3  target;
    bool     has_target;
    bool     own_way;             // its target came from Navigation_SetTarget: it finds its own path, squad or not, until the squad is sent again
    int32_t  state;               // NavigationState
    int32_t  path_count, path_index;
    Vector3  path[NAV_AGENT_PATH];
    float    stuck_time, best_dist;
    uint32_t block_version;       // the blocked set the path was made against
} CNavAgent;

extern EB_DATA const TypeInfo CNavSurfaceType, CNavAgentType, CNavObstacleType;
void Navigation_Register(World *world);                      // harmless if already there (Scene_Register does it)

// ---------- The scene's mesh and the agents ----------

// The mesh agents and Lua queries use (the runtime sets it when a game starts). The module owns it.
void           Navigation_SetActive(NavigationMesh *navigation_mesh);
const NavigationMesh *Navigation_Active(void);
// Hands the active mesh (with its blocked cells) to the caller, who now owns it; nothing is active afterwards. Navigation_SetActive puts it back.
NavigationMesh *Navigation_TakeActive(void);
// The same for where the squads are going (Navigation_SetGroupTarget): set aside with the level they are in, and put back with it.
// Take leaves no squads; Set replaces what is there. Free forgets them. NULL is none.
typedef struct NavGroups NavGroups;
NavGroups     *Navigation_TakeGroups(void);
void           Navigation_SetGroups(NavGroups *groups);
void           Navigation_FreeGroups(NavGroups *groups);
// For a saved game: where the squads are going (those set aside, or the running ones with NULL), and squads made from such a list
typedef struct { int32_t group; Vector3 target; Vector2 facing; } NavGroupTarget;
// Writes up to max; returns how many there are.
int            Navigation_ListGroups(const NavGroups *groups, NavGroupTarget *out, int max);
NavGroups     *Navigation_MakeGroups(const NavGroupTarget *list, int count);
// Loads the first NavSurface's file from the project folder into the active mesh; false if none
bool           Navigation_LoadScene(World *world, const char *root);
// Bakes the physics world with the first NavSurface's settings (or the defaults around the
// colliders when there is none) into the active mesh. Syncs physics first.
bool           Navigation_BakeScene(World *world, PhysicsWorld *physics, NavigationMesh **out);

// ---------- Tiles: a world's navigation in pieces ----------
// Tiles are meshes baked over neighbouring boxes (one per world cell, see worldcells.h) with the same cell size. They are added as
// their area loads and removed when it unloads. While there are tiles, agents and the Navigation functions use them in place of the
// active mesh: a path inside one tile is that mesh's own, and a path over several goes tile by tile, crossing where the tiles' edges
// meet (the crossing nearest the straight way). A path may be a little longer than the best one over a single mesh.
bool  NavTiles_Add(NavigationMesh *tile);              // takes ownership (freed at once, and false, when there are too many tiles)
void  NavTiles_Remove(NavigationMesh *tile);           // frees it
void  NavTiles_Take(NavigationMesh *tile);             // no longer among the tiles; it is the caller's again
void  NavTiles_Clear(void);
int   NavTiles_Count(void);
void  NavTiles_ApplyObstacles(World *world);           // Navigation_Update does it
// Mesh or tiles, whichever the game uses. Search size is added to *search (may be NULL).
bool     Navigation_Ready(void);
float    Navigation_CellSize(void);
uint32_t Navigation_BlockVersion(void);
int      Navigation_FindPath(Vector3 from, Vector3 to, bool partial, Vector3 *out, int max, int *search);
bool     Navigation_NearestPoint(Vector3 p, float max_dist, Vector3 *out);
bool     Navigation_WalkableLine(Vector3 a, Vector3 b);
bool     Navigation_GroundHeight(Vector3 p, float *y);          // NavigationMesh_HeightAt on the mesh or tile p is on
bool     Navigation_BlockedAt(Vector3 p);

// Sends the agent to a point. False if the entity has no NavAgent.
EB_SCRIPT bool     Navigation_SetTarget(World *world, Entity entity, Vector3 target);
EB_SCRIPT void     Navigation_Stop(World *world, Entity entity);
EB_SCRIPT NavigationState Navigation_State(const World *world, Entity entity);

// Sends every agent whose NavAgent.group is 'group' to a target, together: one flow field is made for the squad (not a path
// each) and each agent walks to target + its formation slot, turned to face the way the squad goes. Returns how many agents
// were sent. Agents with a radius keep from overlapping, whether they are in a squad or not.
EB_SCRIPT int      Navigation_SetGroupTarget(World *world, int group, Vector3 target);
// Switches an entity's NavObstacle on or off. False if it has none.
EB_SCRIPT bool     Navigation_SetObstacle(World *world, Entity entity, bool enabled);
// Blocks the active mesh's cells under every enabled NavObstacle (the editor draws this view too).
// Cheap when nothing moved; Navigation_Update calls it. Returns true if the blocked set changed.
bool Navigation_ApplyObstacles(World *world, NavigationMesh *navigation_mesh);

// Moves every NavAgent; call once a frame before Character_Update (the game runtime does)
struct ScriptVM;
void Navigation_Update(World *world, float dt, struct ScriptVM *vm);
// Path searching an Update may do, in floor spans looked at (default 3000: about 2 ms on a desktop processor).
// Agents over it stand until a later frame, so that many new targets at once do not stall one frame.
// At least one path is found each frame. 0 = no limit.
EB_SCRIPT void Navigation_SetPathBudget(int spans);

#endif
