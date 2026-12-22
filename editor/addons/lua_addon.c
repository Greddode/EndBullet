// Lua add-ons (lua_addon.h)
#include "addons/lua_addon.h"
#include "engine/log.h"
#include "engine/savefile.h"
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
#include <raylib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MEMORY_LIMIT   (32u * 1024 * 1024)
#define HOOK_STEP      1000
#define INSTR_LIMIT    20000000u
#define MAX_FILE_BYTES (8 * 1024 * 1024)
#define MAX_SLOTS      64
#define MAX_HANDLERS   32

typedef struct { int ref; bool broken; } Handler;
typedef struct { char event[24]; Handler h; } EventHandler;

struct LuaAddon {
    lua_State *L;
    const EditorAPI *api;
    char id[64], folder[512];
    size_t mem;
    unsigned long instr;
    EventHandler events[MAX_HANDLERS];
    int event_count;
    Handler panels[16];                 // draw functions
    int panel_count;
    bool failed_save;
};

static LuaAddonUIBinder ui_binder;
void LuaAddon_SetUIBinder(LuaAddonUIBinder fn) { ui_binder = fn; }

static LuaAddon *self(lua_State *L) { return *(LuaAddon **)lua_getextraspace(L); }

// ---------- Limits ----------

static void *l_alloc(void *ud, void *ptr, size_t osize, size_t nsize) {
    LuaAddon *a = ud;
    if (!ptr) osize = 0;
    if (nsize == 0) { free(ptr); a->mem -= osize; return NULL; }
    if (nsize > osize && a->mem + (nsize - osize) > MEMORY_LIMIT) return NULL;
    void *n = realloc(ptr, nsize);
    if (n) a->mem = a->mem - osize + nsize;
    return n;
}

static void count_hook(lua_State *L, lua_Debug *ar) {
    (void)ar;
    LuaAddon *a = self(L);
    a->instr += HOOK_STEP;
    if (a->instr >= INSTR_LIMIT) luaL_error(L, "instruction limit reached (endless loop?)");
}

static int traceback(lua_State *L) {
    const char *m = lua_tostring(L, 1);
    lua_pushstring(L, m ? m : "(error object is not a string)");
    return 1;
}

// Calls the function on top of the stack with nargs arguments (and nres results); logs errors
static bool pcall(LuaAddon *a, int nargs, int nres) {
    lua_State *L = a->L;
    int base = lua_gettop(L) - nargs;
    lua_pushcfunction(L, traceback);
    lua_insert(L, base);
    a->instr = 0;
    int rc = lua_pcall(L, nargs, nres, base);
    lua_remove(L, base);
    if (rc != LUA_OK) {
        Log_Error("%s: %s", a->id, lua_tostring(L, -1));
        lua_pop(L, 1);
        return false;
    }
    return true;
}

// ---------- Paths ----------

static bool rel_ok(const char *p, bool writing) {
    if (!p || !p[0] || p[0] == '/' || p[0] == '\\' || strchr(p, ':') || strchr(p, '\\')) return false;
    for (const char *s = p; *s; s++)
        if ((s == p || s[-1] == '/') && s[0] == '.' && s[1] == '.' && (s[2] == '/' || !s[2])) return false;
    if (writing && (strncmp(p, "addons/", 7) == 0 || strncmp(p, "addons", 7) == 0 || strncmp(p, ".git", 4) == 0)) return false;
    return strlen(p) < 400;
}

static const char *project_file(lua_State *L, int arg, bool writing) {
    LuaAddon *a = self(L);
    const char *rel = luaL_checkstring(L, arg);
    if (!a->api->has_project()) luaL_error(L, "no project is open");
    if (!rel_ok(rel, writing)) luaL_error(L, "'%s' is not a path inside the project%s", rel, writing ? " (not its addons folder)" : "");
    return a->api->project_path(rel);
}

// ---------- editor.* ----------

