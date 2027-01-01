#ifndef EDITOR_EDITOR_H
#define EDITOR_EDITOR_H
#include "engine/version.h"
#include <stdbool.h>
#include <raylib.h>
#include "engine/render.h"
#include "engine/project.h"
#include "engine/terrain.h"
#include "engine/scene.h"
#include "engine/scene_render.h"
#include "engine/assets.h"
#include "assets/files.h"
#include "viewport/tile_tool.h"

// EndBullet Editor: shared state and the pieces each file provides.
//
//   main.c          window, the loop, projects, settings, shortcuts, the save question
//   nk_shell.c      the interface: Nuklear on sokol, menu bar (nk_config.h, nuklear_impl.c)
//   nk_dock.c       docking: split panels with tabs, saved layouts
//   nk_*.c          the panels and the start screen, each drawn into its dock tab
//   viewport.c      the 3D view: fly camera, render target, what is under the mouse
//   terrain_tool.c  sculpt and paint brushes and their settings
//   files.c         the project's files (the Files panel's model)
//   folder_picker.c the Browse folder list (its model)
//   log_store.c     the Log panel's lines (stands alone); nk_log.c draws them
//   history.c       undo and redo (terrain strokes, value edits, structure changes)
//   command.c       the undo history: commands and transactions (stands alone)
//   entity_delta.c  what a structure change did to the entities, to undo and redo it
//   selection.c     the selected entities
//   scene_edit.c    the edited scene (World) and changes to its structure
//   prefab_edit.c   saving, placing, applying and reverting prefabs
//   gizmo.c         move / rotate / scale handles in the viewport
//   autosave_edit.c copies of unsaved work, and offering them back after a crash (autosave.c)
//   play.c          Play mode, building the game, hot reload (game_module.c, build_runner.c)
//   nk_script.c     the built-in Lua editor (script_docs.c, script_view.c, text_buffer.c, lua_lex.c)
//   nk_ui.c         the UI workspace: the game's UI (engine/gui.h) on a preview of the screen

#define EDITOR_NAME          "EndBullet Editor"
#define EDITOR_TITLE         EDITOR_NAME " " EB_VERSION_STRING
#define DEFAULT_SCENE_PATH   "scenes/main.scene"

typedef enum { TOOL_SELECT, TOOL_TERRAIN, TOOL_TILES, TOOL_ADDON, TOOL_VOXELS } EditorTool;   // TOOL_ADDON: an add-on's (addons.h)

typedef struct {
    bool     has_project;
    Project  project;
    Terrain *terrain;
    World   *world;               // the edited scene
    SceneIds ids;                 // its core component ids
    ModelCache *models;           // the project's models, for drawing and picking
    AssetDatabase    *assets;           // the project's assets (GUIDs, imports), polled for changes
    EditorTool tool;              // what a left click in the viewport does
    bool     dirty;               // unsaved changes (terrain, scene or project settings)
    unsigned revision;            // counts changes (Editor_MarkDirty), for autosave
} Editor;

extern Editor ed;

