// Text helpers: formatting, searching and editing strings, UTF-8 coding, and a few small
// helpers that sit with them (hex colours, point-in-rectangle). Functions that return a plain
// char pointer without "Alloc" in the name use a buffer of their own that the next call reuses.
#include "rl_internal.h"
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FORMAT_SLOTS   4
#define SLOT_SIZE      1024
#define SPLIT_MAX      128

// ---- a few rotating scratch buffers ----
static char *scratch(void)
{
    static char slots[FORMAT_SLOTS][SLOT_SIZE];
    static int next;
    char *s = slots[next];
    next = (next + 1)%FORMAT_SLOTS;
    s[0] = 0;
    return s;
}

const char *TextFormat(const char *text, ...)
{
    char *out = scratch();
    va_list args;
    va_start(args, text);
    int n = vsnprintf(out, SLOT_SIZE, text, args);
    va_end(args);
    if (n >= SLOT_SIZE) memcpy(out + SLOT_SIZE - 4, "...", 4);       // too long: end it with dots
    return out;
}

// ---- numbers ----
int TextToInteger(const char *text)
{
    if (!text) return 0;
    bool negative = *text == '-';
    if (*text == '-' || *text == '+') text++;
    int v = 0;
    while (*text >= '0' && *text <= '9') v = v*10 + (*text++ - '0');
    return negative ? -v : v;
}

float TextToFloat(const char *text)
{
    if (!text) return 0.0f;
    bool negative = *text == '-';
    if (*text == '-' || *text == '+') text++;
    float v = 0.0f;
    while (*text >= '0' && *text <= '9') v = v*10.0f + (float)(*text++ - '0');
    if (*text == '.')
    {
        float scale = 0.1f;
        for (text++; *text >= '0' && *text <= '9'; text++, scale *= 0.1f) v += (float)(*text - '0')*scale;
    }
    return negative ? -v : v;
}

// ---- UTF-8 ----
// How many bytes long a sequence starting with this byte is (0 when it cannot start one)
static int seq_length(unsigned char lead)
{
    if (lead < 0x80) return 1;
    if ((lead & 0xe0) == 0xc0) return 2;
    if ((lead & 0xf0) == 0xe0) return 3;
    if ((lead & 0xf8) == 0xf0) return 4;
    return 0;
}

int GetCodepoint(const char *text, int *codepointSize)
{
    const unsigned char *s = (const unsigned char *)text;
    int dummy;
    if (!codepointSize) codepointSize = &dummy;
    *codepointSize = 1;
    if (!s) return '?';
    int len = seq_length(s[0]);
    if (len == 0) return '?';
    if (len == 1) return s[0];
    unsigned int cp = s[0] & (0xffu >> (len + 1));
    for (int i = 1; i < len; i++)
    {
        if ((s[i] & 0xc0) != 0x80) { *codepointSize = i; return '?'; }    // cut short: the bytes that did fit
        cp = (cp << 6) | (s[i] & 0x3f);
    }
    *codepointSize = len;
    static const unsigned int smallest[5] = { 0, 0, 0x80, 0x800, 0x10000 };
    if (cp < smallest[len] || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) return '?';   // overlong, too big, surrogate
    return (int)cp;
}

int GetCodepointNext(const char *text, int *codepointSize) { return GetCodepoint(text, codepointSize); }

int GetCodepointPrevious(const char *text, int *codepointSize)
{
    const char *p = text;
    int back = 0;
    // step back over continuation bytes, at most three
    do { p--; back++; } while (back < 4 && ((unsigned char)*p & 0xc0) == 0x80);
    int size = 0;
    int cp = GetCodepoint(p, &size);
    if (size != back) { cp = '?'; size = 1; }                   // what lies before is not one whole character
    if (codepointSize) *codepointSize = size;
    return cp;
}

