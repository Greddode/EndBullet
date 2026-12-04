// The Files panel: the project folder as a tree, with assets marked by type.
//
//   click: select   double-click: open a folder, place a model, open a script or text file
//   drag a model or prefab: into the viewport (placed where it lands) or onto an Inspector asset field
//   F2 / Rename, Del / Delete, New folder: an asset moves with its .meta, so its GUID and
//   every reference to it survive. Meta files, the import cache, build folders and names
//   starting with '.' are not shown.
#include "editor.h"
#include "raygui.h"
#include <raymath.h>
#include "engine/log.h"
#include "engine/savefile.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <process.h>
#else
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;
#endif

#define MAX_ITEMS 4096
#define PATH_MAX_ 1024

typedef struct {
    char *rel;                 // relative to the project, '/' separated
    int   depth;
    bool  folder;
} Item;

static Item   items[MAX_ITEMS];
static int    count;
static char   open_dirs[256][PATH_MAX_ / 2];       // folders shown open
static int    open_count;
static char   selected[PATH_MAX_];
static int    scroll;
static double next_scan;
static bool   hovered;

static bool   renaming;
static char   rename_buf[256];
static double delete_armed;                        // time "Delete" was pressed once

static char   drag[PATH_MAX_];                     // being dragged ("" none)
static Vector2 press_at;
static char   pressed[PATH_MAX_];
static char   payload[PATH_MAX_];                  // dropped this frame or the last
static int    payload_frames;

static double last_click;
static char   last_click_rel[PATH_MAX_];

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
    if (IsFileExtension(rel, ".c;.h")) return (Kind){ "C", (Color){ 160, 160, 240, 255 } };
    if (IsFileExtension(rel, ".scene")) return (Kind){ "SCN", (Color){ 240, 130, 130, 255 } };
    if (IsFileExtension(rel, ".prefab")) return (Kind){ "PFB", (Color){ 100, 200, 220, 255 } };
    if (IsFileExtension(rel, ".terrain")) return (Kind){ "TER", (Color){ 140, 190, 100, 255 } };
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
    if (open && open_count < 256) snprintf(open_dirs[open_count++], sizeof open_dirs[0], "%s", rel);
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
        Item *it = &items[count];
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
    static char root[PROJECT_PATH_MAX];
    if (strcmp(root, ed.has_project ? ed.project.root : "") != 0) {   // another project
        snprintf(root, sizeof root, "%s", ed.has_project ? ed.project.root : "");
        selected[0] = '\0';
        open_count = scroll = 0;
        renaming = false;
        set_open("assets", true);
    }
    for (int i = 0; i < count; i++) free(items[i].rel);
    count = 0;
    if (ed.has_project) scan_dir("", 0);
    next_scan = GetTime() + 1.5;
}

void FilePanel_Refresh(void) { next_scan = 0; }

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

static void do_rename(void) {
    renaming = false;
    if (!selected[0] || !rename_buf[0] || strcmp(rename_buf, GetFileName(selected)) == 0) return;
    if (strpbrk(rename_buf, "/\\:") || rename_buf[0] == '.') { Log_Error("Files: \"%s\" is not a file name", rename_buf); return; }
    char parent[PATH_MAX_], to[PATH_MAX_];
    parent_of(selected, parent, sizeof parent);
    if (snprintf(to, sizeof to, "%s%s%s", parent, parent[0] ? "/" : "", rename_buf) >= (int)sizeof to) { Log_Error("Files: name too long"); return; }
    char src[PATH_MAX_ * 2], dst[PATH_MAX_ * 2];
    snprintf(src, sizeof src, "%s", full_of(selected));
    snprintf(dst, sizeof dst, "%s", full_of(to));
    if (FileExists(dst) || DirectoryExists(dst)) { Log_Error("Files: %s already exists", to); return; }
    bool ok;
    if (AssetDB_FindPath(ed.assets, selected)) ok = AssetDB_Move(ed.assets, selected, to);   // with its meta
    else {
        ok = rename(src, dst) == 0;                    // a folder takes its metas along
        char ms[PATH_MAX_ * 2 + 8], md[PATH_MAX_ * 2 + 8];
        snprintf(ms, sizeof ms, "%s.meta", src);
        snprintf(md, sizeof md, "%s.meta", dst);
        if (ok && FileExists(ms)) rename(ms, md);
    }
    if (!ok) { Log_Error("Files: could not rename %s", selected); return; }
    Log_Info("Files: %s -> %s", selected, to);
    if (is_open(selected)) { set_open(selected, false); set_open(to, true); }
    snprintf(selected, sizeof selected, "%s", to);
    AssetDB_Poll(ed.assets);
    rescan();
}

static void do_delete(void) {
    if (!selected[0]) return;
    char full[PATH_MAX_ * 2], meta[PATH_MAX_ * 2 + 8];
    snprintf(full, sizeof full, "%s", full_of(selected));
    snprintf(meta, sizeof meta, "%s.meta", full);
    if (!remove_tree(full)) { Log_Error("Files: could not delete all of %s", selected); }
    else Log_Info("Files: deleted %s", selected);
    if (FileExists(meta)) remove(meta);
    selected[0] = '\0';
    AssetDB_Poll(ed.assets);
    rescan();
}

