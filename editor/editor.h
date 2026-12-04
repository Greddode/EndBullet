#ifndef EDITOR_EDITOR_H
#define EDITOR_EDITOR_H
#include <stdbool.h>
#include <raylib.h>
#include "engine/project.h"
#include "engine/terrain.h"
#include "engine/scene.h"
#include "engine/scene_render.h"
#include "engine/assets.h"
#include "files.h"

// EndBullet Editor: shared state and the pieces each file provides.
//
//   main.c          window, start screen, menu bar, dialogs, shortcuts, settings
//   dock.c          docking panels
//   viewport.c      the 3D view: fly camera, render target, what is under the mouse
//   terrain_tool.c  sculpt and paint brushes, the Terrain and Terrain Tools panels
//   panels.c        the Project and Log panels
//   history.c       undo and redo (terrain strokes, value edits, structure changes)
//   selection.c     the selected entities
//   scene_edit.c    the edited scene (World) and changes to its structure
//   prefab_edit.c   saving, placing, applying and reverting prefabs
//   scene_panel.c   the Scene panel (the entity tree)
//   inspector.c     the Inspector (components, from reflection)
//   gizmo.c         move / rotate / scale handles in the viewport
//   play.c          Play mode, building the game, hot reload (game_module.c, build_runner.c)
//   widgets.c       small layout and drawing helpers over raygui

#define EDITOR_NAME          "EndBullet Editor"
#define DEFAULT_SCENE_PATH   "scenes/main.scene"

typedef enum { TOOL_SELECT, TOOL_TERRAIN } EditorTool;

typedef struct {
    bool     has_project;
    Project  project;
    Terrain *terrain;
    World   *world;               // the edited scene (replaced by undo/redo of structure changes)
    SceneIds ids;                 // its core component ids
    ModelCache *models;           // the project's models, for drawing and picking
    AssetDB    *assets;           // the project's assets (GUIDs, imports), polled for changes
    EditorTool tool;              // what a left click in the viewport does
    bool     dirty;               // unsaved changes (terrain, scene or project settings)
} Editor;

extern Editor ed;

// ---------- main.c ----------
bool Editor_OpenProject(const char *folder);
bool Editor_CreateProject(const char *folder, const char *name);
void Editor_CloseProject(void);
bool Editor_Save(void);
void Editor_Quit(void);                         // asks about unsaved changes first
void Editor_Close(void);                        // the project (asks first, too)
bool Editor_CreateProject(const char *folder, const char *name);
const char *Editor_Recent(int i);               // recently opened project folders ("" past the end)
void Editor_NewProjectFolder(const char *location, const char *name, char *out, size_t size);   // location/name, made safe
void Editor_Undo(void);
void Editor_Redo(void);
void Editor_ReplaceTerrain(Terrain *t);           // takes ownership; clears undo
void Editor_SyncTerrain(void);                    // follows the scene's Terrain entity (each frame)
bool Editor_TextEditing(void);                    // a text box has the keyboard

// ---------- viewport.c ----------
void Viewport_Init(void);
void Viewport_Shutdown(void);
void Viewport_Frame(Terrain *t);                  // camera move + pick (before drawing UI)
void Viewport_Panel(Rectangle content, void *user);   // dock panel callback
void Viewport_Render(Terrain *t);                 // the 3D scene into the view's texture
void Viewport_FocusOn(Vector3 target);
void ColliderView_Draw(void);                   // colliders as green wireframes (inside BeginMode3D)
bool Viewport_Hovered(void);                      // the mouse is over the 3D view, nothing in front
bool Viewport_Flying(void);                       // right mouse held: keys move the camera
Ray  Viewport_MouseRay(void);
Vector3 Viewport_PlacePoint(void);                // where a new entity goes: terrain ahead of the camera
Vector3 Viewport_Eye(void);
void Viewport_Size(int *w, int *h);

