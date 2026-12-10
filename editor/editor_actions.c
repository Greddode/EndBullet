#include "editor.h"
#include "actions.h"
#include "nk_panels.h"
#include "files.h"
#include "engine/log.h"
#include <raymath.h>
#include <stdio.h>

// The editor's actions (actions.h): what menus, shortcuts and macros run. Shortcuts and
// macros can be changed in shortcuts.cfg, next to editor.cfg; it is written on start with
// every action and its shortcuts, so it lists what there is.

static char path[PROJECT_PATH_MAX + 32];

static bool project(void) { return ed.has_project; }
static bool playing(void) { return ed.has_project && Play_IsPlaying(); }
static bool editing(void) { return ed.has_project && !Play_IsPlaying(); }
// Delete and duplicate act on the selection when the mouse is over the scene
static bool scene_keys(void) {
    return editing() && ed.tool == TOOL_SELECT && (Viewport_Hovered() || NkScene_Hovered());
}

// Terrain brush keys work wherever the mouse is, but not while flying the camera
static bool brush_keys(void) { return editing() && !Viewport_Flying(); }
static bool in_terrain(void) { return brush_keys() && ed.tool == TOOL_TERRAIN; }
static bool not_terrain(void) { return brush_keys() && ed.tool != TOOL_TERRAIN; }
static bool gizmo_keys(void) { return editing() && ed.tool == TOOL_SELECT && !Viewport_Flying(); }
static bool can_frame(void) { return project() && !Viewport_Flying(); }
static bool file_selected(void) { return project() && Files_Selected()[0]; }
static bool entity_selected(void) { return editing() && Selection_Primary(); }

static void save(void) { Editor_Save(); }
static void upgrade(void) { MigrateEdit_Run(); }
static void create_entity(void) { SceneEdit_Create("Entity", ENTITY_NULL, Viewport_PlacePoint(), NULL); }
static void create_camera(void) { SceneEdit_CreateCamera(Vector3Add(Viewport_PlacePoint(), (Vector3){ 0, 1.7f, 0 })); }

static void select_tool(void)  { Viewport_SetTool(TOOL_SELECT); }
static void terrain_tool(void) { Viewport_SetTool(TOOL_TERRAIN); }
static void move(void)    { Gizmo_SetMode(GIZMO_MOVE); }
static void rotate(void)  { Gizmo_SetMode(GIZMO_ROTATE); }
static void scale(void)   { Gizmo_SetMode(GIZMO_SCALE); }
static void raise(void)   { TerrainTool_SetOp(TERRAIN_BRUSH_RAISE); }
static void lower(void)   { TerrainTool_SetOp(TERRAIN_BRUSH_LOWER); }
static void smooth(void)  { TerrainTool_SetOp(TERRAIN_BRUSH_SMOOTH); }
static void flatten(void) { TerrainTool_SetOp(TERRAIN_BRUSH_FLATTEN); }
static void noise(void)   { TerrainTool_SetOp(TERRAIN_BRUSH_NOISE); }
static void paint(void)   { TerrainTool_SetOp(TERRAIN_BRUSH_PAINT); }
static void smaller(void) { TerrainTool_ScaleRadius(1.0f / 1.2f); }
static void larger(void)  { TerrainTool_ScaleRadius(1.2f); }

#define NOKEY { 0, 0 }
#define CTRL ACTION_CTRL
#define SHIFT ACTION_SHIFT

