#ifndef ENGINE_CRASH_H
#define ENGINE_CRASH_H
#include <stdbool.h>

// Crashes and fatal errors that are never silent. After Crash_Install, a crash (a bad memory
// access, abort(), a divide by zero...) writes a report, shows a message with where it is,
// and then ends the program as it would have ended anyway:
//   crash-<date>-<time>.txt in the program's folder, with the version, the system, what
//   happened, a backtrace where the platform can give one, and the end of the log.
// The message is a dialog (zenity, kdialog or xmessage on Linux, a message box on Windows);
// with none available, or with the environment variable EB_NO_DIALOG set, it goes to stderr.

// 'program' names the program ("EndBullet Editor"). 'folder' is where reports are written
// (created if missing); NULL picks the program's folder in the user's data folder
// (~/.local/share/<program> on Linux, %APPDATA%\<program> on Windows). Also opens the log
// file there as log.txt (Log_OpenFile) unless a log file is already open.
void Crash_Install(const char *program, const char *folder);

// Where reports and the log are written (NULL before Crash_Install).
const char *Crash_Folder(void);

// Writes a report now, as for a crash, with 'what' as the reason, and returns its path
// (valid until the next report) or NULL. Does not show a dialog or end the program.
const char *Crash_WriteReport(const char *what);

// A dialog with an error: blocks until closed. Falls back to stderr as above.
void Crash_ShowError(const char *title, const char *text);

// A fatal error the program cannot go on after: logs it, writes a report, shows it, exits with 1.
void Crash_Fatal(const char *fmt, ...);

// Lua errors: a game with no console shows the first script error of a run in a dialog (the
// game goes on after it); every error is in the log either way. Off by default; the editor
// has its own log panel for them. Called by the script engine, not by games.
void Crash_ShowScriptErrors(bool on);
void Crash_ScriptError(const char *text);

#endif
