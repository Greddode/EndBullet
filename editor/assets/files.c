// The Files panel's model (files.h).
#include "ui/nk_panels.h"
#include "assets/files.h"
#include "script/graph_edit.h"
#include "script/timeline_edit.h"
#include "app/editor.h"
#include "script/script_docs.h"
#include "engine/log.h"
#include "engine/savefile.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <process.h>
#include <direct.h>
#else
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;
#endif

#define MAX_ITEMS 4096
#define PATH_MAX_ 1024

static FileItem items[MAX_ITEMS];
static int    count;
static char   open_dirs[256][PATH_MAX_ / 2];       // folders shown open
static int    open_count;
static char   selected[PATH_MAX_];
static double next_scan;
static bool   list_busy;       // the panel is walking items[]: a rescan would free what it points at
static AssetDependencies *deps;
static bool   deps_stale;
static double deps_built;

// ---------- Kinds ----------

typedef struct { const char *tag; Color color; } Kind;

static Kind kind_of(const char *rel, bool folder) {
    if (folder) return (Kind){ "", (Color){ 0 } };
    const char *ext = GetFileExtension(rel);
    if (!ext) ext = "";
    if (IsFileExtension(rel, ".glb;.gltf;.obj;.fbx;.iqm;.vox;.m3d")) return (Kind){ "MDL", (Color){ 110, 170, 250, 255 } };
    if (IsFileExtension(rel, ".png;.jpg;.jpeg;.tga;.bmp;.gif;.psd;.hdr")) return (Kind){ "TEX", (Color){ 120, 210, 140, 255 } };
    if (IsFileExtension(rel, ".wav;.ogg;.mp3;.flac;.qoa")) return (Kind){ "SND", (Color){ 230, 180, 90, 255 } };
    if (IsFileExtension(rel, ".lua")) return (Kind){ "LUA", (Color){ 190, 140, 240, 255 } };
    if (IsFileExtension(rel, ".js;.mjs")) return (Kind){ "JS", (Color){ 235, 205, 80, 255 } };
    if (IsFileExtension(rel, ".py")) return (Kind){ "PY", (Color){ 95, 160, 215, 255 } };
    if (IsFileExtension(rel, ".cpp;.cc;.cxx;.hpp;.hh;.hxx;.inl")) return (Kind){ "C++", (Color){ 110, 150, 220, 255 } };
    if (IsFileExtension(rel, ".rs")) return (Kind){ "RS", (Color){ 225, 130, 90, 255 } };
    if (IsFileExtension(rel, ".timeline")) return (Kind){ "TL", (Color){ 240, 190, 70, 255 } };
    if (IsFileExtension(rel, ".vcode")) return (Kind){ "VS", (Color){ 230, 120, 170, 255 } };
    if (IsFileExtension(rel, ".shadergraph")) return (Kind){ "SHD", (Color){ 150, 220, 90, 255 } };
    if (IsFileExtension(rel, ".animgraph")) return (Kind){ "ANM", (Color){ 240, 170, 90, 255 } };
    if (IsFileExtension(rel, ".c;.h")) return (Kind){ "C", (Color){ 160, 160, 240, 255 } };
    if (IsFileExtension(rel, ".scene")) return (Kind){ "SCN", (Color){ 240, 130, 130, 255 } };
    if (IsFileExtension(rel, ".prefab")) return (Kind){ "PFB", (Color){ 100, 200, 220, 255 } };
    if (IsFileExtension(rel, ".terrain")) return (Kind){ "TER", (Color){ 140, 190, 100, 255 } };
    if (IsFileExtension(rel, ".mat")) return (Kind){ "MAT", (Color){ 240, 200, 110, 255 } };
    if (IsFileExtension(rel, ".theme")) return (Kind){ "THM", (Color){ 200, 150, 240, 255 } };
    if (IsFileExtension(rel, ".csv")) return (Kind){ "STR", (Color){ 150, 200, 200, 255 } };
    (void)ext;
    return (Kind){ "", (Color){ 0 } };
}