// ---------- main.c ----------
bool Editor_OpenProject(const char *folder);
// As Editor_OpenProject, but the assets and the scene are read over the next frames behind a loading screen; the
// project is there once Editor_Opening() is false again. The Open button and the recent list use this.
bool Editor_OpenProjectSliced(const char *folder);
bool Editor_Opening(void);
void Editor_OpeningFrame(void);                  // one slice of the work; the window's update calls it while Editor_Opening()
void Editor_OpeningDraw(int width, int height);  // the loading screen, in the editor theme
bool Editor_CreateProject(const char *folder, const char *name, const char *template_id, bool c_code);   // project_template.h
void Editor_CloseProject(void);
bool Editor_Save(void);
void Editor_SaveSettings(void);                 // prefs.h into editor.cfg, now
void Editor_Quit(void);                         // asks about unsaved changes first
void Editor_Close(void);                        // the project (asks first, too)
void Editor_PruneRecent(void);                  // drops recent entries whose folder no longer exists
const char *Editor_Recent(int i);               // recently opened project folders ("" past the end)
void Editor_NewProjectFolder(const char *location, const char *name, char *out, size_t size);   // location/name, made safe
void Editor_Undo(void);
void Editor_Redo(void);
void Editor_FrameTerrain(void);                 // the view looks at the whole terrain
void Editor_Export(void);                       // saves, then builds export/ (export.h)
void Editor_ReplaceTerrain(Terrain *terrain);           // takes ownership; clears undo
void Editor_SyncTerrain(void);                    // follows the scene's Terrain entity (each frame)
void Editor_TerrainMoved(const char *from, const char *to);   // its file moved (Files panel)
const char *Editor_TerrainRel(void);              // the file ed.terrain belongs to ("" if none)
void Editor_MarkDirty(void);                      // a change: unsaved, and counted in ed.revision
bool Editor_TextEditing(void);                    // a text field has the keyboard (nk_shell.c)
bool Editor_ModalOpen(void);                      // a question waits for an answer (save, recover)
bool Editor_Unsaved(void);                        // the project or an open script has unsaved changes

// ---------- editor_actions.c (actions.h: menus, shortcuts, macros) ----------
void EditorActions_Init(const char *settings_dir);   // registers them; reads shortcuts.cfg
void EditorActions_Reload(void);                  // shortcuts.cfg again
void EditorActions_Frame(void);                   // runs the actions whose shortcuts were pressed

// ---------- viewport.c ----------
void Viewport_Init(void);
void Viewport_Shutdown(void);
void Viewport_Frame(Terrain *terrain);                  // camera move + pick (before drawing UI)
void Viewport_Render(Terrain *terrain);                 // the 3D scene into the view's texture
void Viewport_FocusOn(Vector3 target);
void Viewport_FrameSelection(void);              // glide to the selection, or the whole terrain
void NavEdit_Register(void);                    // the NavSurface Bake button (Inspector)
void NavEdit_ShowInPlay(bool on);              // draw the navigation mesh in the game view while playing (not saved)
bool NavEdit_ShownInPlay(void);
void NavEdit_Draw(void);                        // the NavSurface box and baked mesh (inside BeginMode3D)
void NavEdit_Shutdown(void);
void CellView_Draw(void);                       // the world-cell grid (inside BeginMode3D)
bool CellView_Stats(Entity owner, int *cells_used, int *densest, int *x, int *z);   // what cutting the scene would give
// ---------- light_bake_edit.c ----------
void LightBakeEdit_Register(void);              // the Bake buttons in the Inspector
void LightBakeEdit_Frame(void);                 // works on what was asked for
void LightBakeEdit_Cancel(void);
void ProbeView_Draw(void);                      // reflection probes: a small ball, and the box of a selected one
void JointView_Draw(void);                      // joints as orange drawings (inside BeginMode3D)
void ColliderView_ShowInPlay(bool on);         // draw the colliders in the game view while playing (not saved)
bool ColliderView_ShownInPlay(void);
void ColliderView_Draw(void);                   // colliders as green wireframes (inside BeginMode3D)
// spline_view.c: splines (engine/spline.h) in the viewport
void SplineView_Draw(void);                     // curves, points and the selected point's handles (inside BeginMode3D)
bool SplineView_Frame(Camera3D cam, Ray ray, bool usable);   // dragging points and handles, Ctrl+click adding; true while it has the mouse
Entity SplineView_PickCurve(void);              // the entity whose curve is under the mouse, or none
bool SplineView_DeleteSelectedPoint(void);      // Delete over the view removes the selected point (true if it did)
int  SplineView_SelectedPoint(Entity e);        // the selected point of e's curve (-1: none)
void SplineView_SelectPoint(Entity e, int i);
void SplineEdit_Register(void);                 // the Inspector's extras for Spline and SplineMesh (scene/spline_edit.c)
Entity SplineView_Selected(void);               // the selected entity, if it has a Spline
bool Viewport_Hovered(void);                      // the mouse is over the 3D view, nothing in front
bool Viewport_Flying(void);                       // right mouse held: keys move the camera
Ray  Viewport_MouseRay(void);
Vector3 Viewport_PlacePoint(void);                // where a new entity goes: terrain ahead of the camera
Vector3 Viewport_Eye(void);
Camera3D Viewport_Camera(void);                   // the editor camera
bool Viewport_Busy(void);                         // flying or panning: the mouse moves the camera
void Viewport_Size(int *w, int *h);

