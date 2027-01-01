// Text drawn into images, a glyph at a time, using a font's glyph pictures.
#include "image_px.h"
#include <string.h>

void ImageDrawTextPro(Image *dst, Font font, const char *text, Vector2 position, Vector2 origin, float rotation, float fontSize, float spacing, Color tint)
{
    if (!dst || !dst->data || !text || font.glyphCount <= 0 || font.baseSize <= 0) return;
    float scale = fontSize/font.baseSize;
    int size = (int)strlen(text), lineAdvance = (int)(fontSize + rlc_text_line_spacing());
    float penX = 0.0f, penY = 0.0f;
    for (int i = 0; i < size;)
    {
        int step = 0;
        int cp = GetCodepoint(text + i, &step);
        int gi = GetGlyphIndex(font, cp);
        i += step > 0 ? step : 1;
        if (cp == '\n') { penX = 0.0f; penY += lineAdvance; continue; }
        if (cp == ' ' || cp == '\t') { penX += (font.glyphs[gi].advanceX ? font.glyphs[gi].advanceX*scale : font.recs[gi].width*scale) + spacing; continue; }
        GlyphInfo g = font.glyphs[gi];
        if (g.image.data)
        {
            Rectangle from = { 0, 0, (float)g.image.width, (float)g.image.height };
            Rectangle to = { position.x + penX + g.offsetX*scale, position.y + penY + g.offsetY*scale, g.image.width*scale, g.image.height*scale };
            ImageDrawImagePro(dst, g.image, from, to, origin, rotation, tint);
        }
        penX += (g.advanceX ? g.advanceX*scale : font.recs[gi].width*scale) + spacing;
    }
}

void ImageDrawTextEx(Image *dst, Font font, const char *text, Vector2 position, float fontSize, float spacing, Color tint)
{
    ImageDrawTextPro(dst, font, text, position, (Vector2){ 0, 0 }, 0.0f, fontSize, spacing, tint);
}

void ImageDrawText(Image *dst, const char *text, int posX, int posY, int fontSize, Color color)
{
    Font font = GetFontDefault();
    if (font.texture.id == 0) return;
    const int baseSize = 10;          // the default font's own size
    if (fontSize < baseSize) fontSize = baseSize;
    ImageDrawTextEx(dst, font, text, (Vector2){ (float)posX, (float)posY }, (float)fontSize, (float)(fontSize/baseSize), color);
}

Image ImageTextEx(Font font, const char *text, float fontSize, float spacing, Color tint)
{
    Image im = { 0 };
    if (!text || !*text) return im;
    Vector2 size = MeasureTextEx(font, text, fontSize, spacing);
    im = GenImageColor((int)size.x, (int)size.y, BLANK);
    if (im.data) ImageDrawTextEx(&im, font, text, (Vector2){ 0, 0 }, fontSize, spacing, tint);
    return im;
}

Image ImageText(const char *text, int fontSize, Color color)
{
    const int baseSize = 10;
    if (fontSize < baseSize) fontSize = baseSize;
    return ImageTextEx(GetFontDefault(), text, (float)fontSize, (float)(fontSize/baseSize), color);
}
