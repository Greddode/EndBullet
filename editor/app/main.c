// EndBullet Editor: opens a game project, edits its terrain, saves it.
//
//   ebeditor                 start screen (recent projects, open, new)
//   ebeditor <folder>        open that project straight away
//   --play                   start Play mode once the project is open
//   --select <name>          select and frame the top-level entity with that name once open (for screenshots)
//   --screenshot <file.png>  save a picture of the window after a moment, then quit
//   --screenshot-at <frames> how long that moment is (default 90 frames)
//   --version                print the version and quit
//   --crash-test             crash on purpose, to see the crash report (for testing)
//   --upgrade <folder>       back up and upgrade that project's older files (migrate.h), then
//                            quit without opening a window (exit code 1 if any failed)
//   --export <folder>        export that project into <folder>/export, then quit without
//                            opening a window (exit code 1 if it failed)
#include <sys/stat.h>
#ifndef S_ISDIR
#define S_ISDIR(m) (((m) & 0170000) == 0040000)
#endif
#include "app/editor.h"
#include "engine/gui.h"
#include "engine/crash.h"
#include "engine/version.h"
#include "app/prefs.h"
#include "app/external_editor.h"
#include "engine/character.h"
#include "engine/physics.h"
#include "engine/migrate.h"
#include "engine/shadows.h"
#include "engine/particles.h"
#include <raymath.h>
#include "app/project_template.h"
#include "ui/nk_shell.h"
#include "ui/nk_panels.h"
#include "assets/thumbs.h"
#include "script/script_docs.h"
#include "engine/app.h"
#include "engine/config.h"
#include "engine/log.h"
#include "app/log_store.h"
#include "engine/savefile.h"
#include "engine/export.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

Editor ed;

#define MAX_RECENT 8

static const char *start_folder;          // from the command line
static const char *new_template;          // --new <template>: make the project there from a template, then open it
static const char *shot_file;             // --screenshot
static int         shot_frame = 90;       // --screenshot-at
static bool        crash_test;            // --crash-test
static bool        play_on_open;          // --play
static const char *select_name;           // --select (a name, or a path "UI/Help")
static const char *workspace_name;        // --workspace 3d | ui | script
static Config settings;
static char   settings_path[PROJECT_PATH_MAX + 16];

// ---------- Settings (recent projects, panel layout) ----------

static void config_dir(char *dir, size_t size) {
    const char *base = getenv("XDG_CONFIG_HOME");
#ifdef _WIN32
    if (!base) base = getenv("APPDATA");
    snprintf(dir, size, "%s/EndBulletEditor", base ? base : ".");
#else
    if (base && base[0]) snprintf(dir, size, "%s/endbullet", base);
    else snprintf(dir, size, "%s/.config/endbullet", getenv("HOME") ? getenv("HOME") : ".");
#endif
}

static void settings_locate(void) {
    char dir[PROJECT_PATH_MAX];
    config_dir(dir, sizeof dir);
    SaveFile_MakeFolder(dir);
    snprintf(settings_path, sizeof settings_path, "%s/editor.cfg", dir);
    EditorActions_Init(dir);
}

static void recent_add(const char *folder) {
    if (strlen(folder) >= CONFIG_VALUE_MAX) return;      // a config value can't hold it; a cut path would be wrong
    char list[MAX_RECENT][CONFIG_VALUE_MAX];
    int n = 0;
    memcpy(list[n++], folder, strlen(folder) + 1);
    char key[16];
    for (int i = 0; i < MAX_RECENT && n < MAX_RECENT; i++) {
        snprintf(key, sizeof key, "recent%d", i);
        const char *v = Config_Get(&settings, key, "");
        if (v[0] && strcmp(v, folder) != 0) snprintf(list[n++], CONFIG_VALUE_MAX, "%s", v);
    }
    for (int i = 0; i < MAX_RECENT; i++) {
        snprintf(key, sizeof key, "recent%d", i);
        Config_Set(&settings, key, i < n ? list[i] : "");
    }
    Config_Save(&settings, settings_path, "EndBullet Editor settings");
}

