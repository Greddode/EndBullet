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
void NkTileTools_Panel(struct nk_context *ctx, void *user);   // nk_tiles.c
void NkVoxelTools_Panel(struct nk_context *ctx, void *user);  // nk_voxels.c
void NkCells_Panel(struct nk_context *ctx, void *user);        // nk_cells.c
void NkGraph_Panel(struct nk_context *ctx, void *user);       // nk_graph.c: visual scripts and animation graphs
void NkSheet_Panel(struct nk_context *ctx, void *user);       // nk_sheet.c: sprite sheets
void NkTileMap_Panel(struct nk_context *ctx, void *user);     // viewport/tile_paint.c
void NkTimeline_Panel(struct nk_context *ctx, void *user);    // nk_timeline.c: cutscenes, camera moves, timed events
bool NkTimeline_Open(const char *rel);                         // a .timeline file
void NkSheet_Open(const char *rel);                           // a .sheet file
void NkSheet_New(const char *image);                          // a new sheet of an image, opened
void NkSheet_CloseAll(void);                                  // the project closes; unsaved changes go
void NkGame_Panel(struct nk_context *ctx, void *user);       // nk_game.c
void NkAddons_Panel(struct nk_context *ctx, void *user);     // addons/nk_addons.c
void NkAddons_TrustPrompt(struct nk_context *ctx, float w, float h);   // the "allow this add-on" question
void NkStart_ShowNew(void);                                   // the start screen on its New project page
void NkStart_Frame(struct nk_context *ctx, float x, float y, float w, float h);   // nk_start.c: no project open
void NkFiles_DragFrame(void);                                 // after the UI: drag and drop into the view
// A file just dropped on the next widget (relative path; one taker), else NULL
const char *NkFiles_TakeDrop(struct nk_context *ctx);
void NkProfiler_Panel(struct nk_context *ctx, void *user);   // nk_profiler.c: frame and zone timings
void NkProfiler_Show(void);
void NkLog_Panel(struct nk_context *ctx, void *user);        // nk_log.c
void NkLog_Show(void);              // the Log panel on top of its tabs (no project: a window)
void NkLog_Window(struct nk_context *ctx, float x, float y, float w, float h);   // that window
void NkLog_Clear(void);
int  NkLog_Unseen(LogLevel level);   // messages of the level since the panel was last on screen
void NkViewport_Panel(struct nk_context *ctx, void *user);   // nk_viewport.c
void NkViewport_Render(void);                                // after Viewport_Render, before the UI
void NkViewport_Shutdown(void);
void NkViewport_Menu(struct nk_context *ctx);                // the view's right-click menu (a window)
bool NkCheckbox(struct nk_context *ctx, const char *label, bool *active);   // nk_checkbox_label, plainer when on
void NkTheme_Apply(struct nk_context *ctx, int theme);       // nk_theme.c: an EditorTheme
void NkTheme_Backdrop(int theme, unsigned char rgb[3]);      // the colour behind the panels
void NkSettings_Show(void);                                  // nk_settings.c: the Settings window
void NkSettings_Window(struct nk_context *ctx, float w, float h);
void NkStore_Frame(struct nk_context *ctx, float w, float h);     // nk_store.c: the Plugin Store window
void NkStore_Select(const char *id);
void NkPluginPrompt_Window(struct nk_context *ctx, float w, float h);   // nk_plugin_prompt.c: a project that needs plugins
void NkShell_StoreOnly(const char *select_id);                    // this program is the store window
void NkPalette_Show(void);                                   // nk_palette.c: the command palette (Ctrl+K)
void NkPalette_Window(struct nk_context *ctx, float w, float h);
// nk_script.c: the built-in script editor, drawn in the Viewport panel's place in the Script
// workspace (nk_shell.h). Its commands are the "script" actions (editor_actions.c).
void NkScript_Panel(struct nk_context *ctx);
void NkScript_Window(struct nk_context *ctx, float w, float h);   // "save changes?" for a closing tab
bool NkScript_Open(const char *rel, int line, const char *message);   // shows it (at a line, 0: as it was)
bool NkScript_Focused(void);        // its text has the keyboard
void NkScript_CloseAll(void);       // without asking (the project closes)
void NkScript_Save(void);
void NkScript_Close(void);
void NkScript_Undo(void);
void NkScript_Redo(void);
void NkScript_Cut(void);
void NkScript_Copy(void);
void NkScript_Paste(void);
void NkScript_SelectAll(void);
void NkScript_Comment(void);
void NkScript_Duplicate(void);
void NkScript_Find(void);
void NkScript_Replace(void);
void NkScript_FindNext(void);
void NkScript_FindPrev(void);
void NkScript_GotoLine(void);
void NkScript_GotoDefinition(void);   // Lua: to where the name under the cursor is defined (also in another script)
void NkScript_FindUses(void);
void NkScript_Rename(void);
void NkScript_Back(void);             // to where Go to definition came from
void NkScript_ToggleBreakpoint(void);
void NkScript_DebugContinue(void);    // a script stopped at a breakpoint goes on, or steps
void NkScript_DebugInto(void);
void NkScript_DebugOver(void);
void NkScript_DebugOut(void);
void NkScript_NextTab(void);
void NkScript_PrevTab(void);
// nk_ui.c: the UI editor (engine/gui.h), drawn in the Viewport panel's place in the UI workspace
struct nk_rect;
void NkUi_Render(int w, int h);                 // the preview, into the view's texture (Viewport_Render)
void NkUi_Panel(struct nk_context *ctx, struct nk_rect area, bool mouse_free);
bool NkUi_Hovered(void);                        // the mouse is over its preview
void NkUi_Add(int kind);                        // a GuiKind (-1: a Canvas) under the selection; one undo step
void NkUi_NudgeLeft(void);
void NkUi_NudgeRight(void);
void NkUi_NudgeUp(void);
void NkUi_NudgeDown(void);
void NkUi_NudgeLeftFar(void);
void NkUi_NudgeRightFar(void);
void NkUi_NudgeUpFar(void);
void NkUi_NudgeDownFar(void);
float NkShell_Scale(void);          // pixels per UI unit: the screen's scale times ui_scale
#endif
