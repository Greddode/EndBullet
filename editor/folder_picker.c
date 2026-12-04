#include "folder_picker.h"
#include "editor.h"
#include "raygui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_DIRS 512

static bool   open;
static char   title[64];
static char  *target;
static size_t target_cap;
static char   cur[PROJECT_PATH_MAX];
static char  *dirs[MAX_DIRS];
static bool   is_project[MAX_DIRS];
static int    count, scroll;

static int by_name(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static void list_dir(void) {
    for (int i = 0; i < count; i++) free(dirs[i]);
    count = scroll = 0;
    FilePathList all = LoadDirectoryFiles(cur);
    for (unsigned i = 0; i < all.count && count < MAX_DIRS; i++) {
        const char *name = GetFileName(all.paths[i]);
        if (name[0] == '.' || !DirectoryExists(all.paths[i])) continue;
        if ((dirs[count] = malloc(strlen(name) + 1))) strcpy(dirs[count++], name);
    }
    UnloadDirectoryFiles(all);
    qsort(dirs, (size_t)count, sizeof *dirs, by_name);
    for (int i = 0; i < count; i++) {
        char p[PROJECT_PATH_MAX * 2];
        snprintf(p, sizeof p, "%s/%s/%s", cur, dirs[i], PROJECT_FILE);
        is_project[i] = FileExists(p);
    }
}

static void go_to(const char *path) {
    if (!path[0] || !DirectoryExists(path)) return;
    snprintf(cur, sizeof cur, "%s", path);
    size_t n = strlen(cur);
    while (n > 1 && (cur[n - 1] == '/' || cur[n - 1] == '\\')) cur[--n] = '\0';
    list_dir();
}

static const char *home(void) {
    const char *h = getenv("HOME");
    if (!h) h = getenv("USERPROFILE");
    return h ? h : ".";
}

void FolderPicker_Open(const char *t, char *out, size_t cap) {
    snprintf(title, sizeof title, "%s", t);
    target = out;
    target_cap = cap;
    open = true;
    cur[0] = '\0';
    if (out[0] && DirectoryExists(out)) go_to(out);
    if (!cur[0]) {
        char projects[PROJECT_PATH_MAX];
        snprintf(projects, sizeof projects, "%s/Projects", home());
        go_to(DirectoryExists(projects) ? projects : home());
    }
}

bool FolderPicker_IsOpen(void) { return open; }
const char *FolderPicker_Title(void) { return title; }
const char *FolderPicker_Current(void) { return cur; }
int  FolderPicker_Count(void) { return count; }
const char *FolderPicker_Name(int i) { return i >= 0 && i < count ? dirs[i] : ""; }
bool FolderPicker_IsProject(int i) { return i >= 0 && i < count && is_project[i]; }
void FolderPicker_Enter(int i) {
    if (i < 0 || i >= count) return;
    char p[PROJECT_PATH_MAX * 2];
    snprintf(p, sizeof p, "%s/%s", cur, dirs[i]);
    go_to(p);
}
void FolderPicker_Up(void) {
    char parent[PROJECT_PATH_MAX];
    snprintf(parent, sizeof parent, "%s", GetPrevDirectoryPath(cur));
    go_to(parent);
}
void FolderPicker_Home(void) { go_to(home()); }
void FolderPicker_Close(bool select) {
    if (select && target) snprintf(target, target_cap, "%s", cur);
    open = false;
}

void FolderPicker_Draw(void) {
    if (!open) return;
    DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(), Fade(BLACK, 0.5f));
    float W = 640, H = 480;
    Rectangle r = { (GetScreenWidth() - W) / 2, (GetScreenHeight() - H) / 2, W, H };
    GuiPanel(r, title);
    float x = r.x + 12, y = r.y + 34, w = W - 24;
    if (GuiButton((Rectangle){ x, y, 60, ROW_H }, "Up")) FolderPicker_Up();
    if (GuiButton((Rectangle){ x + 66, y, 70, ROW_H }, "Home")) FolderPicker_Home();
    Ed_TextIn(cur, (Rectangle){ x + 146, y, w - 146, ROW_H }, Ed_Color(TEXT_COLOR_NORMAL));
    y += ROW_H + 8;

    Rectangle list = { x, y, w, H - (y - r.y) - ROW_H - 24 };
    DrawRectangleLinesEx(list, 1, Ed_Color(BORDER_COLOR_NORMAL));
    int rows = (int)((list.height - 8) / ROW_H);
    if (CheckCollisionPointRec(GetMousePosition(), list)) scroll -= (int)GetMouseWheelMove() * 3;
    if (scroll > count - rows) scroll = count - rows;
    if (scroll < 0) scroll = 0;
    char picked[PROJECT_PATH_MAX * 2] = "";
    for (int i = scroll; i < count && i < scroll + rows; i++) {
        char label[300];
        snprintf(label, sizeof label, "%s%s", dirs[i], is_project[i] ? "   (project)" : "");
        Rectangle row = { list.x + 4, list.y + 4 + (float)(i - scroll) * ROW_H, list.width - 8, ROW_H - 2 };
        if (GuiButton(row, label)) snprintf(picked, sizeof picked, "%s/%s", cur, dirs[i]);
    }
    if (!count) Ed_TextIn("(no folders here)", (Rectangle){ list.x + 8, list.y + 4, list.width, ROW_H }, Ed_Color(TEXT_COLOR_DISABLED));
    if (picked[0]) go_to(picked);                       // a click opens the folder

    float by = r.y + H - ROW_H - 12;
    if (GuiButton((Rectangle){ r.x + W - 252, by, 120, ROW_H }, "Select this folder")) FolderPicker_Close(true);
    if (GuiButton((Rectangle){ r.x + W - 126, by, 114, ROW_H }, "Cancel") || IsKeyPressed(KEY_ESCAPE)) FolderPicker_Close(false);
}
