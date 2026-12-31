// Native add-ons on disk: their addon.json and their libraries (addon_loader.h)
#include "addons/addon_loader.h"
#include "engine/vfs.h"
#include "cJSON.h"
#include <raylib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
    #define WIN32_LEAN_AND_MEAN
    #define NOGDI
    #define NOUSER
    #include <windows.h>
    #undef near
    #undef far
    static void *lib_open(const char *p)            { return (void *)LoadLibraryA(p); }
    static void *lib_sym(void *h, const char *s)    { return (void *)GetProcAddress((HMODULE)h, s); }
    static void  lib_close(void *h)                 { FreeLibrary((HMODULE)h); }
    static const char *lib_error(void)              { return "LoadLibrary failed"; }
#else
    #include <dlfcn.h>
    static void *lib_open(const char *p)            { return dlopen(p, RTLD_NOW | RTLD_LOCAL); }
    static void *lib_sym(void *h, const char *s)    { return dlsym(h, s); }
    static void  lib_close(void *h)                 { dlclose(h); }
    static const char *lib_error(void)              { const char *e = dlerror(); return e ? e : "unknown"; }
#endif

const char *AddonLoader_LibrarySuffix(void) {
#if defined(_WIN32)
    return ".dll";
#else
    return ".so";
#endif
}

static void copy_str(char *dst, size_t size, const cJSON *j, const char *key) {
    const char *s = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(j, key));
    snprintf(dst, size, "%s", s ? s : "");
}

static bool valid_id(const char *id) {
    if (!id[0] || id[0] == '.') return false;                   // not "." or "..": the id names a folder
    for (const char *p = id; *p; p++)
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '_' || *p == '.' || *p == '-'))
            return false;
    return true;
}

bool AddonLoader_ReadManifest(const char *folder, AddonManifest *out, char *why, size_t why_size) {
    char dummy[8];
    if (!why) { why = dummy; why_size = sizeof dummy; }
    why[0] = '\0';
    memset(out, 0, sizeof *out);
    char path[600];
    snprintf(path, sizeof path, "%s/addon.json", folder);
    cJSON *j = VirtualFiles_LoadJSON(path);
    if (!j) { snprintf(why, why_size, "no readable addon.json in %s", folder); return false; }
    copy_str(out->id, sizeof out->id, j, "id");
    copy_str(out->name, sizeof out->name, j, "name");
    copy_str(out->version, sizeof out->version, j, "version");
    copy_str(out->description, sizeof out->description, j, "description");
    char lib[256], script[256];
    copy_str(lib, sizeof lib, j, "library");
    copy_str(script, sizeof script, j, "script");
    cJSON_Delete(j);
    snprintf(out->folder, sizeof out->folder, "%s", folder);
    if (!valid_id(out->id)) { snprintf(why, why_size, "%s: addon.json has no id (letters, digits, _ . -)", folder); return false; }
    if (!out->name[0]) snprintf(out->name, sizeof out->name, "%s", out->id);
    if (lib[0] && !strchr(lib, '/') && !strchr(lib, '\\') && !strstr(lib, ".."))
        snprintf(out->library, sizeof out->library, "%s/%s%s", folder, lib, AddonLoader_LibrarySuffix());
    // a script path may go into subfolders of the add-on's own folder, never out of it
    if (script[0] && script[0] != '/' && script[0] != '.' && !strchr(script, '\\') && !strchr(script, ':') && !strstr(script, ".."))
        snprintf(out->script, sizeof out->script, "%s/%s", folder, script);
    return true;
}

static int by_folder(const void *a, const void *b) { return strcmp(((const AddonManifest *)a)->folder, ((const AddonManifest *)b)->folder); }

int AddonLoader_Find(const char *root, AddonManifest *out, int max) {
    if (!root || !DirectoryExists(root)) return 0;
    FilePathList list = LoadDirectoryFiles(root);
    int n = 0;
    for (unsigned i = 0; i < list.count && n < max; i++) {
        if (IsPathFile(list.paths[i])) continue;
        if (AddonLoader_ReadManifest(list.paths[i], &out[n], NULL, 0)) n++;
    }
    UnloadDirectoryFiles(list);
    qsort(out, (size_t)n, sizeof *out, by_folder);
    return n;
}

const AddonInfo *AddonLoader_Load(const AddonManifest *m, void **handle, char *why, size_t why_size) {
    char dummy[8];
    if (!why) { why = dummy; why_size = sizeof dummy; }
    why[0] = '\0';
    *handle = NULL;
    if (!m->library[0]) { snprintf(why, why_size, "addon.json names no library"); return NULL; }
    if (!FileExists(m->library)) { snprintf(why, why_size, "no %s (build it first)", GetFileName(m->library)); return NULL; }
    void *h = lib_open(m->library);
    if (!h) { snprintf(why, why_size, "cannot load %s: %s", GetFileName(m->library), lib_error()); return NULL; }
    AddonEntryFn entry = (AddonEntryFn)lib_sym(h, EB_ADDON_ENTRY_SYMBOL);
    const AddonInfo *info = entry ? entry() : NULL;
    if (!info) {
        snprintf(why, why_size, "%s has no %s()", GetFileName(m->library), EB_ADDON_ENTRY_SYMBOL);
        lib_close(h);
        return NULL;
    }
    if (info->api_version != EB_ADDON_API_VERSION) {
        snprintf(why, why_size, "built for add-on API %d, this editor has %d: rebuild it", info->api_version, EB_ADDON_API_VERSION);
        lib_close(h);
        return NULL;
    }
    if (!info->id || strcmp(info->id, m->id) != 0 || !info->init) {
        snprintf(why, why_size, "its id (%s) is not addon.json's (%s), or it has no init", info->id ? info->id : "none", m->id);
        lib_close(h);
        return NULL;
    }
    *handle = h;
    return info;
}

void AddonLoader_Unload(void *handle) { if (handle) lib_close(handle); }