static bool is_model(const char *rel) { return IsFileExtension(rel, ".glb;.gltf;.obj;.fbx;.iqm;.vox;.m3d"); }
static bool placeable(const char *rel) { return is_model(rel) || IsFileExtension(rel, ".prefab"); }

// ---------- Scanning ----------

static bool hidden(const char *rel, const char *name, bool folder, int depth) {
    if (name[0] == '.' || IsFileExtension(name, ".meta") || IsFileExtension(name, ".tmp")) return true;
    if (folder && depth == 0 && (strcmp(name, "build") == 0 || strncmp(name, "build-", 6) == 0 ||
                                 strcmp(name, "dist") == 0 || strcmp(name, "extern") == 0)) return true;
    (void)rel;
    return false;
}

static bool is_open(const char *rel) {
    for (int i = 0; i < open_count; i++) if (strcmp(open_dirs[i], rel) == 0) return true;
    return false;
}

static void set_open(const char *rel, bool open) {
    for (int i = 0; i < open_count; i++)
        if (strcmp(open_dirs[i], rel) == 0) {
            if (!open) memmove(open_dirs[i], open_dirs[--open_count], sizeof open_dirs[i]);
            return;
        }
    if (open && open_count < 256 && strlen(rel) < sizeof open_dirs[0])
        memcpy(open_dirs[open_count++], rel, strlen(rel) + 1);
}

static int cmp_names(const void *a, const void *b) {
    const char *x = *(const char *const *)a, *y = *(const char *const *)b;
    bool dx = DirectoryExists(x), dy = DirectoryExists(y);
    if (dx != dy) return dx ? -1 : 1;                  // folders first
    return strcmp(GetFileName(x), GetFileName(y));
}

static void scan_dir(const char *rel, int depth) {
    char full[PATH_MAX_];
    snprintf(full, sizeof full, "%s", rel[0] ? Project_Path(&ed.project, rel) : ed.project.root);
    FilePathList list = LoadDirectoryFiles(full);
    qsort(list.paths, list.count, sizeof *list.paths, cmp_names);
    for (unsigned i = 0; i < list.count && count < MAX_ITEMS; i++) {
        const char *name = GetFileName(list.paths[i]);
        bool folder = DirectoryExists(list.paths[i]);
        char child[PATH_MAX_];
        snprintf(child, sizeof child, "%s%s%s", rel, rel[0] ? "/" : "", name);
        if (hidden(child, name, folder, depth)) continue;
        FileItem *it = &items[count];
        if (!(it->rel = malloc(strlen(child) + 1))) break;
        strcpy(it->rel, child);
        it->depth = depth;
        it->folder = folder;
        count++;
        if (folder && is_open(child)) scan_dir(child, depth + 1);
    }
    UnloadDirectoryFiles(list);
}

static void rescan(void) {
    if (list_busy) { next_scan = 0; return; }   // after the panel is drawn (Files_Update)
    static char root[PROJECT_PATH_MAX];
    if (strcmp(root, ed.has_project ? ed.project.root : "") != 0) {   // another project
        snprintf(root, sizeof root, "%s", ed.has_project ? ed.project.root : "");
        selected[0] = '\0';
        open_count = 0;
        AssetDependencies_Free(deps);
        deps = NULL;
        set_open("assets", true);
    }
    int before = count;
    for (int i = 0; i < count; i++) free(items[i].rel);
    count = 0;
    if (ed.has_project) scan_dir("", 0);
    if (count != before) deps_stale = true;
    next_scan = GetTime() + 1.5;
}

void Files_ListBusy(bool busy) { list_busy = busy; }
void Files_Refresh(void) { next_scan = 0; deps_stale = true; }

// ---------- File operations ----------

static const char *full_of(const char *rel) {
    static char buf[PATH_MAX_ * 2];
    snprintf(buf, sizeof buf, "%s", Project_Path(&ed.project, rel));
    return buf;
}

