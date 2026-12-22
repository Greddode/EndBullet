// Lua add-ons: the editor table, the sandbox, limits and error handling, with a fake editor.
#include "test.h"
#include "addons/lua_addon.h"
#include "addons/addon_pack.h"
#include "engine/savefile.h"
#include "engine/log.h"
#include <raylib.h>
#include <stdio.h>
#include <string.h>

static void write_text(const char *path, const char *text) {
    FILE *f = fopen(path, "wb");
    if (f) { fputs(text, f); fclose(f); }
}

// ---- a fake editor ----
static char logged[2048];
static int actions_added, items_added, panels_added, created, dirty;
static char last_action[128], last_menu[64];
static void (*action_run)(void);
static bool (*action_enabled)(void);
static AddonPanelDraw panel_fn;
static void *panel_user;

static void hook(LogLevel level, const char *text, void *user) { (void)user; size_t n = strlen(logged); snprintf(logged + n, sizeof logged - n, "%d:%s\n", (int)level, text); }
static bool f_has_project(void) { return true; }
static const char *f_path(const char *rel) { static char b[512]; snprintf(b, sizeof b, "lua_test/project/%s", rel); return b; }
static bool f_false(void) { return false; }
static void f_dirty(void) { dirty++; }
static int f_sel_count(void) { return 2; }
static Entity f_sel_get(int i) { return (Entity)(10 + i); }
static void f_select(Entity entity) { (void)entity; }
static Entity f_create(const char *name, Entity parent, Vector3 p) { (void)parent; (void)p; created++; return (Entity)(100 + (int)strlen(name)); }
static World *f_world(void) { return (World *)1; }
static Vector3 f_place(void) { return (Vector3){ 0, 0, 5 }; }
static bool f_add_action(const Action *a) { actions_added++; snprintf(last_action, sizeof last_action, "%s", a->id); action_run = a->run; action_enabled = a->enabled; return true; }
static bool f_add_item(const char *menu, const char *label, const char *action) { (void)label; (void)action; items_added++; snprintf(last_menu, sizeof last_menu, "%s", menu); return true; }
static bool f_add_panel(const char *id, const char *title, AddonPanelDraw d, void *u) { (void)id; (void)title; panels_added++; panel_fn = d; panel_user = u; return true; }
static void f_log(int level, const char *text) { size_t n = strlen(logged); snprintf(logged + n, sizeof logged - n, "%d:%s\n", level, text); }

static const EditorAPI fake = {
    .version = EB_ADDON_API_VERSION, .size = sizeof(EditorAPI),
    .has_project = f_has_project, .project_path = f_path, .world = f_world, .playing = f_false, .mark_dirty = f_dirty,
    .selection_count = f_sel_count, .selection_get = f_sel_get, .select = f_select,
    .create_entity = f_create, .place_point = f_place,
    .add_action = f_add_action, .add_menu_item = f_add_item, .add_panel = f_add_panel, .log = f_log,
};

static LuaAddon *make(const char *script, char *why, size_t n) {
    SaveFile_MakeFolder("lua_test/addon");
    SaveFile_MakeFolder("lua_test/project");
    write_text("lua_test/addon/main.lua", script);
    logged[0] = '\0';
    return LuaAddon_Create(&fake, "demo", "lua_test/addon", "main.lua", why, n);
}

TEST(registers_and_runs) {
    char why[256] = "";
    LuaAddon *a = make(
        "editor.add_action{ id = 'hello', label = 'Hello', run = function() editor.log('ran ' .. #editor.selection()) end }\n"
        "editor.add_menu_item('Tools', 'Hello', 'hello')\n"
        "editor.add_panel('p', 'Panel', function(ui) end)\n"
        "local frames = 0\n"
        "editor.on('frame', function(dt) frames = frames + 1 end)\n"
        "editor.on('project_opened', function() editor.log('opened ' .. frames) end)\n"
        "print('loaded', 1, true)\n", why, sizeof why);
    CHECK(a != NULL);
    if (!a) { printf("    %s\n", why); return; }
    CHECK(actions_added == 1 && items_added == 1 && panels_added == 1);
    CHECK(strcmp(last_action, "demo.hello") == 0 && strcmp(last_menu, "Tools") == 0);
    CHECK(strstr(logged, "loaded\t1\ttrue") != NULL);
    action_run();
    CHECK(strstr(logged, "[demo] ran 2") != NULL);
    LuaAddon_Frame(a, 0.016f);
    LuaAddon_Frame(a, 0.016f);
    LuaAddon_Event(a, "project_opened");
    CHECK(strstr(logged, "opened 2") != NULL);
    LuaAddon_Destroy(a);
}