const char *CodepointToUTF8(int codepoint, int *utf8Size)
{
    static char buf[8];
    int n;
    memset(buf, 0, sizeof buf);
    if (codepoint <= 0x7f) { buf[0] = (char)codepoint; n = 1; }
    else if (codepoint <= 0x7ff) { buf[0] = (char)(0xc0 | (codepoint >> 6)); buf[1] = (char)(0x80 | (codepoint & 0x3f)); n = 2; }
    else if (codepoint <= 0xffff) { buf[0] = (char)(0xe0 | (codepoint >> 12)); buf[1] = (char)(0x80 | ((codepoint >> 6) & 0x3f)); buf[2] = (char)(0x80 | (codepoint & 0x3f)); n = 3; }
    else if (codepoint <= 0x10ffff)
    {
        buf[0] = (char)(0xf0 | (codepoint >> 18)); buf[1] = (char)(0x80 | ((codepoint >> 12) & 0x3f));
        buf[2] = (char)(0x80 | ((codepoint >> 6) & 0x3f)); buf[3] = (char)(0x80 | (codepoint & 0x3f)); n = 4;
    }
    else n = 0;
    if (utf8Size) *utf8Size = n;
    return buf;
}

int GetCodepointCount(const char *text)
{
    int count = 0;
    if (!text) return 0;
    for (const char *p = text; *p;) { int step; GetCodepoint(p, &step); p += step; count++; }
    return count;
}

int *LoadCodepoints(const char *text, int *count)
{
    int n = GetCodepointCount(text);
    if (count) *count = n;
    int *out = (int *)calloc((size_t)(n > 0 ? n : 1), sizeof(int));
    const char *p = text;
    for (int i = 0; i < n; i++) { int step; out[i] = GetCodepoint(p, &step); p += step; }
    return out;
}
void UnloadCodepoints(int *codepoints) { free(codepoints); }

char *LoadUTF8(const int *codepoints, int length)
{
    size_t cap = (size_t)(length > 0 ? length : 0)*4 + 1;
    char *out = (char *)MemAlloc((unsigned int)cap);
    size_t at = 0;
    for (int i = 0; i < length; i++)
    {
        int n;
        const char *enc = CodepointToUTF8(codepoints[i], &n);
        memcpy(out + at, enc, (size_t)n);
        at += (size_t)n;
    }
    out[at] = 0;
    return out;
}
void UnloadUTF8(char *text) { MemFree(text); }

// ---- measuring and searching ----
unsigned int TextLength(const char *text) { return text ? (unsigned int)strlen(text) : 0; }
bool TextIsEqual(const char *a, const char *b) { return a && b && strcmp(a, b) == 0; }

int TextCopy(char *dst, const char *src)
{
    if (!dst || !src) return 0;
    size_t n = strlen(src);
    memcpy(dst, src, n + 1);
    return (int)n;
}

int TextFindIndex(const char *text, const char *search)
{
    if (!text || !search) return -1;
    const char *hit = strstr(text, search);
    return hit ? (int)(hit - text) : -1;
}

void TextAppend(char *text, const char *append, int *position)
{
    if (!text || !append || !position) return;
    size_t n = strlen(append);
    memcpy(text + *position, append, n + 1);
    *position += (int)n;
}

// ---- pieces ----
const char *TextSubtext(const char *text, int position, int length)
{
    char *out = scratch();
    int size = (int)TextLength(text);
    if (!text || position < 0 || position >= size || length <= 0) return out;
    if (length >= SLOT_SIZE) length = SLOT_SIZE - 1;
    if (position + length > size) length = size - position;
    memcpy(out, text + position, (size_t)length);
    out[length] = 0;
    return out;
}

const char *TextRemoveSpaces(const char *text)
{
    char *out = scratch();
    if (!text) return out;
    int n = 0;
    for (; *text && n < SLOT_SIZE - 1; text++) if (*text != ' ') out[n++] = *text;
    out[n] = 0;
    return out;
}

char *GetTextBetween(const char *text, const char *begin, const char *end)
{
    static char buf[SLOT_SIZE];
    buf[0] = 0;
    if (!text || !begin || !end) return buf;
    const char *from = strstr(text, begin);
    if (!from) return buf;
    from += strlen(begin);
    const char *to = strstr(from, end);
    if (!to) return buf;
    size_t n = (size_t)(to - from);
    if (n >= SLOT_SIZE) n = SLOT_SIZE - 1;
    memcpy(buf, from, n);
    buf[n] = 0;
    return buf;
}

// The string with [at, at+cut) replaced by `with`, in fresh heap memory
static char *splice(const char *text, size_t at, size_t cut, const char *with)
{
    size_t total = strlen(text), wl = strlen(with);
    char *out = (char *)MemAlloc((unsigned int)(total - cut + wl + 1));
    memcpy(out, text, at);
    memcpy(out + at, with, wl);
    memcpy(out + at + wl, text + at + cut, total - at - cut + 1);
    return out;
}