bool Viewport_ScreenRect(Rectangle *out);         // where the view is on screen (false if hidden)
// For the Viewport panel (nk_viewport.c), which draws the view:
void Viewport_SetArea(Rectangle pixels, bool mouse_free); // where the view is, and whether nothing covers the mouse
RenderImage Viewport_Image(void);                 // what Viewport_Render drew (a render target)
void Viewport_Status(char *out, size_t size);     // FPS, tiles, fly speed
const char *Viewport_Hint(void);                  // the mouse and key help line (NULL while flying)
void Viewport_SetTool(EditorTool tool);
bool Viewport_TakeMenuClick(Vector3 *at);        // a right click (no drag) on the view: once, with where it hit
void Viewport_MenuSurface(Vector3 *at, Vector3 *normal);          // the surface that click was on, for laying things on it
bool Viewport_DropFile(const char *path);         // a file dropped at the mouse: placed if over the view
bool Viewport_Is2D(void);                         // the straight-on 2D view (viewport.c)
void Viewport_Set2D(bool on);
void Viewport_Show2D(Vector2 centre, float height);   // where the 2D view looks

// ---------- voxel_tool.c ----------
// Dig and build a VoxelWorld in the viewport; each stroke is one undo step.
typedef enum { VOXEL_TOOL_DIG, VOXEL_TOOL_BUILD } VoxelToolMode;
typedef struct { int mode; float radius; int material; } VoxelToolSettings;
VoxelToolSettings *VoxelTool_Settings(void);
Entity      VoxelTool_Target(void);             // the world edited: the selected entity's, else the first
void        VoxelTool_Frame(float dt);
void        VoxelTool_Draw3D(void);             // brush rings, inside BeginMode3D
void        VoxelTool_ResetStroke(void);
const char *VoxelTool_Hint(void);

// ---------- terrain_tool.c ----------
void TerrainTool_Init(void);
void TerrainTool_Frame(Terrain *terrain, float dt);     // brushing in the viewport
void TerrainTool_Draw3D(Terrain *terrain);              // brush ring, inside BeginMode3D
// The brush keys are actions (terrain.raise.., terrain.smaller/larger in editor_actions.c)
void TerrainTool_SetOp(int op);                   // TerrainBrushOp; picks the terrain tool
void TerrainTool_ScaleRadius(float factor);
typedef struct {                                 // the tool's settings, shown by the panels
    int   op;                                    // TerrainBrushOp
    float radius, strength, falloff, flatten_h;
    int   layer;                                 // painted, and shown in Layer look
    bool  wire;
    int   size_choice;                           // New terrain: TerrainTool_SizeCells(size_choice)
    float new_spacing;
    char  import_path[256];
    float import_min, import_max;
    bool  scatter;                               // the brush places Scatter copies instead of sculpting
    float scatter_density, scatter_min, scatter_max, scatter_slope, scatter_spacing;
    float road_width, road_shoulder;             // the Road tool
    bool  road_level;
    int   world_choice;                          // regions per side of a streamed world: 2, 4, 8, 16
    float stream_radius;                         // regions kept loaded around the camera, each way
} TerrainToolSettings;
// The Scatter component the brush works on: the selected entity's, else the scene's first ("" if none)
Entity TerrainTool_ScatterTarget(void);
#define TERRAIN_OP_ROAD  TERRAIN_BRUSH_COUNT     // not a brush: click points, Enter lays the road
int   TerrainTool_RoadPoints(void);
void  TerrainTool_RoadApply(void);               // lays the road along the points (one undo step), clears them
void  TerrainTool_RoadClear(void);
void  TerrainTool_RoadBack(void);                // drops the last point
bool  TerrainTool_RoadFromSpline(Entity spline);  // the road's points become the spline's curve (nothing is changed until Lay road)
// Levels and paints the terrain along a spline's curve at once (one undo step); width, shoulder in metres, layer -1 = no paint
bool  TerrainTool_RoadAlong(Entity spline, float width, float shoulder, int layer, bool level);
TerrainToolSettings *TerrainTool_Settings(void);
int  TerrainTool_SizeCells(int choice);          // 0..4: 128 to 2048
void TerrainTool_CreateNew(void);                // replaces the terrain (one can't undo it)
int  TerrainTool_WorldRegions(int choice);       // 0..3: 2, 4, 8, 16 regions a side
void TerrainTool_NewWorld(void);                 // replaces the terrain with an empty streamed world (one can't undo it)
void TerrainTool_ConvertToWorld(void);           // the terrain as region (0, 0) of a streamed world; its data is kept
void TerrainTool_JumpToRegion(int rx, int rz);   // fly the camera to the middle of a region
void TerrainTool_ImportHeights(void);            // from import_path; one undo step
void TerrainTool_ResetStroke(void);

