// Drawing into images on the CPU: pixels, lines, rectangles, circles, triangles, other images.
// Nothing here blends into the destination except drawing one image over another.
#include "image_px.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static inline bool inside(const Image *im, int x, int y) { return x >= 0 && y >= 0 && x < im->width && y < im->height; }
static inline bool ok(const Image *im) { return im && im->data && im->width > 0 && im->height > 0 && px_plain(im->format); }

static inline void put(Image *im, int x, int y, Color c)
{
    if (!inside(im, x, y)) return;
    if (im->format == PIXELFORMAT_UNCOMPRESSED_R8G8B8A8) { ((Color *)im->data)[(size_t)y*im->width + x] = c; return; }
    px_write((unsigned char *)im->data + ((size_t)y*im->width + x)*px_bytes(im->format), im->format, px_float(c));
}

static void hspan(Image *im, int x0, int x1, int y, Color c)
{
    if (y < 0 || y >= im->height) return;
    if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
    if (x0 < 0) x0 = 0;
    if (x1 >= im->width) x1 = im->width - 1;
    for (int x = x0; x <= x1; x++) put(im, x, y, c);
}

void ImageClearBackground(Image *dst, Color color)
{
    if (!ok(dst)) return;
    for (int y = 0; y < dst->height; y++) hspan(dst, 0, dst->width - 1, y, color);
}

void ImageDrawPixel(Image *dst, int posX, int posY, Color color) { if (ok(dst)) put(dst, posX, posY, color); }
void ImageDrawPixelV(Image *dst, Vector2 position, Color color) { ImageDrawPixel(dst, (int)position.x, (int)position.y, color); }

// ---- lines ----
void ImageDrawLine(Image *dst, int x0, int y0, int x1, int y1, Color color)
{
    if (!ok(dst)) return;
    int dx = abs(x1 - x0), dy = abs(y1 - y0);
    // a flat line is always walked left to right, so it looks the same whichever end it starts from
    if (dx >= dy && x0 > x1) { int t = x0; x0 = x1; x1 = t; t = y0; y0 = y1; y1 = t; }
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    // walk along the longer axis; the decision value says when to step on the other one
    if (dx >= dy)
    {
        int p = 2*dy - dx;
        for (int x = x0, y = y0, i = 0; i <= dx; i++, x += sx)
        {
            put(dst, x, y, color);
            if (p >= 0) { y += sy; p -= 2*dx; }
            p += 2*dy;
        }
    }
    else
    {
        int p = 2*dx - dy;
        for (int x = x0, y = y0, i = 0; i <= dy; i++, y += sy)
        {
            put(dst, x, y, color);
            if (p >= 0) { x += sx; p -= 2*dy; }
            p += 2*dx;
        }
    }
}
void ImageDrawLineV(Image *dst, Vector2 start, Vector2 end, Color color) { ImageDrawLine(dst, (int)roundf(start.x), (int)roundf(start.y), (int)roundf(end.x), (int)roundf(end.y), color); }

void ImageDrawTriangle(Image *dst, Vector2 v1, Vector2 v2, Vector2 v3, Color color)
{
    ImageDrawTriangleGradient(dst, v1, v2, v3, color, color, color);
}

void ImageDrawLineEx(Image *dst, Vector2 start, Vector2 end, int thick, Color color)
{
    if (!ok(dst)) return;
    if (thick < 1) return;
    if (thick == 1) { ImageDrawLineV(dst, start, end, color); return; }
    // a thick line is a quad: two triangles along the line, thick apart
    float dx = end.x - start.x, dy = end.y - start.y, len = sqrtf(dx*dx + dy*dy);
    if (len <= 0.0f) { ImageDrawCircleV(dst, start, thick/2, color); return; }
    float nx = -dy/len*thick*0.5f, ny = dx/len*thick*0.5f;
    Vector2 a = { start.x - nx, start.y - ny }, b = { start.x + nx, start.y + ny };
    Vector2 c = { end.x + nx, end.y + ny }, d = { end.x - nx, end.y - ny };
    ImageDrawTriangle(dst, a, b, c, color);
    ImageDrawTriangle(dst, a, c, d, color);
}

