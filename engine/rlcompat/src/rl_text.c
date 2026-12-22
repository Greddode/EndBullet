// raylib compatibility: text helpers, UTF-8 and colour helpers (no window needed).
#include "rl_internal.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEXTFORMAT_BUFFERS 4
#define TEXTFORMAT_LENGTH  1024
#define MAX_TEXT_BUFFER_LENGTH 1024
#define MAX_TEXTSPLIT_COUNT 128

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

// Get total number of characters(codepoints) in a UTF-8 encoded text, until '\0' is found
// NOTE: If an invalid UTF-8 sequence is encountered a '?'(0x3f) codepoint is counted instead
int GetCodepointCount(const char *text)
{
    unsigned int length = 0;
    const char *ptr = text;

    if (ptr != NULL)
    {
        while (*ptr != '\0')
        {
            int next = 0;
            GetCodepointNext(ptr, &next);
            ptr += next;
            length++;
        }
    }

    return length;
}

// Get text between two strings
char *GetTextBetween(const char *text, const char *begin, const char *end)
{
    static char buffer[MAX_TEXT_BUFFER_LENGTH] = { 0 };
    memset(buffer, 0, MAX_TEXT_BUFFER_LENGTH);

    int beginIndex = TextFindIndex(text, begin);

    if (beginIndex > -1)
    {
        int beginLen = TextLength(begin);
        int endIndex = TextFindIndex(text + beginIndex + beginLen, end);

        if (endIndex > -1)
        {
            endIndex += (beginIndex + beginLen);
            int len = (endIndex - beginIndex - beginLen);
            if (len < (MAX_TEXT_BUFFER_LENGTH - 1)) memcpy(buffer, text + beginIndex + beginLen, len);
            else snprintf(buffer, MAX_TEXT_BUFFER_LENGTH, "%s", text + beginIndex + beginLen);
        }
    }

    return buffer;
}

//----------------------------------------------------------------------------------
// Text strings management functions
//----------------------------------------------------------------------------------
// Load text as separate lines ('\n')
// NOTE: Returned lines end with null terminator '\0'
char **LoadTextLines(const char *text, int *count)
{
    char **lines = NULL;
    int lineCount = 0;

    if (text != NULL)
    {
        int textLength = TextLength(text);
        lineCount = 1;

        // First text scan pass to get required line count
        for (int i = 0; i < textLength; i++)
        {
            if (text[i] == '\n') lineCount++;
        }

        lines = (char **)RL_CALLOC(lineCount, sizeof(char *));
        for (int i = 0, l = 0, lineLen = 0; i <= textLength; i++)
        {
            if ((text[i] == '\n') || (text[i] == '\0'))
            {
                lines[l] = (char *)RL_CALLOC(lineLen + 1, 1);
                memcpy(lines[l], &text[i - lineLen], lineLen);
                lineLen = 0;
                l++;
            }
            else lineLen++;
        }
    }

    *count = lineCount;
    return lines;
}

// Encode text codepoint into UTF-8 text
// REQUIRES: memcpy()
// WARNING: Allocated memory must be manually freed
char *LoadUTF8(const int *codepoints, int length)
{
    char *text = NULL;

    if ((codepoints != NULL) && (length > 0))
    {
        // Allocate enough memory to fit all possible codepoints
        // NOTE: 5 bytes for every codepoint should be enough
        text = (char *)RL_CALLOC(length*5, 1);
        const char *utf8 = NULL;
        int size = 0;

        for (int i = 0, bytes = 0; i < length; i++)
        {
            utf8 = CodepointToUTF8(codepoints[i], &bytes);
            memcpy(text + size, utf8, bytes);
            size += bytes;
        }

        // Create second buffer and copy data manually to it
        char *temp = (char *)RL_CALLOC(size + 1, 1);
        memcpy(temp, text, size);
        RL_FREE(text);
        text = temp;
    }

    return text;
}