static int l_log(lua_State *L) {
    LuaAddon *a = self(L);
    const char *text = luaL_checkstring(L, 1);
    int level = (int)luaL_optinteger(L, 2, 0);
    char line[1024];
    snprintf(line, sizeof line, "[%s] %s", a->id, text);
    a->api->log(level, line);
    return 0;
}

static int l_has_project(lua_State *L) { lua_pushboolean(L, self(L)->api->has_project()); return 1; }
static int l_playing(lua_State *L) { lua_pushboolean(L, self(L)->api->playing()); return 1; }
static int l_mark_dirty(lua_State *L) { (void)L; self(L)->api->mark_dirty(); return 0; }

static int l_project_path(lua_State *L) {
    LuaAddon *a = self(L);
    const char *rel = luaL_checkstring(L, 1);
    if (!a->api->has_project()) { lua_pushnil(L); return 1; }
    if (!rel_ok(rel, false)) luaL_error(L, "'%s' is not a path inside the project", rel);
    lua_pushstring(L, a->api->project_path(rel));
    return 1;
}

static int l_read_file(lua_State *L) {
    const char *path = project_file(L, 1, false);
    int size = 0;
    unsigned char *data = FileExists(path) ? LoadFileData(path, &size) : NULL;
    if (!data) { lua_pushnil(L); lua_pushstring(L, "cannot read the file"); return 2; }
    if (size > MAX_FILE_BYTES) { UnloadFileData(data); luaL_error(L, "the file is larger than 8 MB"); }
    lua_pushlstring(L, (const char *)data, (size_t)size);
    UnloadFileData(data);
    return 1;
}

static int l_write_file(lua_State *L) {
    size_t len;
    const char *text = luaL_checklstring(L, 2, &len);
    const char *path = project_file(L, 1, true);
    if (len > MAX_FILE_BYTES) luaL_error(L, "the text is larger than 8 MB");
    char dir[1024];
    snprintf(dir, sizeof dir, "%s", path);
    char *slash = strrchr(dir, '/');
    if (slash) { *slash = '\0'; SaveFile_MakeFolder(dir); }
    bool ok = SaveFileData(path, (void *)text, (int)len);
    lua_pushboolean(L, ok);
    return 1;
}

static int l_file_exists(lua_State *L) {
    lua_pushboolean(L, FileExists(project_file(L, 1, false)) || DirectoryExists(project_file(L, 1, false)));
    return 1;
}

static int l_list_files(lua_State *L) {
    const char *dir = project_file(L, 1, false);
    lua_newtable(L);
    if (!DirectoryExists(dir)) return 1;
    FilePathList list = LoadDirectoryFiles(dir);
    for (unsigned i = 0; i < list.count; i++) {
        lua_pushstring(L, GetFileName(list.paths[i]));
        lua_rawseti(L, -2, (lua_Integer)i + 1);
    }
    UnloadDirectoryFiles(list);
    return 1;
}

static int l_create_entity(lua_State *L) {
    LuaAddon *a = self(L);
    if (!a->api->has_project() || !a->api->world()) luaL_error(L, "no project is open");
    const char *name = luaL_checkstring(L, 1);
    Entity parent = (Entity)luaL_optinteger(L, 2, ENTITY_NULL);
    Vector3 p = a->api->place_point();
    if (lua_gettop(L) >= 5) p = (Vector3){ (float)luaL_checknumber(L, 3), (float)luaL_checknumber(L, 4), (float)luaL_checknumber(L, 5) };
    Entity entity = a->api->create_entity(name, parent, p);
    lua_pushinteger(L, (lua_Integer)entity);
    return 1;
}

static int l_selection(lua_State *L) {
    LuaAddon *a = self(L);
    int n = a->api->selection_count();
    lua_createtable(L, n, 0);
    for (int i = 0; i < n; i++) { lua_pushinteger(L, (lua_Integer)a->api->selection_get(i)); lua_rawseti(L, -2, i + 1); }
    return 1;
}