static void open_external(const char *rel) {
    char path[PATH_MAX_ * 2];
    snprintf(path, sizeof path, "%s", full_of(rel));
#ifdef _WIN32
    for (char *c = path; *c; c++) if (*c == '/') *c = '\\';
    _spawnlp(_P_NOWAIT, "explorer", "explorer", path, NULL);
#else
#ifdef __APPLE__
    char *argv[] = { "open", path, NULL };
#else
    char *argv[] = { "xdg-open", path, NULL };
#endif
    pid_t pid;
    if (posix_spawnp(&pid, argv[0], NULL, NULL, argv, environ) != 0) Log_Error("Files: cannot open %s", path);
    else Log_Info("Files: opened %s", rel);
#endif
}

static bool remove_tree(const char *full) {
#ifndef _WIN32
    struct stat st;
    if (lstat(full, &st) == 0 && S_ISLNK(st.st_mode)) return unlink(full) == 0;   // never follow a link
#endif
    if (!DirectoryExists(full)) return remove(full) == 0;
    FilePathList list = LoadDirectoryFiles(full);
    bool ok = true;
    for (unsigned i = 0; i < list.count; i++) ok = remove_tree(list.paths[i]) && ok;
    UnloadDirectoryFiles(list);
#ifdef _WIN32
    return ok && _rmdir(full) == 0;
#else
    return ok && rmdir(full) == 0;
#endif
}

static void parent_of(const char *rel, char *out, size_t cap) {
    const char *slash = strrchr(rel, '/');
    snprintf(out, cap, "%.*s", slash ? (int)(slash - rel) : 0, rel);
}

// Moves or renames the selection to 'to' (relative), with its meta(s)
static void file_rewritten(const char *rel, void *user) {
    (void)user;
    Log_Info("Files: updated the paths in %s", rel);
}

// After 'from' moved to 'to': what named it by its path names the new place
static void update_references(AssetDependencies *before, const char *from, const char *to) {
    int files = AssetDependencies_Retarget(before, ed.project.root, from, to, file_rewritten, NULL);
    World *world = Play_EditedWorld();
    int fields = Scene_RetargetPaths(world, from, to);
    if (world != ed.world) fields += Scene_RetargetPaths(ed.world, from, to);
    if (fields) Editor_MarkDirty();
    if (Project_RetargetPaths(&ed.project, from, to)) Project_Save(&ed.project);
    Editor_TerrainMoved(from, to);
    if (files || fields) Log_Info("Files: %d file%s and %d field%s of the open scene now name %s", files, files == 1 ? "" : "s", fields, fields == 1 ? "" : "s", to);
    // Models read their own files (textures, buffers) by paths relative to themselves
    const char *list[64];
    int n = AssetDependencies_UsedBy(before, from, list, 64);
    for (int i = 0; i < n && i < 64; i++) {
        char tmp[PATH_MAX_];
        if (!IsFileExtension(list[i], ".scene;.prefab;.json;.lua;.js;.mjs;.py;.vcode;.animgraph;.shadergraph;.mat") && !AssetDependencies_MovedPath(list[i], from, to, tmp, sizeof tmp))
            Log_Warning("Files: %s reads %s by a relative path: move them together, or it will miss it", list[i], from);
    }
    char pf[PATH_MAX_], pt[PATH_MAX_];
    parent_of(from, pf, sizeof pf);
    parent_of(to, pt, sizeof pt);
    n = is_model(from) && strcmp(pf, pt) != 0 ? AssetDependencies_Uses(before, from, list, 64) : 0;   // a rename in place keeps them
    for (int i = 0; i < n && i < 64; i++)
        if (!Asset_IsRef(list[i])) Log_Warning("Files: %s reads %s by a relative path: move them together, or it will miss it", to, list[i]);
}

