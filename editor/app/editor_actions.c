#include "app/editor.h"
#include "app/actions.h"
#include "app/prefs.h"
#include "ui/nk_panels.h"
#include "script/script_ide.h"
#include "assets/files.h"
#include "ui/nk_shell.h"
#include "engine/log.h"
#include "addons/addons.h"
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
    return editing() && ((ed.tool == TOOL_SELECT && Viewport_Hovered()) || NkScene_Hovered() || NkUi_Hovered());
}
static bool ui_keys(void) { return editing() && NkUi_Hovered() && Selection_Primary(); }

// Terrain brush keys work wherever the mouse is, but not while flying the camera
static bool brush_keys(void) { return editing() && !Viewport_Flying(); }
static bool in_terrain(void) { return brush_keys() && ed.tool == TOOL_TERRAIN; }
static bool not_terrain(void) { return brush_keys() && ed.tool != TOOL_TERRAIN; }
static bool gizmo_keys(void) { return editing() && (ed.tool == TOOL_SELECT || ed.tool == TOOL_ADDON) && !Viewport_Flying(); }   // add-on tools use the mode too
static bool can_frame(void) { return project() && !Viewport_Flying(); }
static bool file_selected(void) { return project() && Files_Selected()[0]; }
static bool entity_selected(void) { return editing() && Selection_Primary(); }

static void save(void) { Editor_Save(); }
static void upgrade(void) { MigrateEdit_Run(); }
static void toggle_play_colliders(void) { ColliderView_ShowInPlay(!ColliderView_ShownInPlay()); }
static void toggle_play_nav(void) { NavEdit_ShowInPlay(!NavEdit_ShownInPlay()); }
static void create_entity(void) { SceneEdit_Create("Entity", ENTITY_NULL, Viewport_PlacePoint(), NULL); }
static void create_camera(void) { SceneEdit_CreateCamera(Vector3Add(Viewport_PlacePoint(), (Vector3){ 0, 1.7f, 0 })); }

static void select_tool(void)  { Viewport_SetTool(TOOL_SELECT); }
static void terrain_tool(void) { Viewport_SetTool(TOOL_TERRAIN); }
static void move(void)    { Gizmo_SetMode(GIZMO_MOVE); }
static void rotate(void)  { Gizmo_SetMode(GIZMO_ROTATE); }
static void scale(void)   { Gizmo_SetMode(GIZMO_SCALE); }
static void snap_toggle(void) { Prefs()->snap_on = !Prefs()->snap_on; }
static void raise(void)   { TerrainTool_SetOp(TERRAIN_BRUSH_RAISE); }
static void lower(void)   { TerrainTool_SetOp(TERRAIN_BRUSH_LOWER); }
static void smooth(void)  { TerrainTool_SetOp(TERRAIN_BRUSH_SMOOTH); }
static void flatten(void) { TerrainTool_SetOp(TERRAIN_BRUSH_FLATTEN); }
static void noise(void)   { TerrainTool_SetOp(TERRAIN_BRUSH_NOISE); }
static void paint(void)   { TerrainTool_SetOp(TERRAIN_BRUSH_PAINT); }
static void smaller(void) { TerrainTool_ScaleRadius(1.0f / 1.2f); }
static void larger(void)  { TerrainTool_ScaleRadius(1.2f); }