static void do_new_folder(void) {
    char base[PATH_MAX_];
    if (!selected[0]) base[0] = '\0';
    else if (DirectoryExists(full_of(selected))) snprintf(base, sizeof base, "%s", selected);
    else parent_of(selected, base, sizeof base);
    char rel[PATH_MAX_];
    for (int n = 1; n < 100; n++) {
        if (snprintf(rel, sizeof rel, "%s%sNew Folder%s", base, base[0] ? "/" : "", n > 1 ? TextFormat(" %d", n) : "") >= (int)sizeof rel) return;
        if (!DirectoryExists(full_of(rel)) && !FileExists(full_of(rel))) break;
    }
    if (!SaveFile_MakeFolder(full_of(rel))) { Log_Error("Files: could not make %s", rel); return; }
    if (base[0]) set_open(base, true);
    snprintf(selected, sizeof selected, "%s", rel);
    snprintf(rename_buf, sizeof rename_buf, "%s", GetFileName(rel));
    renaming = true;
    rescan();
}

static void place_model(const char *rel, Vector3 at) {
    if (!ed.world) return;
    if (IsFileExtension(rel, ".prefab")) PrefabEdit_Place(rel, at);
    else SceneEdit_Create(GetFileNameWithoutExt(rel), ENTITY_NULL, at, rel);   // stored as its GUID
}

// ---------- Drag and drop ----------

const char *FilePanel_TakeDrop(Rectangle target) {
    if (!payload_frames || !payload[0] || !CheckCollisionPointRec(GetMousePosition(), target)) return NULL;
    payload_frames = 0;                                 // taken
    return payload;
}

bool FilePanel_Dragging(void) { return drag[0] != '\0'; }
bool FilePanel_Hovered(void) { return hovered; }

void FilePanel_EndFrame(void) {
    if (payload_frames && --payload_frames == 0) payload[0] = '\0';
    if (pressed[0] && !drag[0] && IsMouseButtonDown(MOUSE_BUTTON_LEFT) &&
        Vector2Distance(press_at, GetMousePosition()) > 6) snprintf(drag, sizeof drag, "%s", pressed);
    if (drag[0]) {
        Vector2 m = GetMousePosition();
        const char *name = GetFileName(drag);
        float w = (float)MeasureText(name, (int)Ed_TextSize()) + 16;
        DrawRectangleRec((Rectangle){ m.x + 12, m.y + 8, w, ROW_H }, Fade(Ed_Color(BASE_COLOR_PRESSED), 0.9f));
        Ed_Text(name, m.x + 20, m.y + 12, Ed_Color(TEXT_COLOR_PRESSED));
    }
    if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
        if (drag[0]) {
            Rectangle view;
            snprintf(payload, sizeof payload, "%s", drag);
            payload_frames = 2;                          // the Inspector looks during the next frame
            if (placeable(drag) && Viewport_ScreenRect(&view) && CheckCollisionPointRec(GetMousePosition(), view)) {
                Ray r = Viewport_MouseRay();               // dropped into the view: where it lands
                Vector3 at = Viewport_PlacePoint();
                if (ed.terrain && Terrain_Raycast(ed.terrain, r, 4000.0f, &at)) { /* on the ground */ }
                else if (r.direction.y < -1e-4f) at = Vector3Add(r.position, Vector3Scale(r.direction, -r.position.y / r.direction.y));
                place_model(drag, at);
                payload_frames = 0;
            }
        }
        drag[0] = pressed[0] = '\0';
    }
}

// ---------- The panel ----------

static void info_line(Rectangle r) {
    if (!selected[0]) { Ed_TextIn("Drag models into the view or onto a Model field", r, Ed_Color(TEXT_COLOR_DISABLED)); return; }
    const AssetInfo *a = AssetDB_FindPath(ed.assets, selected);
    char text[PATH_MAX_ + 64];
    if (!a) snprintf(text, sizeof text, "%s", selected);
    else if (a->error[0]) snprintf(text, sizeof text, a->imported ? "Needs files that are not there: %s" : "Import failed: %s", a->error + (a->imported && strncmp(a->error, "missing ", 8) == 0 ? 8 : 0));
    else if (a->type == ASSET_TEXTURE) snprintf(text, sizeof text, "Texture %d x %d, %d channels%s", a->width, a->height, a->channels, a->has_alpha ? ", alpha" : "");
    else if (a->type == ASSET_MODEL) snprintf(text, sizeof text, "%d mesh%s, %lld verts, %lld tris, %d mat%s%s",
                                              a->meshes, a->meshes == 1 ? "" : "es", a->vertices, a->triangles, a->materials, a->materials == 1 ? "" : "s", a->animations ? ", animated" : "");
    else if (a->type == ASSET_AUDIO) snprintf(text, sizeof text, "Sound: %.2f s, %d Hz, %d channel%s", a->seconds, a->sample_rate, a->channels, a->channels == 1 ? "" : "s");
    else snprintf(text, sizeof text, "%s", a->path);
    Ed_TextIn(text, r, a && a->error[0] ? (Color){ 240, 110, 100, 255 } : Ed_Color(TEXT_COLOR_NORMAL));
}

