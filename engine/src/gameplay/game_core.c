// Random, Clock, Events and Stats for Lua: thin bindings over rng.h, gameclock.h and stats.h.
#include "gameplay/game_core.h"
#include "scripting/script_internal.h"
#include "scripting/script_vm.h"
#include "engine/rng.h"
#include "engine/gameclock.h"
#include "engine/stats.h"
#include "engine/script.h"
#include "engine/log.h"
#include "engine/crash.h"
#include <raylib.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static lua_State *core_L;
static World     *core_w;
static ScriptVM  *core_vm;                 // knows whose script runs now
static ComponentId stats_id;

// ---------- Helpers ----------

// pcall that reports the error (log + the script error banner) and leaves nothing on the stack for it
static bool safe_call(lua_State *L, int nargs, int nresults) {
    if (lua_pcall(L, nargs, nresults, 0) == LUA_OK) return true;
    const char *msg = lua_tostring(L, -1);
    Log_Error("%s", msg ? msg : "(error object is not a string)");
    Crash_ScriptError(msg ? msg : "script error");
    lua_pop(L, 1);
    return false;
}

static Entity live_entity(lua_State *L, int idx, const char *fn) {
    Entity entity = Script_CheckEntity(L, idx);
    if (!World_IsAlive(core_w, entity)) luaL_error(L, "%s: that entity is gone", fn);
    return entity;
}

// ---------- Random ----------

#define RANDOM_META "EndBullet.Random"
static Random main_rng;

// Random.f(...) uses the main stream; r:f(...) a stream made by Random.new. Returns the stream and sets *a to the first argument index.
static Random *stream(lua_State *L, int *a) {
    Random *r = lua_type(L, 1) == LUA_TUSERDATA ? luaL_testudata(L, 1, RANDOM_META) : NULL;
    *a = r ? 2 : 1;
    return r ? r : &main_rng;
}

static int rng_seed(lua_State *L) {
    int a; Random *r = stream(L, &a);
    uint64_t seed = lua_isnoneornil(L, a) ? ((uint64_t)(GetTime() * 1e6) ^ 0x9E3779B97F4A7C15ULL) : (uint64_t)luaL_checkinteger(L, a);
    Random_Seed(r, seed);
    lua_pushinteger(L, (lua_Integer)seed);
    return 1;
}

static int rng_int(lua_State *L) {
    int a; Random *r = stream(L, &a);
    int lo = (int)luaL_checkinteger(L, a), hi = (int)luaL_optinteger(L, a + 1, 0);
    if (lua_isnoneornil(L, a + 1)) { hi = lo; lo = 1; }       // Random.int(6) is 1..6
    lua_pushinteger(L, Random_Int(r, lo, hi));
    return 1;
}

static int rng_float(lua_State *L) {
    int a; Random *r = stream(L, &a);
    float lo = 0, hi = 1;
    if (!lua_isnoneornil(L, a)) {
        if (lua_isnoneornil(L, a + 1)) hi = (float)luaL_checknumber(L, a);
        else { lo = (float)luaL_checknumber(L, a); hi = (float)luaL_checknumber(L, a + 1); }
    }
    lua_pushnumber(L, Random_FloatRange(r, lo, hi));
    return 1;
}

static int rng_chance(lua_State *L) {
    int a; Random *r = stream(L, &a);
    lua_pushboolean(L, Random_Chance(r, (float)luaL_checknumber(L, a)));
    return 1;
}

static int rng_roll(lua_State *L) {
    int a; Random *r = stream(L, &a);
    lua_pushinteger(L, Random_Roll(r, (int)luaL_checkinteger(L, a), (int)luaL_checkinteger(L, a + 1), (int)luaL_optinteger(L, a + 2, 0)));
    return 1;
}

static int rng_pick(lua_State *L) {
    int a; Random *r = stream(L, &a);
    luaL_checktype(L, a, LUA_TTABLE);
    lua_Integer n = luaL_len(L, a);
    if (n == 0) { lua_pushnil(L); return 1; }
    lua_rawgeti(L, a, Random_Int(r, 1, (int)n));
    return 1;
}

static int rng_shuffle(lua_State *L) {                       // in place; returns the table
    int a; Random *r = stream(L, &a);
    luaL_checktype(L, a, LUA_TTABLE);
    for (lua_Integer i = luaL_len(L, a); i > 1; i--) {
        lua_Integer j = Random_Int(r, 1, (int)i);
        lua_rawgeti(L, a, i); lua_rawgeti(L, a, j);
        lua_rawseti(L, a, i); lua_rawseti(L, a, j);
    }
    lua_pushvalue(L, a);
    return 1;
}

static int rng_state(lua_State *L) {
    int a; Random *r = stream(L, &a);
    uint64_t s[2];
    Random_GetState(r, s);
    lua_createtable(L, 2, 0);
    lua_pushinteger(L, (lua_Integer)s[0]); lua_rawseti(L, -2, 1);
    lua_pushinteger(L, (lua_Integer)s[1]); lua_rawseti(L, -2, 2);
    return 1;
}

static int rng_set_state(lua_State *L) {
    int a; Random *r = stream(L, &a);
    luaL_checktype(L, a, LUA_TTABLE);
    uint64_t s[2];
    lua_rawgeti(L, a, 1); lua_rawgeti(L, a, 2);
    if (!lua_isinteger(L, -2) || !lua_isinteger(L, -1)) return luaL_error(L, "Random.set_state: expects what Random.state returned");
    s[0] = (uint64_t)lua_tointeger(L, -2); s[1] = (uint64_t)lua_tointeger(L, -1);
    Random_SetState(r, s);
    return 0;
}

static const luaL_Reg rng_fns[] = {
    { "seed", rng_seed }, { "int", rng_int }, { "float", rng_float }, { "chance", rng_chance }, { "roll", rng_roll },
    { "pick", rng_pick }, { "shuffle", rng_shuffle }, { "state", rng_state }, { "set_state", rng_set_state }, { NULL, NULL },
};