static void show_3d(void) { Viewport_Set2D(false); NkShell_SetWorkspace(NK_WORKSPACE_3D); }
static void show_2d(void) { NkShell_SetWorkspace(NK_WORKSPACE_2D); }
static void toggle_2d(void) { if (NkShell_Workspace() == NK_WORKSPACE_2D) show_3d(); else show_2d(); }
static void create_sprite(void) { SceneEdit_CreateSprite("", Viewport_PlacePoint()); }
static void create_camera_2d(void) { SceneEdit_CreateCamera2D(Viewport_PlacePoint()); }
static void show_script(void) { NkShell_SetWorkspace(NK_WORKSPACE_SCRIPT); }
static void show_ui(void) { NkShell_SetWorkspace(NK_WORKSPACE_UI); }
static bool script_keys(void) { return NkScript_Focused(); }
static bool script_debugging(void) { return NkScript_Focused() && ScriptIde_DebugStopped(); }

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
    { "scene.create_sprite", "Create sprite",  create_sprite,               editing,    { NOKEY, NOKEY }, NULL },
    { "scene.create_camera2d", "Create 2D camera", create_camera_2d,         editing,    { NOKEY, NOKEY }, NULL },
    { "view.2d",             "2D view on / off", toggle_2d,                 editing,    { { KEY_TWO, CTRL }, NOKEY }, NULL },
    { "view.frame",          "Frame selection", Viewport_FrameSelection,   can_frame,  { { KEY_F, 0 }, NOKEY }, NULL },
    { "view.frame_terrain",  "Frame terrain",  Editor_FrameTerrain,         project,    { NOKEY, NOKEY }, NULL },
    { "log.show",            "Show log",       NkLog_Show,                  NULL,       { { KEY_L, CTRL | SHIFT }, NOKEY }, NULL },
    { "profiler.show",       "Show profiler",  NkProfiler_Show,             project,    { { KEY_P, CTRL | SHIFT }, NOKEY }, NULL },
    { "editor.palette",      "Command palette", NkPalette_Show,             NULL,       { { KEY_K, CTRL }, NOKEY }, NULL },
    { "view.play_colliders", "Show colliders while playing", toggle_play_colliders, NULL, { { 0, 0 }, NOKEY }, NULL },
    { "view.play_navigation", "Show navigation while playing", toggle_play_nav, NULL, { { 0, 0 }, NOKEY }, NULL },
    { "editor.settings",     "Settings",       NkSettings_Show,             NULL,       { { KEY_COMMA, CTRL }, NOKEY }, NULL },
    { "log.clear",           "Clear log",      NkLog_Clear,                 NULL,       { NOKEY, NOKEY }, NULL },
    { "view.3d",             "3D view",        show_3d,                     project,    { { KEY_F2, CTRL }, NOKEY }, NULL },
    { "view.script",         "Script editor",  show_script,                 project,    { { KEY_F3, CTRL }, NOKEY }, NULL },
    { "view.ui",             "UI editor",      show_ui,                     project,    { { KEY_F4, CTRL }, NOKEY }, NULL },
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
    { "gizmo.snap",          "Toggle snapping", snap_toggle,                gizmo_keys,      { { KEY_Y, 0 }, NOKEY }, "viewport" },
    { "ui.nudge_left",       "Nudge left",     NkUi_NudgeLeft,              ui_keys,         { { KEY_LEFT, 0 }, NOKEY }, "ui" },
    { "ui.nudge_right",      "Nudge right",    NkUi_NudgeRight,             ui_keys,         { { KEY_RIGHT, 0 }, NOKEY }, "ui" },
    { "ui.nudge_up",         "Nudge up",       NkUi_NudgeUp,                ui_keys,         { { KEY_UP, 0 }, NOKEY }, "ui" },
    { "ui.nudge_down",       "Nudge down",     NkUi_NudgeDown,              ui_keys,         { { KEY_DOWN, 0 }, NOKEY }, "ui" },
    { "ui.nudge_left_far",   "Nudge left 10",  NkUi_NudgeLeftFar,           ui_keys,         { { KEY_LEFT, SHIFT }, NOKEY }, "ui" },
    { "ui.nudge_right_far",  "Nudge right 10", NkUi_NudgeRightFar,          ui_keys,         { { KEY_RIGHT, SHIFT }, NOKEY }, "ui" },
    { "ui.nudge_up_far",     "Nudge up 10",    NkUi_NudgeUpFar,             ui_keys,         { { KEY_UP, SHIFT }, NOKEY }, "ui" },
    { "ui.nudge_down_far",   "Nudge down 10",  NkUi_NudgeDownFar,           ui_keys,         { { KEY_DOWN, SHIFT }, NOKEY }, "ui" },
    { "files.rename",        "Rename file",    NkFiles_Rename,              file_selected,   { { KEY_F2, 0 }, NOKEY }, "files" },
    { "files.delete",        "Delete file",    NkFiles_Delete,              file_selected,   { { KEY_DELETE, 0 }, NOKEY }, "files" },
    // The script editor (nk_script.c), while its text has the keyboard. Keys without Ctrl or
    // Alt type there (see EditorActions_Frame), so these need one (F keys excepted).
    { "script.save",         "Save script",    NkScript_Save,               script_keys,     { { KEY_S, CTRL }, NOKEY }, "script" },
    { "script.close",        "Close script",   NkScript_Close,              script_keys,     { { KEY_W, CTRL }, NOKEY }, "script" },
    { "script.undo",         "Undo typing",    NkScript_Undo,               script_keys,     { { KEY_Z, CTRL }, NOKEY }, "script" },
    { "script.redo",         "Redo typing",    NkScript_Redo,               script_keys,     { { KEY_Z, CTRL | SHIFT }, { KEY_Y, CTRL } }, "script" },
    { "script.cut",          "Cut",            NkScript_Cut,                script_keys,     { { KEY_X, CTRL }, NOKEY }, "script" },
    { "script.copy",         "Copy",           NkScript_Copy,               script_keys,     { { KEY_C, CTRL }, NOKEY }, "script" },
    { "script.paste",        "Paste",          NkScript_Paste,              script_keys,     { { KEY_V, CTRL }, NOKEY }, "script" },
    { "script.select_all",   "Select all",     NkScript_SelectAll,          script_keys,     { { KEY_A, CTRL }, NOKEY }, "script" },
    { "script.comment",      "Comment lines",  NkScript_Comment,            script_keys,     { { KEY_SLASH, CTRL }, { KEY_K, CTRL } }, "script" },
    { "script.duplicate",    "Duplicate lines", NkScript_Duplicate,         script_keys,     { { KEY_D, CTRL }, NOKEY }, "script" },
    { "script.find",         "Find",           NkScript_Find,               script_keys,     { { KEY_F, CTRL }, NOKEY }, "script" },
    { "script.replace",      "Replace",        NkScript_Replace,            script_keys,     { { KEY_H, CTRL }, { KEY_R, CTRL } }, "script" },
    { "script.find_next",    "Find next",      NkScript_FindNext,           script_keys,     { { KEY_F3, 0 }, { KEY_G, CTRL } }, "script" },
    { "script.find_prev",    "Find previous",  NkScript_FindPrev,           script_keys,     { { KEY_F3, SHIFT }, { KEY_G, CTRL | SHIFT } }, "script" },
    { "script.goto_line",    "Go to line",     NkScript_GotoLine,           script_keys,     { { KEY_L, CTRL }, NOKEY }, "script" },
    { "script.goto_definition", "Go to definition", NkScript_GotoDefinition, script_keys, { { KEY_F12, 0 }, NOKEY }, "script" },
    { "script.find_uses",    "Find uses",      NkScript_FindUses,           script_keys,     { { KEY_F12, SHIFT }, NOKEY }, "script" },
    { "script.rename",       "Rename name",    NkScript_Rename,             script_keys,     { { KEY_F2, 0 }, NOKEY }, "script" },
    { "script.back",         "Back to where I was", NkScript_Back,          script_keys,     { { KEY_LEFT, ACTION_ALT }, NOKEY }, "script" },
    { "script.toggle_breakpoint", "Toggle breakpoint", NkScript_ToggleBreakpoint, script_keys, { { KEY_F9, 0 }, NOKEY }, "script" },
    { "script.debug_continue", "Continue (debugger)", NkScript_DebugContinue, script_debugging, { { KEY_F8, 0 }, NOKEY }, "script" },
    { "script.debug_into",   "Step into",      NkScript_DebugInto,          script_debugging, { { KEY_F11, 0 }, NOKEY }, "script" },
    { "script.debug_over",   "Step over",      NkScript_DebugOver,          script_debugging, { { KEY_F10, 0 }, NOKEY }, "script" },
    { "script.debug_out",    "Step out",       NkScript_DebugOut,           script_debugging, { { KEY_F11, SHIFT }, NOKEY }, "script" },
    { "script.next_tab",     "Next script",    NkScript_NextTab,            script_keys,     { { KEY_TAB, CTRL }, { KEY_PAGE_DOWN, CTRL } }, "script" },
    { "script.prev_tab",     "Previous script", NkScript_PrevTab,           script_keys,     { { KEY_TAB, CTRL | SHIFT }, { KEY_PAGE_UP, CTRL } }, "script" },
};

