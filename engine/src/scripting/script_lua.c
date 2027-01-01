// Lua, as a script language (script_language.h): the state with its sandbox and limits, the entity
// script modules, and the parts of script.h that are about Lua alone. The world API is in
// script_world.c, the glue for EB_SCRIPT functions is generated.
#include "engine/input.h"
#include "engine/script.h"
#include "engine/log.h"
#include "engine/graph.h"
#include "scripting/script_internal.h"
#include "scripting/script_vm.h"
#include "lualib.h"
#include <raylib.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MODULES_KEY "eb.modules"     // registry: path -> module table
#define HOOK_STEP   1000             // instructions between limit checks

typedef struct { char script[128]; int line; } DebugBreak;

typedef struct {
    lua_State *L;
    ScriptVM  *vm;
    size_t     mem, mem_limit;
    uint32_t   instr_limit, instr_used;
    // The script debugger (ScriptDebug_*): lines to stop at, stepping, and the last stop
    DebugBreak *breaks;
    int        break_count;
    ScriptStepKind step;
    int        step_depth;          // how deep the last stop was
    bool       stopped;             // a stop is waiting to be taken (no more are looked for until then)
    ScriptDebugStop stop;
    int        stop_depth;
} LuaRuntime;

static LuaRuntime *runtime_of(lua_State *L) { return *(LuaRuntime **)lua_getextraspace(L); }
static ScriptVM   *vm_of(lua_State *L)      { return runtime_of(L)->vm; }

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
    LuaRuntime *rt = ud;
    if (!ptr) osize = 0;
    if (nsize == 0) {
        free(ptr);
        rt->mem -= osize;
        return NULL;
    }
    if (rt->mem_limit && nsize > osize && rt->mem + (nsize - osize) > rt->mem_limit) return NULL;
    void *n = realloc(ptr, nsize);
    if (n) rt->mem = rt->mem - osize + nsize;
    return n;
}

static void debug_line(lua_State *L, lua_Debug *ar);

// One hook for both: the instruction budget (count) and the debugger (line)
static void hook(lua_State *L, lua_Debug *ar) {
    LuaRuntime *rt = runtime_of(L);
    if (ar->event == LUA_HOOKLINE) { debug_line(L, ar); return; }
    rt->instr_used += HOOK_STEP;
    if (rt->instr_used >= rt->instr_limit) luaL_error(L, "instruction limit reached (endless loop?)");
}

static void set_hook(LuaRuntime *rt) {
    int mask = rt->instr_limit ? LUA_MASKCOUNT : 0;
    if (!rt->stopped && (rt->break_count || rt->step != SCRIPT_STEP_NONE)) mask |= LUA_MASKLINE;
    lua_sethook(rt->L, mask ? hook : NULL, mask, HOOK_STEP);
}

// Reports the error on top of the stack and pops it
static void report(LuaRuntime *rt) {
    const char *msg = lua_tostring(rt->L, -1);
    Script_ReportError(rt->vm, msg ? msg : "(error object is not a string)");
    lua_pop(rt->L, 1);
}

// lua_pcall with the instruction budget reset. Reports and pops the error on failure.
static bool pcall(LuaRuntime *rt, int nargs, int nresults) {
    rt->instr_used = 0;
    if (lua_pcall(rt->L, nargs, nresults, 0) == LUA_OK) return true;
    report(rt);
    return false;
}

void ScriptVM_ResetBudget(ScriptVM *vm) {
    lua_Debug ar;
    if (!lua_getstack(vm->at, 0, &ar)) runtime_of(vm->L)->instr_used = 0;
}