// Random.new([seed]) -> an independent stream with the same methods: r:int(1, 6)
static int rng_new(lua_State *L) {
    Random *r = lua_newuserdatauv(L, sizeof(Random), 0);
    uint64_t seed = lua_isnoneornil(L, 1) ? ((uint64_t)(GetTime() * 1e6) ^ 0xD1B54A32D192ED03ULL) : (uint64_t)luaL_checkinteger(L, 1);
    Random_Seed(r, seed);
    luaL_setmetatable(L, RANDOM_META);
    return 1;
}

bool GameCore_RandomState(lua_State *L, int idx, uint64_t state[2]) {
    const Random *r = luaL_testudata(L, idx, RANDOM_META);
    if (r) Random_GetState(r, state);
    return r != NULL;
}

void GameCore_PushRandom(lua_State *L, const uint64_t state[2]) {
    Random *r = lua_newuserdatauv(L, sizeof(Random), 0);
    Random_SetState(r, state);
    luaL_setmetatable(L, RANDOM_META);
}

static void open_rng(lua_State *L) {
    if (luaL_newmetatable(L, RANDOM_META)) {
        luaL_newlib(L, rng_fns);
        lua_setfield(L, -2, "__index");
    }
    lua_pop(L, 1);
    Script_OpenModule(L, "Random", rng_fns);
    lua_getglobal(L, "Random");
    lua_pushcfunction(L, rng_new);
    lua_setfield(L, -2, "new");
    lua_pop(L, 1);
    Random_Seed(&main_rng, (uint64_t)(GetTime() * 1e6) ^ 0x9E3779B97F4A7C15ULL);
}

// ---------- Events ----------

#define EVENT_NAME 48
typedef struct { uint32_t id; char name[EVENT_NAME]; int ref; Entity owner, maker; bool once, dead; } Handler;     // maker: whose script added it
typedef struct { char name[EVENT_NAME]; int args_ref; } Posted;

static Handler *handlers;
static int      handler_count, handler_cap;
static uint32_t next_handler = 1;
static int      emit_depth;
static Posted  *posted;
static int      posted_count, posted_cap;

static bool name_matches(const char *pattern, const char *name) {
    size_t n = strlen(pattern);
    if (strcmp(pattern, "*") == 0) return true;
    if (n >= 2 && pattern[n - 1] == '*' && pattern[n - 2] == '.') return strncmp(pattern, name, n - 1) == 0;
    return strcmp(pattern, name) == 0;
}

static void kill_handler(lua_State *L, Handler *h) {
    if (h->dead) return;
    h->dead = true;
    luaL_unref(L, LUA_REGISTRYINDEX, h->ref);
}

static void compact_handlers(void) {
    int k = 0;
    for (int i = 0; i < handler_count; i++) if (!handlers[i].dead) handlers[k++] = handlers[i];
    handler_count = k;
}

static uint32_t add_handler(lua_State *L, const char *name, int fn_idx, Entity owner, bool once) {
    if (strlen(name) >= EVENT_NAME) luaL_error(L, "Events: the name \"%s\" is too long (%d at most)", name, EVENT_NAME - 1);
    luaL_checktype(L, fn_idx, LUA_TFUNCTION);
    if (handler_count == handler_cap) {
        handler_cap = handler_cap ? handler_cap * 2 : 64;
        handlers = realloc(handlers, sizeof(Handler) * (size_t)handler_cap);
    }
    Handler h = { .id = next_handler++, .owner = owner, .maker = core_vm->current, .once = once };
    strcpy(h.name, name);
    lua_pushvalue(L, fn_idx);
    h.ref = luaL_ref(L, LUA_REGISTRYINDEX);
    handlers[handler_count++] = h;
    return h.id;
}

// Calls every handler for name with the nargs values at stack indices first..first+nargs-1. Returns how many ran.
static int emit(lua_State *L, const char *name, int first, int nargs) {
    uint32_t local_ids[256], *ids = local_ids;            // every matching handler, however many
    int n = 0;
    for (int i = 0; i < handler_count; i++) {
        if (handlers[i].dead || !name_matches(handlers[i].name, name)) continue;
        if (n == 256 && ids == local_ids) {
            ids = malloc(sizeof *ids * (size_t)handler_count);
            if (!ids) { ids = local_ids; break; }
            memcpy(ids, local_ids, sizeof local_ids);
        }
        ids[n++] = handlers[i].id;
    }
    int called = 0;
    emit_depth++;
    for (int k = 0; k < n; k++) {
        Handler *h = NULL;
        for (int i = 0; i < handler_count; i++) if (handlers[i].id == ids[k]) { h = &handlers[i]; break; }
        if (!h || h->dead) continue;
        if (World_IsParked(core_w, h->owner) || World_IsParked(core_w, h->maker)) continue;      // quiet until its level is resumed
        if (h->owner && !World_IsAlive(core_w, h->owner)) { kill_handler(L, h); continue; }
        int ref = h->ref;
        Entity before = core_vm->current;
        core_vm->current = h->maker;                          // what it adds is its maker's too
        lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
        if (h->once) kill_handler(L, h);                      // the function stays on the stack; the ref is freed
        for (int i = 0; i < nargs; i++) lua_pushvalue(L, first + i);
        called++;
        safe_call(L, nargs, 0);
        core_vm->current = before;
    }
    if (--emit_depth == 0) compact_handlers();
    if (ids != local_ids) free(ids);
    return called;
}

static int ev_on(lua_State *L) {
    Entity owner = lua_isnoneornil(L, 3) ? ENTITY_NULL : Script_CheckEntity(L, 3);
    lua_pushinteger(L, add_handler(L, luaL_checkstring(L, 1), 2, owner, false));
    return 1;
}

static int ev_once(lua_State *L) {
    Entity owner = lua_isnoneornil(L, 3) ? ENTITY_NULL : Script_CheckEntity(L, 3);
    lua_pushinteger(L, add_handler(L, luaL_checkstring(L, 1), 2, owner, true));
    return 1;
}

static int ev_off(lua_State *L) {
    uint32_t id = (uint32_t)luaL_checkinteger(L, 1);
    bool found = false;
    for (int i = 0; i < handler_count; i++)
        if (handlers[i].id == id && !handlers[i].dead) { kill_handler(L, &handlers[i]); found = true; }
    if (emit_depth == 0) compact_handlers();
    lua_pushboolean(L, found);
    return 1;
}