// Append text at specific position and move cursor
// WARNING: It's up to the user to make sure appended text does not overflow the buffer!
void TextAppend(char *text, const char *append, int *position)
{
    if ((text != NULL) && (append != NULL))
    {
        TextCopy(text + *position, append);
        *position += TextLength(append);
    }
}

// Copy one string to another, returns bytes copied
// NOTE: Alternative implementation to strcpy(dst, src) from C standard library
int TextCopy(char *dst, const char *src)
{
    int bytes = 0;

    if ((src != NULL) && (dst != NULL))
    {
        while (*src != '\0')
        {
            *dst = *src;
            dst++;
            src++;

            bytes++;
        }

        *dst = '\0';
    }

    return bytes;
}

// Find first text occurrence within a string
// REQUIRES: strstr()
int TextFindIndex(const char *text, const char *search)
{
    int position = -1;

    if (text != NULL)
    {
        char *ptr = strstr(text, search);

        if (ptr != NULL) position = (int)(ptr - text);
    }

    return position;
}

// Insert text in a specific position, moves all text forward
// WARNING: Allocated memory must be manually freed
char *TextInsert(const char *text, const char *insert, int position)
{
    static char buffer[MAX_TEXT_BUFFER_LENGTH] = { 0 };
    memset(buffer, 0, MAX_TEXT_BUFFER_LENGTH);
    int textLen = TextLength(text);

    if ((text != NULL) && (insert != NULL) && (position >= 0))
    {
        if (position > textLen) position = textLen; // End of text string
        int insertLen = TextLength(insert);

        if ((textLen + insertLen) < (MAX_TEXT_BUFFER_LENGTH - 1))
        {
            for (int i = 0; i < position; i++) buffer[i] = text[i];
            for (int i = 0; i < insertLen; i++) buffer[i+position] = insert[i];
            for (int i = position; i < textLen; i++) buffer[i+insertLen] = text[i];

            buffer[textLen + insertLen] = '\0'; // Add EOL
        }
        else TRACELOG(LOG_WARNING, "Text with inserted string is longer than internal buffer, use TextInserExt()");
    }

    return buffer;
}

// Insert text in a specific position, moves all text forward
// WARNING: Allocated memory must be manually freed
char *TextInsertAlloc(const char *text, const char *insert, int position)
{
    char *result = NULL;
    int textLen = TextLength(text);

    if ((text != NULL) && (insert != NULL) && (position >= 0))
    {
        if (position > textLen) position = textLen; // End of text string
        int insertLen = TextLength(insert);

        result = (char *)RL_MALLOC(textLen + insertLen + 1);

        for (int i = 0; i < position; i++) result[i] = text[i];
        for (int i = 0; i < insertLen; i++) result[i+position] = insert[i];
        for (int i = position; i < textLen; i++) result[i+insertLen] = text[i];

        result[textLen + insertLen] = '\0'; // Add EOL
    }

    return result;
}

// Join text strings with delimiter
// REQUIRES: memset(), memcpy()
char *TextJoin(char **textList, int count, const char *delimiter)
{
    static char buffer[MAX_TEXT_BUFFER_LENGTH] = { 0 };
    memset(buffer, 0, MAX_TEXT_BUFFER_LENGTH);
    char *textPtr = buffer;

    int totalLength = 0;
    int delimiterLen = TextLength(delimiter);

    for (int i = 0; i < count; i++)
    {
        int textLength = TextLength(textList[i]);

        // Make sure joined text could fit inside MAX_TEXT_BUFFER_LENGTH
        if ((totalLength + textLength + delimiterLen) < MAX_TEXT_BUFFER_LENGTH)
        {
            memcpy(textPtr, textList[i], textLength);
            totalLength += textLength;
            textPtr += textLength;

            if ((delimiterLen > 0) && (i < (count - 1)))
            {
                memcpy(textPtr, delimiter, delimiterLen);
                totalLength += delimiterLen;
                textPtr += delimiterLen;
            }
        }
    }

    return buffer;
}