static void macro_begin(const char *label) { History_Begin(label); }
static void macro_end(void) { History_End(); }

static void register_all(void) {
    Actions_Clear();
    for (size_t i = 0; i < sizeof actions / sizeof actions[0]; i++) Actions_Register(&actions[i]);
    Addons_RegisterActions();                     // what add-ons registered (addons.h)
}

void EditorActions_Reload(void) {
    register_all();
    static Config c;                              // large: not on the stack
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

// The script editor while it has the keyboard, else the panel under the mouse, has the focus
// for scoped shortcuts
static const char *focus(void) {
    if (NkScript_Focused()) return "script";
    if (NkFiles_Hovered()) return "files";
    if (NkScene_Hovered()) return "scene";
    if (Viewport_Hovered()) return "viewport";
    if (NkUi_Hovered()) return "ui";
    return NULL;
}

// While the script editor has the keyboard, keys typed without Ctrl or Alt are text: only
// F keys reach the actions then
static bool command_key(int key) { return IsKeyPressed(key) && key >= KEY_F1 && key <= KEY_F12; }

// While a text field has the keyboard: F keys, and Ctrl or Alt with a key the field does not
// use itself (it copies, cuts, pastes, selects all, undoes and moves by words)
static bool field_key(int key) {
    if (command_key(key)) return true;
    switch (key) {
    case KEY_C: case KEY_X: case KEY_V: case KEY_A: case KEY_Z: case KEY_Y:
    case KEY_LEFT: case KEY_RIGHT: case KEY_UP: case KEY_DOWN: case KEY_HOME: case KEY_END:
    case KEY_BACKSPACE: case KEY_DELETE: case KEY_ENTER: case KEY_TAB:
        return false;
    default:
        return IsKeyPressed(key);
    }
}

void EditorActions_Frame(void) {
    bool ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
    bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    bool alt = IsKeyDown(KEY_LEFT_ALT) || IsKeyDown(KEY_RIGHT_ALT);
    bool field = Editor_TextEditing();
    Actions_SetFocus(NkScript_Focused() ? "script" : field ? NULL : focus());   // a field: the global ones
    bool typing = (field || NkScript_Focused()) && !ctrl && !alt;
    unsigned mods = (ctrl ? ACTION_CTRL : 0) | (shift ? ACTION_SHIFT : 0) | (alt ? ACTION_ALT : 0);
    if (field && !typing) { Actions_Poll(field_key, mods); return; }
    Actions_Poll(typing ? command_key : IsKeyPressed, mods);
}