static int l_select(lua_State *L) {
    self(L)->api->select(lua_isnil(L, 1) ? ENTITY_NULL : (Entity)luaL_checkinteger(L, 1));
    return 0;
}

// ---------- Actions: a pool of fixed functions, since an Action has no user pointer ----------

typedef struct { LuaAddon *a; int run_ref, enabled_ref; bool broken; } Slot;
static Slot slots[MAX_SLOTS];

static void slot_run(int i) {
    Slot *s = &slots[i];
    if (!s->a || s->broken) return;
    lua_rawgeti(s->a->L, LUA_REGISTRYINDEX, s->run_ref);
    if (!pcall(s->a, 0, 0)) { s->broken = true; Log_Warning("%s: that action is off until the add-on is turned off and on", s->a->id); }
}

static bool slot_enabled(int i) {
    Slot *s = &slots[i];
    if (!s->a || s->broken) return false;
    if (s->enabled_ref == LUA_NOREF) return true;
    lua_rawgeti(s->a->L, LUA_REGISTRYINDEX, s->enabled_ref);
    bool ok = true;
    if (!pcall(s->a, 0, 1)) { s->broken = true; return false; }
    ok = lua_toboolean(s->a->L, -1);
    lua_pop(s->a->L, 1);
    return ok;
}

#define ALL_SLOTS X(0) X(1) X(2) X(3) X(4) X(5) X(6) X(7) X(8) X(9) X(10) X(11) X(12) X(13) X(14) X(15) X(16) X(17) X(18) X(19) X(20) X(21) X(22) X(23) X(24) X(25) X(26) X(27) X(28) X(29) X(30) X(31) X(32) X(33) X(34) X(35) X(36) X(37) X(38) X(39) X(40) X(41) X(42) X(43) X(44) X(45) X(46) X(47) X(48) X(49) X(50) X(51) X(52) X(53) X(54) X(55) X(56) X(57) X(58) X(59) X(60) X(61) X(62) X(63)
#define X(n) static void run##n(void) { slot_run(n); } static bool en##n(void) { return slot_enabled(n); }
ALL_SLOTS
#undef X
#define X(n) run##n,
static void (*const run_fns[MAX_SLOTS])(void) = { ALL_SLOTS };
#undef X
#define X(n) en##n,
static bool (*const en_fns[MAX_SLOTS])(void) = { ALL_SLOTS };
#undef X

static int l_add_action(lua_State *L) {
    LuaAddon *a = self(L);
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_getfield(L, 1, "id");
    lua_getfield(L, 1, "label");
    const char *id = luaL_checkstring(L, -2);
    const char *label = lua_isstring(L, -1) ? lua_tostring(L, -1) : id;
    lua_getfield(L, 1, "run");
    if (!lua_isfunction(L, -1)) luaL_error(L, "add_action needs a run function");
    int run_ref = luaL_ref(L, LUA_REGISTRYINDEX);
    lua_getfield(L, 1, "enabled");
    int en_ref = lua_isfunction(L, -1) ? luaL_ref(L, LUA_REGISTRYINDEX) : (lua_pop(L, 1), LUA_NOREF);
    int slot = -1;
    for (int i = 0; i < MAX_SLOTS; i++) if (!slots[i].a) { slot = i; break; }
    if (slot < 0) luaL_error(L, "too many Lua add-on actions (64)");
    // the Action keeps its id and label for as long as the editor runs: copy them once, here
    char full[128];
    if (strncmp(id, a->id, strlen(a->id)) == 0 && id[strlen(a->id)] == '.') snprintf(full, sizeof full, "%s", id);
    else snprintf(full, sizeof full, "%s.%s", a->id, id);
    char *id_copy = strdup(full), *label_copy = strdup(label);
    slots[slot] = (Slot){ a, run_ref, en_ref, false };
    Action act = { id_copy, label_copy, run_fns[slot], en_ref == LUA_NOREF ? NULL : en_fns[slot], { { 0, 0 }, { 0, 0 } }, NULL };
    bool ok = a->api->add_action(&act);
    if (!ok) { slots[slot].a = NULL; luaL_error(L, "cannot add action '%s' (is the id taken?)", full); }
    lua_pushstring(L, full);
    return 1;
}