// Remove text spaces, concat words
const char *TextRemoveSpaces(const char *text)
{
    static char buffer[MAX_TEXT_BUFFER_LENGTH] = { 0 };
    memset(buffer, 0, MAX_TEXT_BUFFER_LENGTH);

    if (text != NULL)
    {
        // Avoid copying the ' ' characters
        for (int i = 0, j = 0; (i < MAX_TEXT_BUFFER_LENGTH - 1) && (text[i] != '\0'); i++)
        {
            if (text[i] != ' ') { buffer[j] = text[i]; j++; }
        }
    }

    return buffer;
}

// Replace text string
// REQUIRES: strstr(), memcpy()
// NOTE: Limited text replace functionality, using static string
char *TextReplace(const char *text, const char *search, const char *replacement)
{
    static char buffer[MAX_TEXT_BUFFER_LENGTH] = { 0 };
    memset(buffer, 0, MAX_TEXT_BUFFER_LENGTH);

    if ((text != NULL) && (search != NULL) && (search[0] != '\0'))
    {
        if (replacement == NULL) replacement = "";

        char *insertPoint = NULL;   // Next insert point
        char *tempPtr = NULL;       // Temp pointer
        int textLen = 0;            // Text string length
        int searchLen = 0;          // Search string length of (the string to remove)
        int replaceLen = 0;         // Replacement length (the string to replace by)
        int lastReplacePos = 0;     // Distance between next search and end of last replace
        int count = 0;              // Number of replacements

        textLen = TextLength(text);
        searchLen = TextLength(search);
        replaceLen = TextLength(replacement);

        // Count the number of replacements needed
        insertPoint = (char *)text;
        for (count = 0; (tempPtr = strstr(insertPoint, search)); count++) insertPoint = tempPtr + searchLen;

        if ((textLen + count*(replaceLen - searchLen)) < (MAX_TEXT_BUFFER_LENGTH - 1))
        {
            tempPtr = buffer; // Point to result start

            // First time through the loop, all the variable are set correctly from here on,
            //  - 'temp' points to the end of the result string
            //  - 'insertPoint' points to the next occurrence of replace in text
            //  - 'text' points to the remainder of text after "end of replace"
            while (count > 0)
            {
                insertPoint = strstr(text, search);
                lastReplacePos = (int)(insertPoint - text);

                memcpy(tempPtr, text, lastReplacePos);
                tempPtr += lastReplacePos;

                if (replaceLen > 0)
                {
                    memcpy(tempPtr, replacement, replaceLen);
                    tempPtr += replaceLen;
                }

                text += (lastReplacePos + searchLen); // Move to next "end of replace"
                count--;
            }

            // Copy remaind text part after replacement to result (pointed by moving temp)
            // NOTE: Text pointer internal copy has been updated along the process
            memcpy(tempPtr, text, TextLength(text));
        }
        else TRACELOG(LOG_WARNING, "Text with replacement is longer than internal buffer, use TextReplaceAlloc()");
    }

    return buffer;
}

