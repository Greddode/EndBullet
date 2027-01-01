// Fonts: the built-in pixel font, TrueType and BMFont loading, glyph atlases, measuring and drawing text.
#include "rl_internal.h"
#include "rlgl.h"
#include "rl_gfx.h"
#include "font_default.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#define STB_RECT_PACK_IMPLEMENTATION
#include "stb_rect_pack.h"
#define STBTT_malloc(x,u) ((void)(u),RL_MALLOC(x))
#define STBTT_free(x,u) ((void)(u),RL_FREE(x))
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#define TTF_DEFAULT_SIZE      32
#define TTF_DEFAULT_COUNT     95
#define TTF_DEFAULT_FIRST     32
#define TTF_GLYPH_PADDING     4
#define SDF_PADDING           4
#define SDF_ON_EDGE           128
#define SDF_DIST_SCALE        64.0f

static Font defaultFont = { 0 };
static int lineGap = 2;                 // SetTextLineSpacing

int rlc_text_line_spacing(void) { return lineGap; }
void SetTextLineSpacing(int spacing) { lineGap = spacing; }

// ---------------------------------------------------------------------------------
// The built-in font: cell 10 tall; glyphs are as wide as their picture, 32..255
// ---------------------------------------------------------------------------------
#define CELL_H      10
#define FIRST_CP    32
#define LAST_CP     255
#define ROW0        2                   // the table's first row sits at this cell row

typedef struct { unsigned char w; unsigned char rows[CELL_H][8]; } Bitmap;     // rows[y][x] = 0 or 1

static void bitmap_from_string(Bitmap *b, const char *s)
{
    memset(b, 0, sizeof *b);
    int y = 0, x = 0, w = 0;
    for (const char *p = s; ; p++)
    {
        if (*p == '/' || *p == 0)
        {
            if (y == 0) w = x;
            y++; x = 0;
            if (!*p) break;
        }
        else
        {
            if (*p == '#' && x < 8 && y + ROW0 < CELL_H) b->rows[y + ROW0][x] = 1;
            x++;
        }
    }
    b->w = (unsigned char)w;
}

// two small marks drawn above a letter, five wide; one string per mark, rows top to bottom
typedef enum { MK_NONE, MK_ACUTE, MK_GRAVE, MK_CIRC, MK_TILDE, MK_DIAER, MK_RING, MK_CEDILLA } Mark;
static const char *mark_rows(Mark m)
{
    switch (m)
    {
        case MK_ACUTE: return "...#./..#..";
        case MK_GRAVE: return ".#.../..#..";
        case MK_CIRC:  return "..#../.#.#.";
        case MK_TILDE: return ".##.#/#.##.";
        case MK_DIAER: return "...../.#.#.";
        case MK_RING:  return ".###./.#.#.";
        default: return NULL;
    }
}

static void put_mark(Bitmap *b, Mark m)
{
    if (m == MK_CEDILLA)
    {
        int c = b->w/2;
        b->rows[9][c] = 1;
        return;
    }
    const char *rows = mark_rows(m);
    if (!rows) return;
    int off = b->w < 5 ? (5 - b->w)/2 : 0;
    for (int y = 0; y < 2; y++)
        for (int x = 0; x < b->w && x < 5; x++)
            if (rows[y*6 + x + off] == '#') b->rows[y][x] = 1;     // rows are six apart: five dots and a slash
}

static void widen(Bitmap *b, int w)                     // a narrow letter (the i) that needs room for a mark
{
    if (w <= b->w) return;
    int shift = (w - b->w)/2;
    for (int y = 0; y < CELL_H; y++)
    {
        unsigned char tmp[8] = { 0 };
        for (int x = 0; x < b->w; x++) tmp[x + shift] = b->rows[y][x];
        memcpy(b->rows[y], tmp, 8);
    }
    b->w = (unsigned char)w;
}

typedef struct { int cp; char base; Mark mark; } Accented;
static const Accented accented[] = {
    {192,'A',MK_GRAVE},{193,'A',MK_ACUTE},{194,'A',MK_CIRC},{195,'A',MK_TILDE},{196,'A',MK_DIAER},{197,'A',MK_RING},{199,'C',MK_CEDILLA},
    {200,'E',MK_GRAVE},{201,'E',MK_ACUTE},{202,'E',MK_CIRC},{203,'E',MK_DIAER},{204,'I',MK_GRAVE},{205,'I',MK_ACUTE},{206,'I',MK_CIRC},{207,'I',MK_DIAER},
    {209,'N',MK_TILDE},{210,'O',MK_GRAVE},{211,'O',MK_ACUTE},{212,'O',MK_CIRC},{213,'O',MK_TILDE},{214,'O',MK_DIAER},
    {217,'U',MK_GRAVE},{218,'U',MK_ACUTE},{219,'U',MK_CIRC},{220,'U',MK_DIAER},{221,'Y',MK_ACUTE},
    {224,'a',MK_GRAVE},{225,'a',MK_ACUTE},{226,'a',MK_CIRC},{227,'a',MK_TILDE},{228,'a',MK_DIAER},{229,'a',MK_RING},{231,'c',MK_CEDILLA},
    {232,'e',MK_GRAVE},{233,'e',MK_ACUTE},{234,'e',MK_CIRC},{235,'e',MK_DIAER},{236,'i',MK_GRAVE},{237,'i',MK_ACUTE},{238,'i',MK_CIRC},{239,'i',MK_DIAER},
    {241,'n',MK_TILDE},{242,'o',MK_GRAVE},{243,'o',MK_ACUTE},{244,'o',MK_CIRC},{245,'o',MK_TILDE},{246,'o',MK_DIAER},
    {249,'u',MK_GRAVE},{250,'u',MK_ACUTE},{251,'u',MK_CIRC},{252,'u',MK_DIAER},{253,'y',MK_ACUTE},{255,'y',MK_DIAER},
};

