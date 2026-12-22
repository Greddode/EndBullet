#include "app/actions.h"
#include <raylib.h>
#include <ctype.h>
#include <stdio.h>
#include <string.h>

#define MAX_ACTIONS     256
#define MAX_MACRO_DEPTH 8          // a macro may run macros, but not forever

typedef struct {
    Action   a;                    // a.keys: what is bound now
    bool     macro;
    char     id[CONFIG_KEY_MAX];   // a macro's own copies of its strings
    char     label[48];
    char     steps[CONFIG_VALUE_MAX];
} Entry;

static Entry table[MAX_ACTIONS];
static int   count;
static int   macro_depth;
static char  focus[32];
static void (*macro_begin)(const char *label);
static void (*macro_end)(void);
static bool (*gate)(const char *id);

static const char *scope_of(const Entry *e) { return e->a.scope ? e->a.scope : ""; }
static bool same_scope(const Entry *a, const Entry *b) { return strcmp(scope_of(a), scope_of(b)) == 0; }
// Its shortcuts work now: a global action, or one of the focused scope
static bool live(const Entry *e) { return !scope_of(e)[0] || strcmp(scope_of(e), focus) == 0; }

static Entry *find(const char *id) {
    if (!id) return NULL;
    for (int i = 0; i < count; i++) if (strcmp(table[i].a.id, id) == 0) return &table[i];
    return NULL;
}

bool Actions_Register(const Action *a) {
    if (!a || !a->id || find(a->id) || count == MAX_ACTIONS) return false;
    Entry *e = &table[count];
    memset(e, 0, sizeof *e);
    e->a = *a;
    count++;
    for (int k = 0; k < ACTION_KEYS; k++)          // through Bind, so no two actions share a key
        if (a->keys[k].key) Actions_Bind(a->id, k, a->keys[k]);
    return true;
}

void Actions_Clear(void) { count = 0; macro_depth = 0; }
int  Actions_Count(void) { return count; }
const char *Actions_IdAt(int i) { return i >= 0 && i < count ? table[i].a.id : NULL; }

const char *Actions_Label(const char *id) {
    const Entry *e = find(id);
    return e ? (e->a.label ? e->a.label : e->a.id) : NULL;
}

bool Actions_Enabled(const char *id) {
    const Entry *e = find(id);
    if (e && !e->macro && gate && !gate(id)) return false;
    return e && (e->macro || !e->a.enabled || e->a.enabled());
}

void Actions_SetGate(bool (*fn)(const char *id)) { gate = fn; }

static void run_macro(Entry *e) {
    if (macro_depth >= MAX_MACRO_DEPTH) return;
    macro_depth++;
    if (macro_begin) macro_begin(e->a.label);
    char steps[CONFIG_VALUE_MAX];
    snprintf(steps, sizeof steps, "%s", e->steps);   // a step may redefine this macro
    for (char *s = steps, *next; s; s = next) {       // not strtok: a step may be a macro too
        next = strchr(s, ',');
        if (next) *next++ = '\0';
        while (isspace((unsigned char)*s)) s++;
        char *end = s + strlen(s);
        while (end > s && isspace((unsigned char)end[-1])) *--end = '\0';
        Actions_Run(s);                               // steps that cannot run now are skipped
    }
    if (macro_end) macro_end();
    macro_depth--;
}

bool Actions_Run(const char *id) {
    Entry *e = find(id);
    if (!e || !Actions_Enabled(id)) return false;
    if (e->macro) run_macro(e);
    else if (e->a.run) e->a.run();
    return true;
}

const char *Actions_Scope(const char *id) {
    const Entry *e = find(id);
    return e ? scope_of(e) : NULL;
}

void Actions_SetFocus(const char *scope) { snprintf(focus, sizeof focus, "%s", scope ? scope : ""); }
const char *Actions_Focus(void) { return focus; }

// ---------- Shortcuts ----------

static bool same(Shortcut a, Shortcut b) { return a.key && a.key == b.key && a.mods == b.mods; }

void Actions_Bind(const char *id, int slot, Shortcut s) {
    Entry *e = find(id);
    if (!e || slot < 0 || slot >= ACTION_KEYS) return;
    if (s.key)
        for (int i = 0; i < count; i++)
            for (int k = 0; k < ACTION_KEYS; k++)
                if (same_scope(&table[i], e) && same(table[i].a.keys[k], s)) table[i].a.keys[k] = (Shortcut){ 0, 0 };
    e->a.keys[slot] = s.key ? s : (Shortcut){ 0, 0 };
}

Shortcut Actions_Key(const char *id, int slot) {
    const Entry *e = find(id);
    return e && slot >= 0 && slot < ACTION_KEYS ? e->a.keys[slot] : (Shortcut){ 0, 0 };
}

