// Add-ons: the registry, the EditorAPI handed to them, and the editor's calls into them
// (addons.h, addon_api.h)
#include "app/editor.h"
#include "ui/nk_palette.h"
#include "addons/addons.h"
#include "addons/addon_loader.h"
#include "addons/addon_pack.h"
#include "addons/addon_trust.h"
#include "addons/lua_addon.h"
#include "ui/nk_dock.h"
#include "ui/nk_shell.h"
#include "engine/log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The built-in add-ons, compiled into the editor
const AddonInfo *MeshTool_Addon(void);                 // addons/mesh_tool
static AddonEntryFn const builtins[] = { MeshTool_Addon };

#define MAX_REG 128

static Addon addons[ADDONS_MAX];
static int   addon_count;
static int   registering = -1;      // the add-on whose init is running (owns what it registers)

typedef struct { Action a; int owner; } RegAction;
typedef struct { char id[64], title[64]; AddonPanelDraw draw; void *user; int owner; int dock; } RegPanel;
typedef struct { char menu[32], label[64], action[64]; int owner; } RegItem;
typedef struct { AddonTool t; int owner; } RegTool;
static RegAction reg_actions[MAX_REG]; static int n_actions;
static RegPanel  reg_panels[32];       static int n_panels;
static RegItem   reg_items[MAX_REG];   static int n_items;
static RegTool   reg_tools[32];        static int n_tools;
static int active_tool = -1;
static bool panels_added;
static bool actions_changed;        // an add-on took back an action it had before: the table needs rebuilding
static const AddonInfo lua_stub = { .name = "Lua add-on", .api_version = EB_ADDON_API_VERSION };   // stands for a Lua add-on's hooks
void LuaAddonUI_Install(void);      // lua_addon_ui.c

static void draw_panel(struct nk_context *ctx, void *user);
static bool owner_on(int owner) { return owner >= 0 && owner < addon_count && addons[owner].on && addons[owner].info; }

// ---------- The API ----------

static bool api_has_project(void) { return ed.has_project; }
static const char *api_root(void) { return ed.has_project ? ed.project.root : ""; }
static const char *api_path(const char *rel) { return ed.has_project ? Project_Path(&ed.project, rel) : rel; }
static World *api_world(void) { return ed.has_project ? ed.world : NULL; }
static SceneIds api_ids(void) { return ed.ids; }
static ModelCache *api_models(void) { return ed.models; }
static bool api_playing(void) { return Play_IsPlaying(); }
static void api_dirty(void) { Editor_MarkDirty(); }
static unsigned api_frame(void) { return NkShell_FrameNumber(); }
static void api_select(Entity entity) { Selection_Set(entity); }
static Entity api_create(const char *name, Entity parent, Vector3 p) { return SceneEdit_Create(name, parent, p, NULL); }
static void api_add_comp(Entity entity, ComponentId c) { SceneEdit_AddComponent(entity, c); }
static void api_remove_comp(Entity entity, ComponentId c) { SceneEdit_RemoveComponent(entity, c); }
static void api_values(Entity entity, ComponentId c, const void *b, const void *a, unsigned size) { History_Values(entity, c, b, a, size); }
static bool api_run(const CommandType *t, const void *d, size_t size) {
    bool ok = Command_Run(t, d, size);
    if (ok) Editor_MarkDirty();
    return ok;
}
static void api_record(const CommandType *t, const void *d, size_t size, bool join) { Command_Record(t, d, size, join); Editor_MarkDirty(); }
static void api_begin(const char *label) { History_Begin(label); }
static void api_end(void) { History_End(); }
static unsigned api_press(void) { return History_PressId(); }