// Forgets recent projects whose folder is gone (deleted or moved), and saves the shorter list.
void Editor_PruneRecent(void) {
    char list[MAX_RECENT][CONFIG_VALUE_MAX];
    int n = 0, total = 0;
    char key[16];
    for (int i = 0; i < MAX_RECENT; i++) {
        snprintf(key, sizeof key, "recent%d", i);
        const char *v = Config_Get(&settings, key, "");
        if (!v[0]) continue;
        total++;
        struct stat st;
        if (stat(v, &st) == 0 && S_ISDIR(st.st_mode)) snprintf(list[n++], CONFIG_VALUE_MAX, "%s", v);
    }
    if (n == total) return;
    for (int i = 0; i < MAX_RECENT; i++) {
        snprintf(key, sizeof key, "recent%d", i);
        Config_Set(&settings, key, i < n ? list[i] : "");
    }
    Config_Save(&settings, settings_path, "EndBullet Editor settings");
}

void Editor_SaveSettings(void) {
    Prefs_Write(Prefs(), &settings);
    Config_Save(&settings, settings_path, "EndBullet Editor settings");
}

// ---------- Project ----------

static void update_title(void) {
    static char last[256];
    char title[256];
    if (ed.has_project) snprintf(title, sizeof title, "%s%s - %s", ed.project.name, Editor_Unsaved() ? " *" : "", EDITOR_TITLE);
    else snprintf(title, sizeof title, "%s", EDITOR_TITLE);
    if (strcmp(title, last) != 0) { SetWindowTitle(title); snprintf(last, sizeof last, "%s", title); }
}

void Editor_ReplaceTerrain(Terrain *t) {
    TerrainTool_ResetStroke();
    History_Clear();
    Terrain_Free(ed.terrain);
    ed.terrain = t;
    if (t) Viewport_FocusOn(Terrain_Center(t));
}

// Where the terrain comes from. Projects made before terrain was a component name one in
// project.json (main_terrain): that one is always loaded ("legacy"). Otherwise the scene's
// Terrain entity names it, and the editor follows that entity: deleting it puts the
// terrain aside (undo brings it back), pointing it at another file loads that file.
static bool    legacy_terrain;
static char    terrain_rel[PROJECT_PATH_MAX];    // the file ed.terrain belongs to
static Terrain *parked;                          // the last terrain whose entity went away
static char    parked_rel[PROJECT_PATH_MAX];

static void drop_parked(void) { Terrain_Free(parked); parked = NULL; parked_rel[0] = '\0'; }

static bool save_terrain(Terrain *t, const char *rel) {
    char dir[PROJECT_PATH_MAX * 2];
    snprintf(dir, sizeof dir, "%s", GetDirectoryPath(Project_Path(&ed.project, rel)));
    SaveFile_MakeFolder(dir);
    return Terrain_Save(t, Project_Path(&ed.project, rel));
}

void Editor_SyncTerrain(void) {
    // While playing, ed.world is the game's: a level it loads with its own ground is the game's business (it has
    // its own copy), not a reason to put the edited terrain aside, clear the undo history or save it
    if (legacy_terrain || !ed.world || !ed.has_project || Editor_TextEditing() || Play_IsPlaying()) return;
    char want[PROJECT_PATH_MAX];
    snprintf(want, sizeof want, "%s", Scene_TerrainPath(ed.world, NULL));
    if (strcmp(want, terrain_rel) == 0) return;
    if (ed.terrain) {                                    // put the current one aside
        TerrainTool_ResetStroke();
        drop_parked();
        parked = ed.terrain;
        snprintf(parked_rel, sizeof parked_rel, "%s", terrain_rel);
        ed.terrain = NULL;
    }
    snprintf(terrain_rel, sizeof terrain_rel, "%s", want);
    if (!want[0]) return;
    if (parked && strcmp(parked_rel, want) == 0) {       // its entity came back
        ed.terrain = parked;
        parked = NULL;
        parked_rel[0] = '\0';
        return;
    }
    if (parked && ed.dirty) save_terrain(parked, parked_rel);   // keep its edits
    const char *path = Project_Path(&ed.project, want);
    Terrain *t = FileExists(path) ? Terrain_Load(path) : NULL;
    if (t) Log_Info("Loaded terrain %s (%d cells)", want, Terrain_Cells(t));
    else {
        if (FileExists(path)) Log_Error("Could not read the terrain %s: started a flat one in its place", want);
        else Log_Info("New terrain %s: flat, 512 x 512 m (saved with the project)", want);
        t = Terrain_Create(512, 1.0f);
        Editor_MarkDirty();
    }
    History_Clear();                                     // its undo steps were for another terrain
    ed.terrain = t;
}

