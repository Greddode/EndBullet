// EndBullet Game as its own program: the host a player runs. It loads the start scene and its
// terrain and runs the game (game.c) through the engine's GameAPI, as the editor's Play
// mode does. An exported game reads everything from the .pak next to the program.
#include "engine/app.h"
#include "engine/game_api.h"
#include "engine/log.h"
#include "engine/crash.h"
#include "engine/version.h"
#include "engine/pack.h"
#include "engine/vfs.h"
#include "engine/scene.h"
#include "engine/game_runtime.h"
#include "engine/network.h"
#include <raylib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
// (windows.h clashes with raylib's names, so only the one function is declared)
__declspec(dllimport) int __stdcall AttachConsole(unsigned long process_id);
#define ATTACH_PARENT_PROCESS ((unsigned long)-1)
#endif

static Project        project;
static GameHost       host;
static const GameAPI *api;
static void          *state;

// Command line: --headless (no window), --server [port] (headless and hosting), --host [port], --max-players N,
// --password TEXT, --player-name TEXT. See docs/dedicated-server.md.
static struct { bool host; int port, max_players; const char *password, *name; } net = { false, NETWORK_PORT, 8, NULL, NULL };

static void quit(void) { App_RequestQuit(); }

static void on_init(World *w) {
    Pack_MountNextToProgram();           // an exported game's data
    // project.json is next to the program when exported; a development build finds the
    // one at the top of the source tree, a few folders up from build/.
    if (!Project_Find(&project, GetApplicationDirectory())) snprintf(project.name, sizeof project.name, "EndBullet Game");
    SetWindowTitle(project.name);
    api = Game_GetAPI();
    Game_ApplyTypes(api, w);             // the game's own components, before the scene uses them
    const char *scene = Project_Path(&project, Project_GetString(&project, "main_scene", "scenes/main.scene"));
    if (project.root[0] && VirtualFiles_Exists(scene)) Scene_Load(w, scene);
    const char *terrain = Scene_TerrainPath(w, NULL);
    Terrain *t = terrain[0] ? Terrain_Load(Project_Path(&project, terrain)) : NULL;
    if (terrain[0] && !t) Log_Error("Could not load the terrain %s", terrain);
    host = (GameHost){ .api_version = GAME_API_VERSION, .in_editor = false, .project = &project,
                       .terrain = t, .world = w, .width = GetScreenWidth(), .height = GetScreenHeight(), .quit = quit };
    GameRuntime_Start(&host, NULL);                  // Lua scripts and physics (game_runtime.h)
    state = calloc(1, api->state_size);
    if (net.name) Network_SetPlayerName(net.name);
    if (net.password) Network_SetPassword(net.password);
    if (net.host && !Network_Host(net.port, net.max_players)) {
        Log_Error("Could not host on port %d", net.port);
        App_RequestQuit();
    }
    api->start(state, &host);
}

static void on_update(World *w, float dt) {
    (void)w;
    host.width = GetScreenWidth();
    host.height = GetScreenHeight();
    GameRuntime_PreUpdate(&host, dt);
    api->update(state, &host, dt);
    GameRuntime_PostUpdate(&host, dt);
}

static void on_draw(World *w) {
    (void)w;
    api->draw(state, &host);
}

static void on_shutdown(World *w) {
    (void)w;
    api->stop(state, &host);
    GameRuntime_Stop(&host);
    free(state);
    Terrain_Free(host.terrain);
    Terrain_UnloadShared();
    Project_Close(&project);
}

int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++)
        if (strcmp(argv[i], "--version") == 0) { printf("EndBullet Game, made with EndBullet %s\n", EB_VERSION_STRING); return 0; }
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *next = i + 1 < argc ? argv[i + 1] : NULL;
        if (strcmp(a, "--headless") == 0) App_SetHeadless(true);
        else if (strcmp(a, "--server") == 0 || strcmp(a, "--host") == 0) {
            net.host = true;
            if (a[2] == 's') App_SetHeadless(true);
            if (next && next[0] >= '0' && next[0] <= '9') net.port = atoi(argv[++i]);
        }
        else if (strcmp(a, "--max-players") == 0 && next) net.max_players = atoi(argv[++i]);
        else if (strcmp(a, "--password") == 0 && next) net.password = argv[++i];
        else if (strcmp(a, "--player-name") == 0 && next) net.name = argv[++i];
    }
#ifdef _WIN32
    if (App_IsHeadless() && AttachConsole(ATTACH_PARENT_PROCESS)) {      // the release build has no console of its own: use the one it was started from
        freopen("CONOUT$", "w", stdout);
        freopen("CONOUT$", "w", stderr);
    }
#endif
    Crash_Install("EndBullet Game", NULL);       // a crash writes a report and says where; log.txt is next to it
    Crash_ShowScriptErrors(true);        // a script error is shown once, not only logged
    Log_TakeTraceLog();
    AppConfig cfg = {
        .title = "EndBullet Game",
        .width = 1280, .height = 720, .target_fps = 144,
        .resizable = true, .min_width = 800, .min_height = 450,
        .on_init = on_init, .on_update = on_update, .on_draw = on_draw, .on_shutdown = on_shutdown,
    };
    return App_Run(&cfg);
}
