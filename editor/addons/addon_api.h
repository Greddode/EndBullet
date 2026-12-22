#ifndef EDITOR_ADDON_API_H
#define EDITOR_ADDON_API_H
// EndBullet Editor add-ons: code that adds to the editor (tools, panels, menu items,
// components, asset types, undoable commands) through one versioned table of functions,
// the EditorAPI.
//
// AN ADD-ON is described by an AddonInfo: its id, name, version, the API version it was built
// for, and its hooks. init(api) is where it registers what it adds; the api pointer stays
// valid until shutdown. Every hook but init is optional.
//
// BUILT-IN add-ons are compiled into the editor (the mesh tool is one) and are on unless a
// project turns them off. NATIVE add-ons are shared libraries in a project's addons folder:
//     <project>/addons/<folder>/addon.json   { "id": "my_tool", "name": "My Tool",
//                                               "version": "1.0", "library": "my_tool" }
//     <project>/addons/<folder>/my_tool.so   (my_tool.dll on Windows)
// They are off until turned on in the Add-ons panel (they run native code: only turn on what
// you trust). The library exports one C function, EB_ADDON_ENTRY_SYMBOL, that returns its
// AddonInfo:
//     EB_ADDON_EXPORT const AddonInfo *EndBullet_Addon(void) { return &info; }
// It links engine_shared (the editor's own engine) and includes the editor's headers; if it
// draws UI it compiles its own copy of Nuklear with the editor's settings (ui/nk_config.h),
// which works on the context the editor passes to it.
//
// The editor refuses an add-on whose api_version differs from EB_ADDON_API_VERSION, or whose
// id another add-on already has. While an add-on is turned off its tools, panels, menu items,
// actions and hooks do nothing; its component types stay registered so scenes keep their data.
//
// UNDO. Changes an add-on makes to the project should go through commands (undo/command.h):
// api->command_run for a change it makes now, api->command_record for one already made. The
// CommandType must stay loaded while the history holds it: a native add-on that is turned off
// clears the history first.
#include <stdbool.h>
#include <stddef.h>
#include <raylib.h>
#include "engine/ecs.h"
#include "engine/scene.h"
#include "engine/scene_render.h"
#include "engine/reflect.h"
#include "undo/command.h"
#include "app/actions.h"
#include "scene/inspector.h"

#define EB_ADDON_API_VERSION   1
#define EB_ADDON_ENTRY_SYMBOL  "EndBullet_Addon"
#if defined(_WIN32)
#define EB_ADDON_EXPORT __declspec(dllexport)
#else
#define EB_ADDON_EXPORT __attribute__((visibility("default")))
#endif

struct nk_context;
typedef struct EditorAPI EditorAPI;

typedef struct {
    const char *id;               // unique, letters digits _ and .
    const char *name;             // shown in the Add-ons panel
    const char *version;
    const char *description;      // one line (may be NULL)
    int         api_version;      // EB_ADDON_API_VERSION
    bool (*init)(const EditorAPI *api);       // registers; false: the add-on stays off
    void (*shutdown)(void);
    void (*project_opened)(void);
    void (*project_closed)(void);
    bool (*save)(void);           // the project is being saved: write your files (false stops the save)
    void (*frame)(float dt);      // each frame with a project open, not while playing
    void (*draw3d)(void);         // in the 3D view after the scene, inside its 3D pass
    void (*turned_on)(bool on);   // after it is turned on or off
} AddonInfo;

typedef const AddonInfo *(*AddonEntryFn)(void);

// What the 3D view shows and where the mouse is, for tools
typedef struct {
    Camera3D  camera;
    Ray       mouse_ray;            // through the mouse, in world space
    Vector2   mouse;                // in the view's pixels
    float     width, height;        // the view's size in pixels
    bool      hovered;              // the mouse is over the view and nothing covers it
    bool      busy;                 // flying or panning the camera: leave the mouse alone
} AddonView;

// A viewport tool: while it is the active tool the view's left mouse is its own
typedef struct {
    const char *id, *label;
    const char *hint;               // the view's help line (may be NULL)
    void (*activate)(void);
    void (*deactivate)(void);
    void (*frame)(const AddonView *view);    // each frame while active
    void (*draw3d)(const AddonView *view);   // inside the 3D pass, while active
} AddonTool;

typedef void (*AddonPanelDraw)(struct nk_context *ctx, void *user);

struct EditorAPI {
    int    version;                 // EB_ADDON_API_VERSION
    size_t size;                    // sizeof(EditorAPI): later versions only add at the end

    // ----- The project and its scene -----
    bool        (*has_project)(void);
    const char *(*project_root)(void);
    const char *(*project_path)(const char *rel);       // root/rel (a rotating buffer: copy it)
    World      *(*world)(void);                         // the edited scene (NULL with no project)
    SceneIds    (*scene_ids)(void);
    ModelCache *(*models)(void);
    bool        (*playing)(void);
    void        (*mark_dirty)(void);                    // unsaved changes
    unsigned    (*frame_number)(void);

    // ----- Selection (entities) -----
    int    (*selection_count)(void);
    Entity (*selection_get)(int i);
    Entity (*selection_primary)(void);
    void   (*select)(Entity e);                         // just this one (ENTITY_NULL: none)

    // ----- Scene changes, each one undo step (or part of an open transaction) -----
    Entity (*create_entity)(const char *name, Entity parent, Vector3 world_pos);
    void   (*add_component)(Entity e, ComponentId c);   // with the type's defaults
    void   (*remove_component)(Entity e, ComponentId c);
    // A component's bytes changed in place: records before -> after
    void   (*record_values)(Entity e, ComponentId c, const void *before, const void *after, unsigned size);

    // ----- Undo (undo/command.h) -----
    bool (*command_run)(const CommandType *type, const void *data, size_t size);
    void (*command_record)(const CommandType *type, const void *data, size_t size, bool join);
    void (*begin)(const char *label);                   // a transaction: one undo step
    void (*end)(void);
    unsigned (*press_id)(void);                         // counts left-mouse presses (to join drags)

    // ----- Registration (in init) -----
    bool (*add_action)(const Action *a);                // menus, shortcuts, macros (actions.h)
    bool (*add_panel)(const char *id, const char *title, AddonPanelDraw draw, void *user);
    // An item in a menu of the menu bar ("Tools") or the view's right-click menu ("Create"):
    // runs the action
    bool (*add_menu_item)(const char *menu, const char *label, const char *action_id);
    bool (*add_tool)(const AddonTool *t);
    bool (*add_component_type)(const TypeInfo *t);       // reflected: scenes, the inspector
    void (*add_field_drawer)(const InspectorFieldDrawer *d);
    void (*add_component_drawer)(const char *type_name, InspectorComponentDraw draw);
    bool (*add_model_loader)(const ModelLoader *l);       // a model file format (scene_render.h)

    // ----- Tools and the view -----
    bool        (*activate_tool)(const char *id);        // NULL: back to the select tool
    const char *(*active_tool)(void);                    // NULL if none of the add-ons'
    bool        (*view)(AddonView *out);                 // false if the view is not on screen
    void        (*focus_on)(Vector3 p);
    Vector3     (*place_point)(void);                    // where a new entity goes (the ground ahead)
    int         (*gizmo_mode)(void);                     // 0 move, 1 rotate, 2 scale (W E R)
    void        (*show_panel)(const char *id);            // opens a registered panel on top of its tabs

    // ----- Messages -----
    void (*log)(int level, const char *text);            // 0 info, 1 warning, 2 error
    bool (*text_editing)(void);                          // a text field has the keyboard
};

#endif
