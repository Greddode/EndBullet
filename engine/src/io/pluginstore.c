// The plugin store's installed folder, the list of plugins and the downloads' state (engine/pluginstore.h).
#include "engine/pluginstore.h"
#include "engine/version.h"
#include "engine/log.h"
#include "engine/savefile.h"
#include "engine/project.h"
#include "engine/script_language.h"
#include "cJSON.h"
#include "raylib.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif
#ifdef _WIN32
#define remove_dir _rmdir
#include <direct.h>
#else
#define remove_dir rmdir
#endif

static void copy(char *dst, size_t n, const char *src) { snprintf(dst, n, "%s", src ? src : ""); }
static bool safe_id(const char *id) {
    if (!id || !id[0] || strlen(id) > 47) return false;
    for (const char *c = id; *c; c++) if (!((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '-' || *c == '_')) return false;
    return true;
}

const char *PluginStore_Platform(void) {
#ifdef _WIN32
    return "windows-x64";
#else
    return "linux-x86_64";
#endif
}

static const char *data_dir(void) {
    static char dir[900];
    dir[0] = 0;
#ifdef _WIN32
    const char *base = getenv("LOCALAPPDATA");
    if (base && base[0]) snprintf(dir, sizeof dir, "%s/EndBullet", base);
#else
    const char *data = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
    if (data && data[0]) snprintf(dir, sizeof dir, "%s/endbullet", data);
    else if (home && home[0]) snprintf(dir, sizeof dir, "%s/.local/share/endbullet", home);
#endif
    return dir;
}

const char *PluginStore_Folder(void) {
    static char dir[1000];
    const char *over = getenv("EB_PLUGINS");           // for tests, and for a person who keeps them elsewhere
    if (over && over[0]) { copy(dir, sizeof dir, over); return dir; }
    dir[0] = 0;
    if (data_dir()[0]) snprintf(dir, sizeof dir, "%s/plugins", data_dir());
    return dir;
}

const char *PluginStore_ListAddress(void) {
    const char *over = getenv("EB_STORE_LIST");
    return over && over[0] ? over : "https://github.com/Greddode/EndBullet/releases/latest/download/store.json";
}

const char *PluginStore_ListFile(void) {
    static char path[1100];
    snprintf(path, sizeof path, "%s/.store/store.json", PluginStore_Folder());
    return path;
}

// ---------- The list ----------

static const char *str_of(const cJSON *o, const char *key) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    return cJSON_IsString(v) ? v->valuestring : "";
}

static void resolve(char *out, size_t n, const char *url, const char *list_address) {
    if (!url[0] || strstr(url, "://") || !list_address || !list_address[0]) { copy(out, n, url); return; }
    char base[600];
    copy(base, sizeof base, list_address);
    char *slash = strrchr(base, '/');
    if (slash) slash[1] = 0;
    snprintf(out, n, "%s%s", base, url);
}