static int l_add_menu_item(lua_State *L) {
    LuaAddon *a = self(L);
    const char *menu = luaL_checkstring(L, 1), *label = luaL_checkstring(L, 2), *id = luaL_checkstring(L, 3);
    char full[128];
    if (strncmp(id, a->id, strlen(a->id)) == 0 && id[strlen(a->id)] == '.') snprintf(full, sizeof full, "%s", id);
    else snprintf(full, sizeof full, "%s.%s", a->id, id);
    lua_pushboolean(L, a->api->add_menu_item(menu, label, full));
    return 1;
}

// ---------- Panels ----------

typedef struct { LuaAddon *a; int ref; bool broken; } PanelUser;

static void panel_draw(struct nk_context *ctx, void *user) {
    PanelUser *p = user;
    if (!p->a || p->broken || !ui_binder) return;
    lua_State *L = p->a->L;
    lua_rawgeti(L, LUA_REGISTRYINDEX, p->ref);
    ui_binder(L, ctx);
    if (!pcall(p->a, 1, 0)) p->broken = true;
}

static PanelUser *panel_users[64];
static int panel_user_count;

static int l_add_panel(lua_State *L) {
    LuaAddon *a = self(L);
    const char *id = luaL_checkstring(L, 1), *title = luaL_checkstring(L, 2);
    luaL_checktype(L, 3, LUA_TFUNCTION);
    if (panel_user_count >= 64) luaL_error(L, "too many panels");
    lua_pushvalue(L, 3);
    PanelUser *p = calloc(1, sizeof *p);
    p->a = a;
    p->ref = luaL_ref(L, LUA_REGISTRYINDEX);
    char full[128];
    snprintf(full, sizeof full, "%s.%s", a->id, id);
    // the dock keeps the panel's id and title: they live as long as the editor
    bool ok = a->api->add_panel(strdup(full), strdup(title), panel_draw, p);
    if (!ok) { free(p); luaL_error(L, "cannot add panel '%s'", full); }
    panel_users[panel_user_count++] = p;
    return 0;
}

// ---------- Events ----------

static int l_on(lua_State *L) {
    LuaAddon *a = self(L);
    const char *ev = luaL_checkstring(L, 1);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    if (a->event_count >= MAX_HANDLERS) luaL_error(L, "too many handlers");
    lua_pushvalue(L, 2);
    EventHandler *h = &a->events[a->event_count++];
    snprintf(h->event, sizeof h->event, "%s", ev);
    h->h = (Handler){ luaL_ref(L, LUA_REGISTRYINDEX), false };
    return 0;
}

static bool fire(LuaAddon *a, const char *event, bool has_dt, float dt) {
    bool ok = true;
    for (int i = 0; i < a->event_count; i++) {
        EventHandler *h = &a->events[i];
        if (h->h.broken || strcmp(h->event, event) != 0) continue;
        lua_rawgeti(a->L, LUA_REGISTRYINDEX, h->h.ref);
        if (has_dt) lua_pushnumber(a->L, dt);
        if (!pcall(a, has_dt ? 1 : 0, 0)) { h->h.broken = true; ok = false; }
    }
    return ok;
}

void LuaAddon_Event(LuaAddon *a, const char *event) { if (a) fire(a, event, false, 0); }
void LuaAddon_Frame(LuaAddon *a, float dt) { if (a) fire(a, "frame", true, dt); }
bool LuaAddon_Save(LuaAddon *a) { return !a || fire(a, "save", false, 0); }

// ---------- Life ----------