static int ev_emit(lua_State *L) {
    const char *name = luaL_checkstring(L, 1);
    lua_pushinteger(L, emit(L, name, 2, lua_gettop(L) - 1));
    return 1;
}

// Events.post(name, ...): the same, at the start of the next frame
static int ev_post(lua_State *L) {
    const char *name = luaL_checkstring(L, 1);
    if (strlen(name) >= EVENT_NAME) return luaL_error(L, "Events.post: the name is too long");
    int n = lua_gettop(L) - 1;
    lua_createtable(L, n, 1);
    lua_pushinteger(L, n); lua_setfield(L, -2, "n");
    for (int i = 1; i <= n; i++) { lua_pushvalue(L, 1 + i); lua_rawseti(L, -2, i); }
    if (posted_count == posted_cap) {
        posted_cap = posted_cap ? posted_cap * 2 : 32;
        posted = realloc(posted, sizeof(Posted) * (size_t)posted_cap);
    }
    Posted p = { .args_ref = luaL_ref(L, LUA_REGISTRYINDEX) };
    strcpy(p.name, name);
    posted[posted_count++] = p;
    return 0;
}

static int ev_count(lua_State *L) {
    const char *name = luaL_optstring(L, 1, NULL);
    int n = 0;
    for (int i = 0; i < handler_count; i++)
        if (!handlers[i].dead && (!name || strcmp(handlers[i].name, name) == 0)) n++;
    lua_pushinteger(L, n);
    return 1;
}

static int ev_clear(lua_State *L) {                          // Events.clear([name]): drop handlers (all, or one name)
    const char *name = luaL_optstring(L, 1, NULL);
    for (int i = 0; i < handler_count; i++)
        if (!name || strcmp(handlers[i].name, name) == 0) kill_handler(L, &handlers[i]);
    if (emit_depth == 0) compact_handlers();
    return 0;
}

static void flush_posted(lua_State *L) {
    int guard = 0;
    while (posted_count > 0 && guard++ < 10000) {
        Posted p = posted[0];
        memmove(&posted[0], &posted[1], sizeof(Posted) * (size_t)(posted_count - 1));
        posted_count--;
        int top = lua_gettop(L);
        lua_rawgeti(L, LUA_REGISTRYINDEX, p.args_ref);
        luaL_unref(L, LUA_REGISTRYINDEX, p.args_ref);
        lua_getfield(L, -1, "n");
        int n = (int)lua_tointeger(L, -1);
        lua_pop(L, 1);
        int first = lua_gettop(L) + 1;
        for (int i = 1; i <= n; i++) lua_rawgeti(L, top + 1, i);
        emit(L, p.name, first, n);
        lua_settop(L, top);
    }
}

void GameCore_EmitEntities(const char *name, Entity a, Entity b) {
    if (!core_L) return;
    int top = lua_gettop(core_L);
    Script_PushEntity(core_L, a);
    Script_PushEntity(core_L, b);
    emit(core_L, name, top + 1, 2);
    lua_settop(core_L, top);
}

void GameCore_EmitString(const char *name, const char *text) {
    if (!core_L) return;
    int top = lua_gettop(core_L);
    lua_pushstring(core_L, text);
    emit(core_L, name, top + 1, 1);
    lua_settop(core_L, top);
}

void GameCore_EmitStack(const char *name, int count) {
    if (!core_L) return;
    int first = lua_gettop(core_L) - count + 1;
    emit(core_L, name, first, count);
    lua_settop(core_L, first - 1);
}

static void open_events(lua_State *L) {
    static const luaL_Reg fns[] = {
        { "on", ev_on }, { "once", ev_once }, { "off", ev_off }, { "emit", ev_emit }, { "post", ev_post },
        { "count", ev_count }, { "clear", ev_clear }, { NULL, NULL },
    };
    Script_OpenModule(L, "Events", fns);
}

// ---------- Stats ----------

static Clock   clk;                       // the game clock (below)
static int64_t next_expiry = -1;          // the earliest tick a modifier expires at, or -1: none

static CStats *stats_of(Entity entity) { return World_GetRaw(core_w, entity, stats_id); }

static CStats *stats_need(lua_State *L, Entity entity, const char *fn) {
    CStats *s = stats_of(entity);
    if (!s) luaL_error(L, "%s: the entity has no stats (Stats.define first)", fn);
    return s;
}

static int stat_index(lua_State *L, CStats *s, int idx, const char *fn) {
    const char *name = luaL_checkstring(L, idx);
    int i = Stats_Find(s, name);
    if (i < 0) luaL_error(L, "%s: no stat \"%s\"", fn, name);
    return i;
}

static void emit_changed(lua_State *L, Entity entity, const char *name, float now, float was) {
    if (now == was || emit_depth > 8) return;
    int top = lua_gettop(L);
    Script_PushEntity(L, entity);
    lua_pushstring(L, name);
    lua_pushnumber(L, now);
    lua_pushnumber(L, was);
    emit(L, "stat.changed", top + 1, 4);
    lua_settop(L, top);
}

// Every stat's value, for comparing after a change (one change can move others through max_stat)
static void snapshot(const CStats *s, float out[STATS_MAX]) {
    for (int i = 0; i < s->count; i++) out[i] = Stats_Value(s, i);
}

// Emits "stat.changed" (entity, name, new, old) for every stat whose value differs from 'before'
static void announce(lua_State *L, Entity entity, const float before[STATS_MAX], int n) {
    CStats *s = stats_of(entity);
    if (!s) return;
    float now[STATS_MAX];
    char names[STATS_MAX][STAT_NAME];
    snapshot(s, now);
    for (int i = 0; i < n && i < s->count; i++) memcpy(names[i], s->stats[i].name, STAT_NAME);
    for (int i = 0; i < n && i < s->count; i++) emit_changed(L, entity, names[i], now[i], before[i]);
}