bool Script_PCall(ScriptVM *vm, int nargs, int nresults) { return pcall(runtime_of(vm->L), nargs, nresults); }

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
    // Binding codes for Input.AddAction / Input.Rebind (keys are Key.W as they are)
    static const char *pads[] = { "PAD_UP", "PAD_RIGHT", "PAD_DOWN", "PAD_LEFT", "PAD_Y", "PAD_B", "PAD_A", "PAD_X", "PAD_LB", "PAD_LT",
                                  "PAD_RB", "PAD_RT", "PAD_BACK", "PAD_GUIDE", "PAD_START", "PAD_LSTICK", "PAD_RSTICK" };
    static const char *sticks[] = { "LEFT_STICK_LEFT", "LEFT_STICK_RIGHT", "LEFT_STICK_UP", "LEFT_STICK_DOWN",
                                    "RIGHT_STICK_LEFT", "RIGHT_STICK_RIGHT", "RIGHT_STICK_UP", "RIGHT_STICK_DOWN" };
    lua_newtable(L);
    lua_pushinteger(L, INPUT_MOUSE(MOUSE_BUTTON_LEFT));   lua_setfield(L, -2, "MOUSE_LEFT");
    lua_pushinteger(L, INPUT_MOUSE(MOUSE_BUTTON_RIGHT));  lua_setfield(L, -2, "MOUSE_RIGHT");
    lua_pushinteger(L, INPUT_MOUSE(MOUSE_BUTTON_MIDDLE)); lua_setfield(L, -2, "MOUSE_MIDDLE");
    for (size_t i = 0; i < sizeof pads / sizeof *pads; i++) { lua_pushinteger(L, INPUT_PAD((int)i + 1)); lua_setfield(L, -2, pads[i]); }
    for (size_t i = 0; i < sizeof sticks / sizeof *sticks; i++) { lua_pushinteger(L, 3000 + (int)i); lua_setfield(L, -2, sticks[i]); }
    lua_setglobal(L, "Bind");
}

// ---------- The debugger ----------

static int tostring_protected(lua_State *L) { luaL_tolstring(L, 1, NULL); return 1; }

// A value as a short text for the debugger's list (idx: on the stack)
static void describe(lua_State *L, int idx, char *out, int size) {
    idx = lua_absindex(L, idx);
    switch (lua_type(L, idx)) {
    case LUA_TNIL: snprintf(out, (size_t)size, "nil"); return;
    case LUA_TBOOLEAN: snprintf(out, (size_t)size, lua_toboolean(L, idx) ? "true" : "false"); return;
    case LUA_TNUMBER:
        if (lua_isinteger(L, idx)) snprintf(out, (size_t)size, "%lld", (long long)lua_tointeger(L, idx));
        else snprintf(out, (size_t)size, "%.6g", lua_tonumber(L, idx));
        return;
    case LUA_TSTRING: {
        size_t n;
        const char *str = lua_tolstring(L, idx, &n);
        snprintf(out, (size_t)size, "\"%.*s%s\"", n > 60 ? 60 : (int)n, str, n > 60 ? "..." : "");
        return;
    }
    case LUA_TFUNCTION: snprintf(out, (size_t)size, "function"); return;
    case LUA_TTABLE: {
        if (!luaL_getmetafield(L, idx, "__tostring")) {          // a plain table: its first names and values
            int n = 0, used = 0;
            used += snprintf(out, (size_t)size, "{");
            lua_pushnil(L);
            while (lua_next(L, idx)) {
                int kt = lua_type(L, -2), vt = lua_type(L, -1);
                if (n < 4 && used < size - 24 && (kt == LUA_TSTRING || kt == LUA_TNUMBER) && vt != LUA_TTABLE && vt != LUA_TFUNCTION && vt != LUA_TUSERDATA) {
                    char v[40];
                    describe(L, -1, v, sizeof v);
                    if (kt == LUA_TSTRING) used += snprintf(out + used, (size_t)(size - used), "%s%s=%s", n ? ", " : "", lua_tostring(L, -2), v);
                    else used += snprintf(out + used, (size_t)(size - used), "%s%s", n ? ", " : "", v);
                }
                n++;
                lua_pop(L, 1);
            }
            snprintf(out + used, (size_t)(size - used), "%s}", n > 4 ? ", ..." : "");
            return;
        }
        lua_pop(L, 1);
        goto own_text;
    }
    default:
    own_text:
        lua_pushcfunction(L, tostring_protected);
        lua_pushvalue(L, idx);
        if (lua_pcall(L, 1, 1, 0) == LUA_OK) { snprintf(out, (size_t)size, "%s", lua_tostring(L, -1)); lua_pop(L, 1); }
        else { snprintf(out, (size_t)size, "%s", lua_typename(L, lua_type(L, idx))); lua_pop(L, 1); }
    }
}

static int stack_depth(lua_State *L) {
    lua_Debug d;
    int n = 0;
    while (lua_getstack(L, n, &d)) n++;
    return n;
}

static bool same_script(const char *chunk, const char *script) {     // one may be the other's end ("assets/x.lua" and "/home/p/assets/x.lua")
    if (chunk[0] == '@' || chunk[0] == '=') chunk++;
    size_t a = strlen(chunk), b = strlen(script);
    if (a >= b) return strcmp(chunk + (a - b), script) == 0 && (a == b || chunk[a - b - 1] == '/' || chunk[a - b - 1] == '\\');
    return strcmp(script + (b - a), chunk) == 0 && script[b - a - 1] == '/';
}