static int l_print(lua_State *L) {
    int n = lua_gettop(L);
    char line[1024] = "";
    for (int i = 1; i <= n; i++) {
        size_t len;
        const char *s = luaL_tolstring(L, i, &len);
        size_t used = strlen(line);
        snprintf(line + used, sizeof line - used, "%s%s", i > 1 ? "\t" : "", s);
        lua_pop(L, 1);
    }
    Log_Info("[%s] %s", self(L)->id, line);
    return 0;
}

static int l_load(lua_State *L) {                 // text chunks only
    size_t len;
    const char *s = luaL_checklstring(L, 1, &len);
    if (len && s[0] == LUA_SIGNATURE[0]) {         // bytecode could break out of the sandbox
        luaL_pushfail(L);
        lua_pushstring(L, "binary chunks are not allowed");
        return 2;
    }
    if (luaL_loadbufferx(L, s, len, luaL_optstring(L, 2, s), "t") != LUA_OK) {
        luaL_pushfail(L);
        lua_insert(L, -2);
        return 2;
    }
    return 1;
}

// require "name": name.lua (or name/init.lua) inside the add-on's folder
static int l_require(lua_State *L) {
    LuaAddon *a = self(L);
    const char *name = luaL_checkstring(L, 1);
    lua_getfield(L, LUA_REGISTRYINDEX, "eb_modules");
    lua_getfield(L, -1, name);
    if (!lua_isnil(L, -1)) return 1;
    lua_pop(L, 1);
    for (const char *s = name; *s; s++)
        if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '_' || *s == '.' || *s == '-') ) luaL_error(L, "bad module name '%s'", name);
    if (strstr(name, "..")) luaL_error(L, "bad module name '%s'", name);
    char rel[256], path[1100];
    snprintf(rel, sizeof rel, "%s", name);
    for (char *c = rel; *c; c++) if (*c == '.') *c = '/';
    snprintf(path, sizeof path, "%s/%s.lua", a->folder, rel);
    if (!FileExists(path)) snprintf(path, sizeof path, "%s/%s/init.lua", a->folder, rel);
    if (!FileExists(path)) luaL_error(L, "no module '%s' in the add-on's folder", name);
    int size = 0;
    unsigned char *data = LoadFileData(path, &size);
    if (!data) luaL_error(L, "cannot read module '%s'", name);
    int rc = luaL_loadbufferx(L, (const char *)data, (size_t)size, name, "t");
    UnloadFileData(data);
    if (rc != LUA_OK) lua_error(L);
    lua_pushstring(L, name);
    lua_call(L, 1, 1);
    if (lua_isnil(L, -1)) { lua_pop(L, 1); lua_pushboolean(L, 1); }
    lua_pushvalue(L, -1);
    lua_setfield(L, -3, name);            // eb_modules[name] = result
    return 1;
}

static void open_sandbox(lua_State *L) {
    static const luaL_Reg libs[] = {
        { LUA_GNAME, luaopen_base }, { LUA_COLIBNAME, luaopen_coroutine }, { LUA_TABLIBNAME, luaopen_table },
        { LUA_STRLIBNAME, luaopen_string }, { LUA_MATHLIBNAME, luaopen_math }, { LUA_UTF8LIBNAME, luaopen_utf8 },
        { LUA_OSLIBNAME, luaopen_os }, { NULL, NULL }
    };
    for (const luaL_Reg *l = libs; l->name; l++) { luaL_requiref(L, l->name, l->func, 1); lua_pop(L, 1); }
    lua_pushnil(L); lua_setglobal(L, "dofile");
    lua_pushnil(L); lua_setglobal(L, "loadfile");
    lua_pushcfunction(L, l_load); lua_setglobal(L, "load");
    lua_pushcfunction(L, l_print); lua_setglobal(L, "print");
    lua_pushcfunction(L, l_require); lua_setglobal(L, "require");
    lua_getglobal(L, "os");
    lua_newtable(L);
    static const char *keep[] = { "clock", "time", "date", "difftime" };
    for (int i = 0; i < 4; i++) { lua_getfield(L, -2, keep[i]); lua_setfield(L, -2, keep[i]); }
    lua_setglobal(L, "os");
    lua_pop(L, 1);
    lua_getglobal(L, "string");
    lua_pushnil(L);
    lua_setfield(L, -2, "dump");
    lua_pop(L, 1);
    lua_newtable(L);
    lua_setfield(L, LUA_REGISTRYINDEX, "eb_modules");
}

