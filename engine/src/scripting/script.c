// Script VMs: the Lua state, its sandbox and limits, running and calling code, hot reload,
// and entity scripts (the Script component). The world API is in script_world.c.
#include "engine/script.h"
#include "engine/scene.h"
#include "engine/log.h"
#include "engine/crash.h"
#include "engine/assets.h"
#include "engine/vfs.h"
#include "scripting/script_internal.h"
#include "lualib.h"
#include <raylib.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MODULES_KEY "eb.modules"     // registry: path -> module table
#define HOOK_STEP   1000             // instructions between limit checks

// ---------- The Script component ----------

static const FieldInfo script_fields[] = {
    REFLECT_FIELD(CScript, path, FIELD_ASSET, .tooltip = "A .lua file in the project that returns a table"),
    REFLECT_FIELD(CScript, enabled, FIELD_BOOL),
};
static const CScript script_defaults = { "", true };

const TypeInfo CScriptType = {
    .name = "Script", .size = (uint32_t)sizeof(CScript), .align = (uint32_t)_Alignof(CScript),
    .fields = script_fields, .field_count = (int)(sizeof script_fields / sizeof *script_fields),
    .defaults = &script_defaults,
};

ComponentId Script_Register(World *w) { return World_RegisterComponent(w, &CScriptType); }

// ---------- The VM ----------

typedef struct {
    char      path[128];
    long      mtime;
    int       size;
    bool      module;         // an entity script module (else a file run with RunFile)
} Watched;

typedef struct {
    Entity e;
    char   path[128];
    int    self_ref;          // LUA_NOREF until started
    bool   started, failed;
    char   error[256];        // why it failed
} Instance;

struct ScriptVM {
    lua_State *L;
    World     *w;
    Terrain   *terrain;
    ComponentId script_id;
    char       base[512];
    size_t     mem, mem_limit;
    uint32_t   instr_limit, instr_used;
    int        errors;
    char       last_error[256];
    Watched   *files;
    int        file_count, file_cap;
    Instance  *run;
    int        run_count, run_cap;
};

static ScriptVM *vm_of(lua_State *L) { return *(ScriptVM **)lua_getextraspace(L); }

World *Script_ContextWorld(lua_State *L) { return vm_of(L)->w; }

Terrain *Script_ContextTerrain(lua_State *L) {
    ScriptVM *vm = vm_of(L);
    if (!vm->terrain) luaL_error(L, "there is no terrain");
    return vm->terrain;
}

void Script_OpenModule(lua_State *L, const char *name, const luaL_Reg *fns) {
    if (lua_getglobal(L, name) != LUA_TTABLE) {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushvalue(L, -1);
        lua_setglobal(L, name);
    }
    luaL_setfuncs(L, fns, 0);
    lua_pop(L, 1);
}

static void *l_alloc(void *ud, void *ptr, size_t osize, size_t nsize) {
    ScriptVM *vm = ud;
    if (!ptr) osize = 0;
    if (nsize == 0) {
        free(ptr);
        vm->mem -= osize;
        return NULL;
    }
    if (vm->mem_limit && nsize > osize && vm->mem + (nsize - osize) > vm->mem_limit) return NULL;
    void *n = realloc(ptr, nsize);
    if (n) vm->mem = vm->mem - osize + nsize;
    return n;
}

static void count_hook(lua_State *L, lua_Debug *ar) {
    (void)ar;
    ScriptVM *vm = vm_of(L);
    vm->instr_used += HOOK_STEP;
    if (vm->instr_used >= vm->instr_limit) luaL_error(L, "instruction limit reached (endless loop?)");
}

static void report(ScriptVM *vm) {
    const char *msg = lua_tostring(vm->L, -1);
    snprintf(vm->last_error, sizeof vm->last_error, "%s", msg ? msg : "(error object is not a string)");
    Log_Error("%s", vm->last_error);
    Crash_ScriptError(vm->last_error);
    vm->errors++;
    lua_pop(vm->L, 1);
}

// lua_pcall with the instruction budget reset. Logs and pops the error on failure.
static bool pcall(ScriptVM *vm, int nargs, int nresults) {
    vm->instr_used = 0;
    if (lua_pcall(vm->L, nargs, nresults, 0) == LUA_OK) return true;
    report(vm);
    return false;
}

