#include "app/toolchains.h"
#include "engine/log.h"
#include "engine/version.h"
#include "raylib.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <process.h>
#define PATH_SEPARATOR ';'
#define EXE ".exe"
#else
#define PATH_SEPARATOR ':'
#define EXE ""
#endif

// Build tools (toolchains.h): finding them, and starting the download script.

static const struct {
    const char *name;
    const char *programs[4];         // any of these will do
    const char *folder;              // inside EndBullet's toolchains folder
} TOOLS[TOOL_COUNT] = {
    { "CMake",          { "cmake" },                      "cmake/bin" },
    { "C/C++ compiler", { "gcc", "clang", "cc", "cl" },   "llvm-mingw/bin" },
    { "Rust (cargo)",   { "cargo" },                      "rust/cargo/bin" },
};

const char *Toolchains_Name(Tool tool) { return TOOLS[tool].name; }

static bool is_file(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && (st.st_mode & S_IFMT) == S_IFREG;
}

static bool program_in(const char *dir, size_t len, Tool tool, ToolStatus *out) {
    for (int i = 0; i < 4 && TOOLS[tool].programs[i]; i++) {
        int n = snprintf(out->path, sizeof out->path, "%.*s/%s%s", (int)len, dir, TOOLS[tool].programs[i], EXE);
        if (n > 0 && n < (int)sizeof out->path && is_file(out->path)) return out->found = true;
    }
    out->path[0] = 0;
    return false;
}

ToolStatus Toolchains_Find(Tool tool, const char *path, const char *root) {
    ToolStatus s = { 0 };
    char ours[1024] = "";
    if (root && root[0]) snprintf(ours, sizeof ours, "%s/%s", root, TOOLS[tool].folder);
    for (const char *p = path ? path : ""; *p;) {
        const char *end = strchr(p, PATH_SEPARATOR);
        size_t len = end ? (size_t)(end - p) : strlen(p);
        // our own folder, once added to PATH, is left for last
        if (len && !(ours[0] && len == strlen(ours) && strncmp(p, ours, len) == 0) && program_in(p, len, tool, &s)) return s;
        p += len + (end ? 1 : 0);
    }
    if (ours[0] && program_in(ours, strlen(ours), tool, &s)) s.ours = true;
    return s;
}

static const char *root_dir(void) {
    static char root[1024];
#ifdef _WIN32
    const char *local = getenv("LOCALAPPDATA");
    if (local) snprintf(root, sizeof root, "%s\\EndBullet\\toolchains", local);
#endif
    return root;
}

ToolStatus Toolchains_Status(Tool tool) { return Toolchains_Find(tool, getenv("PATH"), root_dir()); }

#ifdef _WIN32

static bool has_visual_studio(void) {
    const char *bases[] = { getenv("ProgramFiles"), getenv("ProgramFiles(x86)") };
    const char *versions[] = { "2019", "2022", "18" };
    for (int b = 0; b < 2; b++)
        for (int v = 0; bases[b] && v < 3; v++) {
            char dir[1024];
            struct stat st;
            snprintf(dir, sizeof dir, "%s\\Microsoft Visual Studio\\%s", bases[b], versions[v]);
            if (stat(dir, &st) == 0) return true;
        }
    return false;
}

void Toolchains_UseInstalled(void) {
    const char *root = root_dir();
    if (!root[0]) return;
    // or a first build of the engine runs one file at a time
    const char *cores = getenv("NUMBER_OF_PROCESSORS");
    if (cores && !getenv("CMAKE_BUILD_PARALLEL_LEVEL")) _putenv_s("CMAKE_BUILD_PARALLEL_LEVEL", cores);
    bool use_compiler = false;
    for (int i = 0; i < TOOL_COUNT; i++) {
        ToolStatus s = Toolchains_Status((Tool)i);
        if (!s.ours) continue;
        if (i == TOOL_COMPILER) use_compiler = true;
        char dir[1100];                              // root and a folder under it
        snprintf(dir, sizeof dir, "%s/%s", root, TOOLS[i].folder);
        const char *path = getenv("PATH");
        if (path && strstr(path, dir)) continue;
        size_t size = (path ? strlen(path) : 0) + strlen(dir) + 2;
        char *joined = malloc(size);
        if (!joined) return;
        snprintf(joined, size, "%s;%s", path ? path : "", dir);   // after the person's own tools
        _putenv_s("PATH", joined);
        free(joined);
        if (i == TOOL_RUST) {                        // cargo and rustc look for their files here
            char home[1100];
            snprintf(home, sizeof home, "%s\\rust\\rustup", root);
            _putenv_s("RUSTUP_HOME", home);
            snprintf(home, sizeof home, "%s\\rust\\cargo", root);
            _putenv_s("CARGO_HOME", home);
        }
    }
    // CMake on Windows assumes Visual Studio; with only our compiler there, say which to use
    if (use_compiler && !getenv("CMAKE_GENERATOR") && !has_visual_studio()) _putenv_s("CMAKE_GENERATOR", "MinGW Makefiles");
    // Rust for the GNU toolchain takes any gcc it finds to link with; ours has not all that it needs, and Rust's own has
    const char *rust_flags = "CARGO_TARGET_X86_64_PC_WINDOWS_GNU_RUSTFLAGS";
    if (use_compiler && !getenv(rust_flags)) _putenv_s(rust_flags, "-C link-self-contained=yes");
}