// letters and signs drawn by hand (the same row convention as the ASCII table)
typedef struct { int cp; const char *art; } Hand;
static const Hand hand[] = {
    {161, "#/./#/#/#/#/#/."},
    {162, "..#../.###./#.#../#.#../#.#../.###./..#../....."},
    {163, "..##./.#..#/.#.../###../.#.../.#.../#####/....."},
    {165, "#...#/.#.#./..#../#####/..#../#####/..#../....."},
    {166, "#/#/#/./#/#/#/#"},
    {167, ".###./#..../.##../#..#./.##../....#/####./....."},
    {168, "#.#/.../.../.../.../.../.../..."},
    {169, ".###./#...#/#.##./#.#../#.##./#...#/.###./....."},
    {170, ".##./..#./.###/#..#/.###/..../..../...."},
    {171, "...../...../..#.#/.#.#./#.#../.#.#./..#.#/....."},
    {172, "...../...../...../#####/....#/...../...../....."},
    {174, ".###./#...#/#.#../#.##./#.#.#/#...#/.###./....."},
    {175, "###/.../.../.../.../.../.../..."},
    {176, ".#./#.#/.#./.../.../.../.../..."},
    {177, "...../..#../..#../#####/..#../..#../#####/....."},
    {178, ".#./#.#/..#/.#./###/.../.../..."},
    {179, "##./..#/.#./..#/##./.../.../..."},
    {180, "..#/.#./.../.../.../.../.../..."},
    {181, "...../...../#...#/#...#/#...#/#..##/#.##./#...."},
    {183, "./././#/././././."},
    {184, ".../.../.../.../.../.../.#./#.."},
    {185, ".#./##./.#./.#./###/.../.../..."},
    {186, ".##./#..#/#..#/.##./..../####/..../...."},
    {187, "...../...../#.#../.#.#./..#.#/.#.#./#.#../....."},
    {191, "..#../...../..#../.#.../#..../#...#/.###./....."},
    {198, "..#####/.##..../#.#..../#.####./######./#.#..../#.#####/......."},
    {208, "####./#..#./#...#/###.#/#...#/#..#./####./....."},
    {215, "...../...../.#.#./..#../.#.#./...../...../....."},
    {216, ".###./#..##/#.#.#/#.#.#/#.#.#/##..#/.###./....."},
    {222, "#..../####./#...#/#...#/####./#..../#..../....."},
    {223, ".###./#...#/#..#./#.##./#...#/#...#/#.##./#...."},
    {230, "......./......./.##.##./#..#..#/.######/#..#.../.##.###/......."},
    {240, "..##./...#./.####/#...#/#...#/#...#/.###./....."},
    {247, "...../...../..#../...../#####/...../..#../....."},
    {248, "...../...../.###./#..##/#.#.#/##..#/.###./....."},
    {254, "#..../#..../####./#...#/#...#/####./#..../#...."},
};

static void build_glyph(int cp, Bitmap *out)
{
    memset(out, 0, sizeof *out);
    if (cp == 160) { bitmap_from_string(out, eb_font_ascii[0]); return; }
    if (cp == 173) { bitmap_from_string(out, eb_font_ascii['-' - 32]); return; }
    if (cp >= 32 && cp <= 126) { bitmap_from_string(out, eb_font_ascii[cp - 32]); return; }
    for (size_t i = 0; i < sizeof hand/sizeof *hand; i++)
        if (hand[i].cp == cp) { bitmap_from_string(out, hand[i].art); return; }
    for (size_t i = 0; i < sizeof accented/sizeof *accented; i++)
        if (accented[i].cp == cp)
        {
            bitmap_from_string(out, eb_font_ascii[accented[i].base - 32]);
            if (accented[i].base == 'i') { out->rows[ROW0 + 1][0] = 0; widen(out, 3); }   // the dot gives way to the mark
            put_mark(out, accented[i].mark);
            return;
        }
    bitmap_from_string(out, eb_font_ascii['?' - 32]);              // no picture for this one
}