static bool api_add_action(const Action *a) {
    if (!a || !a->id || n_actions >= MAX_REG) return false;
    for (int i = 0; i < n_actions; i++)          // an add-on turned on again takes back its old entry
        if (strcmp(reg_actions[i].a.id, a->id) == 0 && reg_actions[i].owner < 0) {
            reg_actions[i] = (RegAction){ *a, registering };
            actions_changed = true;
            return true;
        }
    reg_actions[n_actions] = (RegAction){ *a, registering };
    if (!Actions_Register(a)) return false;
    n_actions++;
    return true;
}

static bool api_add_panel(const char *id, const char *title, AddonPanelDraw draw, void *user) {
    if (!id || !draw || n_panels >= (int)(sizeof reg_panels / sizeof reg_panels[0])) return false;
    for (int i = 0; i < n_panels; i++)           // an add-on turned on again takes back its tab
        if (strcmp(reg_panels[i].id, id) == 0 && reg_panels[i].owner < 0) {
            snprintf(reg_panels[i].title, sizeof reg_panels[i].title, "%s", title ? title : id);
            reg_panels[i].draw = draw;
            reg_panels[i].user = user;
            reg_panels[i].owner = registering;
            return true;
        }
    RegPanel *p = &reg_panels[n_panels++];
    snprintf(p->id, sizeof p->id, "%s", id);
    snprintf(p->title, sizeof p->title, "%s", title ? title : id);
    p->draw = draw;
    p->user = user;
    p->owner = registering;
    p->dock = -1;
    if (panels_added) p->dock = NkDock_Add(p->id, p->title, draw_panel, p);   // after start: its own tab, closed
    return true;
}

static bool api_add_item(const char *menu, const char *label, const char *action) {
    if (!menu || !label || !action || n_items >= MAX_REG) return false;
    for (int i = 0; i < n_items; i++)
        if (reg_items[i].owner < 0 && strcmp(reg_items[i].menu, menu) == 0 && strcmp(reg_items[i].label, label) == 0 && strcmp(reg_items[i].action, action) == 0) {
            reg_items[i].owner = registering;
            return true;
        }
    RegItem *it = &reg_items[n_items++];
    snprintf(it->menu, sizeof it->menu, "%s", menu);
    snprintf(it->label, sizeof it->label, "%s", label);
    snprintf(it->action, sizeof it->action, "%s", action);
    it->owner = registering;
    return true;
}

static bool api_add_tool(const AddonTool *t) {
    if (!t || !t->id || n_tools >= (int)(sizeof reg_tools / sizeof reg_tools[0])) return false;
    reg_tools[n_tools++] = (RegTool){ *t, registering };
    return true;
}

static bool api_add_type(const TypeInfo *t) {
    if (!t || !Reflect_Validate(t)) return false;
    const TypeInfo *own = addons[registering >= 0 ? registering : 0].builtin ? t : Reflect_Own(t);
    if (!own || (!Reflect_Register(own) && Reflect_Find(own->name) != own)) return false;
    if (ed.world) World_RegisterComponent(ed.world, own);
    return true;
}

static void api_field_drawer(const InspectorFieldDrawer *d) { Inspector_AddFieldDrawer(d); }
static void api_comp_drawer(const char *type, InspectorComponentDraw draw) { Inspector_AddComponentDrawer(type, draw); }
static bool api_loader(const ModelLoader *l) { return ModelCache_AddLoader(l); }

static bool api_activate(const char *id) {
    if (!id) { if (ed.tool == TOOL_ADDON) Viewport_SetTool(TOOL_SELECT); return true; }
    for (int i = 0; i < n_tools; i++) {
        if (strcmp(reg_tools[i].t.id, id) != 0 || !owner_on(reg_tools[i].owner)) continue;
        if (active_tool == i && ed.tool == TOOL_ADDON) return true;
        if (ed.tool == TOOL_ADDON) Addons_DeactivateTool();
        Viewport_SetTool(TOOL_ADDON);
        active_tool = i;
        if (reg_tools[i].t.activate) reg_tools[i].t.activate();
        return true;
    }
    return false;
}

static const char *api_active(void) {
    return ed.tool == TOOL_ADDON && active_tool >= 0 ? reg_tools[active_tool].t.id : NULL;
}