static void open_editor(lua_State *L) {
    static const luaL_Reg fns[] = {
        { "log", l_log }, { "add_action", l_add_action }, { "add_menu_item", l_add_menu_item }, { "add_panel", l_add_panel },
        { "on", l_on }, { "project_path", l_project_path }, { "read_file", l_read_file }, { "write_file", l_write_file },
        { "file_exists", l_file_exists }, { "list_files", l_list_files }, { "create_entity", l_create_entity },
        { "selection", l_selection }, { "select", l_select }, { "mark_dirty", l_mark_dirty }, { "playing", l_playing },
        { "has_project", l_has_project }, { NULL, NULL }
    };
    luaL_newlib(L, fns);
    lua_setglobal(L, "editor");
}

LuaAddon *LuaAddon_Create(const EditorAPI *api, const char *id, const char *folder, const char *script, char *why, size_t why_size) {
    LuaAddon *a = calloc(1, sizeof *a);
    if (!a) return NULL;
    a->api = api;
    snprintf(a->id, sizeof a->id, "%s", id);
    snprintf(a->folder, sizeof a->folder, "%s", folder);
    a->L = lua_newstate(l_alloc, a);
    if (!a->L) { free(a); snprintf(why, why_size, "out of memory"); return NULL; }
    *(LuaAddon **)lua_getextraspace(a->L) = a;
    open_sandbox(a->L);
    open_editor(a->L);
    lua_sethook(a->L, count_hook, LUA_MASKCOUNT, HOOK_STEP);
    char path[1100];
    snprintf(path, sizeof path, "%s/%s", folder, script);
    int size = 0;
    unsigned char *data = FileExists(path) ? LoadFileData(path, &size) : NULL;
    if (!data) { snprintf(why, why_size, "cannot read %s", script); LuaAddon_Destroy(a); return NULL; }
    int rc = luaL_loadbufferx(a->L, (const char *)data, (size_t)size, script, "t");
    UnloadFileData(data);
    if (rc != LUA_OK) {
        snprintf(why, why_size, "%s", lua_tostring(a->L, -1));
        LuaAddon_Destroy(a);
        return NULL;
    }
    lua_pushcfunction(a->L, traceback);
    lua_insert(a->L, -2);
    rc = lua_pcall(a->L, 0, 0, -2);
    if (rc != LUA_OK) {
        snprintf(why, why_size, "%s", lua_tostring(a->L, -1));
        LuaAddon_Destroy(a);
        return NULL;
    }
    lua_pop(a->L, 1);
    return a;
}

void LuaAddon_Destroy(LuaAddon *a) {
    if (!a) return;
    for (int i = 0; i < MAX_SLOTS; i++) if (slots[i].a == a) slots[i].a = NULL;
    for (int i = 0; i < panel_user_count; i++) if (panel_users[i]->a == a) panel_users[i]->a = NULL;   // the structs stay: the dock keeps the pointer
    lua_close(a->L);
    free(a);
}

bool LuaAddon_Run(LuaAddon *a, const char *code, char *why, size_t why_size) {
    lua_State *L = a->L;
    if (luaL_loadstring(L, code) != LUA_OK) {
        snprintf(why, why_size, "%s", lua_tostring(L, -1));
        lua_pop(L, 1);
        return false;
    }
    lua_pushcfunction(L, traceback);
    lua_insert(L, -2);
    a->instr = 0;
    if (lua_pcall(L, 0, 0, -2) != LUA_OK) {
        snprintf(why, why_size, "%s", lua_tostring(L, -1));
        lua_pop(L, 2);
        return false;
    }
    lua_pop(L, 1);
    return true;
}