TEST(editor_functions) {
    char why[256] = "";
    LuaAddon *a = make(
        "local id = editor.create_entity('Box')\n"
        "editor.log('id ' .. id)\n"
        "assert(editor.write_file('notes/a.txt', 'hello'))\n"
        "editor.log(editor.read_file('notes/a.txt'))\n"
        "editor.log(tostring(editor.file_exists('notes/a.txt')) .. tostring(editor.file_exists('nope.txt')))\n"
        "editor.log('n ' .. #editor.list_files('notes'))\n"
        "editor.mark_dirty()\n", why, sizeof why);
    CHECK(a != NULL);
    if (!a) { printf("    %s\n", why); return; }
    CHECK(created == 1 && dirty == 1);
    CHECK(strstr(logged, "id 103") != NULL);
    CHECK(strstr(logged, "hello") != NULL);
    CHECK(strstr(logged, "truefalse") != NULL);
    CHECK(strstr(logged, "n 1") != NULL);
    CHECK(FileExists("lua_test/project/notes/a.txt"));
    LuaAddon_Destroy(a);
}

TEST(sandbox) {
    char why[256] = "";
    LuaAddon *a = make(
        "assert(io == nil and package == nil and debug == nil)\n"
        "assert(os.execute == nil and os.remove == nil and os.getenv == nil)\n"
        "assert(dofile == nil and loadfile == nil)\n"
        "assert(os.clock and os.time)\n"
        "assert(string.dump == nil)\n"
        "assert(not pcall(editor.read_file, '../secret'))\n"
        "assert(not pcall(editor.read_file, '/etc/passwd'))\n"
        "assert(not pcall(editor.write_file, 'addons/x/evil.lua', 'x'))\n"
        "assert(not pcall(editor.write_file, 'a\\\\b', 'x'))\n"
        "assert(not pcall(editor.project_path, 'c:/x'))\n"
        "assert(load(string.char(27) .. 'Lua') == nil)\n", why, sizeof why);
    if (!a) printf("    %s\n", why);
    CHECK(a != NULL);
    LuaAddon_Destroy(a);
}

TEST(require_stays_in_the_folder) {
    char why[256] = "";
    write_text("lua_test/addon/util.lua", "local M = {} function M.double(x) return x * 2 end return M\n");
    LuaAddon *a = make(
        "local u = require('util')\n"
        "editor.log('d ' .. u.double(21))\n"
        "assert(require('util') == u)\n"
        "assert(not pcall(require, '../main'))\n"
        "assert(not pcall(require, 'missing'))\n", why, sizeof why);
    if (!a) printf("    %s\n", why);
    CHECK(a != NULL);
    CHECK(strstr(logged, "d 42") != NULL);
    LuaAddon_Destroy(a);
}

TEST(errors_are_contained) {
    char why[256] = "";
    LuaAddon *a = make("editor.on('frame', function() error('boom') end)\n"
                       "editor.on('frame', function() editor.log('still') end)\n", why, sizeof why);
    CHECK(a != NULL);
    LuaAddon_Frame(a, 0.1f);
    CHECK(strstr(logged, "demo: ") != NULL && strstr(logged, "boom") != NULL);
    char *first = strstr(logged, "boom");
    CHECK(first && strstr(logged, "still") != NULL);
    logged[0] = '\0';
    LuaAddon_Frame(a, 0.1f);                              // the broken handler is skipped now
    CHECK(strstr(logged, "boom") == NULL && strstr(logged, "still") != NULL);
    LuaAddon_Destroy(a);
    // a syntax error and a runtime error at load
    CHECK(make("this is not lua", why, sizeof why) == NULL && why[0]);
    CHECK(make("error('at load')", why, sizeof why) == NULL && strstr(why, "at load") != NULL);
    CHECK(make("editor.add_action{ id = 'x' }", why, sizeof why) == NULL);   // no run function
}

TEST(limits) {
    char why[256] = "";
    LuaAddon *a = make("editor.on('frame', function() while true do end end)\n", why, sizeof why);
    CHECK(a != NULL);
    LuaAddon_Frame(a, 0.1f);                              // stops instead of hanging
    CHECK(strstr(logged, "instruction limit") != NULL);
    LuaAddon_Destroy(a);
    a = make("local t = {} for i = 1, 1e9 do t[i] = string.rep('x', 1000) end\n", why, sizeof why);
    CHECK(a == NULL);                                     // memory or instruction limit, not a crash
    CHECK(why[0] != '\0');
}

TEST(actions_can_be_disabled) {
    char why[256] = "";
    LuaAddon *a = make("local on = false\n"
                       "editor.add_action{ id = 'a', run = function() on = true end, enabled = function() return on end }\n", why, sizeof why);
    CHECK(a && action_enabled && action_run);
    if (!a) return;
    CHECK(!action_enabled());
    action_run();
    CHECK(action_enabled());
    LuaAddon_Destroy(a);
    action_run();                                         // the add-on is gone: nothing happens, no crash
    CHECK(action_enabled && !action_enabled());
}

int main(void) {
    Log_SetHook(hook, NULL);
    RUN(registers_and_runs);
    RUN(editor_functions);
    RUN(sandbox);
    RUN(require_stays_in_the_folder);
    RUN(errors_are_contained);
    RUN(limits);
    RUN(actions_can_be_disabled);
    AddonPack_RemoveTree("lua_test");
    return TEST_RESULT();
}