static bool api_view(AddonView *out) {
    Rectangle r;
    if (!Viewport_ScreenRect(&r)) return false;
    Vector2 m = GetMousePosition();
    *out = (AddonView){
        .camera = Viewport_Camera(), .mouse_ray = Viewport_MouseRay(),
        .mouse = { m.x - r.x, m.y - r.y }, .width = r.width, .height = r.height,
        .hovered = Viewport_Hovered(), .busy = Viewport_Busy(),
    };
    return true;
}

static void api_focus(Vector3 p) { Viewport_FocusOn(p); }
static Vector3 api_place(void) { return Viewport_PlacePoint(); }
static void api_show_panel(const char *id) { Addons_ShowPanel(id); }
static int api_gizmo(void) { return (int)Gizmo_Mode(); }
static void api_log(int level, const char *text) {
    if (level >= 2) Log_Error("%s", text);
    else if (level == 1) Log_Warning("%s", text);
    else Log_Info("%s", text);
}
static bool api_text(void) { return Editor_TextEditing(); }

static const EditorAPI api = {
    .version = EB_ADDON_API_VERSION, .size = sizeof(EditorAPI),
    .has_project = api_has_project, .project_root = api_root, .project_path = api_path, .world = api_world,
    .scene_ids = api_ids, .models = api_models, .playing = api_playing, .mark_dirty = api_dirty, .frame_number = api_frame,
    .selection_count = Selection_Count, .selection_get = Selection_Get, .selection_primary = Selection_Primary, .select = api_select,
    .create_entity = api_create, .add_component = api_add_comp, .remove_component = api_remove_comp, .record_values = api_values,
    .command_run = api_run, .command_record = api_record, .begin = api_begin, .end = api_end, .press_id = api_press,
    .add_action = api_add_action, .add_panel = api_add_panel, .add_menu_item = api_add_item, .add_tool = api_add_tool,
    .add_component_type = api_add_type, .add_field_drawer = api_field_drawer, .add_component_drawer = api_comp_drawer,
    .add_model_loader = api_loader,
    .activate_tool = api_activate, .active_tool = api_active, .view = api_view, .focus_on = api_focus, .place_point = api_place, .gizmo_mode = api_gizmo, .show_panel = api_show_panel,
    .log = api_log, .text_editing = api_text,
};

const EditorAPI *Addons_API(void) { return &api; }

// ---------- On and off ----------

static bool gate(const char *id) {
    for (int i = 0; i < n_actions; i++)
        if (strcmp(reg_actions[i].a.id, id) == 0) return owner_on(reg_actions[i].owner);
    return true;
}

// id in a comma-separated list
static bool listed(const char *list, const char *id) {
    size_t n = strlen(id);
    for (const char *p = list; p && *p;) {
        while (*p == ' ' || *p == ',') p++;
        const char *e = p;
        while (*e && *e != ',') e++;
        const char *t = e;
        while (t > p && t[-1] == ' ') t--;
        if ((size_t)(t - p) == n && strncmp(p, id, n) == 0) return true;
        p = e;
    }
    return false;
}

static void write_lists(void) {
    if (!ed.has_project) return;
    char off[512] = "", on[512] = "";
    for (int i = 0; i < addon_count; i++) {
        char *list = addons[i].builtin ? off : on;
        bool want = addons[i].builtin ? !addons[i].on : addons[i].on;
        if (!want) continue;
        size_t len = strlen(list);
        snprintf(list + len, 512 - len, "%s%s", len ? "," : "", addons[i].id);
    }
    Project_SetString(&ed.project, "addons_off", off);
    Project_SetString(&ed.project, "addons_on", on);
}

static bool start(int i) {
    Addon *a = &addons[i];
    if (!a->info || !a->info->init) return false;
    registering = i;
    bool ok = a->info->init(&api);
    registering = -1;
    if (!ok) { a->failed = true; Log_Error("Add-on %s did not start (see above)", a->name); }
    return ok;
}