// ---------- Sandbox ----------

static int l_print(lua_State *L) {
    int n = lua_gettop(L);               // before luaL_buffinit, which pushes a placeholder
    luaL_Buffer b;
    luaL_buffinit(L, &b);
    for (int i = 1; i <= n; i++) {
        if (i > 1) luaL_addchar(&b, '\t');
        luaL_tolstring(L, i, NULL);
        luaL_addvalue(&b);
    }
    luaL_pushresult(&b);
    Log_Info("%s", lua_tostring(L, -1));
    return 0;
}

// load(chunk [, name [, mode [, env]]]) for text only
static int l_load(lua_State *L) {
    size_t len;
    const char *s = luaL_checklstring(L, 1, &len);
    const char *name = luaL_optstring(L, 2, s);
    int env = !lua_isnone(L, 4) ? 4 : 0;
    if (luaL_loadbufferx(L, s, len, name, "t") != LUA_OK) {
        luaL_pushfail(L);
        lua_insert(L, -2);
        return 2;
    }
    if (env) {
        lua_pushvalue(L, env);
        if (!lua_setupvalue(L, -2, 1)) lua_pop(L, 1);
    }
    return 1;
}

static void open_sandbox(lua_State *L) {
    static const luaL_Reg libs[] = {
        { LUA_GNAME, luaopen_base }, { LUA_COLIBNAME, luaopen_coroutine }, { LUA_TABLIBNAME, luaopen_table },
        { LUA_STRLIBNAME, luaopen_string }, { LUA_MATHLIBNAME, luaopen_math }, { LUA_UTF8LIBNAME, luaopen_utf8 },
        { LUA_OSLIBNAME, luaopen_os }, { NULL, NULL }
    };
    for (const luaL_Reg *l = libs; l->name; l++) {
        luaL_requiref(L, l->name, l->func, 1);
        lua_pop(L, 1);
    }
    lua_pushnil(L); lua_setglobal(L, "dofile");
    lua_pushnil(L); lua_setglobal(L, "loadfile");
    lua_pushcfunction(L, l_load); lua_setglobal(L, "load");
    lua_pushcfunction(L, l_print); lua_setglobal(L, "print");
    // os: only the clock and dates
    lua_getglobal(L, "os");
    lua_newtable(L);
    static const char *keep[] = { "clock", "time", "date", "difftime" };
    for (int i = 0; i < 4; i++) {
        lua_getfield(L, -2, keep[i]);
        lua_setfield(L, -2, keep[i]);
    }
    lua_setglobal(L, "os");
    lua_pop(L, 1);
    // string.dump makes bytecode, which nothing here loads: leave it out anyway
    lua_getglobal(L, "string");
    lua_pushnil(L);
    lua_setfield(L, -2, "dump");
    lua_pop(L, 1);
}

// Key and mouse button codes for Input.*
static void open_keys(lua_State *L) {
    static const struct { const char *name; int code; } keys[] = {
        { "SPACE", KEY_SPACE }, { "ESCAPE", KEY_ESCAPE }, { "ENTER", KEY_ENTER }, { "TAB", KEY_TAB },
        { "BACKSPACE", KEY_BACKSPACE }, { "LEFT_SHIFT", KEY_LEFT_SHIFT }, { "RIGHT_SHIFT", KEY_RIGHT_SHIFT },
        { "LEFT_CONTROL", KEY_LEFT_CONTROL }, { "RIGHT_CONTROL", KEY_RIGHT_CONTROL },
        { "LEFT_ALT", KEY_LEFT_ALT }, { "RIGHT_ALT", KEY_RIGHT_ALT },
        { "UP", KEY_UP }, { "DOWN", KEY_DOWN }, { "LEFT", KEY_LEFT }, { "RIGHT", KEY_RIGHT },
        { "F1", KEY_F1 }, { "F2", KEY_F2 }, { "F3", KEY_F3 }, { "F4", KEY_F4 }, { "F5", KEY_F5 },
        { "F6", KEY_F6 }, { "F7", KEY_F7 }, { "F8", KEY_F8 }, { "F9", KEY_F9 }, { "F10", KEY_F10 },
        { "F11", KEY_F11 }, { "F12", KEY_F12 },
    };
    lua_newtable(L);
    for (size_t i = 0; i < sizeof keys / sizeof *keys; i++) {
        lua_pushinteger(L, keys[i].code);
        lua_setfield(L, -2, keys[i].name);
    }
    char name[2] = { 0, 0 };
    for (int c = 'A'; c <= 'Z'; c++) { name[0] = (char)c; lua_pushinteger(L, c); lua_setfield(L, -2, name); }
    for (int c = '0'; c <= '9'; c++) { name[0] = (char)c; lua_pushinteger(L, c); lua_setfield(L, -2, name); }
    lua_setglobal(L, "Key");
    lua_newtable(L);
    lua_pushinteger(L, MOUSE_BUTTON_LEFT);   lua_setfield(L, -2, "LEFT");
    lua_pushinteger(L, MOUSE_BUTTON_RIGHT);  lua_setfield(L, -2, "RIGHT");
    lua_pushinteger(L, MOUSE_BUTTON_MIDDLE); lua_setfield(L, -2, "MIDDLE");
    lua_setglobal(L, "Mouse");
}

