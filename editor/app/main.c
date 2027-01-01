// EndBullet Editor: opens a game project, edits its terrain, saves it.
//
//   ebeditor                 start screen (recent projects, open, new)
//   ebeditor <folder>        open that project straight away
//   --play                   start Play mode once the project is open
//   --players <n>            Play with n players: the others get windows of their own
//   --select <name>          select and frame the top-level entity with that name once open (for screenshots)
//   --graph <file>           open that .vcode, .animgraph or .shadergraph in the Graph panel (for screenshots)
//   --screenshot <file.png>  save a picture of the window after a moment, then quit
//   --screenshot-at <frames> how long that moment is (default 90 frames)
//   --version                print the version and quit
//   --crash-test             crash on purpose, to see the crash report (for testing)
//   --pack-addon <folder> [file]   pack an add-on folder (addon.json) into a .ebaddon file, no window
//   --upgrade <folder>       back up and upgrade that project's older files (migrate.h), then
//                            quit without opening a window (exit code 1 if any failed)
//   --export <folder>        export that project into <folder>/export, then quit without
//                            opening a window (exit code 1 if it failed)
#include <sys/stat.h>
#ifndef S_ISDIR
#define S_ISDIR(m) (((m) & 0170000) == 0040000)
#endif
#include "app/editor.h"
#include "script/graph_edit.h"
#include "script/timeline_edit.h"
#include "viewport/tile_paint.h"
#include "engine/material.h"
#include "engine/sprite2d.h"
#include "engine/gui.h"
#include "engine/crash.h"
#include "engine/profiler.h"
#include "engine/version.h"
#include "app/store_window.h"
#include "engine/pluginstore.h"
#include "app/prefs.h"
#include "app/play_windows.h"
#include "script/native_scripts.h"
#include "app/external_editor.h"
#include "app/toolchains.h"
#include "engine/character.h"
#include "engine/physics.h"
#include "engine/migrate.h"
#include "engine/shadows.h"
#include "engine/postfx.h"
#include "engine/particles.h"
#include <raymath.h>
#include "app/project_template.h"
#include "addons/addons.h"
#include "addons/addon_loader.h"
#include "addons/addon_pack.h"
#include "addons/addon_trust.h"
#include "ui/nk_shell.h"
#include "ui/nk_panels.h"
#include "assets/thumbs.h"
#include "assets/material_preview.h"
#include "script/script_docs.h"
#include "engine/app.h"
#include "engine/config.h"
#include "engine/log.h"
#include "engine/loading.h"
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
static bool store_mode;                    // --store: this program is the Plugin Store window
static const char *shot_file;             // --screenshot
static int         shot_frame = 90;       // --screenshot-at
static bool        crash_test;            // --crash-test
static bool        play_on_open;          // --play
static const char *select_name;           // --select (a name, or a path "UI/Help")
static const char *workspace_name;        // --workspace 3d | 2d | ui | script
static const char *graph_name;            // --graph <file>: open that visual script or animation graph (for screenshots)
static const char *timeline_name;         // --timeline <file>: open that timeline in the Timeline panel (for screenshots)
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

static char trust_path[PROJECT_PATH_MAX + 32];