static void move_selected(const char *to) {
    char src[PATH_MAX_ * 2], dst[PATH_MAX_ * 2];
    snprintf(src, sizeof src, "%s", full_of(selected));
    snprintf(dst, sizeof dst, "%s", full_of(to));
    if (FileExists(dst) || DirectoryExists(dst)) { Log_Error("Files: %s already exists", to); return; }
    AssetDependencies *before = AssetDependencies_Build(ed.project.root, ed.assets);   // who names it, while it is still there
    bool ok;
    if (AssetDatabase_FindPath(ed.assets, selected)) ok = AssetDatabase_Move(ed.assets, selected, to);   // with its meta
    else {
        ok = rename(src, dst) == 0;                    // a folder takes its metas along
        char ms[PATH_MAX_ * 2 + 8], md[PATH_MAX_ * 2 + 8];
        snprintf(ms, sizeof ms, "%s.meta", src);
        snprintf(md, sizeof md, "%s.meta", dst);
        if (ok && FileExists(ms)) rename(ms, md);
    }
    if (!ok) { Log_Error("Files: could not rename %s", selected); AssetDependencies_Free(before); return; }
    Log_Info("Files: %s -> %s", selected, to);
    ScriptDocs_Moved(selected, to);
    GraphEdit_Moved(selected, to);
    TimelineEdit_Moved(selected, to);                    // open in the script editor: follow it
    update_references(before, selected, to);
    AssetDependencies_Free(before);
    deps_stale = true;
    if (is_open(selected)) { set_open(selected, false); set_open(to, true); }
    snprintf(selected, sizeof selected, "%s", to);
    AssetDatabase_Poll(ed.assets);
    rescan();
}

void Files_Rename(const char *name) {
    if (!selected[0] || !name[0] || strcmp(name, GetFileName(selected)) == 0) return;
    if (strpbrk(name, "/\\:") || name[0] == '.') { Log_Error("Files: \"%s\" is not a file name", name); return; }
    char parent[PATH_MAX_], to[PATH_MAX_];
    parent_of(selected, parent, sizeof parent);
    if (snprintf(to, sizeof to, "%s%s%s", parent, parent[0] ? "/" : "", name) >= (int)sizeof to) { Log_Error("Files: name too long"); return; }
    move_selected(to);
}

void Files_Move(const char *rel, const char *folder) {
    char parent[PATH_MAX_], to[PATH_MAX_];
    parent_of(rel, parent, sizeof parent);
    if (strcmp(parent, folder) == 0) return;                          // already there
    size_t n = strlen(rel);
    if (strncmp(folder, rel, n) == 0 && (folder[n] == '\0' || folder[n] == '/')) {
        Log_Error("Files: cannot move %s into itself", rel); return;
    }
    if (snprintf(to, sizeof to, "%s%s%s", folder, folder[0] ? "/" : "", GetFileName(rel)) >= (int)sizeof to) { Log_Error("Files: name too long"); return; }
    snprintf(selected, sizeof selected, "%s", rel);
    if (folder[0]) set_open(folder, true);
    move_selected(to);
}

void Files_Delete(void) {
    if (!selected[0]) return;
    char full[PATH_MAX_ * 2], meta[PATH_MAX_ * 2 + 8];
    snprintf(full, sizeof full, "%s", full_of(selected));
    snprintf(meta, sizeof meta, "%s.meta", full);
    const AssetDependencies *d = Files_Deps();                                // who will miss it
    const char *users[8];
    int used = AssetDependencies_UsedBy(d, selected, users, 8);
    if (used) Log_Warning("Files: %s is used by %s%s: it will show there as a missing asset", selected, users[0],
                          used > 1 ? TextFormat(" and %d more", used - 1) : "");
    if (!remove_tree(full)) { Log_Error("Files: could not delete all of %s", selected); }
    else Log_Info("Files: deleted %s", selected);
    if (FileExists(meta)) remove(meta);
    selected[0] = '\0';
    AssetDatabase_Poll(ed.assets);
    rescan();
}

static bool copy_file(const char *from, const char *to) {
    FILE *in = fopen(from, "rb");
    if (!in) return false;
    FILE *out = fopen(to, "wb");
    if (!out) { fclose(in); return false; }
    char buf[1 << 16];
    size_t n;
    bool ok = true;
    while ((n = fread(buf, 1, sizeof buf, in)) > 0) if (fwrite(buf, 1, n, out) != n) { ok = false; break; }
    if (ferror(in)) ok = false;
    fclose(in);
    if (fclose(out) != 0) ok = false;
    if (!ok) remove(to);
    return ok;
}

static bool is_link(const char *full) {
#ifndef _WIN32
    struct stat st;
    return lstat(full, &st) == 0 && S_ISLNK(st.st_mode);
#else
    (void)full; return false;
#endif
}

