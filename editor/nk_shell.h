#ifndef NK_SHELL_H
#define NK_SHELL_H
// The editor's Nuklear shell (ebeditor --nuklear): a menu bar and panels drawn with Nuklear
// through sokol_nuklear. The first step of moving the editor off raygui; see
// docs/plans/nuklear-editor.md.
#include "engine/config.h"
void NkShell_Init(const Config *settings);   // after the window opens; reads the layout
void NkShell_Event(const void *ev);  // each sapp_event (AppConfig.on_event)
void NkShell_Frame(void);            // inside BeginDrawing..EndDrawing, after the rest is drawn
void NkShell_Shutdown(Config *settings);     // writes the layout
#endif
