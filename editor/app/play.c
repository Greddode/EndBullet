#include "app/editor.h"
#include "engine/tasks.h"
#include "engine/hooks.h"
#include "engine/game_runtime.h"
#include "engine/gui.h"
#include "app/build_runner.h"
#include "app/play_windows.h"
#include "app/play_process.h"
#include "engine/savefile.h"
#include "script/native_scripts.h"
#include "engine/network.h"
#include "app/toolchains.h"
#include "script/graph_edit.h"
#include "script/script_ide.h"
#include "script/timeline_edit.h"
#include "app/game_module.h"
#include "app/project_template.h"
#include "engine/export.h"
#include "engine/log.h"
#include <raymath.h>
#include "engine/render.h"
#include "engine/scene.h"
#include <stdio.h>
#include "engine/strategy.h"
#include <stdlib.h>
#include <string.h>

// Play mode and hot reload.
//
// The project names its game library, the command that builds it and the folder its code
// lives in (project.json: game_module, game_build, game_source). The editor:
//   - loads the library when the project opens (if it has been built)
//   - on Play (F5), runs the game in the viewport on a COPY of the terrain and scene, so nothing the
//     game does changes the level being edited; Stop throws the copy away. Edits made in the
//     editor while playing are thrown away too: Stop puts back the scene, the selection and
//     the unsaved-changes mark as they were when Play started (and they are not undo steps)
//   - while playing, ed.world IS the game's world, so the Scene panel and the Inspector show
//     it live and an edit changes the running game (and is thrown away on Stop like the rest)
//   - Pause stops the game's updates (it still draws); Step runs one 1/60 s update, paused
//   - watches the code folder: a saved change starts a build in the background (if Auto
//     rebuild is on), and a library file that changed is loaded again, keeping the running
//     game's state (see the rules in engine/game_api.h)
// A project with compiled scripts (C++) is played in a program of its own (play_process.h), after its scripts
// are built: the editor's scene stays as it is.
// A project whose game_module is "builtin" (project_template.h) has no code to build: it
// plays the built-in game, ebgame next to the editor.

#define DEFAULT_MODULE "build/game/heroes_game"
#define DEFAULT_BUILD  "cmake --build build --target heroes_game"
#define DEFAULT_SOURCE "game"

static GameModule mod;
static bool       mod_loaded;
static long       mod_time;               // modification time of the library we loaded
static long       seen_time;              // last time seen on disk (a write must settle first)

static bool       playing, quit_asked, start_after_build, export_after_build, export_built, export_after_scripts;
static bool       paused, step_once, cursor_was_locked;
static enum { WINDOW_NONE, WINDOW_SCRIPTS, WINDOW_PROGRAM, WINDOW_RUNS } in_window;       // what a game in its own window waits for
static GameHost   host;
static void      *state;
static size_t     state_size;

// The edited scene as it was when Play started, put back on Stop
#define MAX_KEPT 256
static World     *scene_before;
static Entity     kept_selection[MAX_KEPT];
static int        kept_count;
static bool       dirty_before;

static int        players = 1;
static bool       auto_rebuild = true;
static double     next_scan;
static long       source_sig = -1;        // sum of the code files' times and count
static char       status[160] = "No game library loaded";

static const char *setting(const char *key, const char *fallback) {
    return ed.has_project ? Project_GetString(&ed.project, key, fallback) : fallback;
}

static bool builtin(void) { return strcmp(setting("game_module", DEFAULT_MODULE), PROJECT_BUILTIN_GAME) == 0; }

static const char *module_path(void) {
    static char p[PROJECT_PATH_MAX * 2];
    if (builtin()) snprintf(p, sizeof p, "%sebgame", GetApplicationDirectory());
    else snprintf(p, sizeof p, "%s", Project_Path(&ed.project, setting("game_module", DEFAULT_MODULE)));
    snprintf(p + strlen(p), sizeof p - strlen(p), "%s", GameModule_FileSuffix());
    return p;
}

static const char *scratch_dir(void) { return Project_Path(&ed.project, ".editor"); }

