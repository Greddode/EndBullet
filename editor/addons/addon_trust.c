// Allowed add-ons (addon_trust.h)
#include "addons/addon_trust.h"
#include "addons/addon_pack.h"
#include "engine/config.h"
#include <raylib.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static char file[512];
static Config cfg;
static bool loaded;

#define FNV_START 0xcbf29ce484222325ull
static uint64_t fnv(const void *data, size_t n, uint64_t h) {
    const unsigned char *p = data;
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 0x100000001b3ull; }
    return h;
}

void AddonTrust_SetFile(const char *path) {
    snprintf(file, sizeof file, "%s", path ? path : "");
    loaded = false;
}

static void load(void) {
    if (loaded) return;
    loaded = true;
    Config_Clear(&cfg);
    if (file[0]) Config_Load(&cfg, file);
}

static void key_for(const char *id, char key[CONFIG_KEY_MAX]) {
    snprintf(key, CONFIG_KEY_MAX, "t%016llx", (unsigned long long)fnv(id, strlen(id), FNV_START));
}

bool AddonTrust_Hash(const char *folder, char out[ADDON_HASH_LEN]) {
    if (!DirectoryExists(folder)) return false;
    static char files[ADDON_PACK_MAX_FILES][256];
    int n = AddonPack_ListFiles(folder, files, ADDON_PACK_MAX_FILES);
    uint64_t h = FNV_START;
    for (int i = 0; i < n; i++) {
        char path[1024];
        snprintf(path, sizeof path, "%s/%.255s", folder, files[i]);
        int size = 0;
        unsigned char *data = LoadFileData(path, &size);
        if (!data && FileExists(path)) return false;
        h = fnv(files[i], strlen(files[i]) + 1, h);
        h = fnv(&size, sizeof size, h);
        if (data) h = fnv(data, (size_t)size, h);
        UnloadFileData(data);
    }
    snprintf(out, ADDON_HASH_LEN, "%016llx", (unsigned long long)h);
    return true;
}

bool AddonTrust_Is(const char *id, const char *hash) {
    load();
    char key[CONFIG_KEY_MAX];
    key_for(id, key);
    char want[128];
    snprintf(want, sizeof want, "%s %s", hash, id);
    return hash && hash[0] && strcmp(Config_Get(&cfg, key, ""), want) == 0;
}

static void save(void) {
    if (file[0]) Config_Save(&cfg, file, "EndBullet Editor: add-ons you allowed to run (id and a hash of their files). Delete a line to ask again.");
}

void AddonTrust_Grant(const char *id, const char *hash) {
    load();
    char key[CONFIG_KEY_MAX], value[128];
    key_for(id, key);
    snprintf(value, sizeof value, "%s %s", hash, id);
    Config_Set(&cfg, key, value);
    save();
}

void AddonTrust_Revoke(const char *id) {
    load();
    char key[CONFIG_KEY_MAX];
    key_for(id, key);
    Config_Set(&cfg, key, "");
    save();
}
