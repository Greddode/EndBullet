#ifndef EDITOR_ADDONS_H
#define EDITOR_ADDONS_H
// The editor's side of add-ons (addon_api.h): the list of them, turning them on and off,
// and the places the editor calls them from.
//
//   addons.c        the registry, the EditorAPI, and what the editor calls each frame
//   addon_loader.c  finding native add-ons in a project and loading their libraries (stands alone)
//   nk_addons.c     the Add-ons panel
//
// Which add-ons are on is kept per project in project.json: "addons_off" lists built-in ones
// turned off, "addons_on" native ones turned on (comma-separated ids).
#include "addons/addon_api.h"

#define ADDONS_MAX 32

typedef struct {
    const AddonInfo *info;          // NULL for a native add-on not loaded
    bool  builtin;
    bool  on;
    bool  failed;                   // init or loading failed: see the log
    char  id[64], name[96], version[32], description[160];
    char  folder[512];              // native: its folder
    char  library[512];             // native: its library file
    void *handle;                   // native: the loaded library
    char  script[512];              // Lua: its script's full path ("" for built-in and native ones)
    struct LuaAddon *lua;           // Lua: its running state
    bool  asked;                    // waiting for the user to allow it to run (the trust prompt)
} Addon;
#define ADDON_IS_LUA(a) ((a)->script[0] && !(a)->library[0])

void Addons_Init(void);                       // before the actions and panels: registers the built-in add-ons
void Addons_Shutdown(void);
void Addons_RegisterActions(void);            // again, after Actions_Clear (editor_actions.c)
void Addons_AddPanels(void);                  // into the dock (nk_shell.c)
void Addons_ProjectOpened(void);              // finds native add-ons, applies the project's on/off lists
void Addons_ProjectClosed(void);              // unloads native ones
bool Addons_Save(void);                       // each add-on's save hook
void Addons_Frame(float dt);
void Addons_Draw3D(void);                     // inside the view's 3D pass
// The view's tool: true while an add-on tool is active (it had the mouse this frame)
bool Addons_ViewportFrame(void);
const char *Addons_Hint(void);                // the active tool's hint, or NULL
void Addons_DeactivateTool(void);             // another tool was picked
void Addons_MenuItems(struct nk_context *ctx, const char *menu, bool (*item)(struct nk_context *, const char *));
int  Addons_MenuCount(const char *menu);         // items in that menu now

// ---- Trust (addon_trust.h): add-ons that are not built in ask before they first run, and again
// when their files change. The prompt is one at a time, in the order asked.
int  Addons_TrustRequest(void);                      // the add-on being asked about, or -1
void Addons_TrustAnswer(bool allow);                 // the user's answer; allowing turns it on
// Install a package (addon_pack.h) into the project's addons folder; the add-on appears in the
// list, off. why/id_out as AddonPack_Install.
bool Addons_Install(const char *package, bool replace, char *id_out, char *why, size_t why_size);
// Pack an add-on found in the project into <project>/<id>.ebaddon (path in out)
bool Addons_Package(int i, char *out, size_t out_size, char *why, size_t why_size);

int  Addons_Count(void);
const Addon *Addons_At(int i);
bool Addons_SetOn(int i, bool on);            // remembered in the project (unsaved change)
const EditorAPI *Addons_API(void);
bool Addons_IsOn(const char *id);
void Addons_ShowPanel(const char *id);
#endif