void Editor_TerrainMoved(const char *from, const char *to) {
    char moved[PROJECT_PATH_MAX * 2];
    if (AssetDeps_MovedPath(terrain_rel, from, to, moved, sizeof moved) && strlen(moved) < sizeof terrain_rel) strcpy(terrain_rel, moved);
    if (AssetDeps_MovedPath(parked_rel, from, to, moved, sizeof moved) && strlen(moved) < sizeof parked_rel) strcpy(parked_rel, moved);
}

const char *Editor_TerrainRel(void) {
    if (!ed.terrain) return "";
    return legacy_terrain ? ed.project.main_terrain : terrain_rel;
}

void Editor_MarkDirty(void) {
    ed.dirty = true;
    ed.revision++;
}

static bool load_project_terrain(void) {
    Terrain *t = NULL;
    drop_parked();
    terrain_rel[0] = '\0';
    legacy_terrain = ed.project.main_terrain[0] != '\0';
    if (!legacy_terrain) { Editor_ReplaceTerrain(NULL); return true; }   // the scene's Terrain entity
    if (ed.project.main_terrain[0]) {
        const char *path = Project_Path(&ed.project, ed.project.main_terrain);
        if (FileExists(path)) {
            t = Terrain_Load(path);
            if (!t) { Log_Error("Could not read the terrain %s; nothing was changed", path); return false; }
            Log_Info("Loaded terrain %s (%d cells)", ed.project.main_terrain, Terrain_Cells(t));
        }
    }
    if (!t) {
        t = Terrain_Create(512, 1.0f);
        Log_Info("No terrain yet: started a flat 512 x 512 m one (saved with the project)");
        Editor_MarkDirty();
    }
    Editor_ReplaceTerrain(t);
    return true;
}

// A model reimported because a file it reads changed or appeared (its texture, say):
// draw it again with the new file. It is cached under its GUID reference or its path.
static void on_asset_change(AssetEvent ev, const AssetInfo *a, void *user) {
    (void)user;
    if (a->type != ASSET_MODEL || !ed.models) return;
    if (ev == ASSET_ADDED) { ModelCache_Get(ed.models, a->path); return; }   // cooks it now (model_cook.h)
    if (ev != ASSET_CHANGED) return;
    char ref[64];
    snprintf(ref, sizeof ref, ASSET_REF_PREFIX "%s", a->guid);
    ModelCache_Reload(ed.models, ref);
    ModelCache_Reload(ed.models, a->path);
}

static void open_scene(void) {
    ed.assets = AssetDB_Open(ed.project.root);
    Assets_SetCurrent(ed.assets);         // scenes name models by "guid:..."
    AssetDB_SetCallback(ed.assets, on_asset_change, NULL);
    ed.models = ModelCache_Create(ed.project.root, true);
    SceneEdit_Open();
    ed.tool = TOOL_SELECT;
    Editor_SyncTerrain();
    if (ed.terrain && !legacy_terrain) Viewport_FocusOn(Terrain_Center(ed.terrain));
}

bool Editor_OpenProject(const char *folder) {
    Editor_CloseProject();
    if (!Project_Open(&ed.project, folder)) {
        Log_Error("No project at %s (it needs a project.json)", folder);
        return false;
    }
    ed.has_project = true;
    ed.dirty = false;
    MigrateEdit_ProjectOpened();          // older or newer file formats: a warning in the log
    if (!load_project_terrain()) { Editor_CloseProject(); return false; }
    Play_ProjectOpened();                 // the game library first: its types are in the scene
    open_scene();
    recent_add(ed.project.root);
    AutosaveEdit_ProjectOpened();         // unsaved work from a run that did not close properly
    return true;
}

bool Editor_CreateProject(const char *folder, const char *name, const char *template_id, bool c_code) {
    Editor_CloseProject();
    if (!Project_Create(&ed.project, folder, name)) return false;
    ed.has_project = true;
    ed.dirty = false;
    ProjectTemplate_Write(&ed.project, template_id, c_code);   // the template's files; a failure is logged, the project still opens
    load_project_terrain();
    Play_ProjectOpened();
    open_scene();                                // its scene; a Terrain entity gets a flat terrain, saved below
    Scene_UpdateTransforms(ed.world);
    History_Clear();
    Selection_Clear();
    Camera3D cam;
    if (!ed.terrain && Scene_MainCamera(ed.world, &cam)) Viewport_FocusOn(cam.target);
    Editor_Save();
    recent_add(ed.project.root);
    AutosaveEdit_ProjectOpened();
    return true;
}