// ---------- Life ----------

ScriptVM *ScriptVM_Create(World *w, const ScriptVMOptions *opt) {
    ScriptVM *vm = calloc(1, sizeof *vm);
    if (!vm) return NULL;
    vm->w = w;
    if (opt) { vm->mem_limit = opt->memory_limit; vm->instr_limit = opt->instruction_limit; }
    Scene_Register(w);
    vm->script_id = Script_Register(w);
    vm->L = lua_newstate(l_alloc, vm);
    if (!vm->L) { free(vm); return NULL; }
    *(ScriptVM **)lua_getextraspace(vm->L) = vm;
    lua_State *L = vm->L;
    open_sandbox(L);
    Script_OpenWorld(L);
    Script_OpenBindings(L);
    open_keys(L);
    lua_newtable(L);
    lua_setfield(L, LUA_REGISTRYINDEX, MODULES_KEY);
    if (vm->instr_limit) lua_sethook(L, count_hook, LUA_MASKCOUNT, HOOK_STEP);
    return vm;
}

void ScriptVM_Destroy(ScriptVM *vm) {
    if (!vm) return;
    ScriptVM_StopAll(vm);
    lua_close(vm->L);
    free(vm->files);
    free(vm->run);
    free(vm);
}

World *ScriptVM_World(const ScriptVM *vm) { return vm->w; }
void   ScriptVM_SetTerrain(ScriptVM *vm, struct Terrain *t) { vm->terrain = t; }
void   ScriptVM_SetBaseDir(ScriptVM *vm, const char *dir) { snprintf(vm->base, sizeof vm->base, "%s", dir ? dir : ""); }
size_t ScriptVM_MemoryUsed(const ScriptVM *vm) { return vm->mem; }
int    ScriptVM_ErrorCount(const ScriptVM *vm) { return vm->errors; }
struct lua_State *ScriptVM_Lua(ScriptVM *vm) { return vm->L; }
int    ScriptVM_RunningCount(const ScriptVM *vm) { return vm->run_count; }

// ---------- Files ----------

static const char *full_path(const ScriptVM *vm, const char *path, char *buf, size_t size) {
    if (Asset_IsRef(path)) {                      // "guid:..." from the editor: the file's path now
        const char *p = Assets_Resolve(vm->base, path);
        if (p) path = p;
    }
    if (!vm->base[0] || path[0] == '/' || (path[0] && path[1] == ':')) snprintf(buf, size, "%s", path);
    else snprintf(buf, size, "%s/%s", vm->base, path);
    return buf;
}

static Watched *watched(ScriptVM *vm, const char *path) {
    for (int i = 0; i < vm->file_count; i++)
        if (strcmp(vm->files[i].path, path) == 0) return &vm->files[i];
    return NULL;
}

