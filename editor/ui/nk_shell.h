#ifndef NK_SHELL_H
#define NK_SHELL_H
// The editor's interface: a menu bar and docked panels drawn with Nuklear through
// sokol_nuklear (docs/plans/nuklear-editor.md).
#include "engine/config.h"
#include <stdbool.h>
void NkShell_Init(const Config *settings);   // after the window opens; reads the layout
void NkShell_Event(const void *ev);  // each sapp_event (AppConfig.on_event)
// Inside BeginDrawing..EndDrawing, after the rest is drawn. With ask_save, a dialog asks
// whether to save first; the answer comes back once.
typedef enum { NK_SAVE_NONE, NK_SAVE_YES, NK_SAVE_NO, NK_SAVE_CANCEL } NkSaveAnswer;
NkSaveAnswer NkShell_Frame(bool ask_save);
bool NkShell_TextEditing(void);      // a Nuklear text field has the keyboard
unsigned NkShell_FrameNumber(void);
// What the Viewport panel shows: the 3D view, the UI editor (nk_ui.c) or the script editor
// (nk_script.c), as in the menu bar's 3D / UI / Script buttons. Playing switches to 3D.
typedef enum { NK_WORKSPACE_3D, NK_WORKSPACE_SCRIPT, NK_WORKSPACE_UI, NK_WORKSPACE_2D } NkWorkspace;
NkWorkspace NkShell_Workspace(void);
void NkShell_SetWorkspace(NkWorkspace w);
void NkShell_Shutdown(Config *settings);     // writes the layout
#endif
