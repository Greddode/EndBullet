#include "engine/vfs.h"
#include "fbx_model.h"
#include "engine/pack.h"
#include "engine/bjson.h"
#include "engine/log.h"
#include "path_util.h"
#include "cJSON.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#include <process.h>
#define rmdir  _rmdir
#define getpid _getpid
#else
#include <unistd.h>
#endif

// ---------- Disk ----------

static unsigned char *disk_read(const char *path, size_t *size) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    unsigned char *buf = NULL;
    long n = -1;
    if (fseek(f, 0, SEEK_END) == 0) n = ftell(f);
    if (n >= 0 && n < INT_MAX && fseek(f, 0, SEEK_SET) == 0 && (buf = MemAlloc((unsigned int)n + 1))) {
        if (fread(buf, 1, (size_t)n, f) != (size_t)n) { MemFree(buf); buf = NULL; }
        else { buf[n] = '\0'; if (size) *size = (size_t)n; }
    }
    fclose(f);
    return buf;
}

// ---------- Reading ----------

unsigned char *Vfs_ReadFile(const char *path, size_t *size) {
    if (size) *size = 0;
    if (!path || !path[0]) return NULL;
    if (Pack_MountedCount() && Pack_MountedHas(path, NULL)) return Pack_MountedRead(path, size);
    return disk_read(path, size);
}

char *Vfs_ReadText(const char *path) { return (char *)Vfs_ReadFile(path, NULL); }

void Vfs_Free(void *data) { if (data) MemFree(data); }

bool Vfs_IsPacked(const char *path) {
    return path && Pack_MountedCount() && Pack_MountedHas(path, NULL);
}

bool Vfs_Exists(const char *path) {
    if (!path || !path[0]) return false;
    return Vfs_IsPacked(path) || (FileExists(path) && !DirectoryExists(path));
}

long Vfs_ModTime(const char *path) {
    if (Vfs_IsPacked(path)) return Pack_MountedTime(path);
    return path && FileExists(path) ? GetFileModTime(path) : 0;
}

long long Vfs_FileSize(const char *path) {
    uint64_t n;
    if (path && Pack_MountedCount() && Pack_MountedHas(path, &n)) return (long long)n;
    if (!path || !FileExists(path) || DirectoryExists(path)) return -1;
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    long size = -1;
    if (fseek(f, 0, SEEK_END) == 0) size = ftell(f);
    fclose(f);
    return size;
}

cJSON *Vfs_LoadJSON(const char *path) {
    size_t n = 0;
    unsigned char *data = Vfs_ReadFile(path, &n);
    if (!data) { Log_Error("Cannot read %s", path ? path : "(null)"); return NULL; }
    cJSON *json = BJson_Parse(data, n);
    if (!json) Log_Error("%s is not valid JSON%s", path, BJson_Is(data, n) ? " (binary form damaged)" : "");
    Vfs_Free(data);
    return json;
}

// ---------- raylib ----------

static unsigned char *load_data_cb(const char *path, int *size) {
    size_t n = 0;
    *size = 0;
    unsigned char *d = Vfs_ReadFile(path, &n);
    if (!d) { TraceLog(LOG_WARNING, "FILEIO: [%s] Failed to open file", path ? path : "(null)"); return NULL; }
    if (n > INT_MAX) { Vfs_Free(d); return NULL; }
    *size = (int)n;
    return d;
}

static char *load_text_cb(const char *path) {
    char *t = Vfs_ReadText(path);
    if (!t) TraceLog(LOG_WARNING, "FILEIO: [%s] Failed to open text file", path ? path : "(null)");
    return t;
}

void Vfs_InstallRaylibCallbacks(void) {
    SetLoadFileDataCallback(load_data_cb);
    SetLoadFileTextCallback(load_text_cb);
}

void Vfs_RemoveRaylibCallbacks(void) {
    SetLoadFileDataCallback(NULL);
    SetLoadFileTextCallback(NULL);
}

// ---------- .obj from a pack ----------

// raylib's OBJ loader opens the .mtl (and the textures it names) itself, relative to the
// .obj's folder on disk. So: copy the .obj, its .mtl and those textures to a temporary
// folder, load from there, and delete the copies (the model is on the GPU by then).

typedef struct {
    char root[PATH_UTIL_MAX];
    char made[64][PATH_UTIL_MAX];      // files and folders made, deleted in reverse order
    int  count;
} TempTree;

static bool temp_put(TempTree *t, const char *rel, const unsigned char *data, size_t size) {
    char clean[PATH_UTIL_MAX], full[PATH_UTIL_MAX];
    if (!Path_PackName(rel, clean, sizeof clean)) return false;
    if (strlen(t->root) + strlen(clean) + 2 > sizeof full) return false;
    // its folders, outermost first
    for (char *s = strchr(clean, '/'); s; s = strchr(s + 1, '/')) {
        *s = '\0';
        memcpy(full, t->root, strlen(t->root));
        full[strlen(t->root)] = '/';
        strcpy(full + strlen(t->root) + 1, clean);
        if (!DirectoryExists(full) && MakeDirectory(full) == 0 && t->count < 64)
            strcpy(t->made[t->count++], full);
        *s = '/';
    }
    if (t->count >= 64) return false;
    memcpy(full, t->root, strlen(t->root));
    full[strlen(t->root)] = '/';
    strcpy(full + strlen(t->root) + 1, clean);
    FILE *f = fopen(full, "wb");
    if (!f) return false;
    bool ok = fwrite(data, 1, size, f) == size;
    ok = fclose(f) == 0 && ok;
    strcpy(t->made[t->count++], full);
    return ok;
}