void LoadFontDefault(void)
{
    if (defaultFont.glyphs) return;
    const int count = LAST_CP - FIRST_CP + 1, atlasSize = 128;
    Bitmap *bm = (Bitmap *)RL_MALLOC(sizeof(Bitmap)*count);
    for (int i = 0; i < count; i++) build_glyph(FIRST_CP + i, &bm[i]);

    Image atlas = { RL_CALLOC((size_t)atlasSize*atlasSize, 2), atlasSize, atlasSize, 1, PIXELFORMAT_UNCOMPRESSED_GRAY_ALPHA };
    unsigned char *px = (unsigned char *)atlas.data;
    defaultFont.baseSize = CELL_H;
    defaultFont.glyphCount = count;
    defaultFont.glyphPadding = 0;
    defaultFont.recs = (Rectangle *)RL_MALLOC(sizeof(Rectangle)*count);
    defaultFont.glyphs = (GlyphInfo *)RL_MALLOC(sizeof(GlyphInfo)*count);
    // shelves: glyph boxes are put left to right, one blank pixel apart
    int x = 1, y = 1;
    for (int i = 0; i < count; i++)
    {
        int w = bm[i].w ? bm[i].w : 1;
        if (x + w + 1 > atlasSize) { x = 1; y += CELL_H + 1; }
        for (int gy = 0; gy < CELL_H; gy++)
            for (int gx = 0; gx < w; gx++)
                if (bm[i].rows[gy][gx]) { px[((y + gy)*atlasSize + x + gx)*2] = 255; px[((y + gy)*atlasSize + x + gx)*2 + 1] = 255; }
        defaultFont.recs[i] = (Rectangle){ (float)x, (float)y, (float)w, (float)CELL_H };
        defaultFont.glyphs[i] = (GlyphInfo){ FIRST_CP + i, 0, 0, 0, { 0 } };
        x += w + 1;
    }
    for (int i = 0; i < count; i++) defaultFont.glyphs[i].image = ImageFromImage(atlas, defaultFont.recs[i]);
    defaultFont.texture = LoadTextureFromImage(atlas);
    UnloadImage(atlas);
    RL_FREE(bm);
    TRACELOG(LOG_INFO, "FONT: Default font loaded successfully (%i glyphs)", count);
}

void UnloadFontDefault(void)
{
    for (int i = 0; i < defaultFont.glyphCount; i++) UnloadImage(defaultFont.glyphs[i].image);
    if (defaultFont.texture.id) UnloadTexture(defaultFont.texture);
    RL_FREE(defaultFont.glyphs);
    RL_FREE(defaultFont.recs);
    defaultFont = (Font){ 0 };
}

Font GetFontDefault(void)
{
    if (defaultFont.texture.id == 0) LoadFontDefault();     // made on first use, once graphics run
    return defaultFont;
}

// ---------------------------------------------------------------------------------
// Loading
// ---------------------------------------------------------------------------------
static bool ext_is(const char *ext, const char *want)
{
    if (!ext) return false;
    if (*ext == '.') ext++;
    for (; *want; want++, ext++) if (tolower_ascii(*ext) != *want) return false;
    return *ext == 0;
}

bool IsFontValid(Font font)
{
    return font.baseSize > 0 && font.glyphCount > 0 && font.texture.id > 0 && font.recs && font.glyphs;
}

