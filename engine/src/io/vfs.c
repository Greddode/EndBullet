#include "engine/vfs.h"
#include "assets/fbx_model.h"
#include "assets/obj_model.h"
#include "engine/pack.h"
#include "engine/bjson.h"
#include "engine/log.h"
#include "core/path_util.h"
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

unsigned char *VirtualFiles_ReadFile(const char *path, size_t *size) {
    if (size) *size = 0;
    if (!path || !path[0]) return NULL;
    if (Pack_MountedCount() && Pack_MountedHas(path, NULL)) return Pack_MountedRead(path, size);
    return disk_read(path, size);
}

char *VirtualFiles_ReadText(const char *path) { return (char *)VirtualFiles_ReadFile(path, NULL); }

void VirtualFiles_Free(void *data) { if (data) MemFree(data); }

bool VirtualFiles_IsPacked(const char *path) {
    return path && Pack_MountedCount() && Pack_MountedHas(path, NULL);
}

bool VirtualFiles_Exists(const char *path) {
    if (!path || !path[0]) return false;
    return VirtualFiles_IsPacked(path) || (FileExists(path) && !DirectoryExists(path));
}

long VirtualFiles_ModTime(const char *path) {
    if (VirtualFiles_IsPacked(path)) return Pack_MountedTime(path);
    return path && FileExists(path) ? GetFileModTime(path) : 0;
}

long long VirtualFiles_FileSize(const char *path) {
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

cJSON *VirtualFiles_LoadJSON(const char *path) {
    size_t n = 0;
    unsigned char *data = VirtualFiles_ReadFile(path, &n);
    if (!data) { Log_Error("Cannot read %s", path ? path : "(null)"); return NULL; }
    cJSON *json = BinaryJson_Parse(data, n);
    if (!json) Log_Error("%s is not valid JSON%s", path, BinaryJson_Is(data, n) ? " (binary form damaged)" : "");
    VirtualFiles_Free(data);
    return json;
}

// ---------- raylib ----------

static unsigned char *load_data_cb(const char *path, int *size) {
    size_t n = 0;
    *size = 0;
    unsigned char *d = VirtualFiles_ReadFile(path, &n);
    if (!d) { TraceLog(LOG_WARNING, "FILEIO: [%s] Failed to open file", path ? path : "(null)"); return NULL; }
    if (n > INT_MAX) { VirtualFiles_Free(d); return NULL; }
    *size = (int)n;
    return d;
}

static char *load_text_cb(const char *path) {
    char *t = VirtualFiles_ReadText(path);
    if (!t) TraceLog(LOG_WARNING, "FILEIO: [%s] Failed to open text file", path ? path : "(null)");
    return t;
}

void VirtualFiles_InstallRaylibCallbacks(void) {
    SetLoadFileDataCallback(load_data_cb);
    SetLoadFileTextCallback(load_text_cb);
}

void VirtualFiles_RemoveRaylibCallbacks(void) {
    SetLoadFileDataCallback(NULL);
    SetLoadFileTextCallback(NULL);
}

ModelAnimation *VirtualFiles_LoadModelAnimations(const char *path, int *count) {
    *count = 0;
    if (!path) return NULL;
    if (IsFileExtension(path, ".fbx")) return FbxModel_LoadAnimations(path, count);
    if (!IsFileExtension(path, ".glb;.gltf;.iqm;.m3d")) return NULL;
    return LoadModelAnimations(path, count);
}

Model VirtualFiles_LoadModel(const char *path) {
    if (path && IsFileExtension(path, ".fbx")) return FbxModel_Load(path);    // raylib reads no FBX
    if (path && IsFileExtension(path, ".obj")) return ObjModel_Load(path);    // see obj_model.h
    return LoadModel(path);
}
