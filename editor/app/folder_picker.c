#include "app/folder_picker.h"
#include "app/editor.h"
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
static int    count;

static int by_name(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static void list_dir(void) {
    for (int i = 0; i < count; i++) free(dirs[i]);
    count = 0;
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
    if (!path[0] || strlen(path) >= sizeof cur || !DirectoryExists(path)) return;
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