static void watch(ScriptVM *vm, const char *path, bool module) {
    char full[1024];
    full_path(vm, path, full, sizeof full);
    Watched *f = watched(vm, path);
    if (!f) {
        if (vm->file_count == vm->file_cap) {
            int cap = vm->file_cap ? vm->file_cap * 2 : 16;
            Watched *n = realloc(vm->files, (size_t)cap * sizeof *n);
            if (!n) return;
            vm->files = n;
            vm->file_cap = cap;
        }
        f = &vm->files[vm->file_count++];
        memset(f, 0, sizeof *f);
        snprintf(f->path, sizeof f->path, "%s", path);
    }
    f->module = f->module || module;
    f->mtime = Vfs_Exists(full) ? Vfs_ModTime(full) : 0;
    f->size = Vfs_Exists(full) ? (int)Vfs_FileSize(full) : -1;
}

// Loads a file as a chunk on top of the stack. False (logged) if missing or bad.
static bool load_file(ScriptVM *vm, const char *path) {
    char full[1024], name[256];
    full_path(vm, path, full, sizeof full);
    char *text = Vfs_Exists(full) ? Vfs_ReadText(full) : NULL;       // from the .pak in an exported game
    if (!text) {
        snprintf(vm->last_error, sizeof vm->last_error, "%.200s: could not read the file", path);
        Log_Error("Script: could not read %s", full);
        vm->errors++;
        return false;
    }
    const char *shown = Asset_IsRef(path) ? Assets_Resolve(vm->base, path) : NULL;
    snprintf(name, sizeof name, "@%s", shown ? shown : path);   // errors name the file, not its GUID
    int r = luaL_loadbufferx(vm->L, text, strlen(text), name, "t");
    Vfs_Free(text);
    if (r != LUA_OK) { report(vm); return false; }
    return true;
}

// ---------- Running code ----------

bool ScriptVM_RunString(ScriptVM *vm, const char *code, const char *chunk_name) {
    char name[256];
    snprintf(name, sizeof name, "=%s", chunk_name && chunk_name[0] ? chunk_name : "string");
    lua_settop(vm->L, 0);
    if (luaL_loadbufferx(vm->L, code, strlen(code), name, "t") != LUA_OK) { report(vm); return false; }
    return pcall(vm, 0, 0);
}

bool ScriptVM_RunFile(ScriptVM *vm, const char *path) {
    lua_settop(vm->L, 0);
    watch(vm, path, false);
    if (!load_file(vm, path)) return false;
    return pcall(vm, 0, 0);
}

bool ScriptVM_Call(ScriptVM *vm, const char *function, const char *fmt, ...) {
    lua_State *L = vm->L;
    lua_settop(L, 0);                  // results of the last call (strings) live until now
    if (lua_getglobal(L, function) != LUA_TFUNCTION) {
        lua_settop(L, 0);
        Log_Error("Script: no function '%s'", function);
        vm->errors++;
        return false;
    }
    va_list ap;
    va_start(ap, fmt);
    const char *p = fmt ? fmt : "";
    int nargs = 0;
    for (; *p && *p != '>'; p++, nargs++) {
        switch (*p) {
        case 'b': lua_pushboolean(L, va_arg(ap, int)); break;
        case 'i': lua_pushinteger(L, va_arg(ap, int)); break;
        case 'n': lua_pushnumber(L, va_arg(ap, double)); break;
        case 's': lua_pushstring(L, va_arg(ap, const char *)); break;
        case 'e': Script_PushEntity(L, va_arg(ap, Entity)); break;
        default:
            va_end(ap);
            lua_settop(L, 0);
            Log_Error("Script: ScriptVM_Call(%s): bad format '%c'", function, *p);
            vm->errors++;
            return false;
        }
    }
    const char *res = *p == '>' ? p + 1 : "";
    int nres = (int)strlen(res);
    if (!pcall(vm, nargs, nres)) { va_end(ap); lua_settop(L, 0); return false; }
    bool ok = true;
    for (int i = 0; i < nres && ok; i++) {
        int idx = i + 1;
        switch (res[i]) {
        case 'b': *va_arg(ap, bool *) = lua_toboolean(L, idx); break;
        case 'i': {
            int isnum;
            lua_Integer v = lua_tointegerx(L, idx, &isnum);
            ok = isnum;
            if (ok) *va_arg(ap, int *) = (int)v;
            break;
        }
        case 'n': {
            int isnum;
            lua_Number v = lua_tonumberx(L, idx, &isnum);
            ok = isnum;
            if (ok) *va_arg(ap, double *) = v;
            break;
        }
        case 's':
            ok = lua_type(L, idx) == LUA_TSTRING;
            if (ok) *va_arg(ap, const char **) = lua_tostring(L, idx);
            break;
        case 'e': {
            int isnum;
            lua_Integer v = lua_tointegerx(L, idx, &isnum);
            ok = isnum || lua_isnil(L, idx);
            if (ok) *va_arg(ap, Entity *) = isnum ? (Entity)v : ENTITY_NULL;
            break;
        }
        default: ok = false;
        }
        if (!ok) {
            Log_Error("Script: %s: result %d is not of type '%c'", function, i + 1, res[i]);
            vm->errors++;
        }
    }
    va_end(ap);
    return ok;
}