static bool has_key(const Entry *e, Shortcut s) {
    for (int k = 0; k < ACTION_KEYS; k++) if (same(e->a.keys[k], s)) return true;
    return false;
}

// The live action of the focused scope (scoped true) or the global one bound to s
static const char *bound(Shortcut s, bool scoped) {
    for (int i = 0; i < count; i++)
        if (live(&table[i]) && (scope_of(&table[i])[0] != 0) == scoped && has_key(&table[i], s)) return table[i].a.id;
    return NULL;
}

const char *Actions_ForShortcut(Shortcut s) {
    const char *id = bound(s, true);
    return id ? id : bound(s, false);
}

static bool press(Shortcut s) {
    const char *scoped = bound(s, true), *global = bound(s, false);
    if (scoped && Actions_Run(scoped)) return true;
    return global && Actions_Run(global);
}

bool Actions_Press(int key, unsigned mods) { return press((Shortcut){ key, mods }); }

int Actions_Poll(bool (*pressed)(int key), unsigned mods) {
    Shortcut due[MAX_ACTIONS * ACTION_KEYS];      // collected first: an action may change the table
    int n = 0;
    for (int i = 0; i < count; i++)
        for (int k = 0; k < ACTION_KEYS; k++) {
            Shortcut s = table[i].a.keys[k];
            if (!s.key || s.mods != mods || !live(&table[i]) || !pressed(s.key)) continue;
            bool seen = false;                    // a scoped and a global action may share it
            for (int j = 0; j < n && !seen; j++) seen = same(due[j], s);
            if (!seen) due[n++] = s;
        }
    int ran = 0;
    for (int i = 0; i < n; i++) ran += press(due[i]);
    return ran;
}

static const struct { int key; const char *name; } key_names[] = {
    { KEY_F1, "F1" }, { KEY_F2, "F2" }, { KEY_F3, "F3" }, { KEY_F4, "F4" }, { KEY_F5, "F5" },
    { KEY_F6, "F6" }, { KEY_F7, "F7" }, { KEY_F8, "F8" }, { KEY_F9, "F9" }, { KEY_F10, "F10" },
    { KEY_F11, "F11" }, { KEY_F12, "F12" },
    { KEY_DELETE, "Del" }, { KEY_INSERT, "Ins" }, { KEY_HOME, "Home" }, { KEY_END, "End" },
    { KEY_PAGE_UP, "PageUp" }, { KEY_PAGE_DOWN, "PageDown" }, { KEY_UP, "Up" }, { KEY_DOWN, "Down" },
    { KEY_LEFT, "Left" }, { KEY_RIGHT, "Right" }, { KEY_SPACE, "Space" }, { KEY_ENTER, "Enter" },
    { KEY_TAB, "Tab" }, { KEY_ESCAPE, "Esc" }, { KEY_BACKSPACE, "Backspace" },
    { KEY_LEFT_BRACKET, "[" }, { KEY_RIGHT_BRACKET, "]" }, { KEY_MINUS, "-" }, { KEY_EQUAL, "=" },
{ KEY_PERIOD, "." }, { KEY_SLASH, "/" }, { KEY_SEMICOLON, ";" },
    { KEY_APOSTROPHE, "'" }, { KEY_BACKSLASH, "\\" }, { KEY_GRAVE, "`" },
};

static int parse_key(const char *t) {
    if (strlen(t) == 1 && isalnum((unsigned char)*t)) return toupper((unsigned char)*t);   // KEY_A.. and KEY_ZERO.. are ASCII
    for (size_t i = 0; i < sizeof key_names / sizeof key_names[0]; i++) {
        const char *a = t, *b = key_names[i].name;
        while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) { a++; b++; }
        if (!*a && !*b) return key_names[i].key;
    }
    if (strcmp(t, "Delete") == 0) return KEY_DELETE;
    if (strcmp(t, "Escape") == 0) return KEY_ESCAPE;
    return 0;
}

static bool word_is(const char *a, const char *b) {
    for (; *a && *b; a++, b++) if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return false;
    return !*a && !*b;
}

bool Shortcut_Parse(const char *text, Shortcut *out) {
    char buf[64];
    snprintf(buf, sizeof buf, "%s", text ? text : "");
    Shortcut s = { 0, 0 };
    char *p = buf;
    for (;;) {
        while (isspace((unsigned char)*p)) p++;
        char *plus = strchr(p + (*p ? 1 : 0), '+');  // "+" right at the start would be a key name
        if (plus) *plus = '\0';
        char *end = p + strlen(p);
        while (end > p && isspace((unsigned char)end[-1])) *--end = '\0';
        if (!plus) { s.key = parse_key(p); break; }
        if (word_is(p, "Ctrl") || word_is(p, "Control")) s.mods |= ACTION_CTRL;
        else if (word_is(p, "Shift")) s.mods |= ACTION_SHIFT;
        else if (word_is(p, "Alt")) s.mods |= ACTION_ALT;
        else return false;
        p = plus + 1;
    }
    if (!s.key) return false;
    *out = s;
    return true;
}

