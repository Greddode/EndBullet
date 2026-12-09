#include "editor.h"
#include "actions.h"
#include "nk_panels.h"
#include "engine/log.h"
#include <raymath.h>
#include <stdio.h>

// The editor's actions (actions.h): what menus, shortcuts and macros run. Shortcuts and
// macros can be changed in shortcuts.cfg, next to editor.cfg; it is written on start with
// every action and its shortcuts, so it lists what there is.

static char path[PROJECT_PATH_MAX + 32];

static bool project(void) { return ed.has_project; }
static bool editing(void) { return ed.has_project && !Play_IsPlaying(); }
// Delete and duplicate act on the selection when the mouse is over the scene
static bool scene_keys(void) {
    return editing() && ed.tool == TOOL_SELECT && (Viewport_Hovered() || NkScene_Hovered());
}

static void save(void) { Editor_Save(); }
static void upgrade(void) { MigrateEdit_Run(); }
static void create_entity(void) { SceneEdit_Create("Entity", ENTITY_NULL, Viewport_PlacePoint(), NULL); }
static void create_camera(void) { SceneEdit_CreateCamera(Vector3Add(Viewport_PlacePoint(), (Vector3){ 0, 1.7f, 0 })); }

#define NOKEY { 0, 0 }
#define CTRL ACTION_CTRL
#define SHIFT ACTION_SHIFT

static const Action actions[] = {
    { "app.quit",            "Quit",           Editor_Quit,                 NULL,       { { KEY_Q, CTRL }, NOKEY } },
    { "file.save",           "Save",           save,                        project,    { { KEY_S, CTRL }, NOKEY } },
    { "file.autosave",       "Autosave now",   AutosaveEdit_Now,            project,    { NOKEY, NOKEY } },
    { "file.upgrade",        "Upgrade project files", upgrade,             editing,    { NOKEY, NOKEY } },
    { "file.export",         "Export game",    Editor_Export,               editing,    { NOKEY, NOKEY } },
    { "file.close",          "Close project",  Editor_Close,                project,    { NOKEY, NOKEY } },
    { "edit.undo",           "Undo",           Editor_Undo,                 project,    { { KEY_Z, CTRL }, NOKEY } },
    { "edit.redo",           "Redo",           Editor_Redo,                 project,    { { KEY_Z, CTRL | SHIFT }, { KEY_Y, CTRL } } },
    { "play.toggle",         "Play / Stop",    Play_Toggle,                 project,    { { KEY_F5, 0 }, NOKEY } },
    { "scene.delete",        "Delete",         SceneEdit_DeleteSelected,    scene_keys, { { KEY_DELETE, 0 }, NOKEY } },
    { "scene.duplicate",     "Duplicate",      SceneEdit_DuplicateSelected, scene_keys, { { KEY_D, CTRL }, NOKEY } },
    { "scene.create_entity", "Create entity",  create_entity,               editing,    { NOKEY, NOKEY } },
    { "scene.create_camera", "Create camera",  create_camera,               editing,    { NOKEY, NOKEY } },
    { "view.frame_terrain",  "Frame terrain",  Editor_FrameTerrain,         project,    { NOKEY, NOKEY } },
    { "log.show",            "Show log",       NkLog_Show,                  NULL,       { { KEY_L, CTRL | SHIFT }, NOKEY } },
    { "log.clear",           "Clear log",      NkLog_Clear,                 NULL,       { NOKEY, NOKEY } },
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

void EditorActions_Frame(void) {
    bool ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
    bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    bool alt = IsKeyDown(KEY_LEFT_ALT) || IsKeyDown(KEY_RIGHT_ALT);
    Actions_Poll(IsKeyPressed, (ctrl ? ACTION_CTRL : 0) | (shift ? ACTION_SHIFT : 0) | (alt ? ACTION_ALT : 0));
}