// Copies the file 'rel' (relative to the folder 'dir' the .obj is in) into the tree.
static bool temp_copy(TempTree *t, const char *dir, const char *rel) {
    char clean[PATH_UTIL_MAX], src[PATH_UTIL_MAX * 2];
    if (!Path_PackName(rel, clean, sizeof clean)) return false;
    snprintf(src, sizeof src, "%s/%s", dir, clean);
    size_t n = 0;
    unsigned char *d = Vfs_ReadFile(src, &n);
    if (!d) return false;
    bool ok = temp_put(t, clean, d, n);
    Vfs_Free(d);
    return ok;
}

static void temp_remove(TempTree *t) {
    for (int i = t->count - 1; i >= 0; i--)
        if (remove(t->made[i]) != 0) rmdir(t->made[i]);
    rmdir(t->root);
}

// The rest of a line after a keyword, trimmed: the last word (options may come first).
static void line_last_word(const char *s, char *out, size_t cap) {
    size_t n = strcspn(s, "\r\n");
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t')) n--;
    size_t b = n;
    while (b && s[b - 1] != ' ' && s[b - 1] != '\t') b--;
    size_t len = n - b < cap - 1 ? n - b : cap - 1;
    memcpy(out, s + b, len);
    out[len] = '\0';
}

static bool starts_word(const char *line, const char *word) {
    size_t n = strlen(word);
    return strncmp(line, word, n) == 0 && (line[n] == ' ' || line[n] == '\t');
}

static Model load_packed_obj(const char *path) {
    static int serial;
    TempTree t = { 0 };
    const char *base = getenv("TMPDIR");
    if (!base || !base[0]) base = getenv("TEMP");
    if (!base || !base[0]) base = getenv("TMP");
#ifdef _WIN32
    if (!base || !base[0]) base = ".";
#else
    if (!base || !base[0]) base = "/tmp";
#endif
    snprintf(t.root, sizeof t.root, "%s/ebe-obj-%d-%d", base, (int)getpid(), ++serial);
    Model m = { 0 };
    if (MakeDirectory(t.root) != 0) {
        Log_Error("Vfs: cannot make a temporary folder for %s; its materials are left out", path);
        return LoadModel(path);
    }
    char dir[PATH_UTIL_MAX], name[256], word[PATH_UTIL_MAX];
    Path_Parent(path, dir, sizeof dir);
    snprintf(name, sizeof name, "%s", GetFileName(path));
    size_t n = 0;
    unsigned char *obj = Vfs_ReadFile(path, &n);
    if (obj && temp_put(&t, name, obj, n)) {
        for (const char *line = (const char *)obj; line; line = strchr(line, '\n'), line = line ? line + 1 : NULL) {
            while (*line == ' ' || *line == '\t') line++;
            if (!starts_word(line, "mtllib")) continue;
            line_last_word(line + 6, word, sizeof word);
            char mtl_path[PATH_UTIL_MAX * 2];
            snprintf(mtl_path, sizeof mtl_path, "%s/%s", dir, word);
            if (!temp_copy(&t, dir, word)) continue;
            char *mtl = Vfs_ReadText(mtl_path);
            for (const char *ml = mtl; ml; ml = strchr(ml, '\n'), ml = ml ? ml + 1 : NULL) {
                while (*ml == ' ' || *ml == '\t') ml++;
                static const char *maps[] = { "map_Ka", "map_Kd", "map_Ks", "map_Ke", "map_Ns", "map_d",
                                              "map_bump", "map_Bump", "bump", "disp", "norm", "map_Pr", "map_Pm" };
                for (size_t k = 0; k < sizeof maps / sizeof *maps; k++) {
                    if (!starts_word(ml, maps[k])) continue;
                    line_last_word(ml + strlen(maps[k]), word, sizeof word);
                    temp_copy(&t, dir, word);
                    break;
                }
            }
            Vfs_Free(mtl);
        }
        char tmp_obj[PATH_UTIL_MAX * 2];
        snprintf(tmp_obj, sizeof tmp_obj, "%s/%s", t.root, name);
        m = LoadModel(tmp_obj);
    } else {
        m = LoadModel(path);
    }
    Vfs_Free(obj);
    temp_remove(&t);
    return m;
}

ModelAnimation *Vfs_LoadModelAnimations(const char *path, int *count) {
    *count = 0;
    if (!path) return NULL;
    if (IsFileExtension(path, ".fbx")) return FbxModel_LoadAnimations(path, count);
    if (!IsFileExtension(path, ".glb;.gltf;.iqm;.m3d")) return NULL;
    return LoadModelAnimations(path, count);
}

Model Vfs_LoadModel(const char *path) {
    if (path && IsFileExtension(path, ".fbx")) return FbxModel_Load(path);    // raylib reads no FBX
    if (path && IsFileExtension(path, ".obj") && Vfs_IsPacked(path)) return load_packed_obj(path);
    return LoadModel(path);
}