void Editor_CloseProject(void) {
    Editor_PruneRecent();                               // the start page shows the list next
    Thumbs_Clear();
    NkScript_CloseAll();
    NkShell_SetWorkspace(NK_WORKSPACE_3D);    // a project opens on its 3D view
    AutosaveEdit_ProjectClosed();
    Play_ProjectClosed();
    Editor_ReplaceTerrain(NULL);
    drop_parked();
    terrain_rel[0] = '\0';
    legacy_terrain = false;
    SceneEdit_Close();
    if (ed.models) ModelCache_Destroy(ed.models);
    ed.models = NULL;
    AssetDB_Close(ed.assets);
    ed.assets = NULL;
    if (ed.has_project) Project_Close(&ed.project);
    ed.has_project = false;
    ed.dirty = false;
}

bool Editor_Save(void) {
    if (!ed.has_project) return false;
    if (Play_IsPlaying()) Play_Toggle();          // stopping puts the scene back as it was: save that
    TerrainTool_ResetStroke();
    if (ed.terrain) {
        const char *rel = legacy_terrain ? ed.project.main_terrain : terrain_rel;
        if (rel[0] && !save_terrain(ed.terrain, rel)) return false;
    }
    if (!SceneEdit_Save()) return false;
    if (!Project_Save(&ed.project)) return false;
    if (!ScriptDocs_SaveAll()) return false;      // the scripts open in the script editor too
    ed.dirty = false;
    AutosaveEdit_Discard();                       // the project's own files have it all now
    Log_Info("Saved %s", ed.project.name);
    return true;
}

// ---------- Dialogs ----------

typedef enum { PENDING_NONE, PENDING_QUIT, PENDING_CLOSE } Pending;
static Pending pending;            // what waits on the "unsaved changes" question

static void run_pending(void) {
    if (pending == PENDING_QUIT) App_RequestQuit();
    else if (pending == PENDING_CLOSE) Editor_CloseProject();
    pending = PENDING_NONE;
}

bool Editor_Unsaved(void) { return ed.dirty || ScriptDocs_AnyModified(); }

static void ask_or_run(Pending what) {
    pending = what;
    if (!Editor_Unsaved()) run_pending();
}

static bool modal_open(void) { return pending != PENDING_NONE || AutosaveEdit_Offered(NULL, 0); }
bool Editor_ModalOpen(void) { return modal_open(); }

void Editor_Quit(void) { ask_or_run(PENDING_QUIT); }
void Editor_Close(void) { ask_or_run(PENDING_CLOSE); }
void Editor_Undo(void) { if (!Play_IsPlaying()) { TerrainTool_ResetStroke(); History_Undo(); } }
void Editor_Redo(void) { if (!Play_IsPlaying()) { TerrainTool_ResetStroke(); History_Redo(); } }
void Editor_FrameTerrain(void) { if (ed.terrain) Viewport_FocusOn(Terrain_Center(ed.terrain)); }

// Writes the game program and its .pak into <project>/export (export.h). A project on the
// built-in game ships the player next to the editor, named after the project.
static bool export_project(const Project *p) {
    char out[PROJECT_PATH_MAX];
    snprintf(out, sizeof out, "%s", Project_Path(p, "export"));
    ExportOptions opt = ExportOptions_Default();
    char player[PROJECT_PATH_MAX];
    const char *program = NULL;
    if (strcmp(Project_GetString(p, "game_program", ""), PROJECT_BUILTIN_GAME) == 0) {
#ifdef _WIN32
        snprintf(player, sizeof player, "%splayer/ebplayer.exe", GetApplicationDirectory());
#else
        snprintf(player, sizeof player, "%splayer/ebplayer", GetApplicationDirectory());
#endif
        program = player;
        size_t k = 0;
        for (const char *s = p->name; *s && k + 1 < sizeof opt.program_name; s++)
            if (!strchr("\\/:*?\"<>|", *s) && (unsigned char)*s >= 32) opt.program_name[k++] = *s;
        while (k && (opt.program_name[k - 1] == ' ' || opt.program_name[k - 1] == '.')) k--;
        opt.program_name[k] = '\0';
        if (!k) snprintf(opt.program_name, sizeof opt.program_name, "game");
    }
    bool ok = Export_Project(p, out, program, &opt);
    if (ok)
        Log_Info("Export: %d files, %llu KB packed, into %s%s", opt.files,
                 (unsigned long long)(opt.bytes_stored / 1024), out, opt.warnings ? " (with warnings, see above)" : "");
    else
        Log_Error("Export failed: %s", opt.error);
    return ok;
}

