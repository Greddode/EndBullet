#include "gui/gui_internal.h"
#include "engine/vfs.h"
#include "engine/log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// String tables (gui.h): a .csv whose first column is the key and whose other columns are
// languages, named in the first row:
//     key,en,fr
//     menu.play,Play,Jouer
//     menu.quit,"Quit, now",Quitter
// Quotes hold commas and new lines; "" is a quote; \n in a cell is a new line.

#define MAX_LANGS 16
#define MAX_KEYS 2048

static char *dup_str(const char *s) {
    size_t n = strlen(s);
    char *d = malloc(n + 1);
    if (d) memcpy(d, s, n + 1);
    return d;
}

typedef struct { char *key; char *text[MAX_LANGS]; } Row;

static char  *langs[MAX_LANGS];
static int    lang_n, current;
static Row   *rows;
static int    row_n, row_cap, version = 1;
static char   loaded[8][128];
static int    loaded_n;

int GuiLoc_Version(void) { return version; }

static int find_lang(const char *name) {
    for (int i = 0; i < lang_n; i++) if (strcmp(langs[i], name) == 0) return i;
    return -1;
}

static Row *find_row(const char *key) {
    for (int i = 0; i < row_n; i++) if (strcmp(rows[i].key, key) == 0) return &rows[i];
    return NULL;
}

static Row *new_row(const char *key) {
    Row *r = find_row(key);
    if (r) return r;
    if (row_n >= MAX_KEYS) return NULL;
    if (row_n == row_cap) {
        int cap = row_cap ? row_cap * 2 : 64;
        Row *n = realloc(rows, (size_t)cap * sizeof *n);
        if (!n) return NULL;
        rows = n; row_cap = cap;
    }
    r = &rows[row_n++];
    memset(r, 0, sizeof *r);
    r->key = dup_str(key);
    return r;
}

// One record (a row of cells) from text; returns where the next one starts
static const char *record(const char *s, char cells[][512], int *count, int max) {
    int c = 0;
    *count = 0;
    while (*s) {
        char *out = cells[c];
        int n = 0;
        bool quoted = *s == '"';
        if (quoted) s++;
        for (; *s; s++) {
            if (quoted) {
                if (*s == '"' && s[1] == '"') { if (n < 511) out[n++] = '"'; s++; }
                else if (*s == '"') { quoted = false; }
                else if (n < 511) out[n++] = *s;
            } else if (*s == ',' || *s == '\n' || *s == '\r') break;
            else if (*s == '\\' && s[1] == 'n') { if (n < 511) out[n++] = '\n'; s++; }
            else if (n < 511) out[n++] = *s;
        }
        out[n] = 0;
        if (c < max) c++;
        if (*s == ',') { s++; continue; }
        while (*s == '\r') s++;
        if (*s == '\n') s++;
        break;
    }
    *count = c;
    return s;
}

static bool parse(const char *text, const char *name) {
    static char cells[MAX_LANGS + 1][512];
    int n;
    text = record(text, cells, &n, MAX_LANGS + 1);
    if (n < 2) { Log_Warning("UI: %s has no languages in its first row", name); return false; }
    int map[MAX_LANGS + 1];
    for (int i = 1; i < n; i++) {
        int l = find_lang(cells[i]);
        if (l < 0 && lang_n < MAX_LANGS) { langs[lang_n] = dup_str(cells[i]); l = lang_n++; }
        map[i] = l;
    }
    while (*text) {
        text = record(text, cells, &n, MAX_LANGS + 1);
        if (n < 1 || !cells[0][0] || cells[0][0] == '#') continue;
        Row *r = new_row(cells[0]);
        if (!r) break;
        for (int i = 1; i < n; i++) {
            if (map[i] < 0) continue;
            free(r->text[map[i]]);
            r->text[map[i]] = dup_str(cells[i]);
        }
    }
    return true;
}

bool Gui_LoadStrings(const char *path) {
    if (!path || !path[0]) return false;
    for (int i = 0; i < loaded_n; i++) if (strcmp(loaded[i], path) == 0) return true;        // once
    const char *full = GuiDraw_FullPath(path);
    size_t size = 0;
    unsigned char *data = full ? VirtualFiles_ReadFile(full, &size) : NULL;
    if (!data) { Log_Warning("UI: cannot read the strings %s", path); return false; }
    char *text = malloc(size + 1);
    if (!text) { VirtualFiles_Free(data); return false; }
    memcpy(text, data, size);
    text[size] = 0;
    VirtualFiles_Free(data);
    const char *body = text;
    if ((unsigned char)body[0] == 0xEF && (unsigned char)body[1] == 0xBB && (unsigned char)body[2] == 0xBF) body += 3;   // BOM
    bool ok = parse(body, path);
    free(text);
    if (ok) {
        if (loaded_n < 8) snprintf(loaded[loaded_n++], sizeof loaded[0], "%s", path);
        version++;
    }
    return ok;
}

bool Gui_SetLanguage(const char *name) {
    int l = name ? find_lang(name) : -1;
    if (l < 0) return false;
    if (l != current) { current = l; version++; }
    return true;
}

const char *Gui_Language(void) { return lang_n ? langs[current] : ""; }
int Gui_LanguageCount(void) { return lang_n; }
const char *Gui_LanguageAt(int i) { return i >= 0 && i < lang_n ? langs[i] : ""; }

const char *Gui_Translate(const char *key) {
    Row *r = key ? find_row(key) : NULL;
    if (!r) return key ? key : "";
    if (r->text[current] && r->text[current][0]) return r->text[current];
    for (int i = 0; i < lang_n; i++) if (r->text[i] && r->text[i][0]) return r->text[i];      // the first language that has it
    return key;
}

// The strings of every canvas that names a table, and every Localize's text
void GuiLoc_Update(World *world, GuiIds *g) {
    if (g->canvas != COMPONENT_NONE)
        for (Query q = World_Query(world, &g->canvas, 1); Query_Next(&q);) {
            const CCanvas *cv = q.data[0];
            if (cv->strings[0]) Gui_LoadStrings(cv->strings);
        }
    if (g->localize == COMPONENT_NONE) return;
    for (Query q = World_Query(world, &g->localize, 1); Query_Next(&q);) {
        CLocalize *l = q.data[0];
        if (l->applied == version || !l->key[0]) continue;
        l->applied = version;
        Gui_SetText(world, q.entity, Gui_Translate(l->key));
    }
}