// Replace text string
// REQUIRES: strstr(), memcpy()
// WARNING: Allocated memory must be manually freed
char *TextReplaceAlloc(const char *text, const char *search, const char *replacement)
{
    char *result = NULL;

    if ((text != NULL) && (search != NULL) && (search[0] != '\0'))
    {
        if (replacement == NULL) replacement = "";

        char *insertPoint = NULL;   // Next insert point
        char *temp = NULL;          // Temp pointer
        int textLen = 0;            // Text string length
        int searchLen = 0;          // Search string length of (the string to remove)
        int replaceLen = 0;         // Replacement length (the string to replace by)
        int lastReplacePos = 0;     // Distance between next search and end of last replace
        int count = 0;              // Number of replacements

        textLen = TextLength(text);
        searchLen = TextLength(search);
        replaceLen = TextLength(replacement);

        // Count the number of replacements needed
        insertPoint = (char *)text;
        for (count = 0; (temp = strstr(insertPoint, search)); count++) insertPoint = temp + searchLen;

        // Allocate returning string and point temp to it
        int tempLen = textLen + (replaceLen - searchLen)*count + 1;
        temp = result = (char *)RL_CALLOC(tempLen, sizeof(char));

        if (result != NULL) // Memory was allocated
        {
            // First time through the loop, all the variable are set correctly from here on,
            //  - 'temp' points to the end of the result string
            //  - 'insertPoint' points to the next occurrence of replace in text
            //  - 'text' points to the remainder of text after "end of replace"
            while (count > 0)
            {
                insertPoint = strstr(text, search);
                lastReplacePos = (int)(insertPoint - text);

                memcpy(temp, text, lastReplacePos);
                temp += lastReplacePos;

                if (replaceLen > 0)
                {
                    memcpy(temp, replacement, replaceLen);
                    temp += replaceLen;
                }

                text += (lastReplacePos + searchLen); // Move to next "end of replace"

                count--;
            }

            // Copy remaind text part after replacement to result (pointed by moving temp)
            // NOTE: Text pointer internal copy has been updated along the process
            memcpy(temp, text, TextLength(text));
        }
    }

    return result;
}

// Replace text between two specific strings
// REQUIRES: strncpy()
// NOTE: If (replacement == NULL) removes "begin"[ ]"end" text
char *TextReplaceBetween(const char *text, const char *begin, const char *end, const char *replacement)
{
    static char buffer[MAX_TEXT_BUFFER_LENGTH] = { 0 };
    memset(buffer, 0, MAX_TEXT_BUFFER_LENGTH);

    if ((text != NULL) && (begin != NULL) && (end != NULL))
    {
        int beginIndex = TextFindIndex(text, begin);

        if (beginIndex > -1)
        {
            int beginLen = TextLength(begin);
            int endIndex = TextFindIndex(text + beginIndex + beginLen, end);

            if (endIndex > -1)
            {
                endIndex += (beginIndex + beginLen);

                int textLen = TextLength(text);
                int replaceLen = (replacement == NULL)? 0 : TextLength(replacement);
                //int toreplaceLen = endIndex - beginIndex - beginLen;

                if ((beginIndex + beginLen + replaceLen + (textLen - endIndex)) < (MAX_TEXT_BUFFER_LENGTH - 1))
                {
                    strncpy(buffer, text, beginIndex + beginLen); // Copy first text part
                    if (replacement != NULL) strncpy(buffer + beginIndex + beginLen, replacement, replaceLen); // Copy replacement (if provided)
                    strncpy(buffer + beginIndex + beginLen + replaceLen, text + endIndex, textLen - endIndex); // Copy end text part
                }
                else TRACELOG(LOG_WARNING, "TEXT: Text with replaced string is longer than internal buffer (MAX_TEXT_BUFFER_LENGTH)");
            }
        }
    }

    return buffer;
}

// Replace text between two specific strings
// REQUIRES: strncpy()
// NOTE: If (replacement == NULL) remove "begin"[ ]"end" text
// WARNING: Returned string must be freed by user
char *TextReplaceBetweenAlloc(const char *text, const char *begin, const char *end, const char *replacement)
{
    char *result = NULL;

    if ((text != NULL) && (begin != NULL) && (end != NULL))
    {
        int beginIndex = TextFindIndex(text, begin);

        if (beginIndex > -1)
        {
            int beginLen = TextLength(begin);
            int endIndex = TextFindIndex(text + beginIndex + beginLen, end);

            if (endIndex > -1)
            {
                endIndex += (beginIndex + beginLen);

                int textLen = TextLength(text);
                int replaceLen = (replacement == NULL)? 0 : TextLength(replacement);
                int toreplaceLen = endIndex - beginIndex - beginLen;
                result = (char *)RL_CALLOC(textLen + replaceLen - toreplaceLen + 1, sizeof(char));

                strncpy(result, text, beginIndex + beginLen); // Copy first text part
                if (replacement != NULL) strncpy(result + beginIndex + beginLen, replacement, replaceLen); // Copy replacement (if provided)
                strncpy(result + beginIndex + beginLen + replaceLen, text + endIndex, textLen - endIndex); // Copy end text part
            }
        }
    }

    return result;
}