int PluginStore_ParseList(const char *json, const char *list_address, StorePlugin *out, int max) {
    cJSON *doc = json ? cJSON_Parse(json) : NULL;
    const cJSON *plugins = cJSON_GetObjectItemCaseSensitive(doc, "plugins");
    if (!cJSON_IsArray(plugins) || (int)cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(doc, "format")) != 1) { cJSON_Delete(doc); return -1; }
    char engine[16];
    snprintf(engine, sizeof engine, "%d.%d", EB_VERSION_MAJOR, EB_VERSION_MINOR);
    int n = 0;
    const cJSON *p;
    cJSON_ArrayForEach(p, plugins) {
        if (n >= max) break;
        const char *id = str_of(p, "id");
        if (!safe_id(id)) continue;
        if (str_of(p, "engine")[0] && strcmp(str_of(p, "engine"), engine) != 0) continue;     // made for another engine version
        StorePlugin *s = &out[n];
        memset(s, 0, sizeof *s);
        copy(s->id, sizeof s->id, id);
        copy(s->name, sizeof s->name, str_of(p, "name")[0] ? str_of(p, "name") : id);
        copy(s->kind, sizeof s->kind, str_of(p, "kind"));
        copy(s->category, sizeof s->category, str_of(p, "category")[0] ? str_of(p, "category") : "Other");
        copy(s->version, sizeof s->version, str_of(p, "version"));
        copy(s->engine, sizeof s->engine, str_of(p, "engine"));
        copy(s->description, sizeof s->description, str_of(p, "description"));
        const cJSON *needs = cJSON_GetObjectItemCaseSensitive(p, "needs"), *nd;
        cJSON_ArrayForEach(nd, needs) if (cJSON_IsString(nd) && safe_id(nd->valuestring)) {
            size_t len = strlen(s->needs);
            snprintf(s->needs + len, sizeof s->needs - len, "%s%s", len ? " " : "", nd->valuestring);
        }
        const cJSON *pkg = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(p, "packages"), PluginStore_Platform());
        if (!pkg) pkg = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(p, "packages"), "any");
        if (pkg) {
            resolve(s->url, sizeof s->url, str_of(pkg, "url"), list_address);
            copy(s->sha256, sizeof s->sha256, str_of(pkg, "sha256"));
            s->size = (uint64_t)cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(pkg, "size"));
        }
        n++;
    }
    cJSON_Delete(doc);
    return n;
}

int PluginStore_Load(StorePlugin *out, int max) {
    char *text = FileExists(PluginStore_ListFile()) ? LoadFileText(PluginStore_ListFile()) : NULL;
    if (!text) return 0;
    char address[600];
    char *addr_file = FileExists(TextFormat("%s/.store/address.txt", PluginStore_Folder())) ? LoadFileText(TextFormat("%s/.store/address.txt", PluginStore_Folder())) : NULL;
    copy(address, sizeof address, addr_file);
    if (addr_file) UnloadFileText(addr_file);
    for (char *c = address; *c; c++) if (*c == '\n' || *c == '\r') *c = 0;
    int n = PluginStore_ParseList(text, address, out, max);
    UnloadFileText(text);
    return n < 0 ? 0 : n;
}

// ---------- What is installed ----------

bool PluginStore_Installed(const char *id, char *version, size_t size) {
    if (!safe_id(id)) return false;
    char *text = FileExists(TextFormat("%s/%s/plugin.json", PluginStore_Folder(), id)) ? LoadFileText(TextFormat("%s/%s/plugin.json", PluginStore_Folder(), id)) : NULL;
    if (!text) return false;
    cJSON *doc = cJSON_Parse(text);
    UnloadFileText(text);
    if (!cJSON_IsObject(doc)) { cJSON_Delete(doc); return false; }
    if (version && size) copy(version, size, str_of(doc, "version"));
    cJSON_Delete(doc);
    return true;
}

const char *PluginStore_FindFile(const char *id, const char *file) {
    static char path[1300];
    path[0] = 0;
    if (!safe_id(id) || !file || strstr(file, "..") || file[0] == '/' || file[0] == '\\') return path;
    snprintf(path, sizeof path, "%s/%s/%s", PluginStore_Folder(), id, file);
    if (!FileExists(path)) path[0] = 0;
    return path;
}

bool PluginStore_Remove(const char *id) {
    if (!safe_id(id) || !PluginStore_Installed(id, NULL, 0)) return false;
    const char *dir = TextFormat("%s/%s", PluginStore_Folder(), id);
    FilePathList all = LoadDirectoryFilesEx(dir, "*.*", true);
    for (int pass = 0; pass < 2; pass++)                       // files, then folders, deepest first
        for (int i = (int)all.count - 1; i >= 0; i--) {
            if (pass == 0 && !IsPathFile(all.paths[i])) continue;
            if (pass == 1 && IsPathFile(all.paths[i])) continue;
            if (pass == 0) remove(all.paths[i]); else remove_dir(all.paths[i]);
        }
    UnloadDirectoryFiles(all);
    remove_dir(dir);
    return !DirectoryExists(dir);
}