bool Viewport_ScreenRect(Rectangle *out);         // where the view is on screen (false if hidden)
// For the Nuklear shell (nk_viewport.c), which draws the view itself:
void Viewport_SetArea(Rectangle pixels, bool mouse_free); // where the view is, and whether nothing covers the mouse
Texture2D Viewport_Texture(void);                 // what Viewport_Render drew (GL rows: bottom first)
void Viewport_Status(char *out, size_t size);     // FPS, tiles, fly speed
const char *Viewport_Hint(void);                  // the mouse and key help line (NULL while flying)
void Viewport_SetTool(EditorTool tool);
bool Viewport_DropFile(const char *path);         // a file dropped at the mouse: placed if over the view

// ---------- file_panel.c ----------
void FilePanel_Panel(Rectangle content, void *user);
void FilePanel_EndFrame(void);                    // after Dock_End: drag and drop
bool FilePanel_Hovered(void);
bool FilePanel_Dragging(void);
// A file dropped on 'target' this frame (taken: one taker), else NULL. Relative path.
const char *FilePanel_TakeDrop(Rectangle target);

// ---------- terrain_tool.c ----------
void TerrainTool_Init(void);
void TerrainTool_Frame(Terrain *t, float dt);     // brushing in the viewport
void TerrainTool_Draw3D(Terrain *t);              // brush ring, inside BeginMode3D
void TerrainTool_ToolsPanel(Rectangle content, void *user);
void TerrainTool_TerrainPanel(Rectangle content, void *user);
bool TerrainTool_HandleKeys(void);
typedef struct {                                 // the tool's settings, shown by the panels
    int   op;                                    // TerrainBrushOp
    float radius, strength, falloff, flatten_h;
    int   layer;                                 // painted, and shown in Layer look
    bool  wire;
    int   size_choice;                           // New terrain: TerrainTool_SizeCells(size_choice)
    float new_spacing;
    char  import_path[256];
    float import_min, import_max;
} TerrainToolSettings;
TerrainToolSettings *TerrainTool_Settings(void);
int  TerrainTool_SizeCells(int choice);          // 0..4: 128 to 2048
void TerrainTool_CreateNew(void);                // replaces the terrain (one can't undo it)
void TerrainTool_ImportHeights(void);            // from import_path; one undo step
void TerrainTool_ResetStroke(void);

// ---------- panels.c ----------
void Panels_Init(void);
int  Panels_LogCount(void);
const char *Panels_LogLine(int age, bool *error);   // age 0 = newest
void Panels_ProjectPanel(Rectangle content, void *user);
void Panels_LogPanel(Rectangle content, void *user);

// ---------- play.c ----------
void Play_ProjectOpened(void);
void Play_ProjectClosed(void);
void Play_Shutdown(void);
bool Play_IsPlaying(void);
void Play_Toggle(void);
void Play_Frame(float dt, int view_w, int view_h);   // builds, file watching, the game's update
void Play_Draw(int view_w, int view_h);              // the game's frame (into the viewport)
void Play_Panel(Rectangle content, void *user);
const char *Play_Status(void);                    // a line for the Game panel
bool *Play_AutoRebuild(void);                     // rebuild when code is saved
bool  Play_Building(void);
void  Play_Build(void);
const char *Play_Setting(int which);              // 0 library, 1 build command, 2 code folder
void Play_ApplyGameTypes(World *w);                  // the game's component types into w

// ---------- history.c ----------
void History_Frame(void);                         // once per frame (tracks mouse presses)
void History_Push(TerrainUndo *u);                // takes ownership
// A component's bytes before and after a change (merged while one drag or typing lasts)
void History_Values(Entity e, ComponentId c, const void *before, const void *after, unsigned size);
void History_BeginWorld(void);                    // before a structure change ...
void History_EndWorld(const char *label);         // ... and after it: one undo step
void History_CancelWorld(void);                   // nothing changed after all
// Between Begin and End: the change also wrote a project file (text NULL: no file), so
// undo and redo write it back
void History_File(const char *rel, const char *before, const char *after);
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
bool   Selection_Has(Entity e);
void   Selection_Set(Entity e);                   // just this one (ENTITY_NULL: none)
void   Selection_Add(Entity e);
void   Selection_Remove(Entity e);
void   Selection_Toggle(Entity e);
void   Selection_Clear(void);
void   Selection_Validate(void);                  // drops entities that no longer exist
int    Selection_Roots(Entity *out, int max);     // selected, without ones under another selected