static int st_define(lua_State *L) {
    Entity entity = live_entity(L, 1, "Stats.define");
    const char *name = luaL_checkstring(L, 2);
    float base = 0, min = 0, max = 0;
    bool has_min = false, has_max = false;
    char max_stat[STAT_NAME] = "";
    if (lua_istable(L, 3)) {
        if (lua_getfield(L, 3, "base") != LUA_TNIL) base = (float)luaL_checknumber(L, -1);
        lua_pop(L, 1);
        if (lua_getfield(L, 3, "min") != LUA_TNIL) { min = (float)luaL_checknumber(L, -1); has_min = true; }
        lua_pop(L, 1);
        if (lua_getfield(L, 3, "max") != LUA_TNIL) { max = (float)luaL_checknumber(L, -1); has_max = true; }
        lua_pop(L, 1);
        if (lua_getfield(L, 3, "max_stat") != LUA_TNIL) snprintf(max_stat, sizeof max_stat, "%s", luaL_checkstring(L, -1));
        lua_pop(L, 1);
    } else if (!lua_isnoneornil(L, 3)) {
        base = (float)luaL_checknumber(L, 3);
    }
    CStats *s = stats_of(entity);
    if (!s) {
        s = World_AddRaw(core_w, entity, stats_id);
        memset(s, 0, sizeof *s);
    }
    int i = Stats_Define(s, name, base, has_min, min, has_max, max, max_stat);
    if (i < 0) return luaL_error(L, "Stats.define: no room (%d stats at most, names under %d characters)", STATS_MAX, STAT_NAME);
    lua_pushnumber(L, Stats_Value(s, i));
    return 1;
}

static int st_get(lua_State *L) {
    CStats *s = stats_of(Script_CheckEntity(L, 1));
    int i = s ? Stats_Find(s, luaL_checkstring(L, 2)) : -1;
    if (i < 0) { if (lua_gettop(L) >= 3) lua_pushvalue(L, 3); else lua_pushnil(L); return 1; }
    lua_pushnumber(L, Stats_Value(s, i));
    return 1;
}

static int st_base(lua_State *L) {
    CStats *s = stats_need(L, Script_CheckEntity(L, 1), "Stats.base");
    lua_pushnumber(L, Stats_Base(s, stat_index(L, s, 2, "Stats.base")));
    return 1;
}

static int st_has(lua_State *L) {
    CStats *s = stats_of(Script_CheckEntity(L, 1));
    lua_pushboolean(L, s && Stats_Find(s, luaL_checkstring(L, 2)) >= 0);
    return 1;
}

static int set_base(lua_State *L, bool relative, const char *fn) {
    Entity entity = live_entity(L, 1, fn);
    CStats *s = stats_need(L, entity, fn);
    int i = stat_index(L, s, 2, fn);
    float v = (float)luaL_checknumber(L, 3), before[STATS_MAX];
    int n = s->count;
    snapshot(s, before);
    Stats_SetBase(s, i, relative ? Stats_Base(s, i) + v : v);
    float result = Stats_Value(s, i);
    announce(L, entity, before, n);
    lua_pushnumber(L, result);
    return 1;
}

static int st_set_base(lua_State *L) { return set_base(L, false, "Stats.set_base"); }
static int st_change(lua_State *L)   { return set_base(L, true, "Stats.change"); }     // adds a (negative) delta to the base

// Stats.add_modifier(e, stat, kind, value [, { source = "ring", duration = 600 }]) -> id
static int st_add_mod(lua_State *L) {
    Entity entity = live_entity(L, 1, "Stats.add_modifier");
    CStats *s = stats_need(L, entity, "Stats.add_modifier");
    int i = stat_index(L, s, 2, "Stats.add_modifier");
    StatModKind kind;
    const char *kn = luaL_checkstring(L, 3);
    if (!Stats_ParseModKind(kn, &kind))
        return luaL_error(L, "Stats.add_modifier: kind is \"flat\", \"percent\", \"mult\" or \"set\" (got \"%s\")", kn);
    float v = (float)luaL_checknumber(L, 4);
    char source[STAT_NAME] = "";
    int64_t expires = -1;
    if (lua_istable(L, 5)) {
        if (lua_getfield(L, 5, "source") != LUA_TNIL) snprintf(source, sizeof source, "%s", luaL_checkstring(L, -1));
        lua_pop(L, 1);
        if (lua_getfield(L, 5, "duration") != LUA_TNIL) expires = clk.tick + (int64_t)luaL_checknumber(L, -1);
        lua_pop(L, 1);
    }
    float before[STATS_MAX];
    int n = s->count;
    snapshot(s, before);
    uint32_t id = Stats_AddMod(s, i, kind, v, source, expires);
    if (!id) return luaL_error(L, "Stats.add_modifier: no room for more modifiers (%d on one entity)", STATS_MODS);
    if (expires >= 0 && (next_expiry < 0 || expires < next_expiry)) next_expiry = expires;
    announce(L, entity, before, n);
    lua_pushinteger(L, id);
    return 1;
}

static int st_remove_mod(lua_State *L) {
    Entity entity = Script_CheckEntity(L, 1);
    CStats *s = stats_of(entity);
    float before[STATS_MAX];
    int n = s ? s->count : 0;
    if (s) snapshot(s, before);
    bool ok = s && Stats_RemoveMod(s, (uint32_t)luaL_checkinteger(L, 2)) >= 0;
    if (ok) announce(L, entity, before, n);
    lua_pushboolean(L, ok);
    return 1;
}

static int st_remove_source(lua_State *L) {
    Entity entity = Script_CheckEntity(L, 1);
    CStats *s = stats_of(entity);
    float before[STATS_MAX];
    int n = s ? s->count : 0, removed = 0;
    if (s) { snapshot(s, before); removed = Stats_RemoveSource(s, luaL_checkstring(L, 2), NULL); }
    if (removed) announce(L, entity, before, n);
    lua_pushinteger(L, removed);
    return 1;
}

