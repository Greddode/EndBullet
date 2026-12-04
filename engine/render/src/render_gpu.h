#ifndef RENDER_GPU_H
#define RENDER_GPU_H
// GPU calls sokol_gfx has no API for (render_sokol.c). Free of raylib's types: that file holds
// sokol_gfx's implementation, whose system headers (windows.h) clash with raylib.h.
#include <stdbool.h>
#include "sokol_gfx.h"

void r_wire(bool on);                                               // polygons as lines
bool r_gpu_read_texture(sg_image img, int w, int h, unsigned char *rgba);
bool r_gpu_read_screen(int w, int h, unsigned char *rgba);          // top row first, opaque

#endif