// Saves, then exports
void Editor_Export(void) {
    if (!ed.has_project || Play_IsPlaying()) return;
    if (ed.dirty && !Editor_Save()) return;
    if (Play_BuildProgramForExport()) return;          // exports itself once the build ends
    export_project(&ed.project);
}

// ---------- Shortcuts ----------

// Bound to actions (editor_actions.c, shortcuts.cfg)
static void shortcuts(void) {
    if (modal_open()) return;
    EditorActions_Frame();                              // (text fields: F keys and Ctrl ones)
}

// ---------- Start screen ----------

const char *Editor_Recent(int i) {
    char key[16];
    snprintf(key, sizeof key, "recent%d", i);
    return i >= 0 && i < MAX_RECENT ? Config_Get(&settings, key, "") : "";
}

void Editor_NewProjectFolder(const char *location, const char *name, char *out, size_t size) {
    out[0] = '\0';
    if (!location[0] || !name[0]) return;
    snprintf(out, size, "%s/%s", location, name);       // the project gets a folder of its own
    size_t at = strlen(location) + 1;
    for (char *f = out + (at < size ? at : size - 1); *f; f++) if (*f == '/' || *f == '\\' || *f == ':') *f = '_';
}

// ---------- App ----------

static void on_init(World *w) {
    (void)w;
    History_Init();
    settings_locate();
    Config_Load(&settings, settings_path);
    Editor_PruneRecent();
    Prefs_Read(Prefs(), &settings);
    Prefs_Write(Prefs(), &settings);                     // every setting shows in the file
    AutosaveEdit_SetInterval(Prefs()->autosave_seconds);   // 0: off
    ExternalEditor_SetCommand(Prefs()->script_editor);     // e.g. code -g {file}:{line}
    Viewport_Init();
    TerrainTool_Init();
    bool opened = start_folder && (new_template ? Editor_CreateProject(start_folder, GetFileName(start_folder), new_template, false)
                                                : Editor_OpenProject(start_folder));
    if (opened && play_on_open) Play_Toggle();
    if (select_name && ed.world && Gui_Find(ed.world, select_name)) Selection_Set(Gui_Find(ed.world, select_name));
    NkShell_Init(&settings);
    if (workspace_name && ed.has_project)
        NkShell_SetWorkspace(strcmp(workspace_name, "ui") == 0 ? NK_WORKSPACE_UI : strcmp(workspace_name, "script") == 0 ? NK_WORKSPACE_SCRIPT : NK_WORKSPACE_3D);
    Log_Info("%s ready", EDITOR_TITLE);
}

// The project's work each frame: camera and picking, edits, play
static void project_frame(float dt) {
    static int frames;
    if (select_name && ++frames == 5) Viewport_FrameSelection();     // once the view has a size
    Viewport_Frame(ed.terrain);
    SceneEdit_Frame();
    Editor_SyncTerrain();                                // the Terrain entity may have changed
    if (ed.tool == TOOL_TERRAIN) TerrainTool_Frame(ed.terrain, dt);
    if (ed.tool == TOOL_TILES) TileTool_Frame(dt);
    static float reload_timer;
    if ((reload_timer += dt) > 1.0f && ed.models) {     // files changed outside: reimport, reload
        reload_timer = 0;
        if (AssetDB_Poll(ed.assets) > 0) Files_Refresh();
        ModelCache_ReloadChanged(ed.models);
    }
    int vw, vh;
    Viewport_Size(&vw, &vh);
    Play_Frame(dt, vw, vh);
    AutosaveEdit_Frame();
    ScriptEdit_Frame();
    ScriptDocs_Poll();                                   // open scripts changed outside
}

static void on_update(World *w, float dt) {
    (void)w;
    if (crash_test) *(volatile int *)0 = 1;       // --crash-test
    History_Frame();
    shortcuts();
    if (ed.has_project) project_frame(dt);
    update_title();
    static int frames;
    if (shot_file && ++frames == shot_frame) { TakeScreenshot(shot_file); App_RequestQuit(); }
}