GlyphInfo *LoadFontData(const unsigned char *fileData, int dataSize, int fontSize, const int *codepoints, int codepointCount, int type, int *glyphCount)
{
    if (glyphCount) *glyphCount = 0;
    if (!fileData || dataSize <= 0) return NULL;
    stbtt_fontinfo info;
    if (!stbtt_InitFont(&info, fileData, 0)) { TRACELOG(LOG_WARNING, "FONT: Failed to process TTF font data"); return NULL; }

    float scale = stbtt_ScaleForPixelHeight(&info, (float)fontSize);
    int ascent = 0, descent = 0, gap = 0;
    stbtt_GetFontVMetrics(&info, &ascent, &descent, &gap);
    int top = (int)((float)ascent*scale);

    int asked = codepointCount > 0 ? codepointCount : TTF_DEFAULT_COUNT;
    GlyphInfo *glyphs = (GlyphInfo *)RL_CALLOC((size_t)asked, sizeof(GlyphInfo));
    int count = 0;
    for (int k = 0; k < asked; k++)
    {
        int cp = (codepoints && codepointCount > 0) ? codepoints[k] : TTF_DEFAULT_FIRST + k;
        int gi = stbtt_FindGlyphIndex(&info, cp);
        if (gi == 0) continue;                                   // the font has nothing for this one
        GlyphInfo *g = &glyphs[count++];
        g->value = cp;
        int adv = 0, bearing = 0, w = 0, h = 0, ox = 0, oy = 0;
        stbtt_GetGlyphHMetrics(&info, gi, &adv, &bearing);
        g->advanceX = (int)((float)adv*scale);
        unsigned char *bits = NULL;
        if (type == FONT_SDF)
        {
            if (cp != ' ') bits = stbtt_GetCodepointSDF(&info, scale, cp, SDF_PADDING, SDF_ON_EDGE, SDF_DIST_SCALE, &w, &h, &ox, &oy);
        }
        else bits = stbtt_GetCodepointBitmap(&info, scale, scale, cp, &w, &h, &ox, &oy);
        if (type == FONT_BITMAP && bits)
            for (int k = 0; k < w*h; k++) bits[k] = bits[k] < 80 ? 0 : 255;          // no anti-aliasing
        g->offsetX = ox;
        g->offsetY = oy + top;
        if (bits && w > 0 && h > 0)
        {
            g->image = (Image){ RL_MALLOC((size_t)w*h), w, h, 1, PIXELFORMAT_UNCOMPRESSED_GRAYSCALE };
            memcpy(g->image.data, bits, (size_t)w*h);
            STBTT_free(bits, NULL);
        }
        else
        {
            if (bits) STBTT_free(bits, NULL);
            // nothing to draw (a space): a clear picture as wide as the advance
            int bw = g->advanceX > 0 ? g->advanceX : 1;
            g->offsetX = g->offsetY = 0;
            g->image = GenImageColor(bw, fontSize, BLANK);
            ImageFormat(&g->image, PIXELFORMAT_UNCOMPRESSED_GRAYSCALE);
        }
    }
    if (count < asked) TRACELOG(LOG_WARNING, "FONT: Requested codepoints glyphs found: [%i/%i]", count, asked);
    if (glyphCount) *glyphCount = count;
    return glyphs;
}

void UnloadFontData(GlyphInfo *glyphs, int glyphCount)
{
    if (!glyphs) return;
    for (int i = 0; i < glyphCount; i++) UnloadImage(glyphs[i].image);
    RL_FREE(glyphs);
}

Image GenImageFontAtlas(const GlyphInfo *glyphs, Rectangle **glyphRecs, int glyphCount, int fontSize, int padding, int packMethod)
{
    Image atlas = { 0 };
    if (glyphRecs) *glyphRecs = NULL;
    if (!glyphs || glyphCount <= 0) return atlas;
    Rectangle *recs = (Rectangle *)RL_CALLOC((size_t)glyphCount, sizeof(Rectangle));

    // a power-of-two square with some room to spare over the glyphs' total area
    float area = 0;
    for (int i = 0; i < glyphCount; i++) area += (float)((glyphs[i].image.width + 2*padding)*(glyphs[i].image.height + 2*padding));
    float guess = sqrtf(area)*1.3f;
    int size = (int)powf(2, ceilf(logf(guess)/logf(2)));
    atlas = (Image){ RL_CALLOC((size_t)size*size, 1), size, size, 1, PIXELFORMAT_UNCOMPRESSED_GRAYSCALE };

    if (packMethod == 1)
    {
        stbrp_context ctx;
        stbrp_node *nodes = (stbrp_node *)RL_MALLOC(sizeof(stbrp_node)*size);
        stbrp_rect *rects = (stbrp_rect *)RL_CALLOC((size_t)glyphCount, sizeof(stbrp_rect));
        stbrp_init_target(&ctx, size, size, nodes, size);
        for (int i = 0; i < glyphCount; i++) { rects[i].id = i; rects[i].w = (stbrp_coord)(glyphs[i].image.width + 2*padding); rects[i].h = (stbrp_coord)(glyphs[i].image.height + 2*padding); }
        stbrp_pack_rects(&ctx, rects, glyphCount);
        for (int i = 0; i < glyphCount; i++)
        {
            if (!rects[i].was_packed) { TRACELOG(LOG_WARNING, "FONT: Failed to package character (%i)", i); continue; }
            recs[i] = (Rectangle){ (float)(rects[i].x + padding), (float)(rects[i].y + padding), (float)glyphs[i].image.width, (float)glyphs[i].image.height };
            for (int y = 0; y < glyphs[i].image.height; y++)
                memcpy((unsigned char *)atlas.data + (size_t)(rects[i].y + padding + y)*size + rects[i].x + padding,
                       (unsigned char *)glyphs[i].image.data + (size_t)y*glyphs[i].image.width, (size_t)glyphs[i].image.width);
        }
        RL_FREE(rects); RL_FREE(nodes);
    }
    else
    {
        // rows of glyphs, each row a font-size plus padding tall; a glyph that would not fit starts the next row
        int x = padding, y = padding;
        for (int i = 0; i < glyphCount; i++)
        {
            const Image *gi = &glyphs[i].image;
            if (i > 0 && x + gi->width + 2*padding >= size)
            {
                x = padding;
                y += fontSize + 2*padding;
                if (y > size - fontSize - padding)
                {
                    for (int j = i; j < glyphCount; j++) TRACELOG(LOG_WARNING, "FONT: Failed to package character (%i)", j);
                    break;
                }
            }
            for (int gy = 0; gy < gi->height; gy++)
                memcpy((unsigned char *)atlas.data + (size_t)(y + gy)*size + x, (unsigned char *)gi->data + (size_t)gy*gi->width, (size_t)gi->width);
            recs[i] = (Rectangle){ (float)x, (float)y, (float)gi->width, (float)gi->height };
            x += gi->width + 2*padding;
        }
    }

    // white glyphs whose alpha is the coverage, so text takes the colour of its tint
    size_t n = (size_t)size*size;
    unsigned char *ga = (unsigned char *)RL_MALLOC(n*2);
    for (size_t i = 0; i < n; i++) { ga[i*2] = 255; ga[i*2 + 1] = ((unsigned char *)atlas.data)[i]; }
    RL_FREE(atlas.data);
    atlas.data = ga;
    atlas.format = PIXELFORMAT_UNCOMPRESSED_GRAY_ALPHA;
    if (glyphRecs) *glyphRecs = recs; else RL_FREE(recs);
    return atlas;
}