int PluginStore_Changes(void) {
    static int count;
    static long stamp = -1;
    long now = 0;
    FilePathList l = { 0 };
    if (DirectoryExists(PluginStore_Folder())) l = LoadDirectoryFiles(PluginStore_Folder());   // no folder yet: nothing installed, and no warning each frame
    for (unsigned i = 0; i < l.count; i++) {
        if (GetFileName(l.paths[i])[0] == '.') continue;
        now += GetFileModTime(TextFormat("%s/plugin.json", l.paths[i])) + (long)i * 7;
    }
    now += (long)l.count;
    UnloadDirectoryFiles(l);
    if (stamp >= 0 && now != stamp) count++;
    stamp = now;
    return count;
}

// ---------- Downloads ----------

static const char *scripts_dir(void) {
    static char dir[1100];
    const char *over = getenv("EB_STORE_SCRIPTS");
    const char *tries[] = { over, TextFormat("%stools", GetApplicationDirectory()), TextFormat("%s../tools", GetApplicationDirectory()) };
    for (int i = 0; i < 3; i++) {
        if (!tries[i] || !tries[i][0]) continue;
#ifdef _WIN32
        const char *file = "get-plugin.ps1";
#else
        const char *file = "get-plugin.sh";
#endif
        if (FileExists(TextFormat("%s/%s", tries[i], file))) { copy(dir, sizeof dir, tries[i]); return dir; }
    }
    return "";
}

static bool start(const char *id, const char *url, const char *sha) {
    const char *scripts = scripts_dir();
    if (!scripts[0] || !PluginStore_Folder()[0]) { Log_Error("Plugin store: the download script is missing (tools/get-plugin next to the editor)"); return false; }
    if (strpbrk(url, "'\"`$\\ \n") || strpbrk(sha, "'\"`$\\ \n") || strpbrk(scripts, "'\"`$\n")) return false;
    const char *folder = PluginStore_Folder();
    {   // "working" at once, so a window shows it before the script has started (and a wait does not see "nothing yet")
        const char *store = TextFormat("%s/.store", folder);
        SaveFile_MakeFolder(store);
        FILE *f = fopen(TextFormat("%s/%s.state", store, id), "wb");
        if (f) { fputs("working\nStarting\n", f); fclose(f); }
    }
#ifdef _WIN32
    char script[1200], f[1100], a[800], b[200], c[100];
    snprintf(script, sizeof script, "\"%s/get-plugin.ps1\"", scripts);
    snprintf(f, sizeof f, "\"%s\"", folder);
    snprintf(a, sizeof a, "\"%s\"", url); snprintf(b, sizeof b, "\"%s\"", id); snprintf(c, sizeof c, "\"%s\"", sha);
    const char *args[] = { "powershell.exe", "-NoProfile", "-WindowStyle", "Hidden", "-ExecutionPolicy", "Bypass", "-File", script,
                           "-Url", a, "-Id", b, "-Sha", c, "-Folder", f, NULL };
    return _spawnvp(_P_NOWAIT, args[0], args) != -1;
#else
    char cmd[3000];
    snprintf(cmd, sizeof cmd, "sh '%s/get-plugin.sh' '%s' '%s' '%s' '%s' >/dev/null 2>&1 &", scripts, url, id, sha, folder);
    return system(cmd) == 0;
#endif
}

bool PluginStore_Fetch(const StorePlugin *plugin) {
    if (!plugin) return start("list", PluginStore_ListAddress(), "-");
    if (!safe_id(plugin->id) || !plugin->url[0]) return false;
    return start(plugin->id, plugin->url, plugin->sha256);
}