// Stats.modifiers(e [, stat]) -> array of { id, stat, kind, value, source, expires }
static int st_modifiers(lua_State *L) {
    CStats *s = stats_of(Script_CheckEntity(L, 1));
    const char *only = luaL_optstring(L, 2, NULL);
    lua_newtable(L);
    int n = 0;
    for (int i = 0; s && i < STATS_MODS; i++) {
        const StatMod *m = &s->mods[i];
        if (!m->id || (only && strcmp(s->stats[m->stat].name, only) != 0)) continue;
        lua_createtable(L, 0, 6);
        lua_pushinteger(L, m->id); lua_setfield(L, -2, "id");
        lua_pushstring(L, s->stats[m->stat].name); lua_setfield(L, -2, "stat");
        lua_pushstring(L, Stats_ModKindName((StatModKind)m->kind)); lua_setfield(L, -2, "kind");
        lua_pushnumber(L, m->value); lua_setfield(L, -2, "value");
        lua_pushstring(L, m->source); lua_setfield(L, -2, "source");
        if (m->expires >= 0) { lua_pushinteger(L, m->expires); lua_setfield(L, -2, "expires"); }
        lua_rawseti(L, -2, ++n);
    }
    return 1;
}

static int st_list(lua_State *L) {
    CStats *s = stats_of(Script_CheckEntity(L, 1));
    lua_newtable(L);
    for (int i = 0; s && i < s->count; i++) { lua_pushstring(L, s->stats[i].name); lua_rawseti(L, -2, i + 1); }
    return 1;
}

// Stats.dump(e) -> { stats = { {name, base, min, max, max_stat}, ... }, mods = { {stat, kind, value, source, expires}, ... } }
// for a save file; Stats.restore(e, t) brings it back (times are clock ticks: restore the clock too).
static int st_dump(lua_State *L) {
    CStats *s = stats_of(Script_CheckEntity(L, 1));
    lua_createtable(L, 0, 2);
    lua_newtable(L);
    for (int i = 0; s && i < s->count; i++) {
        const StatEntry *e = &s->stats[i];
        lua_createtable(L, 0, 5);
        lua_pushstring(L, e->name); lua_setfield(L, -2, "name");
        lua_pushnumber(L, e->base); lua_setfield(L, -2, "base");
        if (e->has_min) { lua_pushnumber(L, e->min); lua_setfield(L, -2, "min"); }
        if (e->has_max) { lua_pushnumber(L, e->max); lua_setfield(L, -2, "max"); }
        if (e->max_stat[0]) { lua_pushstring(L, e->max_stat); lua_setfield(L, -2, "max_stat"); }
        lua_rawseti(L, -2, i + 1);
    }
    lua_setfield(L, -2, "stats");
    lua_newtable(L);
    int n = 0;
    for (int i = 0; s && i < STATS_MODS; i++) {
        const StatMod *m = &s->mods[i];
        if (!m->id) continue;
        lua_createtable(L, 0, 5);
        lua_pushstring(L, s->stats[m->stat].name); lua_setfield(L, -2, "stat");
        lua_pushstring(L, Stats_ModKindName((StatModKind)m->kind)); lua_setfield(L, -2, "kind");
        lua_pushnumber(L, m->value); lua_setfield(L, -2, "value");
        lua_pushstring(L, m->source); lua_setfield(L, -2, "source");
        lua_pushinteger(L, m->expires); lua_setfield(L, -2, "expires");
        lua_rawseti(L, -2, ++n);
    }
    lua_setfield(L, -2, "mods");
    return 1;
}

static int st_restore(lua_State *L) {
    Entity entity = live_entity(L, 1, "Stats.restore");
    luaL_checktype(L, 2, LUA_TTABLE);
    CStats *s = stats_of(entity);
    if (!s) s = World_AddRaw(core_w, entity, stats_id);
    memset(s, 0, sizeof *s);
    if (lua_getfield(L, 2, "stats") == LUA_TTABLE) {
        for (int i = 1; ; i++) {
            if (lua_rawgeti(L, -1, i) != LUA_TTABLE) { lua_pop(L, 1); break; }
            lua_getfield(L, -1, "name");
            const char *name = luaL_checkstring(L, -1);
            lua_getfield(L, -2, "base");
            float base = (float)luaL_optnumber(L, -1, 0);
            lua_getfield(L, -3, "min"); lua_getfield(L, -4, "max"); lua_getfield(L, -5, "max_stat");
            bool has_min = !lua_isnil(L, -3), has_max = !lua_isnil(L, -2);
            float mn = (float)luaL_optnumber(L, -3, 0), mx = (float)luaL_optnumber(L, -2, 0);
            const char *ms = lua_isnil(L, -1) ? NULL : lua_tostring(L, -1);
            if (Stats_Define(s, name, base, has_min, mn, has_max, mx, ms) < 0) return luaL_error(L, "Stats.restore: too many stats");
            lua_pop(L, 6);
        }
    }
    lua_pop(L, 1);
    if (lua_getfield(L, 2, "mods") == LUA_TTABLE) {
        for (int i = 1; ; i++) {
            if (lua_rawgeti(L, -1, i) != LUA_TTABLE) { lua_pop(L, 1); break; }
            lua_getfield(L, -1, "stat"); lua_getfield(L, -2, "kind"); lua_getfield(L, -3, "value");
            lua_getfield(L, -4, "source"); lua_getfield(L, -5, "expires");
            int st = Stats_Find(s, luaL_checkstring(L, -5));
            StatModKind kind;
            if (st < 0 || !Stats_ParseModKind(luaL_checkstring(L, -4), &kind)) return luaL_error(L, "Stats.restore: bad modifier");
            int64_t exp = (int64_t)luaL_optinteger(L, -1, -1);
            Stats_AddMod(s, st, kind, (float)luaL_checknumber(L, -3), luaL_optstring(L, -2, ""), exp);
            if (exp >= 0 && (next_expiry < 0 || exp < next_expiry)) next_expiry = exp;
            lua_pop(L, 6);
        }
    }
    lua_pop(L, 1);
    return 0;
}