void FilePanel_Panel(Rectangle area, void *user) {
    (void)user;
    hovered = CheckCollisionPointRec(GetMousePosition(), area) && !GuiIsLocked();
    if (!ed.has_project) return;
    if (GetTime() >= next_scan) rescan();

    // Toolbar
    Rectangle bar = { area.x, area.y, area.width, ROW_H };
    float bw = (bar.width - 8) / 3;
    if (GuiButton((Rectangle){ bar.x, bar.y, bw, bar.height }, "New folder")) do_new_folder();
    if (GuiButton((Rectangle){ bar.x + bw + 4, bar.y, bw, bar.height }, "Rename") && selected[0]) {
        snprintf(rename_buf, sizeof rename_buf, "%s", GetFileName(selected));
        renaming = true;
    }
    bool armed = delete_armed > 0 && GetTime() - delete_armed < 3.0;
    if (GuiButton((Rectangle){ bar.x + 2 * (bw + 4), bar.y, bw, bar.height }, armed ? "Really delete?" : "Delete") && selected[0]) {
        if (armed) { do_delete(); delete_armed = 0; } else delete_armed = GetTime();
    }
    if (hovered && !Editor_TextEditing() && selected[0]) {
        if (IsKeyPressed(KEY_F2)) { snprintf(rename_buf, sizeof rename_buf, "%s", GetFileName(selected)); renaming = true; }
        if (IsKeyPressed(KEY_DELETE)) { if (armed) { do_delete(); delete_armed = 0; } else delete_armed = GetTime(); }
    }

    // The tree
    Rectangle list = { area.x, area.y + ROW_H + 6, area.width, area.height - 2 * ROW_H - 12 };
    int rows = (int)(list.height / ROW_H);
    if (hovered && CheckCollisionPointRec(GetMousePosition(), list)) scroll -= (int)GetMouseWheelMove() * 3;
    if (scroll > count - rows) scroll = count - rows;
    if (scroll < 0) scroll = 0;
    Vector2 m = GetMousePosition();
    for (int i = scroll; i < count && i < scroll + rows; i++) {
        Item *it = &items[i];
        Rectangle row = { list.x, list.y + (float)(i - scroll) * ROW_H, list.width, ROW_H };
        bool sel = strcmp(it->rel, selected) == 0, over = hovered && CheckCollisionPointRec(m, row);
        if (sel) DrawRectangleRec(row, Ed_Color(BASE_COLOR_PRESSED));
        else if (over) DrawRectangleRec(row, Fade(Ed_Color(BASE_COLOR_FOCUSED), 0.5f));
        float x = row.x + 4 + it->depth * 14.0f;
        if (it->folder) Ed_TextIn(is_open(it->rel) ? "v" : ">", (Rectangle){ x, row.y, 12, row.height }, Ed_Color(TEXT_COLOR_DISABLED));
        Kind k = kind_of(it->rel, it->folder);
        float nx = x + 16;
        if (k.tag[0]) {
            float tw = Ed_TextSize() * 2.4f;               // room for three letters
            Ed_TextIn(k.tag, (Rectangle){ nx, row.y, tw, row.height }, k.color);
            nx += tw + 4;
        }
        const AssetInfo *a = it->folder ? NULL : AssetDB_FindPath(ed.assets, it->rel);
        Color tc = a && a->error[0] ? (Color){ 240, 110, 100, 255 } : Ed_Color(sel ? TEXT_COLOR_PRESSED : TEXT_COLOR_NORMAL);
        if (sel && renaming) {
            bool editing = true;
            if (Ed_TextBox((Rectangle){ nx, row.y + 1, row.width - (nx - row.x) - 4, row.height - 2 }, rename_buf, sizeof rename_buf, &editing)) do_rename();
            else if (!editing || IsKeyPressed(KEY_ESCAPE)) renaming = false;
            continue;
        }
        Ed_TextIn(GetFileName(it->rel), (Rectangle){ nx, row.y, row.width - (nx - row.x), row.height }, tc);
        if (over && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
            bool twice = GetTime() - last_click < 0.35 && strcmp(last_click_rel, it->rel) == 0;
            snprintf(selected, sizeof selected, "%s", it->rel);
            snprintf(last_click_rel, sizeof last_click_rel, "%s", it->rel);
            last_click = GetTime();
            renaming = false;
            if (!it->folder) { snprintf(pressed, sizeof pressed, "%s", it->rel); press_at = m; }
            if (it->folder && (twice || m.x < x + 14)) { set_open(it->rel, !is_open(it->rel)); next_scan = 0; }
            else if (twice && placeable(it->rel)) place_model(it->rel, Viewport_PlacePoint());
            else if (twice) open_external(it->rel);
        }
    }
    if (!count) Ed_TextIn("(empty project)", (Rectangle){ list.x + 4, list.y, list.width, ROW_H }, Ed_Color(TEXT_COLOR_DISABLED));
    info_line((Rectangle){ area.x, area.y + area.height - ROW_H, area.width, ROW_H });
}