// Split string into multiple strings
// REQUIRES: memset()
char **TextSplit(const char *text, char delimiter, int *count)
{
    // NOTE: Current implementation returns a copy of the provided string with '\0' (string end delimiter)
    // inserted between strings defined by "delimiter" parameter. No memory is dynamically allocated,
    // all used memory is static... it has some limitations:
    //      1. Maximum number of possible split strings is set by MAX_TEXTSPLIT_COUNT
    //      2. Maximum size of text to split is MAX_TEXT_BUFFER_LENGTH

    static char *buffers[MAX_TEXTSPLIT_COUNT] = { NULL }; // Pointers to buffer[] text data
    static char buffer[MAX_TEXT_BUFFER_LENGTH] = { 0 }; // Text data with '\0' separators
    memset(buffer, 0, MAX_TEXT_BUFFER_LENGTH);

    buffers[0] = buffer;
    int counter = 0;

    if (text != NULL)
    {
        counter = 1;

        // Count how many substrings ar found on text and set pointers to every one
        // NOTE: Last buffer byte is reserved to terminate the last substring
        for (int i = 0; i < MAX_TEXT_BUFFER_LENGTH - 1; i++)
        {
            buffer[i] = text[i];
            if (buffer[i] == '\0') break;
            else if (buffer[i] == delimiter)
            {
                buffer[i] = '\0';   // Set an end of string at this point
                buffers[counter] = buffer + i + 1;
                counter++;

                if (counter == MAX_TEXTSPLIT_COUNT) break;
            }
        }
    }

    *count = counter;
    return buffers;
}

// Get a piece of a text string
const char *TextSubtext(const char *text, int position, int length)
{
    static char buffer[MAX_TEXT_BUFFER_LENGTH] = { 0 };
    memset(buffer, 0, MAX_TEXT_BUFFER_LENGTH);

    if ((text != NULL) && (position >= 0) && (length > 0))
    {
        int textLength = TextLength(text);

        if (position < textLength)
        {
            int maxLength = textLength - position;
            if (length > maxLength) length = maxLength;
            if (length >= MAX_TEXT_BUFFER_LENGTH) length = MAX_TEXT_BUFFER_LENGTH - 1;

            // NOTE: Alternative: memcpy(buffer, text + position, length)

            for (int c = 0; c < length; c++) buffer[c] = text[position + c];

            buffer[length] = '\0';
        }
    }

    return buffer;
}

// Get Camel case notation version of provided string
// WARNING: Limited functionality, only basic characters set
char *TextToCamel(const char *text)
{
    static char buffer[MAX_TEXT_BUFFER_LENGTH] = { 0 };
    memset(buffer, 0, MAX_TEXT_BUFFER_LENGTH);

    if ((text != NULL) && (text[0] != '\0'))
    {
        // Lower case first character
        if ((text[0] >= 'A') && (text[0] <= 'Z')) buffer[0] = text[0] + 32;
        else buffer[0] = text[0];

        // Check for next separator to upper case another character
        for (int i = 1, j = 1; (i < MAX_TEXT_BUFFER_LENGTH - 1) && (text[j] != '\0'); i++, j++)
        {
            if (text[j] != '_') buffer[i] = text[j];
            else
            {
                while (text[j] == '_') j++;     // Skip one or more separators
                if (text[j] == '\0') break;     // Text ends on a separator, nothing left to copy

                if ((text[j] >= 'a') && (text[j] <= 'z')) buffer[i] = text[j] - 32;
                else buffer[i] = text[j];       // Character can not be upper-cased, copy it as is
            }
        }
    }

    return buffer;
}