static void take_stop(lua_State *L, lua_Debug *ar, LuaRuntime *rt, int depth) {
    ScriptDebugStop *st = &rt->stop;
    memset(st, 0, sizeof *st);
    lua_getinfo(L, "nSl", ar);
    snprintf(st->script, sizeof st->script, "%s", ar->source[0] == '@' ? ar->source + 1 : ar->short_src);
    st->line = ar->currentline;
    if (ar->name) snprintf(st->function, sizeof st->function, "%s", ar->name);
    else if (strcmp(ar->what, "main") == 0) snprintf(st->function, sizeof st->function, "(main chunk)");
    else snprintf(st->function, sizeof st->function, "function (line %d)", ar->linedefined);
    for (int i = 1; st->var_count < 32; i++) {
        const char *name = lua_getlocal(L, ar, i);
        if (!name) break;
        if (name[0] != '(') {
            ScriptDebugVar *v = &st->vars[st->var_count++];
            snprintf(v->name, sizeof v->name, "%s", name);
            describe(L, -1, v->value, sizeof v->value);
        }
        lua_pop(L, 1);
    }
    lua_Debug up;
    for (int level = 0; level < 10 && lua_getstack(L, level, &up); level++) {
        lua_getinfo(L, "nSl", &up);
        snprintf(st->stack[st->stack_count++], sizeof st->stack[0], "%s  (%s:%d)", up.name ? up.name : strcmp(up.what, "main") == 0 ? "(main chunk)" : "function", up.short_src, up.currentline);
    }
    rt->stopped = true;
    rt->stop_depth = depth;
    rt->step = SCRIPT_STEP_NONE;
    set_hook(rt);
}

static void debug_line(lua_State *L, lua_Debug *ar) {
    LuaRuntime *rt = runtime_of(L);
    if (rt->stopped) return;
    bool hit = false;
    int depth = 0;
    if (rt->step != SCRIPT_STEP_NONE) {
        lua_getinfo(L, "S", ar);
        depth = stack_depth(L);
        if (ar->source[0] != '@') return;                     // the engine's own Lua, not a script of the game
        hit = rt->step == SCRIPT_STEP_INTO || (rt->step == SCRIPT_STEP_OVER && depth <= rt->step_depth) || (rt->step == SCRIPT_STEP_OUT && depth < rt->step_depth);
    }
    if (!hit && rt->break_count) {
        lua_getinfo(L, "S", ar);
        for (int i = 0; i < rt->break_count && !hit; i++)
            hit = rt->breaks[i].line == ar->currentline && same_script(ar->source, rt->breaks[i].script);
    }
    if (hit) take_stop(L, ar, rt, depth ? depth : stack_depth(L));
}

void ScriptDebug_SetBreakpoints(ScriptVM *vm, const char *const *scripts, const int *lines, int count) {
    LuaRuntime *rt = runtime_of(vm->L);
    free(rt->breaks);
    rt->breaks = count > 0 ? calloc((size_t)count, sizeof *rt->breaks) : NULL;
    rt->break_count = rt->breaks ? count : 0;
    for (int i = 0; i < rt->break_count; i++) {
        snprintf(rt->breaks[i].script, sizeof rt->breaks[i].script, "%s", scripts[i]);
        rt->breaks[i].line = lines[i];
    }
    set_hook(rt);
}

void ScriptDebug_Step(ScriptVM *vm, ScriptStepKind kind) {
    LuaRuntime *rt = runtime_of(vm->L);
    rt->step = kind;
    rt->step_depth = rt->stop_depth;
    rt->stopped = false;
    set_hook(rt);
}

bool ScriptDebug_TakeStop(ScriptVM *vm, ScriptDebugStop *out) {
    LuaRuntime *rt = runtime_of(vm->L);
    if (!rt->stopped) return false;
    if (out) *out = rt->stop;
    return true;         // it stays taken until ScriptDebug_Step (Continue is a step of kind NONE)
}

// ---------- Life ----------