static long source_signature(void) {
    if (builtin()) return 0;
    const char *dir = Project_Path(&ed.project, setting("game_source", DEFAULT_SOURCE));
    if (!DirectoryExists(dir)) return 0;
    FilePathList files = LoadDirectoryFilesEx(dir, ".c;.h", true);
    long sig = (long)files.count;
    for (unsigned i = 0; i < files.count; i++) sig += GetFileModTime(files.paths[i]) * 31 + (long)i;
    UnloadDirectoryFiles(files);
    return sig;
}

// ---------- Sessions ----------

static void quit_from_game(void) { quit_asked = true; }

// The game as a program
static const char *program_path(void) {
    static char program[PROJECT_PATH_MAX * 2];
#ifdef _WIN32
    if (builtin()) snprintf(program, sizeof program, "%splayer/ebplayer.exe", GetApplicationDirectory());
#else
    if (builtin()) snprintf(program, sizeof program, "%splayer/ebplayer", GetApplicationDirectory());
#endif
    else snprintf(program, sizeof program, "%s", Export_GameProgram(&ed.project));
    return program;
}

// More than one player: this game hosts, and the others join it from windows of their own
static void open_player_windows(void) {
    const char *program = program_path();
    if (!FileExists(program) || DirectoryExists(program)) {
        Log_Error("Play: the other players need the game's program, which is not built yet (%s); Export builds it", program);
        return;
    }
    if (ed.dirty) Log_Warning("Play: there are unsaved changes; the other players have the project as it was saved");
    Network_SetPlayerName("Player 1");
    if (Network_Host(0, players)) PlayWindows_Open(players - 1, program, ed.project.root, Network_Port());
}

static void session_start(void) {
    if (!mod_loaded) return;
    TimelineEdit_ClearPreview();                          // the game starts from the scene, not from a preview of it
    host = (GameHost){ .api_version = GAME_API_VERSION, .in_editor = true, .project = &ed.project,
                       .terrain = ed.terrain ? Terrain_Clone(ed.terrain) : NULL,   // the scene may have none
                       .world = ed.world ? World_Clone(ed.world) : World_Create(),
                       .quit = quit_from_game };
    state_size = mod.api->state_size;
    state = calloc(1, state_size);
    if ((ed.terrain && !host.terrain) || !host.world || !state) {
        Log_Error("Play: out of memory");
        Terrain_Free(host.terrain); if (host.world) World_Destroy(host.world); free(state);
        state = NULL;
        return;
    }
    // Lua scripts and physics, with limits so a runaway script cannot hang the editor
    ScriptVMOptions limits = { .memory_limit = 256u << 20, .instruction_limit = 100000000u };
    GameRuntime_Start(&host, &limits);
    if (players > 1) open_player_windows();
    GraphEdit_SyncBreakpoints(host.scripts);
    TerrainTool_ResetStroke();
    if (scene_before) World_Destroy(scene_before);
    scene_before = ed.world;                              // kept aside; the panels show the game's world
    ed.world = host.world;
    kept_count = Selection_Count() < MAX_KEPT ? Selection_Count() : MAX_KEPT;
    for (int i = 0; i < kept_count; i++) kept_selection[i] = Selection_Get(i);
    dirty_before = ed.dirty;
    playing = true;
    paused = step_once = false;
    History_SetRecording(false);
    quit_asked = false;
    mod.api->start(state, &host);
    Log_Info("Playing %s (F5 or Esc to stop)", mod.name);
}