void Shortcut_Format(Shortcut s, char *out, size_t size) {
    if (!size) return;
    out[0] = '\0';
    if (!s.key) return;
    const char *name = NULL;
    char one[2] = { 0, 0 };
    if ((s.key >= KEY_A && s.key <= KEY_Z) || (s.key >= KEY_ZERO && s.key <= KEY_NINE)) { one[0] = (char)s.key; name = one; }
    for (size_t i = 0; !name && i < sizeof key_names / sizeof key_names[0]; i++)
        if (key_names[i].key == s.key) name = key_names[i].name;
    snprintf(out, size, "%s%s%s%s", s.mods & ACTION_CTRL ? "Ctrl+" : "", s.mods & ACTION_SHIFT ? "Shift+" : "",
             s.mods & ACTION_ALT ? "Alt+" : "", name ? name : "?");
}

const char *Actions_KeyText(const char *id) {
    static char text[32];
    text[0] = '\0';
    const Entry *e = find(id);
    for (int k = 0; e && k < ACTION_KEYS && !text[0]; k++) Shortcut_Format(e->a.keys[k], text, sizeof text);
    return text;
}

// ---------- Macros ----------

bool Actions_DefineMacro(const char *id, const char *label, const char *steps) {
    if (!id || strncmp(id, "macro.", 6) != 0 || !steps) return false;
    Entry *e = find(id);
    if (e && !e->macro) return false;
    if (!e) {
        if (count == MAX_ACTIONS) return false;
        e = &table[count++];
        memset(e, 0, sizeof *e);
        e->macro = true;
    }
    snprintf(e->id, sizeof e->id, "%s", id);
    snprintf(e->label, sizeof e->label, "%s", label && label[0] ? label : id + 6);
    while (isspace((unsigned char)*steps)) steps++;
    snprintf(e->steps, sizeof e->steps, "%s", steps);
    for (size_t n = strlen(e->steps); n && isspace((unsigned char)e->steps[n - 1]); n--) e->steps[n - 1] = '\0';
    e->a.id = e->id;
    e->a.label = e->label;
    return true;
}

void Actions_SetMacroHooks(void (*begin)(const char *label), void (*end)(void)) {
    macro_begin = begin;
    macro_end = end;
}

// ---------- The shortcuts file ----------

// "Ctrl+Shift+Z, Ctrl+Y" (or "none") into an action's slots
static void bind_list(const char *id, const char *list) {
    char buf[CONFIG_VALUE_MAX];
    snprintf(buf, sizeof buf, "%s", list);
    for (int k = 0; k < ACTION_KEYS; k++) Actions_Bind(id, k, (Shortcut){ 0, 0 });
    int slot = 0;
    for (char *s = strtok(buf, ","); s && slot < ACTION_KEYS; s = strtok(NULL, ",")) {
        Shortcut sc;
        if (Shortcut_Parse(s, &sc)) Actions_Bind(id, slot++, sc);
    }
}

void Actions_LoadConfig(const Config *c) {
    for (int i = 0; i < c->count; i++) {
        const char *id = c->key[i], *value = c->value[i];
        if (strncmp(id, "macro.", 6) == 0) {
            char steps[CONFIG_VALUE_MAX];
            snprintf(steps, sizeof steps, "%s", value);
            char *bar = strchr(steps, '|');
            if (bar) *bar = '\0';
            if (Actions_DefineMacro(id, NULL, steps)) bind_list(id, bar ? value + (bar - steps) + 1 : "");
        } else if (find(id)) {
            bind_list(id, value);
        }
    }
}

static void keys_text(const Entry *e, char *out, size_t size) {
    out[0] = '\0';
    for (int k = 0; k < ACTION_KEYS; k++) {
        char one[32];
        Shortcut_Format(e->a.keys[k], one, sizeof one);
        if (!one[0]) continue;
        size_t len = strlen(out);
        snprintf(out + len, size - len, "%s%s", len ? ", " : "", one);
    }
}

void Actions_SaveConfig(Config *c) {
    for (int i = 0; i < count; i++) {
        const Entry *e = &table[i];
        char keys[80], value[CONFIG_VALUE_MAX + 96];      // Config_Set keeps what fits
        keys_text(e, keys, sizeof keys);
        if (e->macro) snprintf(value, sizeof value, "%s%s%s", e->steps, keys[0] ? " | " : "", keys);
        else snprintf(value, sizeof value, "%s", keys[0] ? keys : "none");
        Config_Set(c, e->a.id, value);
    }
}