// ---------- tile_tool.c (tile_tool.h): painting the game's Grid ----------

// ---------- play.c ----------
void Play_ProjectOpened(void);
void Play_ProjectClosed(void);
void Play_Shutdown(void);
bool Play_IsPlaying(void);
bool Play_InWindow(void);                         // the game runs in a window of its own (compiled scripts), or is about to: Play stops it
World *Play_EditedWorld(void);                    // the scene Stop puts back (ed.world when not playing)
bool Play_EditedDirty(void);                      // whether that has unsaved changes
bool Play_IsPaused(void);
void Play_TogglePause(void);                      // while playing
void Play_Step(void);                             // one 1/60 s update (pauses first if running)
struct ScriptVM *Play_Scripts(void);              // the playing game's script VM (NULL if none)
void Play_Toggle(void);
void Play_Frame(float dt, int view_w, int view_h);   // builds, file watching, the game's update
void Play_Draw(int view_w, int view_h);              // the game's frame (into the viewport)
const char *Play_Status(void);                    // a line for the Game panel
int  *Play_Players(void);                         // how many play: the others in windows of their own (play_windows.h)
bool *Play_AutoRebuild(void);                     // rebuild when code is saved
bool  Play_Building(void);
void  Play_Build(void);
bool  Play_BuildProgramForExport(void);       // Export: builds the game program when it is missing; true: it exports when done
const char *Play_Setting(int which);              // 0 library, 1 build command, 2 code folder
void Play_ApplyGameTypes(World *world);                  // the game's component types into w

// ---------- history.c ----------
void History_Init(void);                          // once, at startup
void History_Frame(void);                         // once per frame (tracks mouse presses)
void History_Push(TerrainUndo *u);                // takes ownership
// A component's bytes before and after a change (merged while one drag or typing lasts)
void History_Begin(const char *label);            // what follows, up to History_End, is one step
void History_End(void);
void History_Values(Entity entity, ComponentId c, const void *before, const void *after, unsigned size);
void History_ValuesAlso(Entity entity, ComponentId c, const void *before, const void *after, unsigned size);   // same step
// A prefab Apply or Revert: the entities it changed, found by comparing with a copy of the
// World taken at Begin, are one undo step with the commands recorded meanwhile
void History_BeginWorld(const char *label);
void History_EndWorld(void);
void History_CancelWorld(void);                   // undoes what was recorded since Begin
// A project file was written (text NULL: no file): undo and redo write it back
void History_File(const char *rel, const char *before, const char *after);
void History_SetRecording(bool on);               // off while playing
unsigned History_PressId(void);                   // counts left-mouse presses (one drag joins one step)
const char *History_UndoLabel(void);
const char *History_RedoLabel(void);
void History_Clear(void);
bool History_Undo(void);
bool History_Redo(void);
bool History_CanUndo(void);
bool History_CanRedo(void);