static void session_end(bool call_stop) {
    if (!playing) return;
    if (call_stop && mod_loaded) mod.api->stop(state, &host);
    PlayWindows_Close();
    GameRuntime_Stop(&host);                              // stop(self) on each script, before the world goes
    free(state);
    state = NULL;
    Terrain_Free(host.terrain);
    if (ed.world == host.world) ed.world = NULL;
    World_Destroy(host.world);
    host = (GameHost){ 0 };
    playing = paused = step_once = false;
    GraphEdit_ClearBreak();
    ScriptIde_DebugEnd();
    History_SetRecording(true);
    EnableCursor();
    if (scene_before) {                                   // the scene as it was
        if (ed.world) World_Destroy(ed.world);
        ed.world = scene_before;
        scene_before = NULL;
        Play_ApplyGameTypes(ed.world);                    // the game may have been rebuilt meanwhile
        Selection_Clear();
        for (int i = 0; i < kept_count; i++) if (World_IsAlive(ed.world, kept_selection[i])) Selection_Add(kept_selection[i]);
        ed.dirty = dirty_before;
    }
    Log_Info("Stopped playing");
}

// ---------- In a window of its own ----------

static void window_end(void) {
    if (in_window == WINDOW_RUNS) { PlayProcess_Stop(); Log_Info("Stopped playing"); }
    in_window = WINDOW_NONE;
    snprintf(status, sizeof status, mod_loaded ? "Loaded: %s" : "Not playing", mod.name);
}

// Unsaved changes are played too: a copy of the scene and its terrain, under .editor/play
static const char *unsaved_scene(void) {
    static char file[PROJECT_PATH_MAX + 64];
    if (!ed.dirty || !ed.world) return "";
    const char *folder = ".editor/play";
    World *copy = SaveFile_MakeFolder(Project_Path(&ed.project, folder)) ? World_Clone(ed.world) : NULL;
    if (!copy) return "";
    Entity holder;
    char terrain[128] = "";
    if (ed.terrain && Scene_TerrainPath(copy, &holder)[0]) {
        CTerrain *t = World_Get(copy, holder, CTerrain, World_FindComponent(copy, "Terrain"));
        snprintf(terrain, sizeof terrain, "%s/%s", folder, GetFileName(t->path));
        if (Terrain_Save(ed.terrain, Project_Path(&ed.project, terrain))) snprintf(t->path, sizeof t->path, "%s", terrain);
        else Log_Warning("Play: the terrain's unsaved changes could not be written; the saved one is played");
    }
    snprintf(file, sizeof file, "%s/scene.scene", folder);
    bool ok = Scene_Save(copy, Project_Path(&ed.project, file));
    World_Destroy(copy);
    if (!ok) Log_Warning("Play: the unsaved changes could not be written; the saved scene is played");
    return ok ? file : "";
}

static void window_run(void) {
    const char *program = program_path();
    if (!FileExists(program) || DirectoryExists(program)) {
        Log_Error("Play: the game's program is missing (%s)", program);
        in_window = WINDOW_NONE;
        return;
    }
    in_window = PlayProcess_Start(program, ed.project.root, unsaved_scene(), players) ? WINDOW_RUNS : WINDOW_NONE;
    if (in_window != WINDOW_RUNS) return;
    snprintf(status, sizeof status, "Playing in its own window");
    Log_Info("Playing in its own window, as the project has compiled scripts (F5 here to stop)");
}

static bool program_command(char *command, size_t size);

// The scripts are built: now the game's own program, if it has one
static void window_program(void) {
    char command[1024];
    if (builtin()) { window_run(); return; }
    if (!program_command(command, sizeof command)) { Log_Error("Play: project.json names no game_program, which a game with compiled scripts needs"); in_window = WINDOW_NONE; return; }
    Toolchains_UseInstalled();
    in_window = Build_Start(command, ed.project.root) ? WINDOW_PROGRAM : WINDOW_NONE;
    if (in_window == WINDOW_PROGRAM) snprintf(status, sizeof status, "Building the game's program...");
}

static void window_start(void) {
    if (!NativeScripts_Build(ed.project.root, false)) return;
    in_window = WINDOW_SCRIPTS;
    snprintf(status, sizeof status, "Building the scripts...");
}

static void window_frame(void) {
    if (in_window == WINDOW_RUNS && !PlayProcess_Poll()) window_end();
    if (in_window != WINDOW_SCRIPTS) return;
    NativeState scripts = NativeScripts_State();
    if (scripts == NATIVE_READY) window_program();
    else if (scripts != NATIVE_BUILDING) {
        Log_Error("Play: the scripts have to build first");
        window_end();
        snprintf(status, sizeof status, "The scripts did not build (see log)");
    }
}