static void set_on(int i, bool on) {
    Addon *a = &addons[i];
    if (a->on == on) return;
    if (!on && active_tool >= 0 && reg_tools[active_tool].owner == i && ed.tool == TOOL_ADDON) Viewport_SetTool(TOOL_SELECT);
    a->on = on;
    if (a->info && a->info->turned_on) a->info->turned_on(on);
}

// Starts a Lua add-on: its script runs now and registers what it adds
static bool load_lua(int i) {
    Addon *a = &addons[i];
    char why[512];
    registering = i;
    size_t skip = strlen(a->folder) + 1;
    a->lua = LuaAddon_Create(&api, a->id, a->folder, a->script + (strlen(a->script) > skip ? skip : 0), why, sizeof why);
    registering = -1;
    if (!a->lua) { a->failed = true; Log_Error("Add-on %s: %s", a->name, why); return false; }
    a->info = &lua_stub;
    return true;
}

static bool load_native(int i) {
    Addon *a = &addons[i];
    if (a->info) return true;
    int first_action = n_actions;
    actions_changed = false;
    if (ADDON_IS_LUA(a)) {
        if (!load_lua(i)) return false;
    } else {
        AddonManifest m = { 0 };
        snprintf(m.id, sizeof m.id, "%s", a->id);
        snprintf(m.library, sizeof m.library, "%s", a->library);
        char why[256];
        a->info = AddonLoader_Load(&m, &a->handle, why, sizeof why);
        if (!a->info) { a->failed = true; Log_Error("Add-on %s: %s", a->name, why); return false; }
        if (!start(i)) { AddonLoader_Unload(a->handle); a->handle = NULL; a->info = NULL; return false; }
    }
    a->failed = false;
    if (n_actions > first_action || actions_changed) EditorActions_Reload();     // shortcuts.cfg may bind them
    Log_Info("Add-on %s %s loaded (%s from %s)", a->name, a->version, a->lua ? "Lua" : "native code", a->folder);
    if (a->lua) LuaAddon_Event(a->lua, "project_opened");
    else if (a->info->project_opened && ed.has_project) a->info->project_opened();
    return true;
}

// Drops what a native add-on registered, and the library
static void unload_native(int i) {
    Addon *a = &addons[i];
    if (!a->info || a->builtin) return;
    set_on(i, false);
    if (a->lua) LuaAddon_Event(a->lua, "project_closed");
    else if (a->info->project_closed) a->info->project_closed();
    if (a->info->shutdown) a->info->shutdown();
    if (!a->lua) History_Clear();             // its commands' functions go with the library
    for (int k = 0; k < n_tools; k++) if (reg_tools[k].owner == i) { reg_tools[k].owner = -1; reg_tools[k].t.frame = NULL; reg_tools[k].t.draw3d = NULL; }
    for (int k = 0; k < n_panels; k++) if (reg_panels[k].owner == i) reg_panels[k].owner = -1;
    for (int k = 0; k < n_items; k++) if (reg_items[k].owner == i) reg_items[k].owner = -1;
    for (int k = 0; k < n_actions; k++) if (reg_actions[k].owner == i) reg_actions[k].owner = -1;
    if (a->lua) { LuaAddon_Destroy(a->lua); a->lua = NULL; }
    else AddonLoader_Unload(a->handle);
    a->handle = NULL;
    a->info = NULL;
}

static bool trusted(Addon *a) {
    char hash[ADDON_HASH_LEN];
    return AddonTrust_Hash(a->folder, hash) && AddonTrust_Is(a->id, hash);
}

static int first_asked(void) {
    for (int i = 0; i < addon_count; i++) if (addons[i].asked) return i;
    return -1;
}

int Addons_TrustRequest(void) { return first_asked(); }

