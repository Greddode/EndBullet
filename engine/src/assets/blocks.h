#ifndef ENGINE_BLOCKS_H
#define ENGINE_BLOCKS_H
// Block compression: 4 x 4 pixels in 8 or 16 bytes, which the graphics card reads as they are. Pure CPU code, safe on any
// thread. Encodes BC4 (one channel), BC5 (two) and BC7 (four); decodes those as written here, and BC1 and BC3 from other tools.
#include "engine/render.h"
#include <stdbool.h>
#include <stddef.h>

bool   Blocks_Is(RenderFormat f);                                  // a compressed format
size_t Blocks_LevelSize(RenderFormat f, int w, int h);             // bytes of one mip level (RGBA8 too)
size_t Blocks_ChainSize(RenderFormat f, int w, int h, int levels);
int    Blocks_Levels(int w, int h);                                // down to 1 x 1
// The whole picture (any size: edges are repeated into the last blocks)
void   Blocks_Encode(RenderFormat f, const unsigned char *rgba, int w, int h, unsigned char *out);
// Back to RGBA8. BC4 gives r,0,0,255 and BC5 r,g,0,255. False for a kind of BC7 block that Blocks_Encode does not write
bool   Blocks_Decode(RenderFormat f, const unsigned char *in, int w, int h, unsigned char *rgba);
#endif