// Removes expired modifiers from every Stats component and announces the changes
static void expire_modifiers(lua_State *L) {
    if (next_expiry < 0 || clk.tick < next_expiry) return;
    int64_t soonest = -1;
    Entity list[512];
    int n = 0;
    for (Query q = World_Query(core_w, &stats_id, 1); Query_Next(&q) && n < 512;) list[n++] = q.entity;
    for (int k = 0; k < n; k++) {
        CStats *s = stats_of(list[k]);
        if (!s) continue;
        float before[STATS_MAX];
        int count = s->count;
        snapshot(s, before);
        if (Stats_Expire(s, clk.tick, NULL)) announce(L, list[k], before, count);
        s = stats_of(list[k]);
        for (int i = 0; s && i < STATS_MODS; i++)
            if (s->mods[i].id && s->mods[i].expires >= 0 && (soonest < 0 || s->mods[i].expires < soonest)) soonest = s->mods[i].expires;
    }
    next_expiry = soonest;
}

static void open_stats(lua_State *L) {
    static const luaL_Reg fns[] = {
        { "define", st_define }, { "get", st_get }, { "base", st_base }, { "has", st_has }, { "set_base", st_set_base },
        { "change", st_change }, { "add_modifier", st_add_mod }, { "remove_modifier", st_remove_mod },
        { "remove_source", st_remove_source }, { "modifiers", st_modifiers }, { "list", st_list },
        { "dump", st_dump }, { "restore", st_restore }, { NULL, NULL },
    };
    Script_OpenModule(L, "Stats", fns);
}

// ---------- Clock ----------

static uint32_t running_id;
static bool     cancel_running;
static int      parked_jobs;               // in all CoreParks

static void job_drop(void *user, ClockJob *j) {
    lua_State *L = user;
    luaL_unref(L, LUA_REGISTRYINDEX, j->ref);
    luaL_unref(L, LUA_REGISTRYINDEX, j->data_ref);
}

static int64_t job_run(void *user, ClockJob *j, int64_t tick) {
    lua_State *L = user;
    expire_modifiers(L);                                   // what ran out by this tick is gone before the job looks
    int top = lua_gettop(L);
    running_id = j->id;
    cancel_running = false;
    int64_t again = j->period;
    if (j->event[0]) {
        if (j->data_ref >= 0) lua_rawgeti(L, LUA_REGISTRYINDEX, j->data_ref); else lua_pushnil(L);
        lua_pushinteger(L, tick);
        emit(L, j->event, top + 1, 2);
    } else {
        Entity before = core_vm->current;
        core_vm->current = j->owner;
        lua_rawgeti(L, LUA_REGISTRYINDEX, j->ref);
        lua_pushinteger(L, tick);
        if (safe_call(L, 1, 1)) {
            if (lua_isboolean(L, -1) && !lua_toboolean(L, -1)) again = 0;          // false: stop repeating
            else if (lua_isnumber(L, -1)) again = (int64_t)lua_tonumber(L, -1);    // a delay until the next run
        } else again = 0;                                                          // an error ends the job
        core_vm->current = before;
    }
    lua_settop(L, top);
    running_id = 0;
    return cancel_running ? 0 : again;
}

static void advance(lua_State *L, int64_t ticks) {
    Clock_Advance(&clk, ticks, job_run, job_drop, L);
    expire_modifiers(L);
}

static uint32_t schedule(lua_State *L, int64_t delay, int64_t repeat, int fn_or_event, const char *fn_name) {
    uint32_t id;
    if (lua_isfunction(L, fn_or_event)) {
        lua_pushvalue(L, fn_or_event);
        int ref = luaL_ref(L, LUA_REGISTRYINDEX);
        id = Clock_Schedule(&clk, delay, repeat, ref, LUA_REFNIL, NULL);
        if (!id) luaL_unref(L, LUA_REGISTRYINDEX, ref);
    } else {
        const char *ev = luaL_checkstring(L, fn_or_event);
        if (strlen(ev) >= CLOCK_EVENT_NAME) luaL_error(L, "%s: the event name is too long", fn_name);
        int data = LUA_REFNIL;
        if (!lua_isnoneornil(L, fn_or_event + 1)) { lua_pushvalue(L, fn_or_event + 1); data = luaL_ref(L, LUA_REGISTRYINDEX); }
        id = Clock_Schedule(&clk, delay, repeat, LUA_REFNIL, data, ev);
        if (!id) luaL_unref(L, LUA_REGISTRYINDEX, data);
    }
    if (!id) luaL_error(L, "%s: too many scheduled jobs (%d)", fn_name, CLOCK_MAX_JOBS);
    Clock_SetOwner(&clk, id, core_vm->current);
    return id;
}

// Clock.schedule(delay, fn | "event" [, data]) -> id. fn(tick) may return a delay to run again after.
static int ck_schedule(lua_State *L) {
    lua_pushinteger(L, schedule(L, (int64_t)luaL_checknumber(L, 1), 0, 2, "Clock.schedule"));
    return 1;
}

// Clock.every(period, fn | "event" [, data]) -> id. fn(tick) returns false to stop; a number changes the period.
static int ck_every(lua_State *L) {
    int64_t period = (int64_t)luaL_checknumber(L, 1);
    if (period < 1) return luaL_error(L, "Clock.every: the period is at least 1 tick");
    lua_pushinteger(L, schedule(L, period, period, 2, "Clock.every"));
    return 1;
}

static int ck_cancel(lua_State *L) {
    uint32_t id = (uint32_t)luaL_checkinteger(L, 1);
    if (id == running_id) { cancel_running = true; lua_pushboolean(L, 1); return 1; }
    lua_pushboolean(L, Clock_Cancel(&clk, id, job_drop, L));
    return 1;
}

static int ck_advance(lua_State *L) {
    double t = luaL_checknumber(L, 1);
    if (t < 0) return luaL_error(L, "Clock.advance: time does not run backwards");
    advance(L, (int64_t)t);
    lua_pushinteger(L, clk.tick);
    return 1;
}

static int ck_now(lua_State *L)     { lua_pushinteger(L, clk.tick); return 1; }
static int ck_time(lua_State *L)    { lua_pushnumber(L, Clock_Seconds(&clk)); return 1; }
static int ck_pending(lua_State *L) { lua_pushinteger(L, clk.count); return 1; }
static int ck_ticks(lua_State *L)   { lua_pushinteger(L, (lua_Integer)(luaL_checknumber(L, 1) * clk.rate + 0.5)); return 1; }   // seconds -> ticks

