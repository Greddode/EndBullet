#include "app/palette.h"
#include "app/actions.h"
#include <ctype.h>
#include <string.h>

int Palette_Score(const char *query, const char *text) {
    if (!query || !*query) return 0;
    int score = 0, run = 0;
    const char *q = query;
    for (const char *t = text; *t && *q; t++) {
        if (isspace((unsigned char)*q)) { q++; t--; continue; }        // (spaces in the query only separate)
        if (tolower((unsigned char)*t) != tolower((unsigned char)*q)) { run = 0; continue; }
        bool start = t == text || !isalnum((unsigned char)t[-1]);
        score += 1 + run * 2 + (start ? 3 : 0);
        run++;
        q++;
    }
    while (*q && isspace((unsigned char)*q)) q++;
    if (*q) return -1;
    return score;
}

int Palette_Search(const char *query, const char **ids, int max) {
    const char *found[256];
    int scores[256], n = 0;
    for (int i = 0; i < Actions_Count() && n < 256; i++) {
        const char *id = Actions_IdAt(i);
        if (!id || !Actions_Enabled(id)) continue;
        const char *label = Actions_Label(id);
        int s = Palette_Score(query, label ? label : id);
        if (s < 0) continue;
        int at = n++;                                 // an insertion sort: best first, equals stay in order
        while (at > 0 && scores[at - 1] < s) { scores[at] = scores[at - 1]; found[at] = found[at - 1]; at--; }
        scores[at] = s;
        found[at] = id;
    }
    if (n > max) n = max;
    for (int i = 0; i < n; i++) ids[i] = found[i];
    return n;
}