void ImageDrawLineStrip(Image *dst, const Vector2 *points, int pointCount, Color color)
{
    if (!points) return;
    for (int i = 0; i + 1 < pointCount; i++) ImageDrawLineV(dst, points[i], points[i + 1], color);
}

// ---- rectangles ----
void ImageDrawRectangle(Image *dst, int posX, int posY, int width, int height, Color color)
{
    if (!ok(dst) || width < 1 || height < 1) return;
    for (int y = posY; y < posY + height; y++) hspan(dst, posX, posX + width - 1, y, color);
}
void ImageDrawRectangleV(Image *dst, Vector2 position, Vector2 size, Color color) { ImageDrawRectangle(dst, (int)position.x, (int)position.y, (int)size.x, (int)size.y, color); }
void ImageDrawRectangleRec(Image *dst, Rectangle rec, Color color) { ImageDrawRectangle(dst, (int)rec.x, (int)rec.y, (int)rec.width, (int)rec.height, color); }

void ImageDrawRectangleLines(Image *dst, int posX, int posY, int width, int height, Color color)
{
    ImageDrawRectangleLinesEx(dst, (Rectangle){ (float)posX, (float)posY, (float)width, (float)height }, 1, color);
}

void ImageDrawRectangleLinesEx(Image *dst, Rectangle rec, int thick, Color color)
{
    if (!ok(dst) || thick < 1) return;
    int x = (int)rec.x, y = (int)rec.y, w = (int)rec.width, h = (int)rec.height;
    if (thick*2 >= w || thick*2 >= h) { ImageDrawRectangle(dst, x, y, w, h, color); return; }   // the frame fills it
    ImageDrawRectangle(dst, x, y, w, thick, color);
    ImageDrawRectangle(dst, x, y + h - thick, w, thick, color);
    ImageDrawRectangle(dst, x, y + thick, thick, h - 2*thick, color);
    ImageDrawRectangle(dst, x + w - thick, y + thick, thick, h - 2*thick, color);
}

void ImageDrawRectanglePro(Image *dst, Rectangle rec, Vector2 origin, float rotation, Color color)
{
    if (!ok(dst) || rec.width < 1 || rec.height < 1) return;
    // a patch of the colour, drawn like any image: the origin sits at rec.x, rec.y
    Image patch = GenImageColor((int)rec.width, (int)rec.height, color);
    ImageDrawImagePro(dst, patch, (Rectangle){ 0, 0, (float)patch.width, (float)patch.height }, rec, origin, rotation, WHITE);
    UnloadImage(patch);
}

// ---- circles ----
// The circle's outline as pixel steps around one eighth of it: f is called for (x, y) with x <= y,
// and the other seven eighths follow by mirroring
typedef void (*CircleStep)(Image *dst, int cx, int cy, int x, int y, Color color, int *halfWidth);

static void walk_circle(Image *dst, int cx, int cy, int radius, Color color, CircleStep f, int *halfWidth)
{
    int x = 0, y = radius, d = 3 - 2*radius;
    while (y >= x)
    {
        f(dst, cx, cy, x, y, color, halfWidth);
        x++;
        if (d > 0) { y--; d += 4*(x - y) + 10; }
        else d += 4*x + 6;
    }
}

static void step_outline(Image *dst, int cx, int cy, int x, int y, Color c, int *unused)
{
    (void)unused;
    put(dst, cx + x, cy + y, c); put(dst, cx - x, cy + y, c); put(dst, cx + x, cy - y, c); put(dst, cx - x, cy - y, c);
    put(dst, cx + y, cy + x, c); put(dst, cx - y, cy + x, c); put(dst, cx + y, cy - x, c); put(dst, cx - y, cy - x, c);
}

// fill: remember how far out the outline reaches on each row
static void step_fill(Image *dst, int cx, int cy, int x, int y, Color c, int *halfWidth)
{
    (void)dst; (void)cx; (void)cy; (void)c;
    if (halfWidth[y] < x) halfWidth[y] = x;
    if (halfWidth[x] < y) halfWidth[x] = y;
}

