#ifndef NK_PANELS_H
#define NK_PANELS_H
// The editor's panels on Nuklear, each drawn by nk_dock.c into its own group (NkDockDraw).
struct nk_context;
void NkFiles_Panel(struct nk_context *ctx, void *user);      // nk_files.c
void NkScene_Panel(struct nk_context *ctx, void *user);      // nk_scene.c
#endif