// from (absolute) into to (absolute, not there yet); a folder with all in it but links and metas
static bool copy_tree(const char *from, const char *to) {
    if (is_link(from)) return true;
    if (!DirectoryExists(from)) return IsFileExtension(from, ".meta") || copy_file(from, to);
    if (!SaveFile_MakeFolder(to)) return false;
    FilePathList list = LoadDirectoryFiles(from);
    bool ok = true;
    for (unsigned i = 0; i < list.count; i++) {
        char dst[PATH_MAX_ * 2];
        if (snprintf(dst, sizeof dst, "%s/%s", to, GetFileName(list.paths[i])) >= (int)sizeof dst) { ok = false; continue; }
        ok = copy_tree(list.paths[i], dst) && ok;
    }
    UnloadDirectoryFiles(list);
    return ok;
}

int Files_Import(char **paths, int npaths, const char *folder) {
    if (!ed.has_project) return 0;
    int copied = 0;
    for (int i = 0; i < npaths; i++) {
        const char *src = paths[i];
        const char *name = GetFileName(src);
        if (!name[0] || IsFileExtension(src, ".meta")) continue;
        // a free name: "rock.glb", then "rock 2.glb", ...
        char base[256], ext[64] = "", rel[PATH_MAX_];
        bool folder_src = DirectoryExists(src);
        const char *dot = folder_src ? NULL : strrchr(name, '.');
        if (dot && dot != name) { snprintf(ext, sizeof ext, "%s", dot); snprintf(base, sizeof base, "%.*s", (int)(dot - name), name); }
        else snprintf(base, sizeof base, "%s", name);
        bool found = false;
        for (int n = 1; n < 1000 && !found; n++) {
            if (snprintf(rel, sizeof rel, "%s%s%s%s%s", folder, folder[0] ? "/" : "", base, n > 1 ? TextFormat(" %d", n) : "", ext) >= (int)sizeof rel) break;
            found = !FileExists(full_of(rel)) && !DirectoryExists(full_of(rel));
        }
        if (!found) { Log_Error("Files: no room for %s", name); continue; }
        char dst[PATH_MAX_ * 2];
        snprintf(dst, sizeof dst, "%s", full_of(rel));
        size_t sl = strlen(src);
        if (folder_src && strncmp(dst, src, sl) == 0 && (dst[sl] == '/' || dst[sl] == '\\')) {
            Log_Error("Files: cannot copy %s into itself", name); continue;
        }
        if (copy_tree(src, dst)) { Log_Info("Files: imported %s", rel); copied++; }
        else Log_Error("Files: could not copy all of %s", src);
        snprintf(selected, sizeof selected, "%s", rel);
    }
    if (folder[0]) set_open(folder, true);
    AssetDatabase_Poll(ed.assets);
    rescan();
    return copied;
}

bool Files_NewFolder(void) {
    char base[PATH_MAX_];
    if (!selected[0]) base[0] = '\0';
    else if (DirectoryExists(full_of(selected))) snprintf(base, sizeof base, "%s", selected);
    else parent_of(selected, base, sizeof base);
    char rel[PATH_MAX_];
    for (int n = 1; n < 100; n++) {
        if (snprintf(rel, sizeof rel, "%s%sNew Folder%s", base, base[0] ? "/" : "", n > 1 ? TextFormat(" %d", n) : "") >= (int)sizeof rel) return false;
        if (!DirectoryExists(full_of(rel)) && !FileExists(full_of(rel))) break;
    }
    if (!SaveFile_MakeFolder(full_of(rel))) { Log_Error("Files: could not make %s", rel); return false; }
    if (base[0]) set_open(base, true);
    snprintf(selected, sizeof selected, "%s", rel);
    rescan();
    return true;
}

void Files_Place(const char *rel, Vector3 at) {
    if (!ed.world) return;
    if (IsFileExtension(rel, ".prefab")) PrefabEdit_Place(rel, at);
    else SceneEdit_Create(GetFileNameWithoutExt(rel), ENTITY_NULL, at, rel);   // stored as its GUID
}

