#ifndef ENGINE_DECALS_INTERNAL_H
#define ENGINE_DECALS_INTERNAL_H
// Between decals.c, scene_render.c (which draws them after the solid things) and postfx.c
#include "engine/ecs.h"
#include "engine/render.h"
#include <raylib.h>

struct DecalList { void *list; int n; };

bool Decals_Any(const World *w);                                               // a scene with decals needs the post-processing's images
int  Decals_Collect(const World *w, Vector3 eye, struct DecalList *out);       // those in view, with the current camera; returns how many
// Over the current target; distance: how far the scene is at every pixel (DepthFx_Distance)
void Decals_Draw(const struct DecalList *l, const char *root, RenderImage distance, Vector3 eye);
void Decals_Free(struct DecalList *l);
void Decals_Unload(void);
#endif