StoreState PluginStore_State(const char *id, char *message, size_t size) {
    if (message && size) message[0] = 0;
    if (id && strcmp(id, "list") != 0 && !safe_id(id)) return STORE_IDLE;
    const char *file = TextFormat("%s/.store/%s.state", PluginStore_Folder(), id ? id : "list");
    char *text = FileExists(file) ? LoadFileText(file) : NULL;
    if (!text) return STORE_IDLE;
    bool stale = strncmp(text, "working", 7) == 0 && time(NULL) - (time_t)GetFileModTime(file) > 600;      // the script died
    StoreState st = stale ? STORE_FAILED : strncmp(text, "working", 7) == 0 ? STORE_WORKING : strncmp(text, "done", 4) == 0 ? STORE_DONE : strncmp(text, "failed", 6) == 0 ? STORE_FAILED : STORE_IDLE;
    const char *nl = stale ? "\nInterrupted: try again" : strchr(text, '\n');
    if (nl && message && size) { copy(message, size, nl + 1); char *e = strchr(message, '\n'); if (e) *e = 0; }
    UnloadFileText(text);
    return st;
}

// ---------- What a project needs ----------

static bool has_file_with(const char *dir, const char *extensions, int depth) {
    FilePathList list = LoadDirectoryFiles(dir);
    bool found = false;
    for (unsigned i = 0; i < list.count && !found; i++) {
        const char *path = list.paths[i];
        const char *name = GetFileName(path);
        if (name[0] == '.') continue;
        if (DirectoryExists(path)) {
            if (depth < 10 && strcmp(name, "export") != 0 && strcmp(name, "build") != 0 && strcmp(name, "node_modules") != 0) found = has_file_with(path, extensions, depth + 1);
        } else if (IsFileExtension(path, extensions)) found = true;
    }
    UnloadDirectoryFiles(list);
    return found;
}

int PluginStore_Missing(const Project *project, char ids[][48], int max) {
    int n = 0;
    if (!project || !project->root[0]) return 0;
    const ScriptRuntime *js = Script_RuntimeOf("a.js"), *py = Script_RuntimeOf("a.py");
    if (js && n < max && !Script_RuntimeLibrary(js)[0] && has_file_with(project->root, ".js;.mjs", 0)) copy(ids[n++], 48, "javascript");
    if (py && n < max && !Script_RuntimeLibrary(py)[0] && has_file_with(project->root, ".py", 0)) copy(ids[n++], 48, "python");
    return n;
}

// ---------- A package file downloaded by hand ----------

bool PluginStore_InstallFile(const char *path) {
    const char *name = GetFileName(path ? path : "");
    const char *prefix = "EndBullet-plugin-";
    if (!path || strncmp(name, prefix, strlen(prefix)) != 0 || !FileExists(path)) return false;
    char id[48];
    copy(id, sizeof id, name + strlen(prefix));
    // the id ends where the version starts: "-" and a digit
    for (char *c = id; *c; c++) if (*c == '-' && c[1] >= '0' && c[1] <= '9') { *c = 0; break; }
    if (!safe_id(id) || strspn(id, "0123456789") == strlen(id)) return false;
    char full[1100], url[1200];
    snprintf(full, sizeof full, "%s", path);
    if (!IsPathFile(full)) return false;
    const char *abs = full[0] == '/' || (full[0] && full[1] == ':') ? full : TextFormat("%s/%s", GetWorkingDirectory(), full);
    for (char *c = (char *)abs; *c; c++) if (*c == '\\') *c = '/';
    snprintf(url, sizeof url, "file://%s%s", abs[0] == '/' ? "" : "/", abs);
    return start(id, url, "-");
}

bool PluginStore_Newer(const char *a, const char *b) {
    while (*a || *b) {
        long x = strtol(a, (char **)&a, 10), y = strtol(b, (char **)&b, 10);
        if (x != y) return x > y;
        if (*a == '.') a++; else if (*a) break;
        if (*b == '.') b++; else if (*b) break;
    }
    return false;
}

int PluginStore_ListAgeHours(void) {
    if (!FileExists(PluginStore_ListFile())) return -1;
    long age = (long)(time(NULL) - (time_t)GetFileModTime(PluginStore_ListFile()));
    return age < 0 ? 0 : (int)(age / 3600);
}