// Get Pascal case notation version of provided string
// WARNING: Limited functionality, only basic characters set
char *TextToPascal(const char *text)
{
    static char buffer[MAX_TEXT_BUFFER_LENGTH] = { 0 };
    memset(buffer, 0, MAX_TEXT_BUFFER_LENGTH);

    if ((text != NULL) && (text[0] != '\0'))
    {
        // Upper case first character
        if ((text[0] >= 'a') && (text[0] <= 'z')) buffer[0] = text[0] - 32;
        else buffer[0] = text[0];

        // Check for next separator to upper case another character
        for (int i = 1, j = 1; (i < MAX_TEXT_BUFFER_LENGTH - 1) && (text[j] != '\0'); i++, j++)
        {
            if (text[j] != '_') buffer[i] = text[j];
            else
            {
                while (text[j] == '_') j++;     // Skip one or more separators
                if (text[j] == '\0') break;     // Text ends on a separator, nothing left to copy

                if ((text[j] >= 'a') && (text[j] <= 'z')) buffer[i] = text[j] - 32;
                else buffer[i] = text[j];       // Character can not be upper-cased, copy it as is
            }
        }
    }

    return buffer;
}

// Get snake case notation version of provided string
// WARNING: Limited functionality, only basic characters set
char *TextToSnake(const char *text)
{
    static char buffer[MAX_TEXT_BUFFER_LENGTH] = { 0 };
    memset(buffer, 0, MAX_TEXT_BUFFER_LENGTH);

    if (text != NULL)
    {
        // Check for next separator to upper case another character
        for (int i = 0, j = 0; (i < MAX_TEXT_BUFFER_LENGTH - 1) && (text[j] != '\0'); j++)
        {
            if (text[j] == ' ')
            {
                if ((i > 0) && (buffer[i - 1] != '_'))
                {
                    buffer[i] = '_';
                    i++;
                }
            }
            else if ((text[j] >= 'A') && (text[j] <= 'Z'))
            {
                if ((i > 0) && (buffer[i - 1] != '_'))
                {
                    char prev = text[j - 1];
                    char next = text[j + 1];

                    // Considering multiple cap leters to be on single word (HTTPRequest --> http_request)
                    if (((prev >= 'a') && (prev <= 'z')) ||
                        (((prev >= 'A') && (prev <= 'Z')) && ((next >= 'a') && (next <= 'z'))))
                    {
                        if (i < MAX_TEXT_BUFFER_LENGTH - 2)
                        {
                            buffer[i] = '_';
                            i++;
                        }
                    }
                }

                buffer[i] = text[j] + 32;
                i++;
            }
            else
            {
                buffer[i] = text[j];
                i++;
            }
        }
    }

    return buffer;
}

// Get upper case version of provided string
// WARNING: Limited functionality, only basic characters set
// TODO: Support UTF-8 diacritics (á, ñ, ü...) to upper-case, check codepoints
char *TextToUpper(const char *text)
{
    static char buffer[MAX_TEXT_BUFFER_LENGTH] = { 0 };
    memset(buffer, 0, MAX_TEXT_BUFFER_LENGTH);

    if (text != NULL)
    {
        for (int i = 0; (i < MAX_TEXT_BUFFER_LENGTH - 1) && (text[i] != '\0'); i++)
        {
            if ((text[i] >= 'a') && (text[i] <= 'z')) buffer[i] = text[i] - 32;
            else buffer[i] = text[i];
        }
    }

    return buffer;
}

// Unload text lines
void UnloadTextLines(char **lines, int lineCount)
{
    for (int i = 0; i < lineCount; i++) RL_FREE(lines[i]);
    RL_FREE(lines);
}

// Unload UTF-8 text encoded from codepoints array
void UnloadUTF8(char *text)
{
    RL_FREE(text);
}