bool Play_InWindow(void) { return in_window != WINDOW_NONE; }

// ---------- Loading and reloading ----------

static void load_module_now(void) {
    const char *path = module_path();
    if (!FileExists(path)) {
        snprintf(status, sizeof status, builtin() ? "The built-in game is missing" : "Not built yet");
        if (builtin()) Log_Error("Play: the built-in game %s is missing; reinstall the editor", path);
        return;
    }
    GameModule fresh;
    if (!GameModule_Load(&fresh, path, scratch_dir())) {
        snprintf(status, sizeof status, "Could not load (see log)");
        return;
    }
    mod_time = seen_time = GetFileModTime(path);

    // The game's component types are copied into the engine first, so the old library
    // can go; the edited scene (and a running game's world) take the new descriptions.
    Game_ApplyTypes(fresh.api, Play_EditedWorld());
    if (mod_loaded) History_Clear();     // its steps hold component bytes of the old types
    if (!mod_loaded) {
        mod = fresh;
        mod_loaded = true;
        Log_Info("Game library loaded: %s", mod.name);
    } else if (playing && fresh.api->state_size != state_size) {
        // The state's layout changed: the old state means nothing to the new code
        mod.api->stop(state, &host);
        session_end(false);
        Hooks_Clear();
        GameModule_Unload(&mod);
        mod = fresh;
        Log_Info("Game reloaded; its state changed size, so play restarted");
        session_start();
    } else {
        if (playing) Game_ApplyTypes(fresh.api, host.world);
        Hooks_Clear();                   // (the game adds its hooks again in reloaded())
        GameModule_Unload(&mod);         // the new code is already loaded: swap
        mod = fresh;
        if (playing && mod.api->reloaded) mod.api->reloaded(state, &host);
        Log_Info("Game reloaded%s", playing ? " while playing" : "");
    }
    snprintf(status, sizeof status, "Loaded: %s", mod.name);
}

// Background tasks (tasks.h) stop between steps while the library is swapped; if one is mid-step the swap waits for the next look
static void load_module(void) {
    bool held = mod_loaded;
    if (held && !Tasks_Pause(0)) return;
    load_module_now();
    if (held) Tasks_Resume();
}

static void start_build(void) {
    if (!ed.has_project || builtin()) return;
    Toolchains_UseInstalled();                        // tools downloaded since the editor started
    if (Build_Start(setting("game_build", DEFAULT_BUILD), ed.project.root))
        snprintf(status, sizeof status, "Building...");
}

// ---------- Public ----------

void Play_ApplyGameTypes(World *world) {
    if (mod_loaded) Game_ApplyTypes(mod.api, world);
    else if (world) World_UpdateTypes(world);
}

void Play_ProjectOpened(void) {
    Play_ProjectClosed();
    source_sig = source_signature();
    load_module();
}

void Play_ProjectClosed(void) {
    session_end(true);
    if (in_window) window_end();
    NativeScripts_Stop();
    Hooks_Clear();
    if (mod_loaded) GameModule_Unload(&mod);
    mod_loaded = false;
    start_after_build = false;
    snprintf(status, sizeof status, "No game library loaded");
}

void Play_Shutdown(void) {
    Play_ProjectClosed();
    Build_Stop();
}

bool Play_IsPlaying(void) { return playing; }
World *Play_EditedWorld(void) { return playing && scene_before ? scene_before : ed.world; }
bool Play_IsPaused(void) { return playing && paused; }
ScriptVM *Play_Scripts(void) { return playing ? host.scripts : NULL; }

// A paused game lets go of the mouse; resuming locks it again if the game had
void Play_TogglePause(void) {
    if (!playing) return;
    paused = !paused;
    step_once = false;
    if (paused) { cursor_was_locked = IsCursorHidden(); EnableCursor(); }
    else if (cursor_was_locked) DisableCursor();
    if (!paused) GraphEdit_ClearBreak();
    Log_Info(paused ? "Paused" : "Resumed");
}