static Font from_ttf(const unsigned char *data, int size, int fontSize, const int *codepoints, int codepointCount)
{
    Font font = { 0 };
    font.baseSize = fontSize;
    font.glyphPadding = TTF_GLYPH_PADDING;
    font.glyphs = LoadFontData(data, size, fontSize, codepoints, codepointCount, FONT_DEFAULT, &font.glyphCount);
    if (!font.glyphs) return font;
    Image atlas = GenImageFontAtlas(font.glyphs, &font.recs, font.glyphCount, fontSize, font.glyphPadding, 0);
    font.texture = LoadTextureFromImage(atlas);
    // each glyph's own picture now comes from the atlas, with alpha, so it can be drawn into images
    for (int i = 0; i < font.glyphCount; i++)
    {
        UnloadImage(font.glyphs[i].image);
        font.glyphs[i].image = ImageFromImage(atlas, font.recs[i]);
    }
    UnloadImage(atlas);
    return font;
}

Font LoadFontFromMemory(const char *fileType, const unsigned char *fileData, int dataSize, int fontSize, const int *codepoints, int codepointCount)
{
    Font font = { 0 };
    if (ext_is(fileType, "ttf") || ext_is(fileType, "otf"))
    {
        font = from_ttf(fileData, dataSize, fontSize, codepoints, codepointCount);
        if (font.texture.id) { SetTextureFilter(font.texture, TEXTURE_FILTER_POINT); TRACELOG(LOG_INFO, "FONT: Data loaded successfully (%i pixel size | %i glyphs)", font.baseSize, font.glyphCount); }
    }
    else TRACELOG(LOG_WARNING, "FONT: Data format not supported");
    return font;
}

static Font LoadBMFont(const char *fileName);

Font LoadFontEx(const char *fileName, int fontSize, const int *codepoints, int codepointCount)
{
    Font font = { 0 };
    const char *ext = GetFileExtension(fileName);
    if (ext_is(ext, "fnt")) return LoadBMFont(fileName);
    if (ext_is(ext, "ttf") || ext_is(ext, "otf"))
    {
        int size = 0;
        unsigned char *data = LoadFileData(fileName, &size);
        if (data) { font = LoadFontFromMemory(ext, data, size, fontSize, codepoints, codepointCount); UnloadFileData(data); }
    }
    else
    {
        Image im = LoadImage(fileName);
        if (im.data) { font = LoadFontFromImage(im, MAGENTA, 32); UnloadImage(im); }
    }
    if (!IsFontValid(font))
    {
        TRACELOG(LOG_WARNING, "FONT: [%s] Failed to load font, using default font", fileName);
        font = GetFontDefault();
    }
    return font;
}

Font LoadFont(const char *fileName) { return LoadFontEx(fileName, TTF_DEFAULT_SIZE, NULL, 0); }

void UnloadFont(Font font)
{
    if (font.texture.id == defaultFont.texture.id && defaultFont.texture.id != 0) return;     // never the built-in one
    UnloadFontData(font.glyphs, font.glyphCount);
    if (font.texture.id) UnloadTexture(font.texture);
    RL_FREE(font.recs);
}