static int ck_mode(lua_State *L) { lua_pushstring(L, clk.mode == CLOCK_TURN ? "turn" : "realtime"); return 1; }

static int ck_set_mode(lua_State *L) {
    const char *m = luaL_checkstring(L, 1);
    if (strcmp(m, "turn") == 0) Clock_SetMode(&clk, CLOCK_TURN);
    else if (strcmp(m, "realtime") == 0) Clock_SetMode(&clk, CLOCK_REALTIME);
    else return luaL_error(L, "Clock.set_mode: \"turn\" or \"realtime\" (got \"%s\")", m);
    return 0;
}

static int ck_rate(lua_State *L) { lua_pushnumber(L, clk.rate); return 1; }
static int ck_set_rate(lua_State *L) {
    double r = luaL_checknumber(L, 1);
    if (r < 1 || r > 1000) return luaL_error(L, "Clock.set_rate: 1 to 1000 ticks a second");
    clk.rate = (float)r;
    return 0;
}
static int ck_scale(lua_State *L) { lua_pushnumber(L, clk.scale); return 1; }
static int ck_set_scale(lua_State *L) { clk.scale = (float)fmax(0, luaL_checknumber(L, 1)); return 0; }
static int ck_pause(lua_State *L) { clk.paused = lua_isnoneornil(L, 1) ? true : lua_toboolean(L, 1); return 0; }
static int ck_paused(lua_State *L) { lua_pushboolean(L, clk.paused); return 1; }

// Clock.state() -> { tick, mode, rate, scale, paused, jobs = { {id, due, period, event, data} ... }, skipped = n }
// Jobs that run a Lua function, or belong to a parked level, cannot be saved; they are counted in 'skipped'. Schedule an event instead
// and the job survives a save. Clock.restore(t) puts it back (all current jobs are dropped).
static void push_job(lua_State *L, const ClockJob *j) {
    lua_createtable(L, 0, 6);
    lua_pushinteger(L, j->id); lua_setfield(L, -2, "id");
    lua_pushinteger(L, j->due); lua_setfield(L, -2, "due");
    lua_pushinteger(L, j->period); lua_setfield(L, -2, "period");
    lua_pushstring(L, j->event); lua_setfield(L, -2, "event");
    if (j->owner) { lua_pushinteger(L, j->owner); lua_setfield(L, -2, "owner"); }
    if (j->data_ref >= 0) { lua_rawgeti(L, LUA_REGISTRYINDEX, j->data_ref); lua_setfield(L, -2, "data"); }
}

// Schedules the job in the table on the stack's top (as push_job made it), under its old id: a script may have kept that
static void take_job(lua_State *L, int64_t delay) {
    lua_getfield(L, -1, "event"); lua_getfield(L, -2, "data"); lua_getfield(L, -3, "period"); lua_getfield(L, -4, "id"); lua_getfield(L, -5, "owner");
    const char *event = lua_tostring(L, -5);
    int data = LUA_REFNIL;
    if (!lua_isnil(L, -4)) { lua_pushvalue(L, -4); data = luaL_ref(L, LUA_REGISTRYINDEX); }
    uint32_t id = event && event[0] ? Clock_Schedule(&clk, delay, (int64_t)lua_tointeger(L, -3), LUA_REFNIL, data, event) : 0;
    if (id) {
        Clock_SetOwner(&clk, id, (uint32_t)lua_tointeger(L, -1));
        Clock_Rename(&clk, id, (uint32_t)lua_tointeger(L, -2));
    } else luaL_unref(L, LUA_REGISTRYINDEX, data);
    lua_pop(L, 5);
}

static int ck_state(lua_State *L) {
    lua_createtable(L, 0, 7);
    lua_pushinteger(L, clk.tick); lua_setfield(L, -2, "tick");
    lua_pushstring(L, clk.mode == CLOCK_TURN ? "turn" : "realtime"); lua_setfield(L, -2, "mode");
    lua_pushnumber(L, clk.rate); lua_setfield(L, -2, "rate");
    lua_pushnumber(L, clk.scale); lua_setfield(L, -2, "scale");
    lua_pushboolean(L, clk.paused); lua_setfield(L, -2, "paused");
    lua_newtable(L);
    int n = 0, skipped = parked_jobs;
    for (int i = 0; i < clk.count; i++) {
        const ClockJob *j = &clk.jobs[i];
        if (!j->event[0]) { skipped++; continue; }
        push_job(L, j);
        lua_rawseti(L, -2, ++n);
    }
    lua_setfield(L, -2, "jobs");
    lua_pushinteger(L, skipped); lua_setfield(L, -2, "skipped");
    return 1;
}

static int ck_restore(lua_State *L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    Clock_Clear(&clk, job_drop, L);
    lua_getfield(L, 1, "tick"); clk.tick = (int64_t)luaL_optinteger(L, -1, 0);
    lua_getfield(L, 1, "mode"); clk.mode = strcmp(luaL_optstring(L, -1, "realtime"), "turn") == 0 ? CLOCK_TURN : CLOCK_REALTIME;
    lua_getfield(L, 1, "rate"); clk.rate = (float)luaL_optnumber(L, -1, 60);
    lua_getfield(L, 1, "scale"); clk.scale = (float)luaL_optnumber(L, -1, 1);
    lua_getfield(L, 1, "paused"); clk.paused = lua_toboolean(L, -1);
    lua_pop(L, 5);
    clk.remainder = 0;
    if (lua_getfield(L, 1, "jobs") == LUA_TTABLE) {
        for (int i = 1; lua_rawgeti(L, -1, i) == LUA_TTABLE; i++) {
            lua_getfield(L, -1, "due");
            int64_t delay = (int64_t)lua_tointeger(L, -1) - clk.tick;
            lua_pop(L, 1);
            take_job(L, delay);
            lua_pop(L, 1);
        }
        lua_pop(L, 1);                                    // the failed rawgeti's value
    }
    lua_pop(L, 1);
    return 0;
}