void Play_Step(void) {
    if (!playing) return;
    if (!paused) Play_TogglePause();
    else step_once = true;
}
bool Play_EditedDirty(void) { return playing && scene_before ? dirty_before : ed.dirty; }

void Play_Toggle(void) {
    if (playing) { session_end(true); return; }
    if (in_window) { window_end(); return; }
    NativeScripts_Frame(ed.project.root, false);              // (a project that was opened just now)
    if (NativeScripts_State() != NATIVE_NONE) { window_start(); return; }
    if (!mod_loaded && builtin()) {
        load_module();                                    // logs why it cannot
        if (!mod_loaded) return;
    } else if (!mod_loaded) {
        Log_Info("The game is not built yet: building it, then Play starts");
        start_after_build = true;
        start_build();
        return;
    }
    session_start();
}

void Play_Frame(float dt, int view_w, int view_h) {
    if (!ed.has_project) return;
    NativeScripts_Frame(ed.project.root, auto_rebuild);
    window_frame();
    if (export_after_scripts && NativeScripts_State() != NATIVE_BUILDING) {
        export_after_scripts = false;
        if (NativeScripts_State() == NATIVE_READY) Editor_Export();
        else Log_Error("Export: the scripts did not build (see the log above); nothing was exported");
    }

    // Builds
    Build_Poll();
    BuildState result;
    if (Build_TakeFinished(&result)) {
        if (result == BUILD_OK) {
            if (!mod_loaded || GetFileModTime(module_path()) != mod_time) load_module();
            else snprintf(status, sizeof status, "Loaded: %s (up to date)", mod.name);
            if (start_after_build && mod_loaded && !playing) session_start();
            if (in_window == WINDOW_PROGRAM) window_run();
        } else {
            if (in_window == WINDOW_PROGRAM) window_end();
            snprintf(status, sizeof status, "Build failed (see log)");
        }
        start_after_build = false;
        if (export_after_build) {                  // Export asked for the game program first
            export_after_build = false;
            export_built = true;                   // (never builds twice in a row)
            if (result == BUILD_OK) Editor_Export();
            else Log_Error("Export: the game did not build (see the log above); nothing was exported");
            export_built = false;
        }
    }

    // Watch the code and the library
    if (GetTime() >= next_scan && Build_Poll() != BUILD_RUNNING) {
        next_scan = GetTime() + 0.75;
        long sig = source_signature();
        if (sig != source_sig) {
            source_sig = sig;
            if (auto_rebuild) start_build();
        } else if (FileExists(module_path())) {
            long t = GetFileModTime(module_path());       // built outside the editor
            if (t != mod_time) {
                if (t == seen_time) load_module();        // unchanged since the last look: finished writing
                seen_time = t;
            }
        }
    }

    // The game
    if (playing && (!paused || step_once)) {
        if (step_once) dt = 1.0f / 60.0f;
        step_once = false;
        host.width = view_w;
        host.height = view_h;
        Rectangle view;                                   // the UI measures the mouse from the view's corner
        if (Viewport_ScreenRect(&view)) Gui_SetViewArea(view);
        GraphEdit_SyncBreakpoints(host.scripts);          // visual scripts' breakpoints
        ScriptIde_DebugSync(host.scripts);                // written scripts' breakpoints
        GameRuntime_PreUpdate(&host, dt);                 // scripts (and their hot reload)
        mod.api->update(state, &host, dt * GameSpeed_FrameScale());   // the game's time: slowed, sped up or paused (strategy.h)
        GameRuntime_PostUpdate(&host, dt);                // physics
        if (GraphEdit_PollBreak(host.scripts) && !paused) Play_TogglePause();   // a breakpoint ran
        if (ScriptIde_DebugPoll(host.scripts) && !paused) Play_TogglePause();   // a written script reached a breakpoint
        if (quit_asked) session_end(true);
        else ed.world = host.world;                       // in case the game swapped its world
    }
}