static char *keep_in_buffer(char *heap)
{
    static char buf[SLOT_SIZE*4];
    size_t n = strlen(heap);
    if (n >= sizeof buf) n = sizeof buf - 1;
    memcpy(buf, heap, n);
    buf[n] = 0;
    MemFree(heap);
    return buf;
}

char *TextReplaceAlloc(const char *text, const char *search, const char *replacement)
{
    if (!text || !search || !replacement || !*search) return NULL;
    // every place where the search text occurs, left to right, not overlapping
    size_t sl = strlen(search), rl = strlen(replacement), hits = 0;
    for (const char *p = text; (p = strstr(p, search)); p += sl) hits++;
    char *out = (char *)MemAlloc((unsigned int)(strlen(text) + hits*(rl > sl ? rl - sl : 0) + 1));
    char *w = out;
    const char *p = text, *hit;
    while ((hit = strstr(p, search)))
    {
        memcpy(w, p, (size_t)(hit - p)); w += hit - p;
        memcpy(w, replacement, rl); w += rl;
        p = hit + sl;
    }
    strcpy(w, p);
    return out;
}

char *TextReplace(const char *text, const char *search, const char *replacement)
{
    char *heap = TextReplaceAlloc(text, search, replacement);
    if (!heap) { static char none[1]; none[0] = 0; return none; }
    return keep_in_buffer(heap);
}

char *TextReplaceBetweenAlloc(const char *text, const char *begin, const char *end, const char *replacement)
{
    if (!text || !begin || !end || !replacement) return NULL;
    const char *from = strstr(text, begin);
    if (!from) return NULL;
    from += strlen(begin);
    const char *to = strstr(from, end);
    if (!to) return NULL;
    return splice(text, (size_t)(from - text), (size_t)(to - from), replacement);
}

char *TextReplaceBetween(const char *text, const char *begin, const char *end, const char *replacement)
{
    char *heap = TextReplaceBetweenAlloc(text, begin, end, replacement);
    if (!heap) { static char none[1]; none[0] = 0; return none; }
    return keep_in_buffer(heap);
}

char *TextInsertAlloc(const char *text, const char *insert, int position)
{
    if (!text || !insert || position < 0) return NULL;
    size_t at = (size_t)position, len = strlen(text);
    if (at > len) at = len;
    return splice(text, at, 0, insert);
}

char *TextInsert(const char *text, const char *insert, int position)
{
    char *heap = TextInsertAlloc(text, insert, position);
    if (!heap) { static char none[1]; none[0] = 0; return none; }
    return keep_in_buffer(heap);
}

char *TextJoin(char **textList, int count, const char *delimiter)
{
    static char buf[SLOT_SIZE*4];
    buf[0] = 0;
    size_t at = 0, dl = delimiter ? strlen(delimiter) : 0;
    for (int i = 0; i < count && textList; i++)
    {
        size_t n = strlen(textList[i]);
        if (at + n + dl >= sizeof buf) break;
        memcpy(buf + at, textList[i], n); at += n;
        if (i + 1 < count && dl) { memcpy(buf + at, delimiter, dl); at += dl; }
    }
    buf[at] = 0;
    return buf;
}

char **TextSplit(const char *text, char delimiter, int *count)
{
    static char *parts[SPLIT_MAX];
    static char store[SPLIT_MAX][SLOT_SIZE];
    int n = 0;
    if (count) *count = 0;
    if (!text) return parts;
    const char *p = text;
    for (;;)
    {
        const char *stop = p;
        while (*stop && *stop != delimiter) stop++;
        size_t len = (size_t)(stop - p);
        if (len >= SLOT_SIZE) len = SLOT_SIZE - 1;
        memcpy(store[n], p, len);
        store[n][len] = 0;
        parts[n] = store[n];
        n++;
        if (!*stop || n >= SPLIT_MAX) break;
        p = stop + 1;
    }
    if (count) *count = n;
    return parts;
}

char **LoadTextLines(const char *text, int *count)
{
    if (count) *count = 0;
    if (!text) return NULL;
    int n = 1;
    for (const char *p = text; *p; p++) if (*p == '\n') n++;
    char **lines = (char **)MemAlloc((unsigned int)((size_t)n*sizeof(char *)));
    const char *p = text;
    for (int i = 0; i < n; i++)
    {
        const char *stop = strchr(p, '\n');
        size_t len = stop ? (size_t)(stop - p) : strlen(p);
        size_t keep = len;
        lines[i] = (char *)MemAlloc((unsigned int)(keep + 1));
        memcpy(lines[i], p, keep);
        lines[i][keep] = 0;
        p += len + 1;
    }
    if (count) *count = n;
    return lines;
}

