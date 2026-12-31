#ifndef EDITOR_TOOLCHAINS_H
#define EDITOR_TOOLCHAINS_H
// The build tools a game with its own code needs: found on PATH, or in the folder EndBullet
// downloads them to on Windows (%LOCALAPPDATA%\EndBullet\toolchains, filled by
// tools/get-tools.ps1). The system's PATH is never changed, only this process's, which the
// builds it starts inherit. A tool the person installed themselves always comes first.
#include <stdbool.h>
#include <stddef.h>

typedef enum { TOOL_CMAKE, TOOL_COMPILER, TOOL_RUST, TOOL_COUNT } Tool;
typedef struct {
    bool found;
    bool ours;              // the one EndBullet downloaded
    char path[1024];        // the program
} ToolStatus;

const char *Toolchains_Name(Tool tool);
// path: a PATH list; root: EndBullet's toolchains folder, or "" for none
ToolStatus  Toolchains_Find(Tool tool, const char *path, const char *root);
ToolStatus  Toolchains_Status(Tool tool);                 // with this process's PATH and folder
void        Toolchains_UseInstalled(void);                // adds the downloaded tools to this process
bool        Toolchains_CanDownload(void);                 // an installed Windows editor
bool        Toolchains_Download(Tool tool);               // starts it in its own window
const char *Toolchains_InstallCommand(void);              // elsewhere: for the package manager
// The engine's source, for games with their own C code, is a download of its own (a file of the release, checked against
// its SHA-256). Starts the script that fetches this version's into 'folder' (Windows: PowerShell in its own window; elsewhere:
// tools/get-source.sh in the background, its output in the editor's temp folder). False: no script next to the editor.
bool        Toolchains_DownloadSource(const char *folder);
bool        Toolchains_CanDownloadSource(void);
#endif