static void settings_locate(void) {
    char dir[PROJECT_PATH_MAX];
    config_dir(dir, sizeof dir);
    SaveFile_MakeFolder(dir);
    snprintf(settings_path, sizeof settings_path, "%s/editor.cfg", dir);
    snprintf(trust_path, sizeof trust_path, "%s/addon_trust.cfg", dir);
    AddonTrust_SetFile(trust_path);              // the add-ons this user allowed (addons/addon_trust.h)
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

void Editor_ReplaceTerrain(Terrain *terrain) {
    TerrainTool_ResetStroke();
    History_Clear();
    Terrain_Free(ed.terrain);
    ed.terrain = terrain;
    if (terrain) Viewport_FocusOn(Terrain_Center(terrain));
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

static bool save_terrain(Terrain *terrain, const char *rel) {
    char dir[PROJECT_PATH_MAX * 2];
    snprintf(dir, sizeof dir, "%s", GetDirectoryPath(Project_Path(&ed.project, rel)));
    SaveFile_MakeFolder(dir);
    return Terrain_Save(terrain, Project_Path(&ed.project, rel));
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
    Terrain *terrain = FileExists(path) ? Terrain_Load(path) : NULL;
    if (terrain) Log_Info("Loaded terrain %s (%d cells)", want, Terrain_Cells(terrain));
    else {
        if (FileExists(path)) Log_Error("Could not read the terrain %s: started a flat one in its place", want);
        else Log_Info("New terrain %s: flat, 512 x 512 m (saved with the project)", want);
        terrain = Terrain_Create(512, 1.0f);
        if (terrain) Terrain_SetGround(terrain, TERRAIN_GROUND_NEW);
        Editor_MarkDirty();
    }
    History_Clear();                                     // its undo steps were for another terrain
    ed.terrain = terrain;
}

void Editor_TerrainMoved(const char *from, const char *to) {
    char moved[PROJECT_PATH_MAX * 2];
    if (AssetDependencies_MovedPath(terrain_rel, from, to, moved, sizeof moved) && strlen(moved) < sizeof terrain_rel) strcpy(terrain_rel, moved);
    if (AssetDependencies_MovedPath(parked_rel, from, to, moved, sizeof moved) && strlen(moved) < sizeof parked_rel) strcpy(parked_rel, moved);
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
    Terrain *terrain = NULL;
    drop_parked();
    terrain_rel[0] = '\0';
    legacy_terrain = ed.project.main_terrain[0] != '\0';
    if (!legacy_terrain) { Editor_ReplaceTerrain(NULL); return true; }   // the scene's Terrain entity
    if (ed.project.main_terrain[0]) {
        const char *path = Project_Path(&ed.project, ed.project.main_terrain);
        if (FileExists(path)) {
            terrain = Terrain_Load(path);
            if (!terrain) { Log_Error("Could not read the terrain %s; nothing was changed", path); return false; }
            Log_Info("Loaded terrain %s (%d cells)", ed.project.main_terrain, Terrain_Cells(terrain));
        }
    }
    if (!terrain) {
        terrain = Terrain_Create(512, 1.0f);
        if (terrain) Terrain_SetGround(terrain, TERRAIN_GROUND_NEW);
        Log_Info("No terrain yet: started a flat 512 x 512 m one (saved with the project)");
        Editor_MarkDirty();
    }
    Editor_ReplaceTerrain(terrain);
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

static void open_scene_assets_from(AssetDatabase *database) {
    ed.assets = database;
    Assets_SetCurrent(ed.assets);         // scenes name models by "guid:..."
    AssetDatabase_SetCallback(ed.assets, on_asset_change, NULL);
    ed.models = ModelCache_Create(ed.project.root, true);
}

static void open_scene_finish(void) {
    // a 2D scene (its main camera is a Camera2D) opens in the 2D view, framed as the game shows it
    Scene_UpdateTransforms(ed.world);
    const CCamera2D *flat = NULL;
    Entity two = Camera2D_Find(ed.world, &flat);
    Viewport_Set2D(two && flat->main);
    if (two && flat->main) {
        Camera3D view;
        Scene_MainCamera(ed.world, &view);
        Viewport_Show2D((Vector2){ view.target.x, view.target.y }, view.fovy * 1.3f);
    }
    Addons_ProjectOpened();               // which add-ons this project turns on; native ones load (addons.h)
    ed.tool = TOOL_SELECT;
    Editor_SyncTerrain();
    if (ed.terrain && !legacy_terrain) Viewport_FocusOn(Terrain_Center(ed.terrain));
}

static void open_scene_assets(void) { open_scene_assets_from(AssetDatabase_Open(ed.project.root)); }

static void open_scene(void) {
    open_scene_assets();
    SceneEdit_Open();
    open_scene_finish();
}

// Opening a project over several frames (Editor_OpenProjectSliced): 1 the asset database (on its own thread), 2 the
// scene, 3 the models it uses, 4 the rest
static int open_stage;
static AssetOpen *opening_assets;
static ModelWarm *opening_models;

static bool open_project_head(const char *folder) {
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
    return true;
}

bool Editor_OpenProject(const char *folder) {
    if (!open_project_head(folder)) return false;
    open_scene();
    recent_add(ed.project.root);
    AutosaveEdit_ProjectOpened();         // unsaved work from a run that did not close properly
    return true;
}

bool Editor_OpenProjectSliced(const char *folder) {
    if (!open_project_head(folder)) return false;
    open_stage = 1;
    Loading_ResetStyle();
    Loading_Begin(ed.project.name[0] ? ed.project.name : GetFileName(ed.project.root));
    Loading_Update(0.02f, "Scanning the project's files");
    return true;
}

bool Editor_Opening(void) { return open_stage != 0; }

void Editor_OpeningFrame(void) {
    float fraction;
    const char *detail;
    switch (open_stage) {
    case 1:
        if (!opening_assets) {
            opening_assets = AssetDatabase_OpenAsync(ed.project.root);
            break;
        }
        if (!AssetDatabase_OpenProgress(opening_assets, &fraction)) {         // importing models and textures
            Loading_Update(0.02f + 0.38f * fraction, "Importing models and textures");
            break;
        }
        open_scene_assets_from(AssetDatabase_OpenFinish(opening_assets));
        opening_assets = NULL;
        SceneEdit_OpenBegin();
        Loading_Update(0.4f, "Reading the scene file");
        open_stage = 2;
        break;
    case 2:
        if (SceneEdit_OpenStep(30.0, &fraction, &detail)) open_stage = 3;
        Loading_Update(0.4f + 0.2f * fraction, detail);
        break;
    case 3:
        SceneEdit_OpenEnd();
        opening_models = ModelWarm_Begin(ed.world, ed.models);
        open_stage = 4;
        Loading_Update(0.6f, "Loading models and textures");
        break;
    case 4:
        if (!ModelWarm_Step(opening_models, 30.0)) {
            Loading_Update(0.6f + 0.35f * ModelWarm_Progress(opening_models), "Loading models and textures");
            break;
        }
        ModelWarm_End(opening_models);
        opening_models = NULL;
        Loading_Update(0.95f, "Setting up the editor");
        open_stage = 5;
        break;
    case 5:
        open_scene_finish();
        recent_add(ed.project.root);
        AutosaveEdit_ProjectOpened();
        Loading_End();
        open_stage = 0;
        break;
    default: break;
    }
}

void Editor_OpeningDraw(int width, int height) {
    unsigned char back[3], accent[3], text[3];
    NkTheme_Colors(Prefs()->theme, back, accent, text);
    LoadingStyle *st = Loading_Style();
    st->background = (Color){ back[0], back[1], back[2], 255 };
    st->accent = (Color){ accent[0], accent[1], accent[2], 255 };
    st->text = (Color){ text[0], text[1], text[2], 255 };
    snprintf(st->title, sizeof st->title, "%s", Loading_Name());
    ClearBackground(st->background);
    Loading_Draw(width, height, GetFrameTime());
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
    if (open_stage) {
        open_stage = 0;
        if (opening_assets) { AssetDatabase_Close(AssetDatabase_OpenFinish(opening_assets)); opening_assets = NULL; }
        ModelWarm_End(opening_models);
        opening_models = NULL;
        Loading_End();
    }
    Editor_PruneRecent();                               // the start page shows the list next
    Thumbs_Clear();
    MaterialPreview_Clear();
    NkScript_CloseAll();
    GraphEdit_CloseAll();
    TimelineEdit_CloseAll();
    NkSheet_CloseAll();
    TilePaint_CloseAll();
    NkShell_SetWorkspace(NK_WORKSPACE_3D);    // a project opens on its 3D view
    AutosaveEdit_ProjectClosed();
    Play_ProjectClosed();
    if (ed.has_project) Addons_ProjectClosed();
    Editor_ReplaceTerrain(NULL);
    drop_parked();
    terrain_rel[0] = '\0';
    legacy_terrain = false;
    SceneEdit_Close();
    if (ed.models) ModelCache_Destroy(ed.models);
    ed.models = NULL;
    AssetDatabase_Close(ed.assets);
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
    if (!Addons_Save()) return false;            // their files (the mesh tool's meshes)
    TimelineEdit_ClearPreview();                  // the scene without what a timeline preview did to it
    if (!SceneEdit_Save()) return false;
    if (!Project_Save(&ed.project)) return false;
    if (!ScriptDocs_SaveAll()) return false;      // the scripts open in the script editor too
    if (!GraphEdit_SaveAll()) return false;       // and the graphs open in the Graph panel
    if (!TimelineEdit_Save()) return false;       // and the timeline in the Timeline panel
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

bool Editor_Unsaved(void) { return ed.dirty || ScriptDocs_AnyModified() || GraphEdit_AnyModified() || TimelineEdit_Modified(); }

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
static bool export_project(const Project *project) {
    char out[PROJECT_PATH_MAX];
    snprintf(out, sizeof out, "%s", Project_Path(project, "export"));
    ExportOptions opt = ExportOptions_Default();
    char player[PROJECT_PATH_MAX];
    const char *program = NULL;
    if (strcmp(Project_GetString(project, "game_program", ""), PROJECT_BUILTIN_GAME) == 0) {
#ifdef _WIN32
        snprintf(player, sizeof player, "%splayer/ebplayer.exe", GetApplicationDirectory());
#else
        snprintf(player, sizeof player, "%splayer/ebplayer", GetApplicationDirectory());
#endif
        program = player;
        size_t k = 0;
        for (const char *s = project->name; *s && k + 1 < sizeof opt.program_name; s++)
            if (!strchr("\\/:*?\"<>|", *s) && (unsigned char)*s >= 32) opt.program_name[k++] = *s;
        while (k && (opt.program_name[k - 1] == ' ' || opt.program_name[k - 1] == '.')) k--;
        opt.program_name[k] = '\0';
        if (!k) snprintf(opt.program_name, sizeof opt.program_name, "game");
    }
    bool ok = Export_Project(project, out, program, &opt);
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

static bool loading_shot;                 // --loading-shot: open sliced, and take the picture while the scene is read

static void on_init(World *world) {
    (void)world;
    History_Init();
    Addons_Init();                                       // the built-in add-ons register their actions and panels first
    settings_locate();
    Config_Load(&settings, settings_path);
    Editor_PruneRecent();
    Prefs_Read(Prefs(), &settings);
    Prefs_Write(Prefs(), &settings);                     // every setting shows in the file
    AutosaveEdit_SetInterval(Prefs()->autosave_seconds);   // 0: off
    ExternalEditor_SetCommand(Prefs()->script_editor);     // e.g. code -g {file}:{line}
    Toolchains_UseInstalled();                             // downloaded CMake and compiler, for Play's builds
    Graph_SetTrace(true);                                  // visual scripts count their runs, for the Graph panel in Play
    Viewport_Init();
    TerrainTool_Init();
    bool opened = start_folder && (new_template ? Editor_CreateProject(start_folder, GetFileName(start_folder), new_template, false)
                                                : loading_shot ? Editor_OpenProjectSliced(start_folder) : Editor_OpenProject(start_folder));
    if (opened && play_on_open) Play_Toggle();
    if (select_name && ed.world && Gui_Find(ed.world, select_name)) Selection_Set(Gui_Find(ed.world, select_name));
    NkShell_Init(&settings);
    if (workspace_name && ed.has_project)
        NkShell_SetWorkspace(strcmp(workspace_name, "ui") == 0 ? NK_WORKSPACE_UI : strcmp(workspace_name, "script") == 0 ? NK_WORKSPACE_SCRIPT : strcmp(workspace_name, "2d") == 0 ? NK_WORKSPACE_2D : NK_WORKSPACE_3D);
    if (graph_name && ed.has_project) NkGraph_Open(graph_name);
    if (timeline_name && ed.has_project) NkTimeline_Open(timeline_name);
    Log_Info("%s ready", EDITOR_TITLE);
}

// The project's work each frame: camera and picking, edits, play
static void project_frame(float dt) {
    static int frames;
    if (select_name && ++frames == 5) Viewport_FrameSelection();     // once the view has a size
    Viewport_Frame(ed.terrain);
    SceneEdit_Frame();
    LightBakeEdit_Frame();
    TimelineEdit_Frame(dt);                              // the timeline preview follows its playhead
    Editor_SyncTerrain();                                // the Terrain entity may have changed
    if (ed.tool == TOOL_TERRAIN) TerrainTool_Frame(ed.terrain, dt);
    if (ed.tool == TOOL_TILES) TileTool_Frame(dt);
    if (ed.tool == TOOL_VOXELS) VoxelTool_Frame(dt);
    if (!Play_IsPlaying()) Addons_Frame(dt);
    static float reload_timer;
    if ((reload_timer += dt) > 1.0f && ed.models) {     // files changed outside: reimport, reload
        reload_timer = 0;
        if (AssetDatabase_Poll(ed.assets) > 0) Files_Refresh();
        ModelCache_ReloadChanged(ed.models);
    }
    int vw, vh;
    Viewport_Size(&vw, &vh);
    PROFILE_ZONE(z_play, "Play frame");
    Profiler_Begin(z_play);
    Play_Frame(dt, vw, vh);
    Profiler_End(z_play);
    AutosaveEdit_Frame();
    ScriptEdit_Frame();
    ScriptDocs_Poll();                                   // open scripts changed outside
}

static void on_update(World *world, float dt) {
    (void)world;
    if (crash_test) *(volatile int *)0 = 1;       // --crash-test
    if (open_stage) { Editor_OpeningFrame(); return; }      // a project opening behind its loading screen
    History_Frame();
    shortcuts();
    if (ed.has_project) project_frame(dt);
    if (!store_mode) PluginStoreWindow_Poll();
    if (!store_mode) update_title();
    static int frames;
    if (shot_file && frames + 3 == shot_frame) Material_WaitForPictures();      // not a picture of plain colours
    if (shot_file && ++frames == shot_frame) { TakeScreenshot(shot_file); App_RequestQuit(); }
}

static void on_draw(World *world) {
    (void)world;
    if (open_stage) {
        Editor_OpeningDraw(GetScreenWidth(), GetScreenHeight());
        static int drawn;
        if (loading_shot && shot_file && open_stage >= 1 && ++drawn == shot_frame) { TakeScreenshot(shot_file); App_RequestQuit(); }
        return;
    }
    if (ed.has_project) {
        GraphEdit_ShowShaders();
        MaterialPreview_Render();
        Viewport_Render(ed.terrain);
        NkViewport_Render();
        PROFILE_ZONE(z_thumb, "Thumbnails");
        Profiler_Begin(z_thumb);
        Thumbs_Render();
        Profiler_End(z_thumb);
    }
    unsigned char back[3];
    NkTheme_Backdrop(Prefs()->theme, back);
    ClearBackground((Color){ back[0], back[1], back[2], 255 });
    PROFILE_ZONE(z_ui, "Editor UI");
    Profiler_Begin(z_ui);
    NkSaveAnswer shell = NkShell_Frame(pending != PENDING_NONE);
    Profiler_End(z_ui);
    switch (shell) {
    case NK_SAVE_YES:  if (Editor_Save()) run_pending(); else pending = PENDING_NONE; break;
    case NK_SAVE_NO:   ed.dirty = false; AutosaveEdit_Discard(); NkScript_CloseAll(); GraphEdit_CloseAll(); TimelineEdit_CloseAll(); run_pending(); break;
    case NK_SAVE_CANCEL: pending = PENDING_NONE; break;
    default: break;
    }
}

static bool on_close_requested(World *world) {
    (void)world;
    if (!Editor_Unsaved()) return true;
    pending = PENDING_QUIT;           // ask first; the dialog quits if they agree
    return false;
}

static void on_shutdown(World *world) {
    (void)world;
    if (store_mode) return;                          // the store window changes none of the editor's settings
    NkShell_Shutdown(&settings);
    Prefs_Write(Prefs(), &settings);
    Config_Save(&settings, settings_path, "EndBullet Editor settings");
    Play_Shutdown();
    Editor_CloseProject();
    NavEdit_Shutdown();
    Addons_Shutdown();
    Viewport_Shutdown();
    Terrain_UnloadShared();
    Shadows_Unload();
    PostFx_Unload();
    Particles_Unload();
}

// --export: no window, just the export
static int export_only(const char *folder) {
    Project project;
    if (!Project_Open(&project, folder)) { Log_Error("No project at %s (it needs a project.json)", folder); return 1; }
    ed.project = project;
    ed.has_project = true;
    ed.world = World_Create();
    Scene_Register(ed.world);
    Play_ProjectOpened();                                // compiled scripts need the game's component types
    bool built = NativeScripts_BuildNow(project.root), ok = built && export_project(&project);
    if (!built) Log_Error("Export failed: the scripts did not build");
    Play_ProjectClosed();
    ed.has_project = false;
    World_Destroy(ed.world);
    ed.world = NULL;
    Project_Close(&project);
    return ok ? 0 : 1;
}

// --install-plugin <package file>: no window; installs a plugin package downloaded by hand (an offline computer)
static int install_plugin_only(const char *file) {
    if (!PluginStore_InstallFile(file)) { Log_Error("Plugin: %s is not a plugin package (EndBullet-plugin-<id>-<version>-<platform>.tar.gz)", file); return 1; }
    char id[48] = "", msg[200];
    snprintf(id, sizeof id, "%s", GetFileName(file) + 17);
    for (char *c = id; *c; c++) if (*c == '-' && c[1] >= '0' && c[1] <= '9') { *c = 0; break; }
    StoreState st;
    for (int i = 0; i < 600 && (st = PluginStore_State(id, msg, sizeof msg)) == STORE_WORKING; i++) WaitTime(0.1);
    st = PluginStore_State(id, msg, sizeof msg);
    printf("%s: %s\n", id, msg);
    return st == STORE_DONE ? 0 : 1;
}

// --create: no window, a new project from a template ("c": with its own C code)
static int create_only(const char *folder, const char *template_id, bool c_code) {
    if (c_code && !ProjectTemplate_CanWriteCode()) { Log_Error("%s", ProjectTemplate_SourceHelp()); return 1; }
    Project project;
    if (!Project_Create(&project, folder, GetFileName(folder))) { Log_Error("Cannot make a project at %s", folder); return 1; }
    bool ok = ProjectTemplate_Write(&project, template_id, c_code);
    Project_Close(&project);
    return ok ? 0 : 1;
}

// --pack-addon: no window, packs an add-on folder into a .ebaddon file
static int pack_addon_only(const char *folder, const char *out) {
    char file[1024], why[256] = "";
    if (!out) {
        AddonManifest m;
        if (!AddonLoader_ReadManifest(folder, &m, why, sizeof why)) { Log_Error("%s", why); return 1; }
        snprintf(file, sizeof file, "%s%s", m.id, ADDON_PACK_EXT);
        out = file;
    }
    if (!AddonPack_Create(folder, out, why, sizeof why)) { Log_Error("Cannot pack %s: %s", folder, why); return 1; }
    Log_Info("Packed %s into %s", folder, out);
    return 0;
}

// --upgrade: no window, just the files
static int upgrade_only(const char *folder) {
    Project project;
    if (!Project_Open(&project, folder)) { Log_Error("No project at %s (it needs a project.json)", folder); return 1; }
    MigrateReport r;
    bool ok = Migrate_Project(&project, &r);
    Project_Close(&project);
    return ok ? 0 : 1;
}

int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--version") == 0) { printf("%s\n", EDITOR_TITLE); return 0; }
        if (strcmp(argv[i], "--crash-test") == 0) { crash_test = true; continue; }
        if (strcmp(argv[i], "--upgrade") == 0 && i + 1 < argc) return upgrade_only(argv[i + 1]);
        if (strcmp(argv[i], "--pack-addon") == 0 && i + 1 < argc) return pack_addon_only(argv[i + 1], i + 2 < argc ? argv[i + 2] : NULL);
        if (strcmp(argv[i], "--export") == 0 && i + 1 < argc) return export_only(argv[i + 1]);
        if (strcmp(argv[i], "--install-plugin") == 0 && i + 1 < argc) return install_plugin_only(argv[i + 1]);
        if (strcmp(argv[i], "--create") == 0 && i + 2 < argc)
            return create_only(argv[i + 1], argv[i + 2], i + 3 < argc && strcmp(argv[i + 3], "c") == 0);
        if (strcmp(argv[i], "--screenshot") == 0 && i + 1 < argc) shot_file = argv[++i];
        else if (strcmp(argv[i], "--screenshot-at") == 0 && i + 1 < argc) shot_frame = atoi(argv[++i]);
        else if (strcmp(argv[i], "--new") == 0 && i + 1 < argc) new_template = argv[++i];
        else if (strcmp(argv[i], "--store") == 0) { NkShell_StoreOnly(i + 1 < argc ? argv[++i] : ""); store_mode = true; }
        else if (strcmp(argv[i], "--new-page") == 0) NkStart_ShowNew();
        else if (strcmp(argv[i], "--play") == 0) play_on_open = true;
        else if (strcmp(argv[i], "--loading-shot") == 0) loading_shot = true;      // with --screenshot: the loading screen, half way
        else if (strcmp(argv[i], "--players") == 0 && i + 1 < argc) { int n = atoi(argv[++i]); *Play_Players() = n < 1 ? 1 : n > PLAY_WINDOWS_MAX + 1 ? PLAY_WINDOWS_MAX + 1 : n; }
        else if (strcmp(argv[i], "--select") == 0 && i + 1 < argc) select_name = argv[++i];
        else if (strcmp(argv[i], "--workspace") == 0 && i + 1 < argc) workspace_name = argv[++i];
        else if (strcmp(argv[i], "--graph") == 0 && i + 1 < argc) graph_name = argv[++i];
        else if (strcmp(argv[i], "--timeline") == 0 && i + 1 < argc) timeline_name = argv[++i];
        else start_folder = argv[i];
    }
    char dir[PROJECT_PATH_MAX];
    config_dir(dir, sizeof dir);
    Crash_Install(EDITOR_NAME, dir);   // crash reports and log.txt go next to editor.cfg
    LogStore_Init();            // the Log panel hears everything from here on
    Log_TakeTraceLog();         // the raylib API's and sokol's messages too
    SetConfigFlags(FLAG_MSAA_4X_HINT);
    settings_locate();                  // the GPU is picked before the window opens, so this one setting is read early
    Config_Load(&settings, settings_path);
    Prefs_Read(Prefs(), &settings);
    AppConfig cfg = {
        .title = store_mode ? "EndBullet Plugin Store" : EDITOR_NAME,
        .integrated_gpu = !Prefs()->dedicated_gpu,
        .width = store_mode ? 1100 : 1600, .height = store_mode ? 720 : 900, .target_fps = store_mode ? 60 : 120,
        .resizable = true, .min_width = store_mode ? 760 : 1024, .min_height = store_mode ? 480 : 640,
        .on_init = on_init, .on_update = on_update, .on_draw = on_draw,
        .on_shutdown = on_shutdown, .on_close_requested = on_close_requested,
        .on_event = NkShell_Event,
    };
    int result = App_Run(&cfg);
    LogStore_Shutdown();
    return result;
}