// ---------- Entity script modules ----------

// Runs the module file; leaves the table it returns on the stack. False (logged) if it fails.
static bool load_module_table(ScriptVM *vm, const char *path) {
    if (!load_file(vm, path)) return false;
    if (!pcall(vm, 0, 1)) return false;
    if (!lua_istable(vm->L, -1)) {
        lua_pop(vm->L, 1);
        snprintf(vm->last_error, sizeof vm->last_error, "%s: an entity script must return a table", path);
        Log_Error("%s", vm->last_error);
        vm->errors++;
        return false;
    }
    return true;
}

// Pushes the module for path, loading it the first time. False (nothing pushed) on failure.
static bool push_module(ScriptVM *vm, const char *path) {
    lua_State *L = vm->L;
    lua_getfield(L, LUA_REGISTRYINDEX, MODULES_KEY);
    if (lua_getfield(L, -1, path) == LUA_TTABLE) { lua_remove(L, -2); return true; }
    lua_pop(L, 1);
    watch(vm, path, true);
    if (!load_module_table(vm, path)) { lua_pop(L, 1); return false; }
    lua_pushvalue(L, -1);
    lua_setfield(L, -3, path);
    lua_remove(L, -2);
    return true;
}

static bool is_module(ScriptVM *vm, const char *path) {
    lua_getfield(vm->L, LUA_REGISTRYINDEX, MODULES_KEY);
    bool yes = lua_getfield(vm->L, -1, path) == LUA_TTABLE;
    lua_pop(vm->L, 2);
    if (yes) return true;
    for (int i = 0; i < vm->run_count; i++) if (strcmp(vm->run[i].path, path) == 0) return true;
    return false;
}

// Calls self's method 'name' (if the module has it) with optional dt. Marks the instance
// failed on an error.
static void fail(ScriptVM *vm, int idx) {
    vm->run[idx].failed = true;
    snprintf(vm->run[idx].error, sizeof vm->run[idx].error, "%s", vm->last_error);
}

static void call_method(ScriptVM *vm, int idx, const char *name, bool with_dt, float dt) {
    Instance *in = &vm->run[idx];
    if (in->failed || in->self_ref == LUA_NOREF) return;
    lua_State *L = vm->L;
    lua_rawgeti(L, LUA_REGISTRYINDEX, in->self_ref);
    if (lua_getfield(L, -1, name) != LUA_TFUNCTION) { lua_pop(L, 2); return; }
    lua_insert(L, -2);                   // function, self
    if (with_dt) lua_pushnumber(L, dt);
    if (!pcall(vm, with_dt ? 2 : 1, 0)) fail(vm, idx);
}

static int find_instance(ScriptVM *vm, Entity e);

bool ScriptVM_CallMethod(ScriptVM *vm, Entity e, const char *method, Entity arg) {
    int idx = find_instance(vm, e);
    if (idx < 0) return false;
    Instance *in = &vm->run[idx];
    if (in->failed || in->self_ref == LUA_NOREF) return false;
    lua_State *L = vm->L;
    lua_rawgeti(L, LUA_REGISTRYINDEX, in->self_ref);
    if (lua_getfield(L, -1, method) != LUA_TFUNCTION) { lua_pop(L, 2); return false; }
    lua_insert(L, -2);                   // function, self
    Script_PushEntity(L, arg);
    if (!pcall(vm, 2, 0)) { fail(vm, idx); return false; }
    return true;
}

