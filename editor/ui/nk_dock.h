#ifndef NK_DOCK_H
#define NK_DOCK_H
// Docking for the Nuklear editor: a binary tree of splits whose leaves are tab stacks of
// panels. Each leaf is one Nuklear window; the strips between them drag to resize.
// A layout is saved as one line, for example  v0.75(h0.22(scene,*project|files),log)
//   h = side by side, v = one above the other, the number = the first child's share,
//   a leaf = panel ids joined by |, * marks the shown tab (else the first).
#include <stdbool.h>
#include <stddef.h>
struct nk_context;
struct nk_rect;

typedef void (*NkDockDraw)(struct nk_context *ctx, void *user);

int  NkDock_Add(const char *id, const char *title, NkDockDraw draw, void *user);  // a panel's index
bool NkDock_SetLayout(const char *line);          // false (layout unchanged) if it doesn't parse
void NkDock_Layout(char *out, size_t size);       // the current layout as one line
int  NkDock_Count(void);                          // panels added so far (add-ons add some after start)
const char *NkDock_Title(int panel);
const char *NkDock_Id(int panel);
void NkDock_SetTitle(int panel, const char *title);   // its tab's text
void NkDock_SetNoScroll(int panel, bool on);      // it fits its drawing to the panel: no scrollbar
bool NkDock_IsOpen(int panel);
void NkDock_SetOpen(int panel, bool open);        // closed: off its tab stack; open: back in one
int  NkDock_Find(const char *id);                 // a panel's index, or -1
void NkDock_Show(int panel);
// Shows a panel as a tab beside another one. Not open yet: opened there. Open elsewhere: moved there when move is set.
void NkDock_ShowWith(int panel, int with, bool move);                      // opens it and makes it its stack's shown tab
void NkDock_SetResetHook(void (*hook)(const char *line));   // called with the default layout after "Reset layout"
void NkDock_SetDefault(const char *line);         // the layout a tab's "Reset layout" goes back to
void NkDock_Frame(struct nk_context *ctx, float x, float y, float w, float h);
#endif
