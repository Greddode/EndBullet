// raylib compatibility: text helpers, UTF-8 and colour helpers (no window needed).
#include "rl_internal.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEXTFORMAT_BUFFERS 4
#define TEXTFORMAT_LENGTH  1024

// Formats into one of a few rotating static buffers (as raylib: valid until reused)
const char *TextFormat(const char *text, ...) {
    static char buffers[TEXTFORMAT_BUFFERS][TEXTFORMAT_LENGTH];
    static int index;
    char *b = buffers[index];
    index = (index + 1) % TEXTFORMAT_BUFFERS;
    va_list args;
    va_start(args, text);
    int n = vsnprintf(b, TEXTFORMAT_LENGTH, text, args);
    va_end(args);
    if (n >= TEXTFORMAT_LENGTH) memcpy(b + TEXTFORMAT_LENGTH - 4, "...", 4);   // cut, as raylib marks it
    return b;
}

int TextToInteger(const char *text) {
    int sign = 1, v = 0;
    if (*text == '-' || *text == '+') { if (*text == '-') sign = -1; text++; }
    for (; *text >= '0' && *text <= '9'; text++) v = v * 10 + (*text - '0');
    return v * sign;
}

float TextToFloat(const char *text) {
    float sign = 1.0f, v = 0.0f;
    if (*text == '-' || *text == '+') { if (*text == '-') sign = -1.0f; text++; }
    for (; *text >= '0' && *text <= '9'; text++) v = v * 10.0f + (float)(*text - '0');
    if (*text == '.') {
        float div = 10.0f;
        for (text++; *text >= '0' && *text <= '9'; text++, div *= 10.0f) v += (float)(*text - '0') / div;
    }
    return v * sign;
}

// ---------- UTF-8 ----------

// The codepoint at text and its length in bytes; '?' (0x3f) for a broken sequence
int GetCodepoint(const char *text, int *codepointSize) {
    const unsigned char *s = (const unsigned char *)text;
    *codepointSize = 1;
    if (!s) return 0x3f;
    if (s[0] < 0x80) return s[0];
    int n = (s[0] & 0xe0) == 0xc0 ? 2 : (s[0] & 0xf0) == 0xe0 ? 3 : (s[0] & 0xf8) == 0xf0 ? 4 : 0;
    if (!n) return 0x3f;
    int cp = s[0] & (0x7f >> n);
    for (int i = 1; i < n; i++) {
        if ((s[i] & 0xc0) != 0x80) { *codepointSize = i; return 0x3f; }
        cp = (cp << 6) | (s[i] & 0x3f);
    }
    *codepointSize = n;
    static const int least[5] = { 0, 0, 0x80, 0x800, 0x10000 };
    if (cp < least[n] || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) return 0x3f;
    return cp;
}

int GetCodepointNext(const char *text, int *codepointSize) { return GetCodepoint(text, codepointSize); }

int GetCodepointPrevious(const char *text, int *codepointSize) {
    const char *p = text;
    int size = 0;
    do { p--; size++; } while (size < 4 && ((unsigned char)*p & 0xc0) == 0x80);
    int cp = GetCodepoint(p, codepointSize);
    *codepointSize = size;
    return cp;
}

const char *CodepointToUTF8(int codepoint, int *utf8Size) {
    static char utf8[6];
    memset(utf8, 0, sizeof utf8);
    int n = 0;
    if (codepoint <= 0x7f) { utf8[0] = (char)codepoint; n = 1; }
    else if (codepoint <= 0x7ff) { utf8[0] = (char)(0xc0 | (codepoint >> 6)); utf8[1] = (char)(0x80 | (codepoint & 0x3f)); n = 2; }
    else if (codepoint <= 0xffff) {
        utf8[0] = (char)(0xe0 | (codepoint >> 12)); utf8[1] = (char)(0x80 | ((codepoint >> 6) & 0x3f));
        utf8[2] = (char)(0x80 | (codepoint & 0x3f)); n = 3;
    } else if (codepoint <= 0x10ffff) {
        utf8[0] = (char)(0xf0 | (codepoint >> 18)); utf8[1] = (char)(0x80 | ((codepoint >> 12) & 0x3f));
        utf8[2] = (char)(0x80 | ((codepoint >> 6) & 0x3f)); utf8[3] = (char)(0x80 | (codepoint & 0x3f)); n = 4;
    }
    *utf8Size = n;
    return utf8;
}

int *LoadCodepoints(const char *text, int *count) {
    size_t len = strlen(text);
    int *cps = malloc((len + 1) * sizeof *cps);
    int n = 0;
    for (size_t i = 0; cps && i < len;) {
        int size = 1;
        cps[n++] = GetCodepoint(text + i, &size);
        i += (size_t)size;
    }
    *count = n;
    return cps;
}

void UnloadCodepoints(int *codepoints) { free(codepoints); }

// ---------- Colours and rectangles ----------

Color Fade(Color color, float alpha) {
    alpha = alpha < 0 ? 0 : alpha > 1 ? 1 : alpha;
    return (Color){ color.r, color.g, color.b, (unsigned char)(255.0f * alpha) };
}

int ColorToInt(Color c) {
    return (int)(((unsigned)c.r << 24) | ((unsigned)c.g << 16) | ((unsigned)c.b << 8) | (unsigned)c.a);
}

Color GetColor(unsigned int hex) {
    return (Color){ (unsigned char)(hex >> 24), (unsigned char)(hex >> 16), (unsigned char)(hex >> 8), (unsigned char)hex };
}

// factor -1 .. 1: towards black or white
Color ColorBrightness(Color color, float factor) {
    factor = factor < -1 ? -1 : factor > 1 ? 1 : factor;
    float r = color.r, g = color.g, b = color.b;
    if (factor < 0) { factor += 1; r *= factor; g *= factor; b *= factor; }
    else { r += (255 - r) * factor; g += (255 - g) * factor; b += (255 - b) * factor; }
    return (Color){ (unsigned char)r, (unsigned char)g, (unsigned char)b, color.a };
}

bool CheckCollisionPointRec(Vector2 p, Rectangle r) {
    return p.x >= r.x && p.x < r.x + r.width && p.y >= r.y && p.y < r.y + r.height;
}