bool Script_CallMethodN(ScriptVM *vm, Entity e, const char *method, int nargs) {
    lua_State *L = vm->L;
    int idx = find_instance(vm, e);
    Instance *in = idx >= 0 ? &vm->run[idx] : NULL;
    if (!in || in->failed || in->self_ref == LUA_NOREF) { lua_pop(L, nargs); return false; }
    lua_rawgeti(L, LUA_REGISTRYINDEX, in->self_ref);
    if (lua_getfield(L, -1, method) != LUA_TFUNCTION) { lua_pop(L, 2 + nargs); return false; }
    lua_insert(L, -2);                   // args, function, self
    lua_rotate(L, -(nargs + 2), 2);      // function, self, args
    if (!pcall(vm, 1 + nargs, 0)) { fail(vm, idx); return false; }
    return true;
}

bool Script_PCall(ScriptVM *vm, int nargs, int nresults) { return pcall(vm, nargs, nresults); }

static void start_instance(ScriptVM *vm, int idx) {
    lua_State *L = vm->L;
    Instance *in = &vm->run[idx];
    in->started = true;
    if (!push_module(vm, in->path)) { fail(vm, idx); return; }
    lua_newtable(L);                       // self
    lua_newtable(L);                       // its metatable: falls back to the module
    lua_pushvalue(L, -3);
    lua_setfield(L, -2, "__index");
    lua_setmetatable(L, -2);
    Script_PushEntity(L, in->e);
    lua_setfield(L, -2, "entity");
    lua_getfield(L, LUA_REGISTRYINDEX, "eb.world_object");   // script_world.c
    lua_setfield(L, -2, "world");
    in->self_ref = luaL_ref(L, LUA_REGISTRYINDEX);
    lua_pop(L, 1);                         // the module
    call_method(vm, idx, "start", false, 0);
}

static void remove_instance(ScriptVM *vm, int idx, bool call_stop) {
    if (call_stop) call_method(vm, idx, "stop", false, 0);
    luaL_unref(vm->L, LUA_REGISTRYINDEX, vm->run[idx].self_ref);
    vm->run[idx] = vm->run[--vm->run_count];
}

static bool still_wanted(ScriptVM *vm, const Instance *in) {
    if (!World_IsAlive(vm->w, in->e)) return false;
    const CScript *s = World_GetRaw(vm->w, in->e, vm->script_id);
    return s && s->enabled && strcmp(s->path, in->path) == 0;
}

static int find_instance(ScriptVM *vm, Entity e) {
    for (int i = 0; i < vm->run_count; i++) if (vm->run[i].e == e) return i;
    return -1;
}

void ScriptVM_Update(ScriptVM *vm, float dt) {
    lua_settop(vm->L, 0);
    // Stop the ones no longer wanted
    for (int i = vm->run_count - 1; i >= 0; i--)
        if (!still_wanted(vm, &vm->run[i])) remove_instance(vm, i, true);

    // New ones (listed first: Lua may add or remove Script components while they start)
    int before = vm->run_count;
    ComponentId ids[1] = { vm->script_id };
    for (Query q = World_Query(vm->w, ids, 1); Query_Next(&q);) {
        const CScript *s = q.data[0];
        if (!s->enabled || !s->path[0] || find_instance(vm, q.entity) >= 0) continue;
        if (vm->run_count == vm->run_cap) {
            int cap = vm->run_cap ? vm->run_cap * 2 : 32;
            Instance *n = realloc(vm->run, (size_t)cap * sizeof *n);
            if (!n) break;
            vm->run = n;
            vm->run_cap = cap;
        }
        Instance *in = &vm->run[vm->run_count++];
        memset(in, 0, sizeof *in);
        in->e = q.entity;
        in->self_ref = LUA_NOREF;
        snprintf(in->path, sizeof in->path, "%s", s->path);
    }
    int total = vm->run_count;
    for (int i = before; i < total; i++)
        if (still_wanted(vm, &vm->run[i])) start_instance(vm, i);

    // Update every running one that is still wanted (an earlier script may have removed it)
    for (int i = 0; i < total; i++)
        if (vm->run[i].started && still_wanted(vm, &vm->run[i])) call_method(vm, i, "update", true, dt);
}

