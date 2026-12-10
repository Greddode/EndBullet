#ifndef NK_PANELS_H
#define NK_PANELS_H
// The editor's panels on Nuklear, each drawn by nk_dock.c into its own group (NkDockDraw).
#include "engine/log.h"
#include <stdbool.h>
struct nk_context;
struct nk_vec2;
// The size for a dropdown opened from the next widget: w x h, made shorter to fit above the
// bottom of its panel (a dropdown cannot leave its panel; its list scrolls instead)
struct nk_vec2 NkDropSize(struct nk_context *ctx, float w, float h);
struct nk_context;
void NkFiles_Panel(struct nk_context *ctx, void *user);      // nk_files.c
void NkScene_Panel(struct nk_context *ctx, void *user);      // nk_scene.c
bool NkScene_Hovered(void);
void NkScene_Rename(void);          // the primary selection
bool NkFiles_Hovered(void);
void NkFiles_Rename(void);          // the selected file
void NkFiles_Delete(void);          // asks first: a second press within 3 s deletes
void NkInspector_Panel(struct nk_context *ctx, void *user);  // nk_inspector.c
void NkTerrainTools_Panel(struct nk_context *ctx, void *user); // nk_terrain.c
void NkTerrain_Panel(struct nk_context *ctx, void *user);    // nk_terrain.c
void NkGame_Panel(struct nk_context *ctx, void *user);       // nk_game.c
void NkStart_Frame(struct nk_context *ctx, float x, float y, float w, float h);   // nk_start.c: no project open
void NkFiles_DragFrame(void);                                 // after the UI: drag and drop into the view
// A file just dropped on the next widget (relative path; one taker), else NULL
const char *NkFiles_TakeDrop(struct nk_context *ctx);
void NkLog_Panel(struct nk_context *ctx, void *user);        // nk_log.c
void NkLog_Show(void);              // the Log panel on top of its tabs (no project: a window)
void NkLog_Window(struct nk_context *ctx, float x, float y, float w, float h);   // that window
void NkLog_Clear(void);
int  NkLog_Unseen(LogLevel level);   // messages of the level since the panel was last on screen
void NkViewport_Panel(struct nk_context *ctx, void *user);   // nk_viewport.c
void NkViewport_Render(void);                                // after Viewport_Render, before the UI
void NkViewport_Shutdown(void);
void NkViewport_Menu(struct nk_context *ctx);                // the view's right-click menu (a window)
void NkTheme_Apply(struct nk_context *ctx, int theme);       // nk_theme.c: an EditorTheme
void NkSettings_Show(void);                                  // nk_settings.c: the Settings window
void NkSettings_Window(struct nk_context *ctx, float w, float h);
float NkShell_Scale(void);          // pixels per UI unit: the screen's scale times ui_scale
#endif