// A font picture: letters one after another with a key colour between them, rows separated by
// whole key-colour lines. firstChar is the character of the first picture.
Font LoadFontFromImage(Image image, Color key, int firstChar)
{
    Font font = { 0 };
    if (!image.data || image.width < 1 || image.height < 1) return font;
    Color *c = LoadImageColors(image);
    int w = image.width, h = image.height;
#define IS_KEY(x, y) (c[(y)*w + (x)].r == key.r && c[(y)*w + (x)].g == key.g && c[(y)*w + (x)].b == key.b && c[(y)*w + (x)].a == key.a)
    enum { MAXG = 256 };
    Rectangle rec[MAXG];
    int count = 0;
    int y = 0;
    while (y < h && count < MAXG)
    {
        // a band: rows up to the next row that is all key colour
        while (y < h) { bool all = true; for (int x = 0; x < w && all; x++) all = IS_KEY(x, y); if (!all) break; y++; }
        if (y >= h) break;
        int y0 = y;
        while (y < h) { bool all = true; for (int x = 0; x < w && all; x++) all = IS_KEY(x, y); if (all) break; y++; }
        int bandH = y - y0;
        // within the band, a letter is a run of columns that are not all key colour
        int x = 0;
        while (x < w && count < MAXG)
        {
            while (x < w) { bool all = true; for (int yy = y0; yy < y && all; yy++) all = IS_KEY(x, yy); if (!all) break; x++; }
            if (x >= w) break;
            int x0 = x;
            while (x < w) { bool all = true; for (int yy = y0; yy < y && all; yy++) all = IS_KEY(x, yy); if (all) break; x++; }
            rec[count++] = (Rectangle){ (float)x0, (float)y0, (float)(x - x0), (float)bandH };
        }
    }
#undef IS_KEY
    // the picture itself, with the key colour made clear
    Image copy = ImageCopy(image);
    ImageFormat(&copy, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    Color *cc = (Color *)copy.data;
    for (int i = 0; i < w*h; i++) if (c[i].r == key.r && c[i].g == key.g && c[i].b == key.b && c[i].a == key.a) cc[i] = BLANK;
    MemFree(c);

    font.baseSize = count > 0 ? (int)rec[0].height : 0;
    font.glyphCount = count;
    font.glyphPadding = 0;
    font.texture = LoadTextureFromImage(copy);
    font.recs = (Rectangle *)RL_MALLOC(sizeof(Rectangle)*(count > 0 ? count : 1));
    font.glyphs = (GlyphInfo *)RL_CALLOC((size_t)(count > 0 ? count : 1), sizeof(GlyphInfo));
    for (int i = 0; i < count; i++)
    {
        font.recs[i] = rec[i];
        font.glyphs[i].value = firstChar + i;
        font.glyphs[i].image = ImageFromImage(copy, rec[i]);
    }
    UnloadImage(copy);
    return font;
}

// AngelCode bitmap font text files: "char id=65 x=.. y=.. width=.. height=.. xoffset=.. yoffset=.. xadvance=.."
static int field(const char *line, const char *name, int def)
{
    char key[32];
    snprintf(key, sizeof key, " %s=", name);
    const char *p = strstr(line, key);
    return p ? atoi(p + strlen(key)) : def;
}

static Font LoadBMFont(const char *fileName)
{
    Font font = { 0 };
    char *text = LoadFileText(fileName);
    if (!text) return font;
    char pageFile[512] = "";
    int size = 0, chars = 0;
    // first pass: size, page picture and how many characters there are
    for (char *line = text; line && *line;)
    {
        char *next = strchr(line, '\n');
        if (!strncmp(line, "info ", 5)) size = abs(field(line, "size", 0));
        else if (!strncmp(line, "page ", 5))
        {
            char *f = strstr(line, "file=\"");
            if (f && !pageFile[0]) { f += 6; char *e = strchr(f, '"'); if (e) { snprintf(pageFile, sizeof pageFile, "%.*s", (int)(e - f), f); } }
        }
        else if (!strncmp(line, "char ", 5)) chars++;
        line = next ? next + 1 : NULL;
    }
    if (chars == 0 || !pageFile[0]) { UnloadFileText(text); TRACELOG(LOG_WARNING, "FONT: [%s] Invalid BMFont file", fileName); return font; }
    char dir[512];
    snprintf(dir, sizeof dir, "%s", GetDirectoryPath(fileName));
    Image page = LoadImage(TextFormat("%s/%s", dir, pageFile));
    if (!page.data) { UnloadFileText(text); return font; }
    if (page.format != PIXELFORMAT_UNCOMPRESSED_GRAY_ALPHA && page.format != PIXELFORMAT_UNCOMPRESSED_R8G8B8A8) ImageFormat(&page, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    font.baseSize = size;
    font.glyphCount = chars;
    font.glyphPadding = 0;
    font.recs = (Rectangle *)RL_MALLOC(sizeof(Rectangle)*chars);
    font.glyphs = (GlyphInfo *)RL_CALLOC((size_t)chars, sizeof(GlyphInfo));
    int i = 0;
    for (char *line = text; line && *line && i < chars;)
    {
        char *next = strchr(line, '\n');
        if (!strncmp(line, "char ", 5))
        {
            font.recs[i] = (Rectangle){ (float)field(line, "x", 0), (float)field(line, "y", 0), (float)field(line, "width", 0), (float)field(line, "height", 0) };
            font.glyphs[i].value = field(line, "id", 0);
            font.glyphs[i].offsetX = field(line, "xoffset", 0);
            font.glyphs[i].offsetY = field(line, "yoffset", 0);
            font.glyphs[i].advanceX = field(line, "xadvance", 0);
            font.glyphs[i].image = ImageFromImage(page, font.recs[i]);
            i++;
        }
        line = next ? next + 1 : NULL;
    }
    font.texture = LoadTextureFromImage(page);
    UnloadImage(page);
    UnloadFileText(text);
    return font;
}

bool ExportFontAsCode(Font font, const char *fileName)
{
    if (!IsFontValid(font) || !fileName) return false;
    // the atlas as an array, then one line per glyph
    Image atlas = LoadImageFromTexture(font.texture);
    if (!atlas.data) return false;
    int size = GetPixelDataSize(atlas.width, atlas.height, atlas.format);
    size_t cap = (size_t)size*6 + (size_t)font.glyphCount*128 + 2048;
    char *out = (char *)MemAlloc((unsigned int)cap);
    size_t n = (size_t)snprintf(out, cap, "// Font exported by EndBullet: %d glyphs, %d pixels, atlas %dx%d (format %d)\n\n#define FONT_BASE_SIZE %d\n#define FONT_GLYPH_COUNT %d\n#define FONT_ATLAS_WIDTH %d\n#define FONT_ATLAS_HEIGHT %d\n#define FONT_ATLAS_FORMAT %d\n\nstatic const unsigned char fontAtlas[%d] = {",
                                font.glyphCount, font.baseSize, atlas.width, atlas.height, atlas.format, font.baseSize, font.glyphCount, atlas.width, atlas.height, atlas.format, size);
    const unsigned char *d = (const unsigned char *)atlas.data;
    for (int i = 0; i < size; i++) n += (size_t)snprintf(out + n, cap - n, "%s%u,", i%24 == 0 ? "\n    " : "", d[i]);
    n += (size_t)snprintf(out + n, cap - n, "\n};\n\n// value, x, y, width, height, offsetX, offsetY, advanceX\nstatic const int fontGlyphs[%d][8] = {\n", font.glyphCount);
    for (int i = 0; i < font.glyphCount; i++)
        n += (size_t)snprintf(out + n, cap - n, "    { %d, %d, %d, %d, %d, %d, %d, %d },\n", font.glyphs[i].value, (int)font.recs[i].x, (int)font.recs[i].y,
                              (int)font.recs[i].width, (int)font.recs[i].height, font.glyphs[i].offsetX, font.glyphs[i].offsetY, font.glyphs[i].advanceX);
    snprintf(out + n, cap - n, "};\n");
    UnloadImage(atlas);
    bool ok = SaveFileText(fileName, out);
    MemFree(out);
    return ok;
}

// ---------------------------------------------------------------------------------
// Glyph lookup
// ---------------------------------------------------------------------------------
int GetGlyphIndex(Font font, int codepoint)
{
    if (font.glyphCount <= 0 || !font.glyphs) return 0;
    // fonts made from a run of codepoints answer straight away
    int guess = codepoint - font.glyphs[0].value;
    if (guess >= 0 && guess < font.glyphCount && font.glyphs[guess].value == codepoint) return guess;
    int question = 0;
    for (int i = 0; i < font.glyphCount; i++)
    {
        if (font.glyphs[i].value == codepoint) return i;
        if (font.glyphs[i].value == '?') question = i;
    }
    return question;                                         // not there: show a question mark
}

GlyphInfo GetGlyphInfo(Font font, int codepoint) { return font.glyphs[GetGlyphIndex(font, codepoint)]; }
Rectangle GetGlyphAtlasRec(Font font, int codepoint) { return font.recs[GetGlyphIndex(font, codepoint)]; }

// ---------------------------------------------------------------------------------
// Measuring
// ---------------------------------------------------------------------------------
Vector2 MeasureTextCodepoints(Font font, const int *codepoints, int length, float fontSize, float spacing)
{
    Vector2 size = { 0, 0 };
    if (!font.texture.id || !codepoints || length <= 0) return size;
    float scale = fontSize/font.baseSize, widest = 0, line = 0;
    int longestRun = 0, run = 0;
    float height = fontSize;
    for (int i = 0; i < length; i++)
    {
        run++;
        if (codepoints[i] == '\n')
        {
            if (line > widest) widest = line;
            line = 0; run = 0;
            height += fontSize + lineGap;
        }
        else
        {
            int gi = GetGlyphIndex(font, codepoints[i]);
            line += font.glyphs[gi].advanceX ? font.glyphs[gi].advanceX : font.recs[gi].width + font.glyphs[gi].offsetX;
        }
        if (run > longestRun) longestRun = run;
    }
    if (line > widest) widest = line;
    size.x = widest*scale + (float)((longestRun - 1)*spacing);
    size.y = height;
    return size;
}

Vector2 MeasureTextEx(Font font, const char *text, float fontSize, float spacing)
{
    Vector2 size = { 0, 0 };
    if (!font.texture.id || !text || !*text) return size;
    float scale = fontSize/font.baseSize, widest = 0, line = 0, height = fontSize;
    int bytes = (int)strlen(text), longestRun = 0, run = 0;
    for (int i = 0; i < bytes;)
    {
        int step = 0;
        int cp = GetCodepoint(text + i, &step);
        i += step > 0 ? step : 1;
        run++;
        if (cp == '\n')
        {
            if (line > widest) widest = line;
            line = 0; run = 0;
            height += fontSize + lineGap;
        }
        else
        {
            int gi = GetGlyphIndex(font, cp);
            line += font.glyphs[gi].advanceX ? font.glyphs[gi].advanceX : font.recs[gi].width + font.glyphs[gi].offsetX;
        }
        if (run > longestRun) longestRun = run;
    }
    if (line > widest) widest = line;
    size.x = widest*scale + (float)((longestRun - 1)*spacing);
    size.y = height;
    return size;
}

int MeasureText(const char *text, int fontSize)
{
    Font f = GetFontDefault();
    if (!f.texture.id) return 0;
    const int base = 10;
    if (fontSize < base) fontSize = base;
    return (int)MeasureTextEx(f, text, (float)fontSize, (float)(fontSize/base)).x;
}

// ---------------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------------
void DrawTextCodepoint(Font font, int codepoint, Vector2 position, float fontSize, Color tint)
{
    if (!font.texture.id) return;
    int gi = GetGlyphIndex(font, codepoint);
    float scale = fontSize/font.baseSize, pad = (float)font.glyphPadding;
    Rectangle from = { font.recs[gi].x - pad, font.recs[gi].y - pad, font.recs[gi].width + 2.0f*pad, font.recs[gi].height + 2.0f*pad };
    Rectangle to = { position.x + font.glyphs[gi].offsetX*scale - pad*scale, position.y + font.glyphs[gi].offsetY*scale - pad*scale,
                     (font.recs[gi].width + 2.0f*pad)*scale, (font.recs[gi].height + 2.0f*pad)*scale };
    DrawTexturePro(font.texture, from, to, (Vector2){ 0, 0 }, 0.0f, tint);
}

// Lays a line of codepoints out from the pen and draws each one (spaces and tabs only move the pen)
static void lay_out(Font font, const int *cps, int n, float fontSize, float spacing, Color tint)
{
    float scale = fontSize/font.baseSize, penX = 0, penY = 0;
    for (int i = 0; i < n; i++)
    {
        int cp = cps[i];
        if (cp == '\n') { penX = 0; penY += fontSize + lineGap; continue; }
        int gi = GetGlyphIndex(font, cp);
        if (cp != ' ' && cp != '\t') DrawTextCodepoint(font, cp, (Vector2){ penX, penY }, fontSize, tint);
        penX += (font.glyphs[gi].advanceX ? font.glyphs[gi].advanceX*scale : font.recs[gi].width*scale) + spacing;
    }
}

void DrawTextCodepoints(Font font, const int *codepoints, int codepointCount, Vector2 position, float fontSize, float spacing, Color tint)
{
    if (!font.texture.id || !codepoints) return;
    rlPushMatrix();
    rlTranslatef(position.x, position.y, 0.0f);
    lay_out(font, codepoints, codepointCount, fontSize, spacing, tint);
    rlPopMatrix();
}

void DrawTextPro(Font font, const char *text, Vector2 position, Vector2 origin, float rotation, float fontSize, float spacing, Color tint)
{
    if (!font.texture.id || !text) return;
    int n = 0;
    int *cps = LoadCodepoints(text, &n);
    rlPushMatrix();
    rlTranslatef(position.x, position.y, 0.0f);
    rlRotatef(rotation, 0.0f, 0.0f, 1.0f);
    rlTranslatef(-origin.x, -origin.y, 0.0f);
    lay_out(font, cps, n, fontSize, spacing, tint);
    rlPopMatrix();
    UnloadCodepoints(cps);
}

void DrawTextEx(Font font, const char *text, Vector2 position, float fontSize, float spacing, Color tint)
{
    DrawTextPro(font, text, position, (Vector2){ 0, 0 }, 0.0f, fontSize, spacing, tint);
}

void DrawText(const char *text, int posX, int posY, int fontSize, Color color)
{
    Font f = GetFontDefault();
    if (!f.texture.id) return;
    const int base = 10;
    if (fontSize < base) fontSize = base;
    DrawTextEx(f, text, (Vector2){ (float)posX, (float)posY }, (float)fontSize, (float)(fontSize/base), color);
}

void DrawFPS(int posX, int posY)
{
    int fps = GetFPS();
    Color c = fps >= 30 ? LIME : (fps >= 15 ? ORANGE : RED);
    DrawText(TextFormat("%2i FPS", fps), posX, posY, 20, c);
}