static void on_draw(World *w) {
    (void)w;
    if (ed.has_project) { Viewport_Render(ed.terrain); NkViewport_Render(); Thumbs_Render(); }
    unsigned char back[3];
    NkTheme_Backdrop(Prefs()->theme, back);
    ClearBackground((Color){ back[0], back[1], back[2], 255 });
    switch (NkShell_Frame(pending != PENDING_NONE)) {
    case NK_SAVE_YES:  if (Editor_Save()) run_pending(); else pending = PENDING_NONE; break;
    case NK_SAVE_NO:   ed.dirty = false; AutosaveEdit_Discard(); NkScript_CloseAll(); run_pending(); break;
    case NK_SAVE_CANCEL: pending = PENDING_NONE; break;
    default: break;
    }
}

static bool on_close_requested(World *w) {
    (void)w;
    if (!Editor_Unsaved()) return true;
    pending = PENDING_QUIT;           // ask first; the dialog quits if they agree
    return false;
}

static void on_shutdown(World *w) {
    (void)w;
    NkShell_Shutdown(&settings);
    Prefs_Write(Prefs(), &settings);
    Config_Save(&settings, settings_path, "EndBullet Editor settings");
    Play_Shutdown();
    Editor_CloseProject();
    Viewport_Shutdown();
    Terrain_UnloadShared();
    Shadows_Unload();
    Particles_Unload();
}

// --export: no window, just the export
static int export_only(const char *folder) {
    Project p;
    if (!Project_Open(&p, folder)) { Log_Error("No project at %s (it needs a project.json)", folder); return 1; }
    bool ok = export_project(&p);
    Project_Close(&p);
    return ok ? 0 : 1;
}

// --upgrade: no window, just the files
static int upgrade_only(const char *folder) {
    Project p;
    if (!Project_Open(&p, folder)) { Log_Error("No project at %s (it needs a project.json)", folder); return 1; }
    MigrateReport r;
    bool ok = Migrate_Project(&p, &r);
    Project_Close(&p);
    return ok ? 0 : 1;
}

int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--version") == 0) { printf("%s\n", EDITOR_TITLE); return 0; }
        if (strcmp(argv[i], "--crash-test") == 0) { crash_test = true; continue; }
        if (strcmp(argv[i], "--upgrade") == 0 && i + 1 < argc) return upgrade_only(argv[i + 1]);
        if (strcmp(argv[i], "--export") == 0 && i + 1 < argc) return export_only(argv[i + 1]);
        if (strcmp(argv[i], "--screenshot") == 0 && i + 1 < argc) shot_file = argv[++i];
        else if (strcmp(argv[i], "--screenshot-at") == 0 && i + 1 < argc) shot_frame = atoi(argv[++i]);
        else if (strcmp(argv[i], "--new") == 0 && i + 1 < argc) new_template = argv[++i];
        else if (strcmp(argv[i], "--new-page") == 0) NkStart_ShowNew();
        else if (strcmp(argv[i], "--play") == 0) play_on_open = true;
        else if (strcmp(argv[i], "--select") == 0 && i + 1 < argc) select_name = argv[++i];
        else if (strcmp(argv[i], "--workspace") == 0 && i + 1 < argc) workspace_name = argv[++i];
        else start_folder = argv[i];
    }
    char dir[PROJECT_PATH_MAX];
    config_dir(dir, sizeof dir);
    Crash_Install(EDITOR_NAME, dir);   // crash reports and log.txt go next to editor.cfg
    LogStore_Init();            // the Log panel hears everything from here on
    Log_TakeTraceLog();         // the raylib API's and sokol's messages too
    SetConfigFlags(FLAG_MSAA_4X_HINT);
    AppConfig cfg = {
        .title = EDITOR_NAME,
        .width = 1600, .height = 900, .target_fps = 120,
        .resizable = true, .min_width = 1024, .min_height = 640,
        .on_init = on_init, .on_update = on_update, .on_draw = on_draw,
        .on_shutdown = on_shutdown, .on_close_requested = on_close_requested,
        .on_event = NkShell_Event,
    };
    int result = App_Run(&cfg);
    LogStore_Shutdown();
    return result;
}
