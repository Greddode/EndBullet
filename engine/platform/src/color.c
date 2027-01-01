// Colour helpers: alpha, tint, blend, brightness, contrast, lerp, and HSV conversion.
#include "rl_internal.h"
#include <math.h>

static inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline unsigned char byte_of(float v) { return (unsigned char)clampf(v, 0.0f, 255.0f); }

Color ColorAlpha(Color color, float alpha)
{
    color.a = (unsigned char)(255.0f*clampf(alpha, 0.0f, 1.0f));
    return color;
}

bool ColorIsEqual(Color a, Color b) { return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a; }
Vector4 ColorNormalize(Color c) { return (Vector4){ c.r/255.0f, c.g/255.0f, c.b/255.0f, c.a/255.0f }; }
Color ColorFromNormalized(Vector4 n)
{
    return (Color){ byte_of(n.x*255.0f), byte_of(n.y*255.0f), byte_of(n.z*255.0f), byte_of(n.w*255.0f) };
}

Color ColorTint(Color c, Color t)
{
    return (Color){ (unsigned char)((c.r*t.r)/255), (unsigned char)((c.g*t.g)/255), (unsigned char)((c.b*t.b)/255), (unsigned char)((c.a*t.a)/255) };
}

Color ColorContrast(Color c, float contrast)
{
    contrast = clampf(contrast, -1.0f, 1.0f);
    float k = (1.0f + contrast)*(1.0f + contrast);
    float r = (c.r/255.0f - 0.5f)*k + 0.5f, g = (c.g/255.0f - 0.5f)*k + 0.5f, b = (c.b/255.0f - 0.5f)*k + 0.5f;
    return (Color){ byte_of(r*255.0f), byte_of(g*255.0f), byte_of(b*255.0f), c.a };
}

Color ColorLerp(Color a, Color b, float f)
{
    f = clampf(f, 0.0f, 1.0f);
    float g = 1.0f - f;
    return (Color){ (unsigned char)(a.r*g + b.r*f), (unsigned char)(a.g*g + b.g*f), (unsigned char)(a.b*g + b.b*f), (unsigned char)(a.a*g + b.a*f) };
}

// src (multiplied by tint) laid over dst, using 8.8 fixed point like a hardware blender would
Color ColorAlphaBlend(Color dst, Color src, Color tint)
{
    src.r = (unsigned char)((src.r*(tint.r + 1)) >> 8);
    src.g = (unsigned char)((src.g*(tint.g + 1)) >> 8);
    src.b = (unsigned char)((src.b*(tint.b + 1)) >> 8);
    src.a = (unsigned char)((src.a*(tint.a + 1)) >> 8);
    if (src.a == 0) return dst;
    if (src.a == 255) return src;
    unsigned int sa = src.a + 1u;                                   // 1..255
    Color out;
    out.a = (unsigned char)((sa*256u + (256u - sa)*dst.a) >> 8);
    if (out.a == 0) return (Color){ 0, 0, 0, 0 };
    out.r = (unsigned char)((((unsigned)src.r*sa*256u + (unsigned)dst.r*dst.a*(256u - sa))/out.a) >> 8);
    out.g = (unsigned char)((((unsigned)src.g*sa*256u + (unsigned)dst.g*dst.a*(256u - sa))/out.a) >> 8);
    out.b = (unsigned char)((((unsigned)src.b*sa*256u + (unsigned)dst.b*dst.a*(256u - sa))/out.a) >> 8);
    return out;
}

Vector3 ColorToHSV(Color c)
{
    float r = c.r/255.0f, g = c.g/255.0f, b = c.b/255.0f;
    float hi = fmaxf(r, fmaxf(g, b)), lo = fminf(r, fminf(g, b)), d = hi - lo;
    Vector3 hsv = { 0.0f, 0.0f, hi };
    if (d <= 0.0f || hi <= 0.0f) return hsv;
    hsv.y = d/hi;
    float h;
    if (hi == r) h = (g - b)/d;
    else if (hi == g) h = 2.0f + (b - r)/d;
    else h = 4.0f + (r - g)/d;
    h *= 60.0f;
    if (h < 0.0f) h += 360.0f;
    hsv.x = h;
    return hsv;
}

Color ColorFromHSV(float hue, float saturation, float value)
{
    double hd = fmod((double)hue, 360.0);
    if (hd < 0.0) hd += 360.0;
    double h = hd/60.0, s = clampf(saturation, 0.0f, 1.0f), v = clampf(value, 0.0f, 1.0f);
    int sector = (int)h;
    double f = h - sector, p = v*(1.0 - s), q = v*(1.0 - s*f), t = v*(1.0 - s*(1.0 - f));
    double r, g, b;
    switch (sector)
    {
        case 0: r = v; g = t; b = p; break;
        case 1: r = q; g = v; b = p; break;
        case 2: r = p; g = v; b = t; break;
        case 3: r = p; g = q; b = v; break;
        case 4: r = t; g = p; b = v; break;
        default: r = v; g = p; b = q; break;
    }
    return (Color){ (unsigned char)(r*255.0), (unsigned char)(g*255.0), (unsigned char)(b*255.0), 255 };
}