static const Action actions[] = {
    { "app.quit",            "Quit",           Editor_Quit,                 NULL,       { { KEY_Q, CTRL }, NOKEY }, NULL },
    { "file.save",           "Save",           save,                        project,    { { KEY_S, CTRL }, NOKEY }, NULL },
    { "file.autosave",       "Autosave now",   AutosaveEdit_Now,            project,    { NOKEY, NOKEY }, NULL },
    { "file.upgrade",        "Upgrade project files", upgrade,             editing,    { NOKEY, NOKEY }, NULL },
    { "file.export",         "Export game",    Editor_Export,               editing,    { NOKEY, NOKEY }, NULL },
    { "file.close",          "Close project",  Editor_Close,                project,    { NOKEY, NOKEY }, NULL },
    { "edit.undo",           "Undo",           Editor_Undo,                 project,    { { KEY_Z, CTRL }, NOKEY }, NULL },
    { "edit.redo",           "Redo",           Editor_Redo,                 project,    { { KEY_Z, CTRL | SHIFT }, { KEY_Y, CTRL } }, NULL },
    { "play.toggle",         "Play / Stop",    Play_Toggle,                 project,    { { KEY_F5, 0 }, NOKEY }, NULL },
    { "play.pause",          "Pause / Resume", Play_TogglePause,            playing,    { { KEY_F6, 0 }, NOKEY }, NULL },
    { "play.step",           "Step one frame", Play_Step,                   playing,    { { KEY_F7, 0 }, NOKEY }, NULL },
    { "scene.delete",        "Delete",         SceneEdit_DeleteSelected,    scene_keys, { { KEY_DELETE, 0 }, NOKEY }, NULL },
    { "scene.duplicate",     "Duplicate",      SceneEdit_DuplicateSelected, scene_keys, { { KEY_D, CTRL }, NOKEY }, NULL },
    { "scene.create_entity", "Create entity",  create_entity,               editing,    { NOKEY, NOKEY }, NULL },
    { "scene.create_camera", "Create camera",  create_camera,               editing,    { NOKEY, NOKEY }, NULL },
    { "view.frame",          "Frame selection", Viewport_FrameSelection,   can_frame,  { { KEY_F, 0 }, NOKEY }, NULL },
    { "view.frame_terrain",  "Frame terrain",  Editor_FrameTerrain,         project,    { NOKEY, NOKEY }, NULL },
    { "log.show",            "Show log",       NkLog_Show,                  NULL,       { { KEY_L, CTRL | SHIFT }, NOKEY }, NULL },
    { "editor.settings",     "Settings",       NkSettings_Show,             NULL,       { { KEY_COMMA, CTRL }, NOKEY }, NULL },
    { "log.clear",           "Clear log",      NkLog_Clear,                 NULL,       { NOKEY, NOKEY }, NULL },
    { "tool.select",         "Select tool (leave terrain)", select_tool, in_terrain, { { KEY_ESCAPE, 0 }, NOKEY }, NULL },
    { "tool.terrain",        "Terrain tool",   terrain_tool,                not_terrain, { NOKEY, NOKEY }, NULL },
    { "terrain.raise",       "Brush: raise",   raise,                       brush_keys, { { KEY_ONE, 0 }, NOKEY }, NULL },
    { "terrain.lower",       "Brush: lower",   lower,                       brush_keys, { { KEY_TWO, 0 }, NOKEY }, NULL },
    { "terrain.smooth",      "Brush: smooth",  smooth,                      brush_keys, { { KEY_THREE, 0 }, NOKEY }, NULL },
    { "terrain.flatten",     "Brush: flatten", flatten,                     brush_keys, { { KEY_FOUR, 0 }, NOKEY }, NULL },
    { "terrain.noise",       "Brush: noise",   noise,                       brush_keys, { { KEY_FIVE, 0 }, NOKEY }, NULL },
    { "terrain.paint",       "Brush: paint",   paint,                       brush_keys, { { KEY_SIX, 0 }, NOKEY }, NULL },
    { "terrain.smaller",     "Brush smaller",  smaller,                     brush_keys, { { KEY_LEFT_BRACKET, 0 }, NOKEY }, NULL },
    { "terrain.larger",      "Brush larger",   larger,                      brush_keys, { { KEY_RIGHT_BRACKET, 0 }, NOKEY }, NULL },
    // Scoped (actions.h): only while the mouse is over that panel
    { "scene.rename",        "Rename entity",  NkScene_Rename,              entity_selected, { { KEY_F2, 0 }, NOKEY }, "scene" },
    { "gizmo.move",          "Move tool",      move,                        gizmo_keys,      { { KEY_W, 0 }, NOKEY }, "viewport" },
    { "gizmo.rotate",        "Rotate tool",    rotate,                      gizmo_keys,      { { KEY_E, 0 }, NOKEY }, "viewport" },
    { "gizmo.scale",         "Scale tool",     scale,                       gizmo_keys,      { { KEY_R, 0 }, NOKEY }, "viewport" },
    { "files.rename",        "Rename file",    NkFiles_Rename,              file_selected,   { { KEY_F2, 0 }, NOKEY }, "files" },
    { "files.delete",        "Delete file",    NkFiles_Delete,              file_selected,   { { KEY_DELETE, 0 }, NOKEY }, "files" },
};

static void macro_begin(const char *label) { History_Begin(label); }
static void macro_end(void) { History_End(); }

static void register_all(void) {
    Actions_Clear();
    for (size_t i = 0; i < sizeof actions / sizeof actions[0]; i++) Actions_Register(&actions[i]);
}

void EditorActions_Reload(void) {
    register_all();
    Config c;
    if (Config_Load(&c, path)) Actions_LoadConfig(&c);
    Config_Clear(&c);
    Actions_SaveConfig(&c);
    Config_Save(&c, path, "EndBullet Editor shortcuts: action = Ctrl+Shift+Key, ... (none: no shortcut);"
                          " macro.<name> = action, action | shortcut");
    Log_Info("Shortcuts from %s", path);
}

void EditorActions_Init(const char *settings_dir) {
    snprintf(path, sizeof path, "%s/shortcuts.cfg", settings_dir);
    Actions_SetMacroHooks(macro_begin, macro_end);
    EditorActions_Reload();
}

// The panel under the mouse has the focus for scoped shortcuts
static const char *focus(void) {
    if (NkFiles_Hovered()) return "files";
    if (NkScene_Hovered()) return "scene";
    if (Viewport_Hovered()) return "viewport";
    return NULL;
}

void EditorActions_Frame(void) {
    Actions_SetFocus(focus());
    bool ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
    bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    bool alt = IsKeyDown(KEY_LEFT_ALT) || IsKeyDown(KEY_RIGHT_ALT);
    Actions_Poll(IsKeyPressed, (ctrl ? ACTION_CTRL : 0) | (shift ? ACTION_SHIFT : 0) | (alt ? ACTION_ALT : 0));
}