// The script the installed editor ships, next to it (or a folder up, from direct3d\)
static const char *script_path(void) {
    static char path[1024];
    const char *rel[] = { "tools/get-tools.ps1", "../tools/get-tools.ps1" };
    for (int i = 0; i < 2; i++) {
        snprintf(path, sizeof path, "%s%s", GetApplicationDirectory(), rel[i]);
        if (is_file(path)) return path;
    }
    return NULL;
}

bool Toolchains_CanDownload(void) { return script_path() != NULL; }

bool Toolchains_Download(Tool tool) {
    const char *script = script_path();
    if (!script) return false;
    char quoted[1100];                               // the CRT joins arguments with spaces
    snprintf(quoted, sizeof quoted, "\"%s\"", script);
    const char *args[] = { "powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", quoted,
                           "-Tools", tool == TOOL_RUST ? "rust" : "cpp", "-Pause", NULL };
    if (_spawnvp(_P_NOWAIT, args[0], args) != -1) return true;
    Log_Error("Build tools: cannot start PowerShell");
    return false;
}

bool Toolchains_CanDownloadSource(void) { return script_path() != NULL; }

bool Toolchains_DownloadSource(const char *folder) {
    const char *script = script_path();
    if (!script) return false;
    char quoted[1100], dest[1100];
    snprintf(quoted, sizeof quoted, "\"%s\"", script);
    snprintf(dest, sizeof dest, "\"%s\"", folder);
    const char *args[] = { "powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", quoted,
                           "-Tools", "source", "-Version", EB_VERSION_STRING, "-Destination", dest, "-Pause", NULL };
    if (_spawnvp(_P_NOWAIT, args[0], args) != -1) return true;
    Log_Error("Engine source: cannot start PowerShell");
    return false;
}

#else

void Toolchains_UseInstalled(void) {}
bool Toolchains_CanDownload(void) { return false; }
bool Toolchains_Download(Tool tool) { (void)tool; Log_Error("Build tools: install them with your package manager"); return false; }

static const char *source_script(void) {
    static char path[1024];
    const char *rel[] = { "tools/get-source.sh", "../tools/get-source.sh" };
    for (int i = 0; i < 2; i++) {
        snprintf(path, sizeof path, "%s%s", GetApplicationDirectory(), rel[i]);
        if (is_file(path)) return path;
    }
    return NULL;
}
bool Toolchains_CanDownloadSource(void) { return source_script() != NULL; }
bool Toolchains_DownloadSource(const char *folder) {
    const char *script = source_script();
    if (!script || strchr(folder, '\'') || strchr(script, '\'')) return false;
    char cmd[2300];
    snprintf(cmd, sizeof cmd, "sh '%s' '%s' '%s' >\"${TMPDIR:-/tmp}/endbullet-get-source.log\" 2>&1 &", script, EB_VERSION_STRING, folder);
    return system(cmd) == 0;
}


#endif

const char *Toolchains_InstallCommand(void) {
#ifdef _WIN32
    return "Install CMake and a C compiler, then Check again";
#else
    static char command[256];
    if (!command[0]) {
        const char *c = is_file("/usr/bin/pacman") ? "sudo pacman -S cmake gcc rust"
                      : is_file("/usr/bin/apt-get") ? "sudo apt install cmake gcc libgl-dev libx11-dev libxi-dev libxcursor-dev libpulse-dev cargo"
                      : is_file("/usr/bin/dnf")     ? "sudo dnf install cmake gcc mesa-libGL-devel libX11-devel libXi-devel libXcursor-devel pulseaudio-libs-devel cargo"
                      : "Install cmake, gcc and cargo with your package manager";
        snprintf(command, sizeof command, "%s", c);
    }
    return command;
#endif
}
