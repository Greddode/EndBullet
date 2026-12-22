// Packing and unpacking add-ons (addon_pack.h)
#include "addons/addon_pack.h"
#include "addons/addon_loader.h"
#include "engine/savefile.h"
#include <raylib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
    #include <direct.h>
    #define remove_dir _rmdir
#else
    #include <unistd.h>
    #define remove_dir rmdir
#endif

static void fail(char *why, size_t n, const char *fmt, const char *a) {
    if (why && n) snprintf(why, n, fmt, a ? a : "");
}

static bool safe_path(const char *p) {
    if (!p[0] || p[0] == '/' || p[0] == '.' ) return false;     // also no hidden entries (.git, .incoming)
    for (const char *s = p; *s; s++) {
        if (*s == '\\' || *s == ':') return false;
        if ((s == p || s[-1] == '/') && s[0] == '.' && s[1] == '.' && (s[2] == '/' || s[2] == '\0')) return false;
        if (s[0] == '/' && s[1] == '/') return false;
    }
    return strlen(p) < 256;
}

static int by_path(const void *a, const void *b) { return strcmp((const char *)a, (const char *)b); }

static void walk(const char *root, const char *rel, char (*out)[256], int max, int *n) {
    char dir[1024];
    snprintf(dir, sizeof dir, rel[0] ? "%s/%s" : "%s%s", root, rel);
    if (!DirectoryExists(dir)) return;
    FilePathList list = LoadDirectoryFiles(dir);
    for (unsigned i = 0; i < list.count && *n < max; i++) {
        const char *name = GetFileName(list.paths[i]);
        char sub[256];
        snprintf(sub, sizeof sub, rel[0] ? "%s/%s" : "%s%s", rel, name);
        if (IsPathFile(list.paths[i])) snprintf(out[(*n)++], 256, "%s", sub);
        else walk(root, sub, out, max, n);
    }
    UnloadDirectoryFiles(list);
}

int AddonPack_ListFiles(const char *folder, char (*out)[256], int max) {
    int n = 0;
    walk(folder, "", out, max, &n);
    qsort(out, (size_t)n, 256, by_path);
    return n;
}

bool AddonPack_RemoveTree(const char *folder) {
    if (!DirectoryExists(folder)) return true;
    FilePathList list = LoadDirectoryFiles(folder);
    bool ok = true;
    for (unsigned i = 0; i < list.count; i++) {
        if (IsPathFile(list.paths[i])) ok = remove(list.paths[i]) == 0 && ok;
        else ok = AddonPack_RemoveTree(list.paths[i]) && ok;
    }
    UnloadDirectoryFiles(list);
    return remove_dir(folder) == 0 && ok;
}

bool AddonPack_Create(const char *folder, const char *out_file, char *why, size_t why_size) {
    AddonManifest m;
    if (!AddonLoader_ReadManifest(folder, &m, why, why_size)) return false;
    static char files[ADDON_PACK_MAX_FILES][256];
    int n = AddonPack_ListFiles(folder, files, ADDON_PACK_MAX_FILES);
    if (n == 0) { fail(why, why_size, "%s has no files", folder); return false; }
    FILE *f = fopen(out_file, "wb");
    if (!f) { fail(why, why_size, "cannot write %s", out_file); return false; }
    fputs("EBADDON1\n", f);
    long total = 0;
    bool ok = true;
    for (int i = 0; i < n && ok; i++) {
        if (!safe_path(files[i])) continue;                        // hidden files stay out
        char path[1024];
        snprintf(path, sizeof path, "%s/%.255s", folder, files[i]);
        int size = 0;
        unsigned char *data = LoadFileData(path, &size);
        if (!data && FileExists(path)) { ok = false; fail(why, why_size, "cannot read %s", files[i]); break; }
        total += size;
        if (total > ADDON_PACK_MAX_BYTES) { ok = false; fail(why, why_size, "%s", "the add-on is larger than 256 MB"); }
        else {
            fprintf(f, "%d %s\n", size, files[i]);
            if (size > 0 && fwrite(data, 1, (size_t)size, f) != (size_t)size) { ok = false; fail(why, why_size, "cannot write %s", out_file); }
            fputc('\n', f);
        }
        UnloadFileData(data);
    }
    fputs("end\n", f);
    if (fclose(f) != 0) ok = false;
    if (!ok) remove(out_file);
    return ok;
}

bool AddonPack_Install(const char *file, const char *addons_root, bool replace, char *id_out, char *why, size_t why_size) {
    FILE *f = fopen(file, "rb");
    if (!f) { fail(why, why_size, "cannot open %s", file); return false; }
    char line[600];
    if (!fgets(line, sizeof line, f) || strcmp(line, "EBADDON1\n") != 0) {
        fclose(f);
        fail(why, why_size, "%s is not an add-on package", file);
        return false;
    }
    SaveFile_MakeFolder(addons_root);
    char tmp[1024];
    snprintf(tmp, sizeof tmp, "%s/.incoming", addons_root);
    AddonPack_RemoveTree(tmp);
    SaveFile_MakeFolder(tmp);
    bool ok = true, ended = false;
    int count = 0;
    long total = 0;
    while (ok && fgets(line, sizeof line, f)) {
        if (strcmp(line, "end\n") == 0) { ended = true; break; }
        long size = 0;
        char path[300];
        if (sscanf(line, "%ld %299[^\n]", &size, path) != 2 || size < 0 || size > ADDON_PACK_MAX_BYTES || ++count > ADDON_PACK_MAX_FILES
            || (total += size) > ADDON_PACK_MAX_BYTES) { fail(why, why_size, "%s", "the package is damaged or too large"); ok = false; break; }
        if (!safe_path(path)) { fail(why, why_size, "the package has an unsafe path: %s", path); ok = false; break; }
        unsigned char *data = malloc(size > 0 ? (size_t)size : 1);
        if (!data || (size > 0 && fread(data, 1, (size_t)size, f) != (size_t)size) || fgetc(f) != '\n') {
            free(data);
            fail(why, why_size, "%s", "the package is damaged (cut short)");
            ok = false;
            break;
        }
        char dest[1400], dir[1400];
        snprintf(dest, sizeof dest, "%s/%s", tmp, path);
        snprintf(dir, sizeof dir, "%s", dest);
        char *slash = strrchr(dir, '/');
        if (slash) { *slash = '\0'; SaveFile_MakeFolder(dir); }
        FILE *o = fopen(dest, "wb");
        if (!o || (size > 0 && fwrite(data, 1, (size_t)size, o) != (size_t)size)) { fail(why, why_size, "cannot write %s", path); ok = false; }
        if (o) fclose(o);
        free(data);
    }
    fclose(f);
    if (ok && !ended) { fail(why, why_size, "%s", "the package is damaged (no end)"); ok = false; }
    AddonManifest m;
    if (ok && !AddonLoader_ReadManifest(tmp, &m, why, why_size)) ok = false;
    if (ok) {
        char dest[1024];
        snprintf(dest, sizeof dest, "%s/%s", addons_root, m.id);
        if (DirectoryExists(dest) && !replace) { fail(why, why_size, "%s is already installed", m.id); ok = false; }
        else if (!AddonPack_RemoveTree(dest) || rename(tmp, dest) != 0) { fail(why, why_size, "cannot replace %s", dest); ok = false; }
        else if (id_out) snprintf(id_out, 64, "%s", m.id);
    }
    if (!ok) AddonPack_RemoveTree(tmp);
    return ok;
}