void Play_Draw(int view_w, int view_h) {
    if (!playing) return;
    host.width = view_w;
    host.height = view_h;
    mod.api->draw(state, &host);
    if (ColliderView_ShownInPlay() || NavEdit_ShownInPlay()) {      // View > Show colliders / navigation while playing
        Camera3D cam;
        if (ed.world && Scene_MainCamera(ed.world, &cam) && cam.projection == CAMERA_PERSPECTIVE) {
            Matrix view = Render_View(), lens = Render_Projection();
            RenderState before = Render_GetState(), over = before;
            over.depth_test = false;                          // seen through what is in front
            Render_SetState(over);
            Render_SetView(MatrixLookAt(cam.position, cam.target, cam.up));
            Render_SetProjection(MatrixPerspective(cam.fovy * DEG2RAD, (double)view_w / (double)(view_h > 0 ? view_h : 1), 0.1, 6000.0));
            if (ColliderView_ShownInPlay()) ColliderView_Draw();
            if (NavEdit_ShownInPlay()) NavEdit_Draw();
            Render_SetState(before);
            Render_SetView(view);
            Render_SetProjection(lens);
        }
    }
    GameRuntime_DrawUI(&host);                            // the game's UI over its frame (gui.h)
}

const char *Play_Status(void) { return status; }
int *Play_Players(void) { return &players; }
bool *Play_AutoRebuild(void) { return &auto_rebuild; }
bool Play_Building(void) { return Build_Poll() == BUILD_RUNNING || NativeScripts_State() == NATIVE_BUILDING; }
void Play_Build(void) {
    if (NativeScripts_State() != NATIVE_NONE) NativeScripts_Build(ed.project.root, true);
    start_build();
}

// What builds the game program: project.json's game_program_build, else cmake --build <its build folder>
// --target <its name>. False if the project names no program.
static bool program_command(char *cmd, size_t size) {
    const char *custom = setting("game_program_build", "");
    const char *rel = setting("game_program", "");
    if (custom[0]) { snprintf(cmd, size, "%s", custom); return true; }
    const char *slash = strchr(rel, '/');                              // build/game/name: the first folder is the build folder
    if (!slash) return false;
    char dir[256], target[256];
    snprintf(dir, sizeof dir, "%.*s", (int)(slash - rel), rel);
    snprintf(target, sizeof target, "%s", GetFileNameWithoutExt(rel));
    bool configured = FileExists(Project_Path(&ed.project, TextFormat("%s/CMakeCache.txt", dir)));
    snprintf(cmd, size, "%s" "cmake --build %s --target %s",
             configured ? "" : TextFormat("cmake -S . -B %s -DCMAKE_BUILD_TYPE=Release && ", dir), dir, target);
    return true;
}

// Export needs the game program (not only the module Play loads), and the library with the compiled
// scripts: what is missing or changed is built, and Export goes on when that ends. false: nothing to wait for.
bool Play_BuildProgramForExport(void) {
    if (!ed.has_project) return false;
    NativeScripts_Frame(ed.project.root, false);
    if (NativeScripts_State() != NATIVE_NONE) {
        bool started = NativeScripts_Build(ed.project.root, false);
        if (NativeScripts_State() != NATIVE_READY) { export_after_scripts = started; return true; }
    }
    if (builtin() || export_built || Build_Poll() == BUILD_RUNNING) return false;
    const char *prog = Export_GameProgram(&ed.project);
    if (prog[0] && FileExists(prog) && !DirectoryExists(prog)) return false;
    char cmd[1024];
    if (!program_command(cmd, sizeof cmd)) return false;
    Log_Info("Export: the game program is not built yet; building it first (%s)", cmd);
    Toolchains_UseInstalled();
    if (!Build_Start(cmd, ed.project.root)) return false;
    snprintf(status, sizeof status, "Building the game program for Export...");
    export_after_build = true;
    return true;
}
const char *Play_Setting(int which) {
    return which == 0 ? setting("game_module", DEFAULT_MODULE) : which == 1 ? setting("game_build", DEFAULT_BUILD) : setting("game_source", DEFAULT_SOURCE);
}