static void *l_create(ScriptVM *vm, const ScriptVMOptions *limits) {
    LuaRuntime *rt = calloc(1, sizeof *rt);
    if (!rt) return NULL;
    rt->vm = vm;
    if (limits) { rt->mem_limit = limits->memory_limit; rt->instr_limit = limits->instruction_limit; }
    lua_State *L = rt->L = lua_newstate(l_alloc, rt);
    if (!L) { free(rt); return NULL; }
    *(LuaRuntime **)lua_getextraspace(L) = rt;
    vm->L = vm->at = L;
    open_sandbox(L);
    Script_OpenWorld(L);
    Script_OpenBindings(L);
    open_keys(L);
    lua_newtable(L);
    lua_setfield(L, LUA_REGISTRYINDEX, MODULES_KEY);
    set_hook(rt);
    return rt;
}

static void l_destroy(void *state) {
    LuaRuntime *rt = state;
    lua_close(rt->L);
    free(rt->breaks);
    free(rt);
}

static size_t l_memory_used(void *state) { return ((LuaRuntime *)state)->mem; }

struct lua_State *ScriptVM_Lua(ScriptVM *vm) { return vm->L; }

// ---------- Running code ----------

// Compiles code onto the stack. False (reported) on a syntax error.
static bool load_code(LuaRuntime *rt, const char *code, char kind, const char *name) {
    char chunk[256];
    snprintf(chunk, sizeof chunk, "%c%s", kind, name);        // '@': a file, '=': anything else
    if (luaL_loadbufferx(rt->L, code, strlen(code), chunk, "t") == LUA_OK) return true;
    report(rt);
    return false;
}

static bool l_run(void *state, const char *code, const char *name) {
    LuaRuntime *rt = state;
    lua_settop(rt->L, 0);
    return load_code(rt, code, '@', name) && pcall(rt, 0, 0);
}

