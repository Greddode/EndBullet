// The script API's description (engine/api, api.json) against the real thing: a running game's
// Lua state. Whatever scripts can call is described, and whatever is described is there. When
// this fails after you added a function to a Lua table, add its line to engine/api/<subject>.api.
#include "test.h"
#include "engine/game_runtime.h"
#include "engine/gui.h"
#include "engine/scene.h"
#include "engine/vfs.h"
#include "cJSON.h"
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static World     *world;
static Project    project;
static GameHost   host;
static lua_State *L;
static cJSON     *api;
static int        wrong;

static void complain(const char *what, const char *owner, const char *name) {
    printf("  %s%s%s: %s\n", owner, owner[0] ? "." : "", name, what);
    wrong++;
}

static const cJSON *named(const cJSON *list, const char *name) {
    const cJSON *j;
    cJSON_ArrayForEach(j, list)
        if (strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(j, "name")), name) == 0) return j;
    return NULL;
}
static const cJSON *get(const cJSON *j, const char *key) { return cJSON_GetObjectItemCaseSensitive(j, key); }
static const char  *name_of(const cJSON *j) { return cJSON_GetStringValue(get(j, "name")); }

static void begin(void) {
    char *text = VirtualFiles_ReadText(SCRIPT_API_JSON);
    api = text ? cJSON_Parse(text) : NULL;
    if (text) VirtualFiles_Free(text);
    world = World_Create();
    Scene_Register(world);
    host = (GameHost){ .api_version = GAME_API_VERSION, .project = &project, .world = world, .in_editor = true };
    GameRuntime_Start(&host, NULL);
    L = ScriptVM_Lua(host.scripts);
    wrong = 0;
}

static void end(void) {
    GameRuntime_Stop(&host);
    World_Destroy(world);
    cJSON_Delete(api);
}

// The described parameters against the ones a function written in Lua has (C functions do not say).
// self: it is called with the object first.
static void check_params(const cJSON *fn, const char *owner, bool self) {
    lua_Debug d;
    lua_pushvalue(L, -1);
    lua_getinfo(L, ">Su", &d);
    if (strcmp(d.what, "Lua") != 0 || d.isvararg) return;
    int n = cJSON_GetArraySize(get(fn, "params")) + (self ? 1 : 0);
    if (n != d.nparams) {
        char msg[96];
        snprintf(msg, sizeof msg, "described with %d parameters, has %d", n, d.nparams);
        complain(msg, owner, name_of(fn));
    }
}

// The table or object on top of the stack has every function of 'functions'
static void check_present(const cJSON *functions, const char *owner, bool self) {
    const cJSON *fn;
    cJSON_ArrayForEach(fn, functions) {
        if (lua_getfield(L, -1, name_of(fn)) != LUA_TFUNCTION) complain("described, but scripts do not have it", owner, name_of(fn));
        else check_params(fn, owner, self);
        lua_pop(L, 1);
    }
}

// Every function of the table on top of the stack is described. Inventory and Shop are also what
// their objects fall back to, so functions of the class InventoryObject are fine in Inventory.
static void check_described(const cJSON *functions, const char *owner) {
    char object[64];
    snprintf(object, sizeof object, "%sObject", owner);
    const cJSON *methods = get(named(get(api, "classes"), object), "functions");
    lua_pushnil(L);
    while (lua_next(L, -2)) {
        if (lua_type(L, -2) == LUA_TSTRING && lua_isfunction(L, -1)) {
            const char *name = lua_tostring(L, -2);
            if (name[0] != '_' && !named(functions, name) && !named(methods, name)) complain("not described in engine/api", owner, name);
        }
        lua_pop(L, 1);
    }
}

TEST(modules_and_globals) {
    begin();
    CHECK(api != NULL);
    const cJSON *modules = get(api, "modules"), *globals = get(api, "globals"), *constants = get(api, "constants"), *m;
    CHECK(cJSON_GetArraySize(modules) > 25);
    cJSON_ArrayForEach(m, modules) {
        if (lua_getglobal(L, name_of(m)) != LUA_TTABLE) complain("described, but there is no such table", "", name_of(m));
        else {
            check_present(get(m, "functions"), name_of(m), false);
            check_described(get(m, "functions"), name_of(m));
        }
        lua_pop(L, 1);
    }
    lua_pushglobaltable(L);
    check_present(get(globals, "functions"), "", false);
    // What is global and neither described nor Lua's own
    lua_State *plain = luaL_newstate();
    luaL_openlibs(plain);
    lua_pushnil(L);
    while (lua_next(L, -2)) {
        const char *name = lua_type(L, -2) == LUA_TSTRING ? lua_tostring(L, -2) : "?";
        bool standard = lua_getglobal(plain, name) != LUA_TNIL;
        lua_pop(plain, 1);
        if (!standard && !named(modules, name) && !named(constants, name) && !named(get(globals, "functions"), name) &&
            !named(get(globals, "fields"), name)) complain("a global that is not described in engine/api", "", name);
        lua_pop(L, 1);
    }
    lua_close(plain);
    lua_pop(L, 1);
    CHECK_EQ_INT(wrong, 0);
    end();
}