void UnloadTextLines(char **lines, int lineCount)
{
    if (!lines) return;
    for (int i = 0; i < lineCount; i++) MemFree(lines[i]);
    MemFree(lines);
}

// ---- case ----
static char *map_chars(const char *text, int (*f)(int))
{
    static char buf[SLOT_SIZE];
    memset(buf, 0, sizeof buf);
    if (!text) return buf;
    for (int i = 0; i < SLOT_SIZE - 1 && text[i]; i++) buf[i] = (char)f((unsigned char)text[i]);
    return buf;
}
static int up_ascii(int c) { return (c >= 'a' && c <= 'z') ? c - 32 : c; }
static int low_ascii(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }
char *TextToUpper(const char *text) { return map_chars(text, up_ascii); }
char *TextToLower(const char *text) { return map_chars(text, low_ascii); }

// Pascal and camel case: underscores go, the letter after one is capitalised
static char *join_words(const char *text, bool firstUpper)
{
    static char buf[SLOT_SIZE];
    memset(buf, 0, sizeof buf);
    if (!text) return buf;
    int n = 0;
    bool up = false;
    for (int i = 0; text[i] && n < SLOT_SIZE - 1; i++)
    {
        if (text[i] == '_') { up = true; continue; }
        buf[n++] = (char)(up || (i == 0 && firstUpper) ? up_ascii((unsigned char)text[i]) : (i == 0 ? low_ascii((unsigned char)text[i]) : text[i]));
        up = false;
    }
    return buf;
}
char *TextToPascal(const char *text) { return join_words(text, true); }
char *TextToCamel(const char *text) { return join_words(text, false); }

char *TextToSnake(const char *text)
{
    static char buf[SLOT_SIZE];
    memset(buf, 0, sizeof buf);
    if (!text) return buf;
    int n = 0;
    for (int i = 0; text[i] && n < SLOT_SIZE - 2; i++)
    {
        unsigned char c = (unsigned char)text[i];
        if (c >= 'A' && c <= 'Z')
        {
            unsigned char prev = i ? (unsigned char)text[i - 1] : 0, next = (unsigned char)text[i + 1];
            bool afterLower = prev >= 'a' && prev <= 'z';
            bool endsAcronym = prev >= 'A' && prev <= 'Z' && next >= 'a' && next <= 'z';
            if (afterLower || endsAcronym) buf[n++] = '_';
            buf[n++] = (char)low_ascii(c);
        }
        else buf[n++] = (char)c;
    }
    return buf;
}

// ---- small helpers that live with the text functions ----
int ColorToInt(Color c) { return (int)(((unsigned)c.r << 24) | ((unsigned)c.g << 16) | ((unsigned)c.b << 8) | c.a); }
Color GetColor(unsigned int hex) { return (Color){ (unsigned char)(hex >> 24), (unsigned char)(hex >> 16), (unsigned char)(hex >> 8), (unsigned char)hex }; }

Color Fade(Color color, float alpha)
{
    if (alpha < 0.0f) alpha = 0.0f;
    if (alpha > 1.0f) alpha = 1.0f;
    color.a = (unsigned char)(255.0f*alpha);
    return color;
}

Color ColorBrightness(Color color, float factor)
{
    if (factor > 1.0f) factor = 1.0f;
    if (factor < -1.0f) factor = -1.0f;
    float r = color.r, g = color.g, b = color.b;
    if (factor < 0.0f) { factor = 1.0f + factor; r *= factor; g *= factor; b *= factor; }
    else { r += (255.0f - r)*factor; g += (255.0f - g)*factor; b += (255.0f - b)*factor; }
    return (Color){ (unsigned char)(r < 0 ? 0 : (r > 255 ? 255 : r)), (unsigned char)(g < 0 ? 0 : (g > 255 ? 255 : g)), (unsigned char)(b < 0 ? 0 : (b > 255 ? 255 : b)), color.a };
}

bool CheckCollisionPointRec(Vector2 p, Rectangle r) { return p.x >= r.x && p.x < r.x + r.width && p.y >= r.y && p.y < r.y + r.height; }