bool ScriptVM_RunString(ScriptVM *vm, const char *code, const char *chunk_name) {
    LuaRuntime *rt = runtime_of(vm->L);
    lua_settop(vm->L, 0);
    return load_code(rt, code, '=', chunk_name && chunk_name[0] ? chunk_name : "string") && pcall(rt, 0, 0);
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
    if (!Script_PCall(vm, nargs, nres)) { va_end(ap); lua_settop(L, 0); return false; }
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

// ---------- Entity scripts ----------

static bool l_load_module(void *state, const char *path, const char *code, const char *name) {
    LuaRuntime *rt = state;
    lua_State *L = rt->L;
    int top = lua_gettop(L);
    if (!load_code(rt, code, '@', name) || !pcall(rt, 0, 1)) return false;
    if (!lua_istable(L, -1)) {
        lua_settop(L, top);
        char msg[256];
        snprintf(msg, sizeof msg, "%s: an entity script must return a table", path);
        Script_ReportError(rt->vm, msg);
        return false;
    }
    int fresh = lua_gettop(L);
    lua_getfield(L, LUA_REGISTRYINDEX, MODULES_KEY);
    if (lua_getfield(L, -1, path) != LUA_TTABLE) {
        lua_pop(L, 1);
        lua_pushvalue(L, fresh);
        lua_setfield(L, -2, path);
    } else {
        // Replace the old module's contents in place: running instances fall back to it
        int old = lua_gettop(L);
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
    }
    lua_settop(L, top);
    return true;
}

static int l_new_instance(void *state, const char *path, Entity entity) {
    lua_State *L = ((LuaRuntime *)state)->L;
    lua_newtable(L);                       // self
    lua_newtable(L);                       // its metatable: falls back to the module
    lua_getfield(L, LUA_REGISTRYINDEX, MODULES_KEY);
    lua_getfield(L, -1, path);
    lua_setfield(L, -3, "__index");
    lua_pop(L, 1);
    lua_setmetatable(L, -2);
    Script_PushEntity(L, entity);
    lua_setfield(L, -2, "entity");
    lua_getfield(L, LUA_REGISTRYINDEX, "eb.world_object");   // script_world.c
    lua_setfield(L, -2, "world");
    return luaL_ref(L, LUA_REGISTRYINDEX);
}

static void l_free_instance(void *state, int instance) {
    luaL_unref(((LuaRuntime *)state)->L, LUA_REGISTRYINDEX, instance);
}

static void push_script_value(lua_State *L, const ScriptValue *v) {
    switch (v->kind) {
    case SCRIPT_BOOL:    lua_pushboolean(L, v->as.boolean); break;
    case SCRIPT_INTEGER: lua_pushinteger(L, (lua_Integer)v->as.integer); break;
    case SCRIPT_NUMBER:  lua_pushnumber(L, v->as.number); break;
    case SCRIPT_STRING:  lua_pushlstring(L, v->as.string, v->length); break;
    case SCRIPT_ENTITY:  Script_PushEntity(L, v->as.entity); break;
    default:             lua_pushnil(L); break;
    }
}

// Pushes the instance's function and the instance. False (nothing pushed) if it has none.
static bool push_function(lua_State *L, int instance, const char *function) {
    lua_rawgeti(L, LUA_REGISTRYINDEX, instance);
    if (lua_getfield(L, -1, function) != LUA_TFUNCTION) { lua_pop(L, 2); return false; }
    lua_insert(L, -2);
    return true;
}

static ScriptCallResult l_call(void *state, int instance, const char *function, const ScriptValue *args, int arg_count) {
    LuaRuntime *rt = state;
    if (!push_function(rt->L, instance, function)) return SCRIPT_CALL_MISSING;
    for (int i = 0; i < arg_count; i++) push_script_value(rt->L, &args[i]);
    return pcall(rt, 1 + arg_count, 0) ? SCRIPT_CALL_OK : SCRIPT_CALL_FAILED;
}

// A plain value on the stack, for a script in another language. False for a table or a function.
static bool to_script_value(lua_State *L, int idx, ScriptValue *v) {
    switch (lua_type(L, idx)) {
    case LUA_TNIL:     v->kind = SCRIPT_NIL; return true;
    case LUA_TBOOLEAN: v->kind = SCRIPT_BOOL; v->as.boolean = lua_toboolean(L, idx); return true;
    case LUA_TNUMBER:
        if (lua_isinteger(L, idx)) { v->kind = SCRIPT_INTEGER; v->as.integer = lua_tointeger(L, idx); }
        else { v->kind = SCRIPT_NUMBER; v->as.number = lua_tonumber(L, idx); }
        return true;
    case LUA_TSTRING:  v->kind = SCRIPT_STRING; v->as.string = lua_tolstring(L, idx, &v->length); return true;
    default:           return false;
    }
}

#define MAX_METHOD_ARGS 8

bool Script_CallMethodN(ScriptVM *vm, Entity entity, const char *method, int nargs) {
    lua_State *L = vm->L;
    int first = lua_gettop(L) - nargs + 1;
    int index = ScriptVM_FindRunning(vm, entity);
    ScriptCallResult result = SCRIPT_CALL_MISSING;
    ScriptValue args[MAX_METHOD_ARGS];
    bool plain = index >= 0 && nargs <= MAX_METHOD_ARGS;
    for (int i = 0; plain && i < nargs; i++) plain = to_script_value(L, first + i, &args[i]);
    if (plain) result = ScriptVM_CallInstance(vm, index, method, args, nargs);
    lua_settop(L, first - 1);
    return result == SCRIPT_CALL_OK;
}

// ---------- The language ----------

static bool l_check_syntax(const char *code, const char *name, char *err, size_t size) {
    lua_State *L = luaL_newstate();
    if (!L) { snprintf(err, size, "out of memory"); return false; }
    char chunk[256];
    snprintf(chunk, sizeof chunk, "@%s", name);
    bool ok = luaL_loadbufferx(L, code, strlen(code), chunk, "t") == LUA_OK;
    if (!ok) snprintf(err, size, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "syntax error");
    lua_close(L);
    return ok;
}

static bool l_save_state(void *state, const int *instances, const Entity *entities, int count, ScriptWriteFn write, void *context) {
    lua_State *L = ((LuaRuntime *)state)->L;
    lua_getfield(L, LUA_REGISTRYINDEX, SCRIPT_EXTRA_KEY);
    bool ok = ScriptState_Save(L, instances, entities, count, write, context);
    lua_pop(L, 1);
    return ok;
}

static bool l_load_state(void *state, const int *instances, const Entity *entities, int count, const void *bytes, size_t size) {
    lua_State *L = ((LuaRuntime *)state)->L;
    bool ok = ScriptState_Load(L, instances, entities, count, bytes, size);
    lua_setfield(L, LUA_REGISTRYINDEX, SCRIPT_EXTRA_KEY);
    return ok;
}

const ScriptLanguage script_lua = {
    .version = SCRIPT_LANGUAGE_VERSION, .name = "Lua", .extensions = ".lua" ";" GRAPH_EXT,     // (a visual script becomes Lua)
    .create = l_create, .destroy = l_destroy, .run = l_run, .load_module = l_load_module,
    .new_instance = l_new_instance, .free_instance = l_free_instance, .call = l_call,
    .check_syntax = l_check_syntax, .memory_used = l_memory_used, .save = l_save_state, .load = l_load_state,
};