void ScriptVM_StopAll(ScriptVM *vm) {
    while (vm->run_count > 0) remove_instance(vm, vm->run_count - 1, true);
}

// ---------- Hot reload ----------

// A script's name for messages: its file, not its GUID
static const char *shown_name(const ScriptVM *vm, const char *path) {
    const char *shown = Asset_IsRef(path) ? Assets_Resolve(vm->base, path) : NULL;
    return shown ? shown : path;
}

bool ScriptVM_ReloadFile(ScriptVM *vm, const char *path) {
    lua_State *L = vm->L;
    lua_settop(L, 0);
    if (!is_module(vm, path)) {
        if (!watched(vm, path)) { Log_Error("Script: %s was never run", shown_name(vm, path)); vm->errors++; return false; }
        bool ok = ScriptVM_RunFile(vm, path);
        if (ok) Log_Info("Script: reloaded %s", shown_name(vm, path));
        return ok;
    }
    watch(vm, path, true);
    if (!load_module_table(vm, path)) return false;      // the old code stays
    // Replace the old module's contents in place: running instances fall back to it
    lua_getfield(L, LUA_REGISTRYINDEX, MODULES_KEY);
    if (lua_getfield(L, -1, path) != LUA_TTABLE) {
        lua_pop(L, 1);
        lua_pushvalue(L, -2);
        lua_setfield(L, -2, path);
        lua_pop(L, 2);
    } else {
        int old = lua_gettop(L), fresh = old - 2;
        lua_pushnil(L);                                   // clear the old
        while (lua_next(L, old)) {
            lua_pop(L, 1);
            lua_pushvalue(L, -1);
            lua_pushnil(L);
            lua_rawset(L, old);
        }
        lua_pushnil(L);                                   // copy the new
        while (lua_next(L, fresh)) {
            lua_pushvalue(L, -2);
            lua_insert(L, -2);
            lua_rawset(L, old);
        }
        lua_settop(L, 0);
    }
    Log_Info("Script: reloaded %s", shown_name(vm, path));
    for (int i = 0; i < vm->run_count; i++) {
        Instance *in = &vm->run[i];
        if (strcmp(in->path, path) != 0) continue;
        in->failed = false;
        in->error[0] = 0;
        if (in->self_ref == LUA_NOREF) start_instance(vm, i);    // its first load had failed
        else call_method(vm, i, "reload", false, 0);
    }
    return true;
}

const char *ScriptVM_EntityError(const ScriptVM *vm, Entity e) {
    for (int i = 0; i < vm->run_count; i++)
        if (vm->run[i].e == e) return vm->run[i].failed ? vm->run[i].error : NULL;
    return NULL;
}

bool Script_CheckSyntax(const char *code, const char *chunk_name, char *err, size_t size) {
    if (err && size) err[0] = 0;
    lua_State *L = luaL_newstate();
    if (!L) { if (err && size) snprintf(err, size, "out of memory"); return false; }
    char name[256];
    snprintf(name, sizeof name, "@%s", chunk_name && chunk_name[0] ? chunk_name : "string");
    bool ok = luaL_loadbufferx(L, code, strlen(code), name, "t") == LUA_OK;
    if (!ok && err && size) snprintf(err, size, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "syntax error");
    lua_close(L);
    return ok;
}

void ScriptVM_MarkChanged(ScriptVM *vm, const char *path) {
    Watched *f = vm && path ? watched(vm, path) : NULL;
    if (f) f->mtime = -1;
}

int ScriptVM_ReloadChanged(ScriptVM *vm) {
    int n = 0;
    for (int i = 0; i < vm->file_count; i++) {
        char full[1024];
        full_path(vm, vm->files[i].path, full, sizeof full);
        if (!Vfs_Exists(full)) continue;
        long t = Vfs_ModTime(full);
        int size = (int)Vfs_FileSize(full);
        if (t == vm->files[i].mtime && size == vm->files[i].size) continue;
        char path[128];
        snprintf(path, sizeof path, "%s", vm->files[i].path);     // the list may grow
        if (ScriptVM_ReloadFile(vm, path)) n++;
        else { Watched *f = watched(vm, path); if (f) { f->mtime = t; f->size = size; } }
    }
    return n;
}