// ---------- selection.c ----------
int    Selection_Count(void);
Entity Selection_Get(int i);
Entity Selection_Primary(void);                   // the first selected (Inspector, gizmo)
bool   Selection_Has(Entity entity);
void   Selection_Set(Entity entity);                   // just this one (ENTITY_NULL: none)
void   Selection_Add(Entity entity);
void   Selection_Remove(Entity entity);
void   Selection_Toggle(Entity entity);
void   Selection_Clear(void);
void   Selection_Validate(void);                  // drops entities that no longer exist
int    Selection_Roots(Entity *out, int max);     // selected, without ones under another selected

// ---------- scene_edit.c ----------
void   SceneEdit_Open(void);                      // the project's main scene (or an empty one)
// The same in slices, for a loading screen: Begin, Step until true (fraction 0 to 1 and what it does now), End
void   SceneEdit_OpenBegin(void);
bool   SceneEdit_OpenStep(double budget_ms, float *fraction, const char **detail);
void   SceneEdit_OpenEnd(void);
bool   SceneEdit_Load(const char *path);          // that file instead; false keeps the scene
void   SceneEdit_Close(void);
// Missing assets (missing_assets.c): logs the scene's, returns how many; whether e uses one
int    MissingAssets_Report(void);
bool   MissingAssets_Has(Entity entity);
bool   SceneEdit_Save(void);
void   SceneEdit_Frame(void);                     // transforms, selection upkeep
Entity SceneEdit_Create(const char *name, Entity parent, Vector3 world_pos, const char *model);
Entity SceneEdit_CreateCamera(Vector3 world_pos);
Entity SceneEdit_CreateSprite(const char *image, Vector3 world_pos);   // image "" = none yet
Entity SceneEdit_CreateCamera2D(Vector3 world_pos);
Entity SceneEdit_CreateTileMap(const char *tileset, const char *map, Vector3 world_pos);
Entity SceneEdit_CreateParticles(bool fog, Vector3 world_pos);
Entity SceneEdit_CreatePostEffect(void);                         // a PostEffect: one pass of the post-processing chain
Entity SceneEdit_CreatePostFx(void);                             // a PostFx: exposure, tone mapping, bloom, vignette, fog
Entity SceneEdit_CreateSpline(int preset, Vector3 world_pos);   // 0 a curve, 1 wall, 2 road, 3 pipe: a Spline (and a SplineMesh), laid over the ground there
Entity SceneEdit_CreateDecal(Vector3 at, Vector3 normal);        // lying on a surface that faces normal
Entity SceneEdit_CreatePostFxArea(Vector3 world_pos);            // with a PostFx like the scene's, to change
Entity SceneEdit_CreateMistVolume(Vector3 world_pos);            // switches the PostFx's Mist on, or makes a PostFx for it
Entity SceneEdit_CreateLightVolume(Vector3 world_pos);           // a LightVolume standing there
Entity SceneEdit_CreateReflectionProbe(Vector3 world_pos);       // a ReflectionProbe standing there
Entity SceneEdit_CreateWater(Vector3 world_pos);                 // clear Water, its surface there
Entity SceneEdit_CreateSky(void);                                 // a Sky: the background   // a particle emitter, or the fog preset
Entity SceneEdit_CreateLight(int type, Vector3 world_pos);   // LightType (lighting.h), aimed sensibly   // main if it is the scene's first camera
Entity SceneEdit_CreateTerrain(void);               // refused (logged) if the scene has one
void   SceneEdit_DeleteSelected(void);
void   SceneEdit_DuplicateSelected(void);
bool   SceneEdit_Reparent(Entity child, Entity parent, Entity before);
bool   SceneEdit_MoveSelected(Entity parent, Entity before);   // the selection's roots; one undo step
void   SceneEdit_Rename(Entity entity, const char *name);           // one undo step
void   SceneEdit_AddComponent(Entity entity, ComponentId c);
void   SceneEdit_RemoveComponent(Entity entity, ComponentId c);
bool   SceneEdit_IsCore(ComponentId c);