void ImageDrawCircle(Image *dst, int cx, int cy, int radius, Color color)
{
    if (!ok(dst) || radius < 0) return;
    int *half = (int *)MemAlloc((unsigned int)((size_t)(radius + 1)*sizeof(int)));
    memset(half, 0, (size_t)(radius + 1)*sizeof(int));
    walk_circle(dst, cx, cy, radius, color, step_fill, half);
    for (int dy = 0; dy <= radius; dy++)
    {
        hspan(dst, cx - half[dy], cx + half[dy], cy + dy, color);
        if (dy > 0) hspan(dst, cx - half[dy], cx + half[dy], cy - dy, color);
    }
    MemFree(half);
}
void ImageDrawCircleV(Image *dst, Vector2 center, int radius, Color color) { ImageDrawCircle(dst, (int)center.x, (int)center.y, radius, color); }

void ImageDrawCircleLines(Image *dst, int cx, int cy, int radius, Color color)
{
    if (!ok(dst) || radius < 0) return;
    walk_circle(dst, cx, cy, radius, color, step_outline, NULL);
}
void ImageDrawCircleLinesV(Image *dst, Vector2 center, int radius, Color color) { ImageDrawCircleLines(dst, (int)center.x, (int)center.y, radius, color); }

static Color lerp_color(Color a, Color b, float t)
{
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    return (Color){ (unsigned char)(a.r + (b.r - a.r)*t), (unsigned char)(a.g + (b.g - a.g)*t), (unsigned char)(a.b + (b.b - a.b)*t), (unsigned char)(a.a + (b.a - a.a)*t) };
}

void ImageDrawCircleGradient(Image *dst, Vector2 center, float radius, Color inner, Color outer)
{
    if (!ok(dst) || radius <= 0) return;
    int x0 = (int)floorf(center.x - radius), x1 = (int)ceilf(center.x + radius), y0 = (int)floorf(center.y - radius), y1 = (int)ceilf(center.y + radius);
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++)
        {
            float dx = x - center.x, dy = y - center.y, d = sqrtf(dx*dx + dy*dy);
            if (d <= radius) put(dst, x, y, lerp_color(inner, outer, d/radius));
        }
}

// ---- triangles ----
void ImageDrawTriangleGradient(Image *dst, Vector2 v1, Vector2 v2, Vector2 v3, Color c1, Color c2, Color c3)
{
    if (!ok(dst)) return;
    float area = (v2.x - v1.x)*(v3.y - v1.y) - (v3.x - v1.x)*(v2.y - v1.y);
    if (area == 0.0f) return;
    int x0 = (int)floorf(fminf(v1.x, fminf(v2.x, v3.x))), x1 = (int)ceilf(fmaxf(v1.x, fmaxf(v2.x, v3.x)));
    int y0 = (int)floorf(fminf(v1.y, fminf(v2.y, v3.y))), y1 = (int)ceilf(fmaxf(v1.y, fmaxf(v2.y, v3.y)));
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= dst->width) x1 = dst->width - 1;
    if (y1 >= dst->height) y1 = dst->height - 1;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++)
        {
            // barycentric weights of the pixel's own corner
            float px = (float)x, py = (float)y;
            float w1 = ((v2.x - px)*(v3.y - py) - (v3.x - px)*(v2.y - py))/area;
            float w2 = ((v3.x - px)*(v1.y - py) - (v1.x - px)*(v3.y - py))/area;
            float w3 = 1.0f - w1 - w2;
            if (w1 < -1e-5f || w2 < -1e-5f || w3 < -1e-5f) continue;   // a pixel on an edge counts
            Color c = { (unsigned char)(c1.r*w1 + c2.r*w2 + c3.r*w3), (unsigned char)(c1.g*w1 + c2.g*w2 + c3.g*w3),
                        (unsigned char)(c1.b*w1 + c2.b*w2 + c3.b*w3), (unsigned char)(c1.a*w1 + c2.a*w2 + c3.a*w3) };
            put(dst, x, y, c);
        }
}

void ImageDrawTriangleLines(Image *dst, Vector2 v1, Vector2 v2, Vector2 v3, Color color)
{
    ImageDrawLineV(dst, v1, v2, color); ImageDrawLineV(dst, v2, v3, color); ImageDrawLineV(dst, v3, v1, color);
}