void Addons_TrustAnswer(bool allow) {
    int i = first_asked();
    if (i < 0) return;
    Addon *a = &addons[i];
    a->asked = false;
    if (!allow) { Log_Info("Add-on %s was not allowed to run", a->name); return; }
    char hash[ADDON_HASH_LEN];
    if (!AddonTrust_Hash(a->folder, hash)) { Log_Error("Add-on %s: cannot read its files", a->name); return; }
    AddonTrust_Grant(a->id, hash);
    Addons_SetOn(i, true);
}

bool Addons_SetOn(int i, bool on) {
    if (i < 0 || i >= addon_count) return false;
    Addon *a = &addons[i];
    if (on && !a->builtin && !a->info && !trusted(a)) { a->asked = true; return false; }     // the trust prompt asks
    bool fresh = on && !a->builtin && !a->info;
    if (on && !a->builtin && !load_native(i)) return false;
    if (fresh)                                    // its panels open as tabs beside the Add-ons panel
        for (int k = 0; k < n_panels; k++)
            if (reg_panels[k].owner == i && reg_panels[k].dock >= 0) NkDock_ShowWith(reg_panels[k].dock, NkDock_Find("addons"), false);
    if (on && a->failed && a->builtin) return false;
    set_on(i, on);
    write_lists();
    Editor_MarkDirty();
    Log_Info("Add-on %s turned %s", a->name, on ? "on" : "off");
    return true;
}

bool Addons_IsOn(const char *id) {
    for (int i = 0; i < addon_count; i++) if (strcmp(addons[i].id, id) == 0) return owner_on(i);
    return false;
}

int Addons_Count(void) { return addon_count; }
const Addon *Addons_At(int i) { return i >= 0 && i < addon_count ? &addons[i] : NULL; }

// ---------- Life ----------

void Addons_Init(void) {
    Actions_SetGate(gate);
    LuaAddonUI_Install();
    for (size_t b = 0; b < sizeof builtins / sizeof builtins[0] && addon_count < ADDONS_MAX; b++) {
        const AddonInfo *info = builtins[b]();
        if (!info || info->api_version != EB_ADDON_API_VERSION || !info->id) continue;
        Addon *a = &addons[addon_count];
        memset(a, 0, sizeof *a);
        a->info = info;
        a->builtin = true;
        snprintf(a->id, sizeof a->id, "%s", info->id);
        snprintf(a->name, sizeof a->name, "%s", info->name ? info->name : info->id);
        snprintf(a->version, sizeof a->version, "%s", info->version ? info->version : "");
        snprintf(a->description, sizeof a->description, "%s", info->description ? info->description : "");
        snprintf(a->folder, sizeof a->folder, "(built in)");
        int i = addon_count++;
        a->on = start(i);
    }
}

void Addons_Shutdown(void) {
    for (int i = addon_count - 1; i >= 0; i--) {
        if (!addons[i].info) continue;
        if (addons[i].info->shutdown) addons[i].info->shutdown();
        if (addons[i].lua) LuaAddon_Destroy(addons[i].lua);
        else if (!addons[i].builtin) AddonLoader_Unload(addons[i].handle);
    }
    addon_count = 0;
}

void Addons_RegisterActions(void) {
    for (int i = 0; i < n_actions; i++) if (reg_actions[i].owner >= 0) Actions_Register(&reg_actions[i].a);
}

void Addons_AddPanels(void) {
    panels_added = true;
    for (int i = 0; i < n_panels; i++)
        if (reg_panels[i].dock < 0) reg_panels[i].dock = NkDock_Add(reg_panels[i].id, reg_panels[i].title, draw_panel, &reg_panels[i]);
}

static void set_str(char *dst, size_t size, const char *src) {
    size_t n = strnlen(src, size - 1);
    memcpy(dst, src, n);
    dst[n] = '\0';
}