static void open_clock(lua_State *L) {
    static const luaL_Reg fns[] = {
        { "schedule", ck_schedule }, { "every", ck_every }, { "cancel", ck_cancel }, { "advance", ck_advance },
        { "now", ck_now }, { "time", ck_time }, { "pending", ck_pending }, { "ticks", ck_ticks },
        { "mode", ck_mode }, { "set_mode", ck_set_mode }, { "rate", ck_rate }, { "set_rate", ck_set_rate },
        { "scale", ck_scale }, { "set_scale", ck_set_scale }, { "pause", ck_pause }, { "paused", ck_paused },
        { "state", ck_state }, { "restore", ck_restore }, { NULL, NULL },
    };
    Script_OpenModule(L, "Clock", fns);
}

// ---------- The runtime's hooks ----------

void GameCore_Open(GameHost *h) {
    lua_State *L = ScriptVM_Lua(h->scripts);
    core_L = L;
    core_w = h->world;
    core_vm = h->scripts;
    parked_jobs = 0;
    stats_id = World_RegisterComponent(h->world, &CStatsType);
    Clock_Init(&clk);
    next_expiry = -1;
    handler_count = posted_count = 0;
    emit_depth = 0;
    open_rng(L);
    open_events(L);
    open_stats(L);
    open_clock(L);
}

void GameCore_Close(void) {
    free(handlers); handlers = NULL; handler_count = handler_cap = 0;
    free(posted); posted = NULL; posted_count = posted_cap = 0;
    core_L = NULL;
    core_vm = NULL;
    core_w = NULL;
}

// ---------- Parked levels ----------

struct CorePark { ClockJob *jobs; int count; int64_t tick; };

static bool job_parked(void *user, const ClockJob *job) { (void)user; return World_IsParked(core_w, job->owner); }

CorePark *GameCore_Park(void) {
    CorePark *park = core_L ? calloc(1, sizeof *park) : NULL;
    if (!park) return NULL;
    park->tick = clk.tick;
    park->jobs = Clock_Take(&clk, job_parked, NULL, &park->count);
    parked_jobs += park->count;
    return park;
}

void GameCore_DropPark(CorePark *park) {
    if (!park) return;
    for (int i = 0; core_L && i < park->count; i++) job_drop(core_L, &park->jobs[i]);      // (without core_L the Lua state goes too)
    parked_jobs -= park->count;
    free(park->jobs);
    free(park);
}

void GameCore_Return(CorePark *park, const Entity *entities, int count) {
    if (!park) return;
    for (int i = 0; i < park->count; i++) {
        if (Clock_Return(&clk, park->jobs[i], park->jobs[i].due - park->tick)) continue;
        Log_Error("Clock: too many scheduled jobs (%d): one of the resumed level's is lost", CLOCK_MAX_JOBS);
        job_drop(core_L, &park->jobs[i]);
    }
    int64_t away = clk.tick - park->tick;
    for (int k = 0; k < count; k++) {
        CStats *s = stats_of(entities[k]);
        for (int i = 0; s && i < STATS_MODS; i++) {
            if (!s->mods[i].id || s->mods[i].expires < 0) continue;
            s->mods[i].expires += away;
            if (next_expiry < 0 || s->mods[i].expires < next_expiry) next_expiry = s->mods[i].expires;
        }
    }
    parked_jobs -= park->count;
    free(park->jobs);
    free(park);
}

void GameCore_PushSaved(const CorePark *park, const Entity *entities, int count) {
    lua_State *L = core_L;
    lua_createtable(L, 0, 3);
    lua_pushinteger(L, park ? park->tick : clk.tick);
    lua_setfield(L, -2, "tick");
    lua_newtable(L);
    int n = 0;
    for (int i = 0; park && i < park->count; i++) {            // (those of the running level are in Clock.state)
        if (!park->jobs[i].event[0]) continue;
        push_job(L, &park->jobs[i]);
        lua_rawseti(L, -2, ++n);
    }
    lua_setfield(L, -2, "jobs");
    lua_newtable(L);                                       // whose functions the engine holds: those are not saved
    n = 0;
    for (int k = 0; k < count; k++) {
        bool holds = false;
        for (int i = 0; i < handler_count && !holds; i++) holds = !handlers[i].dead && handlers[i].maker == entities[k];
        const ClockJob *jobs = park ? park->jobs : clk.jobs;
        for (int i = 0; i < (park ? park->count : clk.count) && !holds; i++) holds = !jobs[i].event[0] && jobs[i].owner == entities[k];
        if (!holds) continue;
        lua_pushinteger(L, entities[k]);
        lua_rawseti(L, -2, ++n);
    }
    lua_setfield(L, -2, "holders");
}

CorePark *GameCore_SavedPark(int64_t tick) {
    CorePark *park = calloc(1, sizeof *park);
    if (park) park->tick = tick;
    return park;
}

void GameCore_ReturnJobs(int saved) {
    lua_State *L = core_L;
    int top = lua_gettop(L);
    lua_getfield(L, saved, "tick");
    int64_t tick = (int64_t)lua_tointeger(L, -1);
    if (lua_getfield(L, saved, "jobs") == LUA_TTABLE)
        for (int i = 1; lua_rawgeti(L, top + 2, i) == LUA_TTABLE; i++) {
            lua_getfield(L, -1, "due");
            int64_t delay = (int64_t)lua_tointeger(L, -1) - tick;
            lua_pop(L, 1);
            take_job(L, delay);
            lua_pop(L, 1);
        }
    lua_settop(L, top);
}

void GameCore_ForgetScripts(void) {
    for (int i = 0; i < handler_count; i++) if (handlers[i].maker || handlers[i].owner) kill_handler(core_L, &handlers[i]);
    if (emit_depth == 0) compact_handlers();
}

void GameCore_Update(float dt) {
    if (!core_L) return;
    flush_posted(core_L);
    int top = lua_gettop(core_L);                       // "frame"(dt): every frame, for scripts that animate things
    lua_pushnumber(core_L, dt);
    emit(core_L, "frame", top + 1, 1);
    lua_settop(core_L, top);
    if (Clock_Update(&clk, dt, job_run, job_drop, core_L) > 0) expire_modifiers(core_L);
}