void ImageDrawTriangleFan(Image *dst, const Vector2 *points, int pointCount, Color color)
{
    if (!points) return;
    for (int i = 1; i + 1 < pointCount; i++) ImageDrawTriangle(dst, points[0], points[i], points[i + 1], color);
}

void ImageDrawTriangleStrip(Image *dst, const Vector2 *points, int pointCount, Color color)
{
    if (!points) return;
    for (int i = 2; i < pointCount; i++)
        if (i & 1) ImageDrawTriangle(dst, points[i], points[i - 1], points[i - 2], color);
        else ImageDrawTriangle(dst, points[i - 2], points[i - 1], points[i], color);
}

void ImageDrawRectangleGradientEx(Image *dst, Rectangle rec, Color col1, Color col2, Color col3, Color col4)
{
    if (!ok(dst) || rec.width < 1 || rec.height < 1) return;
    // corners: col1 top-left, col2 bottom-left, col3 top-right, col4 bottom-right
    int x0 = (int)rec.x, y0 = (int)rec.y, w = (int)rec.width, h = (int)rec.height;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
        {
            float u = w > 1 ? (float)x/(w - 1) : 0.0f, v = h > 1 ? (float)y/(h - 1) : 0.0f;
            Color left = lerp_color(col1, col2, v), right = lerp_color(col3, col4, v);
            put(dst, x0 + x, y0 + y, lerp_color(left, right, u));
        }
}

// ---- other images ----
// Blend src over dst with src first multiplied by the tint
static Color blend_tinted(Color dst, Color src, Color tint) { return px_over(dst, px_tint(src, tint)); }

void ImageDrawImagePro(Image *dst, Image src, Rectangle srcRec, Rectangle dstRec, Vector2 origin, float rotation, Color tint)
{
    if (!ok(dst) || !ok(&src) || dstRec.width == 0 || dstRec.height == 0 || srcRec.width == 0 || srcRec.height == 0) return;
    // the piece of the source, flipped when a size is negative
    bool flipX = srcRec.width < 0, flipY = srcRec.height < 0;
    if (flipX) { srcRec.x += srcRec.width; srcRec.width = -srcRec.width; }
    if (flipY) { srcRec.y += srcRec.height; srcRec.height = -srcRec.height; }
    Image piece = ImageFromImage(src, srcRec);
    if (!piece.data) return;
    if (flipX) ImageFlipHorizontal(&piece);
    if (flipY) ImageFlipVertical(&piece);
    if ((int)dstRec.width != piece.width || (int)dstRec.height != piece.height) ImageResize(&piece, (int)dstRec.width, (int)dstRec.height);
    if (rotation != 0.0f) ImageRotate(&piece, (int)rotation);
    Color *colors = LoadImageColors(piece);
    int ox = (int)(dstRec.x - origin.x), oy = (int)(dstRec.y - origin.y);
    for (int y = 0; y < piece.height; y++)
        for (int x = 0; x < piece.width; x++)
        {
            int dx = ox + x, dy = oy + y;
            if (!inside(dst, dx, dy)) continue;
            Color d = px_get(dst, dx, dy);
            put(dst, dx, dy, blend_tinted(d, colors[(size_t)y*piece.width + x], tint));
        }
    MemFree(colors);
    UnloadImage(piece);
}

void ImageDrawImage(Image *dst, Image src, int posX, int posY, Color tint)
{
    ImageDrawImagePro(dst, src, (Rectangle){ 0, 0, (float)src.width, (float)src.height }, (Rectangle){ (float)posX, (float)posY, (float)src.width, (float)src.height }, (Vector2){ 0, 0 }, 0, tint);
}
void ImageDrawImageRec(Image *dst, Image src, Rectangle srcRec, Vector2 position, Color tint)
{
    ImageDrawImagePro(dst, src, srcRec, (Rectangle){ position.x, position.y, srcRec.width, srcRec.height }, (Vector2){ 0, 0 }, 0, tint);
}
void ImageDrawImageEx(Image *dst, Image src, Vector2 position, float rotation, float scale, Color tint)
{
    ImageDrawImagePro(dst, src, (Rectangle){ 0, 0, (float)src.width, (float)src.height },
                      (Rectangle){ position.x, position.y, src.width*scale, src.height*scale }, (Vector2){ 0, 0 }, rotation, tint);
}