TEST(constants) {
    begin();
    const cJSON *c, *v;
    cJSON_ArrayForEach(c, get(api, "constants")) {
        int n = 0;
        CHECK(lua_getglobal(L, name_of(c)) == LUA_TTABLE);
        cJSON_ArrayForEach(v, get(c, "values")) {
            if (lua_getfield(L, -1, cJSON_GetStringValue(v)) != LUA_TNUMBER) complain("described, but not there", name_of(c), cJSON_GetStringValue(v));
            lua_pop(L, 1);
        }
        for (lua_pushnil(L); lua_next(L, -2); lua_pop(L, 1)) n++;
        if (n != cJSON_GetArraySize(get(c, "values"))) complain("has other values than the description", "", name_of(c));
        lua_pop(L, 1);
    }
    CHECK_EQ_INT(wrong, 0);
    end();
}

TEST(classes) {
    // How a script gets one of each
    static const struct { const char *name, *make; bool self; } samples[] = {
        { "World", "return world", true },
        { "RandomStream", "return Random.new(1)", true },
        { "EditableMesh", "return Mesh.Shape('Cube')", true },
        { "InventoryObject", "return Inventory.new(4)", true },
        { "DialogueRunner", "return Dialogue.start({ start = 'a', nodes = { a = { text = 'hi' } } })", true },
        { "ShopObject", "return Shop.new{}", true },
        { "Brain", "return AI.attach(world:spawn('a'), { start = 'idle', states = { idle = {} } })", true },
        { "Tooltip", "return Widgets.tooltip(UI.create('Canvas', 'c'))", false },
        { "ScrollList", "return Widgets.scroll_list(UI.create('Canvas', 'c'), 0, 0, 10, 10)", true },
        { "DialogueBox", "return Widgets.dialogue_box(UI.create('Canvas', 'c'))", true },
    };
    begin();
    const cJSON *c;
    cJSON_ArrayForEach(c, get(api, "classes")) {
        int i = 0, n = (int)(sizeof samples / sizeof *samples);
        while (i < n && strcmp(samples[i].name, name_of(c)) != 0) i++;
        if (i == n) { complain("add a sample of this class to test_script_api.c", "", name_of(c)); continue; }
        if (luaL_dostring(L, samples[i].make) != LUA_OK) { complain(lua_tostring(L, -1), "", name_of(c)); lua_settop(L, 0); continue; }
        check_present(get(c, "functions"), name_of(c), samples[i].self);
        // The other way round, where the functions are in one table. (Inventory's and Shop's also holds the module's own.)
        if (luaL_getmetafield(L, 1, "__index") == LUA_TTABLE) {
            lua_pushnil(L);
            while (lua_next(L, -2)) {
                const char *name = lua_tostring(L, -2);
                bool module_too = named(get(api, "modules"), "Inventory") && (strcmp(name, "new") == 0 || strcmp(name, "transfer") == 0);
                if (lua_isfunction(L, -1) && name[0] != '_' && !module_too && !named(get(c, "functions"), name))
                    complain("not described in engine/api", name_of(c), name);
                lua_pop(L, 1);
            }
        }
        lua_settop(L, 0);
    }
    CHECK_EQ_INT(wrong, 0);
    end();
}

TEST(ui_hooks) {
    begin();
    for (int i = 0; i < GUI_EVENT_COUNT; i++) {
        char name[64];
        snprintf(name, sizeof name, "on_%s", Gui_EventName((GuiEventType)i));
        if (!named(get(get(api, "hooks"), "functions"), name)) complain("not described in engine/api/world.api", "hooks", name);
    }
    CHECK_EQ_INT(wrong, 0);
    end();
}

int main(void) {
    RUN(modules_and_globals);
    RUN(constants);
    RUN(classes);
    RUN(ui_hooks);
    return TEST_RESULT();
}