// Finds the add-ons in <project>/addons and lists the ones not listed yet (off, not loaded)
static void scan_project(void) {
    AddonManifest found[16];
    int n = AddonLoader_Find(Project_Path(&ed.project, "addons"), found, 16);
    for (int k = 0; k < n && addon_count < ADDONS_MAX; k++) {
        if (!found[k].library[0] && !found[k].script[0]) { Log_Warning("Add-on %s: addon.json names no library or script", found[k].id); continue; }
        bool taken = false;
        for (int i = 0; i < addon_count; i++) if (strcmp(addons[i].id, found[k].id) == 0) taken = true;
        if (taken) continue;                     // already listed (or another add-on has that id)
        Addon *a = &addons[addon_count++];
        memset(a, 0, sizeof *a);
        set_str(a->id, sizeof a->id, found[k].id);
        set_str(a->name, sizeof a->name, found[k].name);
        set_str(a->version, sizeof a->version, found[k].version);
        set_str(a->description, sizeof a->description, found[k].description);
        set_str(a->folder, sizeof a->folder, found[k].folder);
        set_str(a->library, sizeof a->library, found[k].library);
        set_str(a->script, sizeof a->script, found[k].script);
    }
}

void Addons_ProjectOpened(void) {
    const char *off = Project_GetString(&ed.project, "addons_off", "");
    const char *on = Project_GetString(&ed.project, "addons_on", "");
    for (int i = 0; i < addon_count; i++) if (addons[i].builtin && !addons[i].failed) set_on(i, !listed(off, addons[i].id));
    // add-ons in <project>/addons (native and Lua): listed, loaded only when this project turns
    // them on and the user has allowed them to run (a project cannot allow itself)
    scan_project();
    for (int i = 0; i < addon_count; i++) {
        Addon *a = &addons[i];
        if (a->builtin || a->info || !listed(on, a->id)) continue;
        if (trusted(a)) { if (load_native(i)) set_on(i, true); }
        else { a->asked = true; Log_Warning("This project turns on the add-on %s, which has not been allowed to run yet: see the prompt", a->name); }
    }
    for (int i = 0; i < addon_count; i++)
        if (addons[i].builtin && owner_on(i) && addons[i].info->project_opened) addons[i].info->project_opened();
}

void Addons_ProjectClosed(void) {
    if (ed.tool == TOOL_ADDON) Viewport_SetTool(TOOL_SELECT);
    for (int i = 0; i < addon_count; i++)
        if (addons[i].builtin && addons[i].info && addons[i].info->project_closed) addons[i].info->project_closed();
    for (int i = addon_count - 1; i >= 0; i--) {
        if (addons[i].builtin) continue;
        unload_native(i);
        addons[i] = addons[--addon_count];           // native ones are found again with the next project
    }
}

bool Addons_Save(void) {
    for (int i = 0; i < addon_count; i++)
        if (owner_on(i) && (addons[i].lua ? !LuaAddon_Save(addons[i].lua) : addons[i].info->save && !addons[i].info->save())) {
            Log_Error("Add-on %s could not save its files: nothing was saved", addons[i].name);
            return false;
        }
    return true;
}

void Addons_Frame(float dt) {
    for (int i = 0; i < addon_count; i++) {
        if (!owner_on(i)) continue;
        if (addons[i].lua) LuaAddon_Frame(addons[i].lua, dt);
        else if (addons[i].info->frame) addons[i].info->frame(dt);
    }
}

void Addons_Draw3D(void) {
    for (int i = 0; i < addon_count; i++) if (owner_on(i) && !addons[i].lua && addons[i].info->draw3d) addons[i].info->draw3d();
    if (ed.tool == TOOL_ADDON && active_tool >= 0 && owner_on(reg_tools[active_tool].owner) && reg_tools[active_tool].t.draw3d) {
        AddonView v;
        if (api_view(&v)) reg_tools[active_tool].t.draw3d(&v);
    }
}

