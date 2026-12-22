#ifndef ENGINE_TEST_FILES_H
#define ENGINE_TEST_FILES_H
// Small file helpers for the tests that write files (pack, export).
#include <raylib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "engine/savefile.h"
#ifdef _WIN32
#include <direct.h>
#define test_rmdir _rmdir
#else
#include <unistd.h>
#define test_rmdir rmdir
#endif

static void put_file(const char *path, const void *data, size_t n) {
    char dir[512];
    snprintf(dir, sizeof dir, "%s", path);
    char *slash = strrchr(dir, '/');
    if (slash) { *slash = '\0'; SaveFile_MakeFolder(dir); }
    FILE *f = fopen(path, "wb");
    if (!f) return;
    if (n) fwrite(data, 1, n, f);
    fclose(f);
}

static inline void put_text(const char *path, const char *text) { put_file(path, text, strlen(text)); }

static int by_length_desc(const void *a, const void *b) {
    size_t x = strlen(*(char *const *)a), y = strlen(*(char *const *)b);
    return x < y ? 1 : x > y ? -1 : 0;
}

// Deletes a folder and everything in it.
static void remove_tree(const char *dir) {
    if (!DirectoryExists(dir)) return;
    FilePathList all = LoadDirectoryFilesEx(dir, "*.*", true);      // files and folders
    if (all.count) qsort(all.paths, all.count, sizeof *all.paths, by_length_desc);  // children before parents
    for (unsigned i = 0; i < all.count; i++)
        if (remove(all.paths[i]) != 0) test_rmdir(all.paths[i]);
    UnloadDirectoryFiles(all);
    test_rmdir(dir);
}

#endif
