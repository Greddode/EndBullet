#ifndef IMAGE_PX_H
#define IMAGE_PX_H
// Pixel formats for the image code: sizes, and reading and writing one pixel as four floats
// (r, g, b, a in 0..1; the float formats may go outside that range).
#include "rl_internal.h"
#include <stddef.h>

typedef struct { float r, g, b, a; } PxF;

bool px_plain(int format);                 // uncompressed: the formats the image code can work on
int  px_bytes(int format);                 // bytes per pixel of an uncompressed format, 0 otherwise
PxF  px_read(const unsigned char *p, int format);
void px_write(unsigned char *p, int format, PxF c);
Color px_color(PxF c);                     // rounds to 8 bits
Color px_color_of(const unsigned char *p, int format);
PxF  px_float(Color c);

static inline Color px_get(const Image *im, int x, int y)
{
    const unsigned char *p = (const unsigned char *)im->data;
    if (im->format == PIXELFORMAT_UNCOMPRESSED_R8G8B8A8) { p += ((size_t)y*im->width + x)*4; return (Color){ p[0], p[1], p[2], p[3] }; }
    return px_color_of(p + ((size_t)y*im->width + x)*px_bytes(im->format), im->format);
}

// Blend src over dst (straight alpha), the way image drawing composes pixels
Color px_over(Color dst, Color src);
// Multiply a colour by a tint, channel by channel
Color px_tint(Color c, Color tint);

#endif