// ---------- script_edit.c: the Lua workflow ----------
struct nk_context;
void ScriptEdit_Frame(void);                      // finds saved .lua files: checks them, reloads them in Play
void ScriptEdit_Rescan(void);                     // look again at the next frame
bool ScriptEdit_Checked(const char *rel);          // false for the project's own Python tools (tools/*.py): not scripts of the game
const char *ScriptEdit_FileError(const char *path);   // its syntax error (path or "guid:..."), or NULL
// Opens a script at a line (0: where it was): in the built-in editor (nk_script.c), or in
// the program editor.cfg's script_editor names (external_editor.h)
bool ScriptEdit_Open(const char *path, int line);
bool ScriptEdit_HasLocation(const char *text);    // names "file.lua:line:"
bool ScriptEdit_OpenLocation(const char *text);   // opens that file at that line, showing text
void ScriptEdit_Saved(const char *rel);           // written by the script editor: check it, reload it in Play
int  ScriptEdit_Count(void);                      // the project's scripts
const char *ScriptEdit_At(int i);
const char *ScriptEdit_LanguageName(int i);                        // "Lua", "C++", ...: those a new script can be in; NULL after the last
bool ScriptEdit_New(int language, char *rel, size_t size);         // assets/scripts/ScriptN.lua, .cpp, ... from a template
bool ScriptEdit_Drawer(struct nk_context *ctx, Entity entity, void *data);   // the Script component's

// ---------- autosave_edit.c ----------
void AutosaveEdit_SetInterval(int seconds);       // 0: off
void AutosaveEdit_ProjectOpened(void);            // finds a copy left by a crash: offers it
void AutosaveEdit_ProjectClosed(void);
void AutosaveEdit_Frame(void);                    // writes a copy when one is due
void AutosaveEdit_Now(void);
void AutosaveEdit_Discard(void);                  // saved, or thrown away on purpose
bool AutosaveEdit_Offered(char *when, size_t size);   // a copy waits for Recover or Discard (when: its time)
void AutosaveEdit_Recover(void);                  // its scene, terrain and settings replace the open ones

// ---------- migrate_edit.c (project file formats, migrate.h) ----------
void MigrateEdit_ProjectOpened(void);             // warns about older and newer files in the log
bool MigrateEdit_Run(void);                       // File > Upgrade project files

// ---------- prefab_edit.c ----------
bool   PrefabEdit_Save(Entity entity);                  // writes assets/prefabs/<name>.prefab, links e to it
Entity PrefabEdit_Place(const char *rel, Vector3 at);
void   PrefabEdit_Apply(Entity instance);          // instance -> the prefab file -> its other instances
void   PrefabEdit_Revert(Entity instance);
void   PrefabEdit_CreateVariant(const char *base_rel);   // Files panel: a variant file of a prefab (nothing overridden yet)
void   PrefabEdit_SaveAsVariant(Entity instance);        // Scene panel: the instance and its changes as a variant of its prefab         // back to the prefab (keeps where it is)

// ---------- gizmo.c ----------
typedef enum { GIZMO_MOVE, GIZMO_ROTATE, GIZMO_SCALE } GizmoMode;
void Gizmo_SetMode(GizmoMode m);
GizmoMode Gizmo_Mode(void);
bool Gizmo_Frame(Camera3D cam, Ray mouse, bool hovered);   // true while it has the mouse
void Gizmo_Draw3D(Camera3D cam);
bool Gizmo_Busy(void);

#endif