// ---------- scene_edit.c ----------
void   SceneEdit_Open(void);                      // the project's main scene (or an empty one)
void   SceneEdit_Close(void);
bool   SceneEdit_Save(void);
void   SceneEdit_Frame(void);                     // transforms, selection upkeep
Entity SceneEdit_Create(const char *name, Entity parent, Vector3 world_pos, const char *model);
Entity SceneEdit_CreateCamera(Vector3 world_pos);   // main if it is the scene's first camera
Entity SceneEdit_CreateTerrain(void);               // refused (logged) if the scene has one
void   SceneEdit_DeleteSelected(void);
void   SceneEdit_DuplicateSelected(void);
bool   SceneEdit_Reparent(Entity child, Entity parent, Entity before);
bool   SceneEdit_MoveSelected(Entity parent, Entity before);   // the selection's roots; one undo step
void   SceneEdit_Rename(Entity e, const char *name);           // one undo step
void   SceneEdit_AddComponent(Entity e, ComponentId c);
void   SceneEdit_RemoveComponent(Entity e, ComponentId c);
bool   SceneEdit_IsCore(ComponentId c);

// ---------- prefab_edit.c ----------
bool   PrefabEdit_Save(Entity e);                  // writes assets/prefabs/<name>.prefab, links e to it
Entity PrefabEdit_Place(const char *rel, Vector3 at);
void   PrefabEdit_Apply(Entity instance);          // instance -> the prefab file -> its other instances
void   PrefabEdit_Revert(Entity instance);         // back to the prefab (keeps where it is)

// ---------- scene_panel.c / inspector.c ----------
void ScenePanel_Panel(Rectangle content, void *user);
bool ScenePanel_Hovered(void);                    // (or its Nuklear twin, nk_scene.c)
void ScenePanel_StartRename(Entity e);
void Inspector_Panel(Rectangle content, void *user);

// ---------- gizmo.c ----------
typedef enum { GIZMO_MOVE, GIZMO_ROTATE, GIZMO_SCALE } GizmoMode;
void Gizmo_SetMode(GizmoMode m);
GizmoMode Gizmo_Mode(void);
bool Gizmo_Frame(Camera3D cam, Ray mouse, bool hovered);   // true while it has the mouse
void Gizmo_Draw3D(Camera3D cam);
bool Gizmo_Busy(void);

// ---------- widgets.c ----------
// A column layout: each call hands out the next row of the panel.
typedef struct { Rectangle area; float y; } Column;
Column    Col_Begin(Rectangle area);
Rectangle Col_Row(Column *c, float height);
Rectangle Col_Split(Rectangle row, int parts, int index, float gap);   // one part of a row
void      Col_Gap(Column *c, float height);
void      Col_Heading(Column *c, const char *text);

#define ROW_H 28

void  Ed_Text(const char *text, float x, float y, Color c);
void  Ed_TextIn(const char *text, Rectangle r, Color c);              // left, centred vertically
float Ed_TextSize(void);
Color Ed_Color(int property);                                         // a DEFAULT raygui style colour
void  Ed_ApplyTheme(void);
#define ED_TEXT_MIN 13
#define ED_TEXT_MAX 24
#define ED_TEXT_DEFAULT 17
void  Ed_SetTextSize(int size);                   // the UI font's size in points (View menu)
int   Ed_TextSizeSetting(void);
// A one-line text box that handles its own edit mode. True on Enter.
bool  Ed_TextBox(Rectangle r, char *text, int cap, bool *editing);
void  Ed_FrameStart(void);
// Numbers: drag sideways to change (Shift finer, Ctrl coarser), click to type. True if changed.
bool  Ed_DragFloat(Rectangle r, float *v, float step, float min, float max, const char *fmt);
bool  Ed_DragInt(Rectangle r, int *v, int min, int max);                                            // once per frame, before any UI

#endif