bool Addons_ViewportFrame(void) {
    if (active_tool < 0 || !owner_on(reg_tools[active_tool].owner)) { Viewport_SetTool(TOOL_SELECT); return false; }
    AddonView v;
    if (reg_tools[active_tool].t.frame && api_view(&v)) reg_tools[active_tool].t.frame(&v);
    return true;
}

const char *Addons_Hint(void) {
    return active_tool >= 0 && ed.tool == TOOL_ADDON ? reg_tools[active_tool].t.hint : NULL;
}

void Addons_DeactivateTool(void) {
    int t = active_tool;
    active_tool = -1;
    if (t >= 0 && reg_tools[t].t.deactivate && reg_tools[t].owner >= 0) reg_tools[t].t.deactivate();
}

int Addons_MenuCount(const char *menu) {
    int n = 0;
    for (int i = 0; i < n_items; i++) if (owner_on(reg_items[i].owner) && strcmp(reg_items[i].menu, menu) == 0) n++;
    return n;
}

void Addons_MenuItems(struct nk_context *ctx, const char *menu, bool (*item)(struct nk_context *, const char *)) {
    for (int i = 0; i < n_items; i++) {
        const RegItem *it = &reg_items[i];
        if (!owner_on(it->owner) || strcmp(it->menu, menu) != 0) continue;
        if (item(ctx, it->label)) Actions_Run(it->action);
    }
}

// ---------- Panels ----------

#include "ui/nk_config.h"

static void draw_panel(struct nk_context *ctx, void *user) {
    RegPanel *p = user;
    if (!owner_on(p->owner)) {
        nk_layout_row_dynamic(ctx, 22, 1);
        nk_label_colored(ctx, "This add-on is off (Add-ons panel).", NK_TEXT_LEFT, Pal()->overlay1);
        return;
    }
    p->draw(ctx, p->user);
}

void Addons_ShowPanel(const char *id) {
    for (int i = 0; i < n_panels; i++)
        if (strcmp(reg_panels[i].id, id) == 0 && reg_panels[i].dock >= 0) NkDock_Show(reg_panels[i].dock);
}

// ---------- Packages ----------

bool Addons_Install(const char *package, bool replace, char *id_out, char *why, size_t why_size) {
    char id[64];
    if (!ed.has_project) { snprintf(why, why_size, "open a project first"); return false; }
    if (!AddonPack_Install(package, Project_Path(&ed.project, "addons"), replace, id, why, why_size)) return false;
    if (id_out) snprintf(id_out, 64, "%s", id);
    // a replaced add-on that is running is stopped; it asks for trust again, its files changed
    for (int i = 0; i < addon_count; i++) {
        Addon *a = &addons[i];
        if (strcmp(a->id, id) != 0 || a->builtin) continue;
        if (a->info) { unload_native(i); write_lists(); }
        AddonManifest m;
        if (AddonLoader_ReadManifest(a->folder, &m, NULL, 0)) {
            set_str(a->name, sizeof a->name, m.name);
            set_str(a->version, sizeof a->version, m.version);
            set_str(a->description, sizeof a->description, m.description);
            set_str(a->library, sizeof a->library, m.library);
            set_str(a->script, sizeof a->script, m.script);
            a->failed = false;
        }
    }
    scan_project();
    Log_Info("Add-on %s installed in the project's addons folder (off until you turn it on)", id);
    return true;
}

bool Addons_Package(int i, char *out, size_t out_size, char *why, size_t why_size) {
    if (i < 0 || i >= addon_count || addons[i].builtin) { snprintf(why, why_size, "only add-ons from the project's addons folder can be packaged"); return false; }
    snprintf(out, out_size, "%s", Project_Path(&ed.project, ""));
    size_t len = strlen(out);
    if (len && out[len - 1] != '/') strncat(out, "/", out_size - len - 1);
    strncat(out, addons[i].id, out_size - strlen(out) - 1);
    strncat(out, ADDON_PACK_EXT, out_size - strlen(out) - 1);
    return AddonPack_Create(addons[i].folder, out, why, why_size);
}