void Files_Info(char *text, size_t size, bool *error) {
    *error = false;
    if (!selected[0]) { snprintf(text, size, "Drag models into the view or onto a Model field"); return; }
    const AssetInfo *a = AssetDatabase_FindPath(ed.assets, selected);
    if (!a) snprintf(text, size, "%s", selected);
    else if (a->error[0]) snprintf(text, size, a->imported ? "Needs files that are not there: %s" : "Import failed: %s", a->error + (a->imported && strncmp(a->error, "missing ", 8) == 0 ? 8 : 0));
    else if (a->type == ASSET_TEXTURE) snprintf(text, size, "Texture %d x %d, %d channels%s", a->width, a->height, a->channels, a->has_alpha ? ", alpha" : "");
    else if (a->type == ASSET_MODEL) snprintf(text, size, "%d mesh%s, %lld verts, %lld tris, %d mat%s%s",
                                              a->meshes, a->meshes == 1 ? "" : "es", a->vertices, a->triangles, a->materials, a->materials == 1 ? "" : "s", a->animations ? ", animated" : "");
    else if (a->type == ASSET_AUDIO) snprintf(text, size, "Sound: %.2f s, %d Hz, %d channel%s", a->seconds, a->sample_rate, a->channels, a->channels == 1 ? "" : "s");
    else snprintf(text, size, "%s", a->path);
    *error = a && a->error[0];
}

const AssetDependencies *Files_Deps(void) {
    if (!ed.has_project) return NULL;
    if (!deps || deps_stale || GetTime() - deps_built > 5.0) {
        AssetDependencies_Free(deps);
        deps = AssetDependencies_Build(ed.project.root, ed.assets);
        deps_stale = false;
        deps_built = GetTime();
    }
    return deps;
}

void Files_Reveal(const char *rel) {
    char dir[PATH_MAX_];
    for (const char *s = strchr(rel, '/'); s; s = strchr(s + 1, '/')) {
        snprintf(dir, sizeof dir, "%.*s", (int)(s - rel), rel);
        set_open(dir, true);
    }
    Files_Select(rel);
    next_scan = 0;
}

// ---------- The list ----------

void Files_Update(void) { if (GetTime() >= next_scan) rescan(); }
int Files_Count(void) { return count; }
const FileItem *Files_At(int i) { return i >= 0 && i < count ? &items[i] : NULL; }
const char *Files_Selected(void) { return selected; }
void Files_Select(const char *rel) { snprintf(selected, sizeof selected, "%s", rel ? rel : ""); }
bool Files_IsOpen(const char *rel) { return is_open(rel); }
void Files_SetOpen(const char *rel, bool open) { set_open(rel, open); next_scan = 0; }
bool Files_Placeable(const char *rel) { return placeable(rel); }

void Files_OpenExternal(const char *rel) { open_external(rel); }

void Files_ShowInFolder(const char *rel) {
    if (DirectoryExists(full_of(rel))) { open_external(rel); return; }
    const char *slash = strrchr(rel, '/');
    char dir[PATH_MAX_];
    snprintf(dir, sizeof dir, "%.*s", slash ? (int)(slash - rel) : 0, rel);
    open_external(dir);
}

const char *Files_Tag(const char *rel, bool folder, Color *color) {
    Kind k = kind_of(rel, folder);
    if (color) *color = k.color;
    return k.tag;
}

bool Files_HasError(const char *rel) {
    const AssetInfo *a = AssetDatabase_FindPath(ed.assets, rel);
    return a && a->error[0];
}

void Files_Activate(const char *rel) {
    if (DirectoryExists(full_of(rel))) Files_SetOpen(rel, !is_open(rel));
    else if (placeable(rel)) Files_Place(rel, Viewport_PlacePoint());
    else if (IsFileExtension(rel, ".vcode;.animgraph;.shadergraph")) NkGraph_Open(rel);
    else if (IsFileExtension(rel, ".sheet")) NkSheet_Open(rel);
    else if (IsFileExtension(rel, ".timeline")) NkTimeline_Open(rel);
    else open_external(rel);
}
