// The Script workspace: the built-in script editor, shown in the Viewport panel's place
// (nk_shell.h, NK_WORKSPACE_SCRIPT). Tabs of open scripts (script_docs.c), the find, replace
// and go-to-line bar, the text (script_view.c), a status line with the script's error, and
// the commands the "script" actions run (editor_actions.c).
#include "ui/nk_panels.h"
#include "ui/nk_shell.h"
#include "app/editor.h"
#include "app/actions.h"
#include "script/script_docs.h"
#include "script/script_view.h"
#include "script/script_ide.h"
#include "app/external_editor.h"
#include "engine/script.h"
#include "engine/log.h"
#include "ui/nk_config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TAB_H       26
#define BAR_H       26
#define STATUS_H    20
#define CHECK_DELAY 0.35          // seconds after the last edit before the syntax check

typedef enum { FIND_NONE, FIND_FIND, FIND_REPLACE, FIND_GOTO, FIND_RENAME } FindMode;

static int      active = -1;      // the shown script
static bool     focused;          // its text has the keyboard
static char     window[64];       // the Nuklear window the panel is in
static bool     raise_window;     // make it Nuklear's active window (its text fields take keys then)
static unsigned drawn_frame;
static int      closing = -1;     // a script with unsaved changes whose tab is closing: asked
static FindMode find_mode;
static bool     find_focus, match_case;
static char     find_text[128], repl_text[128], goto_text[16], find_seen[128], find_note[48];
// The shown script's syntax, checked a moment after each edit
static const TextBuffer *checked;
static unsigned checked_ver;
static double   check_due;
static bool     check_pending;
static char     syntax[256];
static int      syntax_line;
// Names (script_ide.h): where Go to definition came from, the uses found, the rename
typedef struct { char rel[256]; int line; } NavSpot;
static NavSpot  nav[32];
static int      nav_n;
static ScriptIdeSpot uses[200];
static int      uses_n;
static char     uses_name[64];
static char     rename_text[64], rename_error[160];
static size_t   rename_at;
#define USES_H  130

static ScriptDoc *doc(void) { return ScriptDocs_At(active); }
static TextBuffer *text(void) { ScriptDoc *d = doc(); return d ? d->text : NULL; }

bool NkScript_Focused(void) {
    return focused && doc() && NkShell_Workspace() == NK_WORKSPACE_SCRIPT && drawn_frame + 1 >= NkShell_FrameNumber();
}

static void show(int i) {
    if (i == active) return;
    active = i;
    ScriptView_Reset();
    checked = NULL;
}

static void go_to_line(ScriptDoc *d, int line) {
    TextBuffer_SetCursor(d->text, TextBuffer_LineStart(d->text, line - 1), false);
    TextBuffer_Move(d->text, TEXT_HOME, false);           // its first non-blank character
    ScriptView_Center();
    focused = true;
}

bool NkScript_Open(const char *rel, int line, const char *message) {
    int i = ScriptDocs_Open(rel);
    if (i < 0) return false;
    show(i);
    ScriptDoc *d = doc();
    if (line > 0) go_to_line(d, line);
    if (message && message[0]) {
        d->mark_line = line;
        snprintf(d->mark, sizeof d->mark, "%s", message);
    }
    NkShell_SetWorkspace(NK_WORKSPACE_SCRIPT);
    focused = true;
    return true;
}

static void close_now(int i) {
    ScriptDocs_Close(i);
    if (closing == i) closing = -1;
    else if (closing > i) closing--;
    int n = ScriptDocs_Count();
    if (active > i || active >= n) active--;
    if (active < 0 && n) active = 0;
    ScriptView_Reset();
    checked = NULL;
}

static void request_close(int i) {
    if (ScriptDocs_Modified(i)) closing = i;
    else close_now(i);
}

void NkScript_CloseAll(void) {
    ScriptDocs_CloseAll();
    active = closing = -1;
    find_mode = FIND_NONE;
    checked = NULL;
}

// ---------- Commands (the "script" actions) ----------

void NkScript_Save(void) {
    ScriptDoc *d = doc();
    if (d && ScriptDocs_Save(active)) Log_Info("Saved %s", d->rel);
}

void NkScript_Close(void) { if (doc()) request_close(active); }
void NkScript_Undo(void) { TextBuffer *t = text(); if (t && TextBuffer_Undo(t)) ScriptView_Follow(); }
void NkScript_Redo(void) { TextBuffer *t = text(); if (t && TextBuffer_Redo(t)) ScriptView_Follow(); }
void NkScript_SelectAll(void) { TextBuffer *t = text(); if (t) TextBuffer_SelectAll(t); }
void NkScript_Comment(void) { TextBuffer *t = text(); if (t) { TextBuffer_ToggleComment(t, IsFileExtension(doc()->rel, ".js;.mjs;.cpp;.cc;.cxx;.hpp;.hh;.hxx;.h;.c;.inl;.rs") ? "//" : IsFileExtension(doc()->rel, ".py") ? "#" : "--"); ScriptView_Follow(); } }
void NkScript_Duplicate(void) { TextBuffer *t = text(); if (t) { TextBuffer_DuplicateLines(t); ScriptView_Follow(); } }

// The selection, or the cursor's whole line when nothing is selected
static void copy_range(TextBuffer *t, size_t *from, size_t *to) {
    TextBuffer_Selection(t, from, to);
    if (*from != *to) return;
    int line = TextBuffer_LineOf(t, *from);
    *from = TextBuffer_LineStart(t, line);
    *to = line + 1 < TextBuffer_LineCount(t) ? TextBuffer_LineStart(t, line + 1) : TextBuffer_Length(t);
}

static void to_clipboard(TextBuffer *t, size_t from, size_t to) {
    char *s = TextBuffer_Copy(t, from, to);
    if (strlen(s) >= (1u << 20)) Log_Warning("Script editor: too much to copy (1 MB at most)");
    else SetClipboardText(s);
    free(s);
}

void NkScript_Copy(void) {
    TextBuffer *t = text();
    size_t from, to;
    if (!t) return;
    copy_range(t, &from, &to);
    if (from != to) to_clipboard(t, from, to);
}

void NkScript_Cut(void) {
    TextBuffer *t = text();
    size_t from, to;
    if (!t) return;
    copy_range(t, &from, &to);
    if (from == to) return;
    to_clipboard(t, from, to);
    TextBuffer_Replace(t, from, to, "");
    ScriptView_Follow();
}

void NkScript_Paste(void) {
    TextBuffer *t = text();
    const char *c = GetClipboardText();
    if (!t || !c || !c[0]) return;
    char *s = malloc(strlen(c) + 1);                 // line ends as '\n'
    if (!s) return;
    size_t n = 0;
    for (const char *p = c; *p; p++) {
        if (*p == '\r') { s[n++] = '\n'; if (p[1] == '\n') p++; }
        else s[n++] = *p;
    }
    s[n] = 0;
    TextBuffer_Insert(t, s);
    free(s);
    ScriptView_Follow();
}

static void find_step(bool forward) {
    TextBuffer *t = text();
    size_t from, to, at = 0;
    if (!t || !find_text[0]) return;
    TextBuffer_Selection(t, &from, &to);
    if (TextBuffer_Find(t, find_text, forward ? to : from, forward, match_case, &at)) {
        TextBuffer_Select(t, at, at + strlen(find_text));
        ScriptView_Center();
        find_note[0] = 0;
    } else {
        snprintf(find_note, sizeof find_note, "not found");
    }
}

static void open_bar(FindMode mode) {
    TextBuffer *t = text();
    if (!t) return;
    if (mode != FIND_GOTO) {
        size_t from, to;
        TextBuffer_Selection(t, &from, &to);
        if (from != to && to - from < sizeof find_text && !memchr(TextBuffer_Text(t) + from, '\n', to - from)) {
            memcpy(find_text, TextBuffer_Text(t) + from, to - from);
            find_text[to - from] = 0;
            snprintf(find_seen, sizeof find_seen, "%s", find_text);   // already selected
        }
    } else {
        goto_text[0] = 0;
    }
    find_mode = mode;
    find_focus = true;
    find_note[0] = 0;
}

void NkScript_Find(void) { open_bar(FIND_FIND); }
void NkScript_Replace(void) { open_bar(FIND_REPLACE); }
void NkScript_GotoLine(void) { open_bar(FIND_GOTO); }
void NkScript_FindNext(void) { if (find_text[0]) find_step(true); else open_bar(FIND_FIND); }
void NkScript_FindPrev(void) { if (find_text[0]) find_step(false); else open_bar(FIND_FIND); }

void NkScript_NextTab(void) { int n = ScriptDocs_Count(); if (n) show((active + 1) % n); }
void NkScript_PrevTab(void) { int n = ScriptDocs_Count(); if (n) show((active + n - 1) % n); }

static void replace_one(void) {
    TextBuffer *t = text();
    size_t from, to, m = strlen(find_text);
    if (!t || !m) return;
    TextBuffer_Selection(t, &from, &to);
    size_t at = 0;
    bool on_match = to - from == m && TextBuffer_Find(t, find_text, from, true, match_case, &at) && at == from;
    if (on_match) {
        TextBuffer_Replace(t, from, to, repl_text);
        TextBuffer_SetCursor(t, from + strlen(repl_text), false);
    }
    find_step(true);
}

static void replace_all(void) {
    TextBuffer *t = text();
    if (!t || !find_text[0]) return;
    int n = TextBuffer_ReplaceAll(t, find_text, repl_text, match_case);
    snprintf(find_note, sizeof find_note, "%d replaced", n);
    ScriptView_Follow();
}

// ---------- Names ----------

static void nav_push(ScriptDoc *d) {
    if (nav_n == 32) { memmove(nav, nav + 1, 31 * sizeof *nav); nav_n--; }
    snprintf(nav[nav_n].rel, sizeof nav[nav_n].rel, "%s", d->rel);
    nav[nav_n++].line = TextBuffer_LineOf(d->text, TextBuffer_Cursor(d->text)) + 1;
}

// To a line and column (1-based), in this script or another
static void jump_to(ScriptDoc *d, const char *rel, int line, int col) {
    nav_push(d);
    if (rel[0] && strcmp(rel, d->rel) != 0) { NkScript_Open(rel, line, NULL); d = doc(); }
    else go_to_line(d, line);
    if (d && col > 1) {
        size_t p = TextBuffer_LineStart(d->text, line - 1) + (size_t)(col - 1);
        if (p <= TextBuffer_LineEnd(d->text, line - 1)) TextBuffer_SetCursor(d->text, p, false);
    }
}

static void goto_definition_at(size_t offset) {
    ScriptDoc *d = doc();
    char rel[256];
    int line, col;
    if (!d) return;
    if (ScriptIde_Definition(d, offset, rel, sizeof rel, &line, &col)) jump_to(d, rel, line, col);
}

void NkScript_GotoDefinition(void) { ScriptDoc *d = doc(); if (d) goto_definition_at(TextBuffer_Cursor(d->text)); }

void NkScript_Back(void) {
    ScriptDoc *d = doc();
    if (!d || nav_n == 0) return;
    NavSpot n = nav[--nav_n];
    if (strcmp(n.rel, d->rel) == 0) go_to_line(d, n.line);
    else NkScript_Open(n.rel, n.line, NULL);
}

void NkScript_FindUses(void) {
    ScriptDoc *d = doc();
    if (!d) return;
    uses_n = ScriptIde_Uses(d, TextBuffer_Cursor(d->text), uses, 200);
    uses_name[0] = 0;
    ScriptIde_NameAt(d, TextBuffer_Cursor(d->text), uses_name, sizeof uses_name);
}

void NkScript_ToggleBreakpoint(void) {
    ScriptDoc *d = doc();
    if (d && ScriptIde_Debuggable(d)) ScriptIde_ToggleBreakpoint(d->rel, TextBuffer_LineOf(d->text, TextBuffer_Cursor(d->text)) + 1);
}

static void debug_go(ScriptIdeDebugAction a) { ScriptIde_DebugResume(a); }
void NkScript_DebugContinue(void) { debug_go(DEBUG_CONTINUE); }
void NkScript_DebugInto(void) { debug_go(DEBUG_INTO); }
void NkScript_DebugOver(void) { debug_go(DEBUG_OVER); }
void NkScript_DebugOut(void) { debug_go(DEBUG_OUT); }

void NkScript_Rename(void) {
    ScriptDoc *d = doc();
    if (!d || !ScriptIde_Debuggable(d)) return;
    size_t from, to;
    TextBuffer_Selection(d->text, &from, &to);
    rename_at = TextBuffer_Cursor(d->text);
    if (!ScriptIde_NameAt(d, rename_at, rename_text, sizeof rename_text)) { snprintf(rename_error, sizeof rename_error, "Put the cursor on a name first"); rename_text[0] = 0; }
    else rename_error[0] = 0;
    find_mode = FIND_RENAME;
    find_focus = true;
}

// ---------- Drawing ----------

static float font_width(struct nk_context *ctx, const char *s) {
    const struct nk_user_font *f = ctx->style.font;
    return f->width(f->userdata, f->height, s, (int)strlen(s));
}

static void open_menu(struct nk_context *ctx) {
    if (!nk_combo_begin_label(ctx, "Open", NkDropSize(ctx, 360, 340))) return;
    nk_layout_row_dynamic(ctx, 22, 1);
    char rel[256];
    for (int i = 0; ScriptEdit_LanguageName(i); i++)
        if (nk_combo_item_label(ctx, TextFormat("New %s script", ScriptEdit_LanguageName(i)), NK_TEXT_LEFT) && ScriptEdit_New(i, rel, sizeof rel)) NkScript_Open(rel, 1, NULL);
    for (int i = 0; i < ScriptEdit_Count(); i++)
        if (nk_combo_item_label(ctx, ScriptEdit_At(i), NK_TEXT_LEFT)) NkScript_Open(ScriptEdit_At(i), 0, NULL);
    nk_combo_end(ctx);
}

static void tab_bar(struct nk_context *ctx, float w) {
    int n = ScriptDocs_Count(), close = -1;
    float sx = ctx->style.window.spacing.x;
    float each = n ? (w - 70 - sx) / (float)n - 20 - 2 * sx : 0;
    nk_layout_row_begin(ctx, NK_STATIC, TAB_H, 1 + 2 * n);
    nk_layout_row_push(ctx, 70);
    open_menu(ctx);
    for (int i = 0; i < n; i++) {
        ScriptDoc *d = ScriptDocs_At(i);
        char label[300];
        snprintf(label, sizeof label, "%s%s", GetFileName(d->rel), ScriptDocs_Modified(i) ? " *" : "");
        float tw = font_width(ctx, label) + 20;
        if (tw > each) tw = each;
        if (tw < 40) tw = 40;
        nk_layout_row_push(ctx, tw);
        struct nk_rect b = nk_widget_bounds(ctx);
        bool on = i == active;
        if (nk_select_label(ctx, label, NK_TEXT_CENTERED, on) != on) { show(i); focused = true; }
        if (nk_input_is_mouse_hovering_rect(&ctx->input, b) && ScriptView_MouseFree(ctx)) {
            nk_tooltip(ctx, d->rel);
            if (nk_input_is_mouse_pressed(&ctx->input, NK_BUTTON_MIDDLE)) close = i;
        }
        nk_layout_row_push(ctx, 20);
        if (nk_button_symbol(ctx, NK_SYMBOL_X)) close = i;
    }
    nk_layout_row_end(ctx);
    if (close >= 0) request_close(close);
}

static void empty_page(struct nk_context *ctx, float h) {
    nk_layout_row_dynamic(ctx, 24, 1);
    nk_label(ctx, "No script is open. Pick one, or use Edit on a Script component or in Files.", NK_TEXT_LEFT);
    int languages = 0;
    while (ScriptEdit_LanguageName(languages)) languages++;
    nk_layout_row_static(ctx, 28, 170, languages);
    char rel[256];
    for (int i = 0; i < languages; i++)
        if (nk_button_label(ctx, TextFormat("New %s script", ScriptEdit_LanguageName(i))) && ScriptEdit_New(i, rel, sizeof rel)) NkScript_Open(rel, 1, NULL);
    float list_h = h - 24 - 28 - 4 * ctx->style.window.spacing.y;
    if (list_h < 40) return;
    nk_layout_row_dynamic(ctx, list_h, 1);
    if (!nk_group_begin(ctx, "script_list", NK_WINDOW_BORDER)) return;
    nk_layout_row_dynamic(ctx, 22, 1);
    if (!ScriptEdit_Count()) nk_label_colored(ctx, "The project has no scripts yet.", NK_TEXT_LEFT, nk_rgb(140, 140, 140));
    for (int i = 0; i < ScriptEdit_Count(); i++)
        if (nk_select_label(ctx, ScriptEdit_At(i), NK_TEXT_LEFT, false)) NkScript_Open(ScriptEdit_At(i), 0, NULL);
    nk_group_end(ctx);
}

static float disk_banner(struct nk_context *ctx, ScriptDoc *d) {
    nk_layout_row_template_begin(ctx, BAR_H);
    nk_layout_row_template_push_dynamic(ctx);
    nk_layout_row_template_push_static(ctx, 110);
    nk_layout_row_template_push_static(ctx, 110);
    nk_layout_row_template_end(ctx);
    nk_label_colored(ctx, "The file changed on disk, and it has unsaved changes here.", NK_TEXT_LEFT, nk_rgb(230, 190, 90));
    if (nk_button_label(ctx, "Read the file")) ScriptDocs_Reload(active);
    if (nk_button_label(ctx, "Keep mine")) d->disk_changed = false;
    return BAR_H + ctx->style.window.spacing.y;
}

static int count_matches(TextBuffer *t) {
    size_t at = 0, p = 0, m = strlen(find_text);
    int n = 0;
    while (n < 9999 && TextBuffer_Find(t, find_text, p, true, match_case, &at) && at >= p) { n++; p = at + m; }
    return n;
}

static bool escape_in(nk_flags ev) { return (ev & NK_EDIT_ACTIVE) && IsKeyPressed(KEY_ESCAPE); }

static void close_bar(void) { find_mode = FIND_NONE; focused = true; }

static float find_bar(struct nk_context *ctx, ScriptDoc *d) {
    float row = BAR_H + ctx->style.window.spacing.y;
    if (find_focus) raise_window = true;
    bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    if (find_mode == FIND_RENAME) {
        nk_layout_row_template_begin(ctx, BAR_H);
        nk_layout_row_template_push_static(ctx, 80);
        nk_layout_row_template_push_static(ctx, 200);
        nk_layout_row_template_push_static(ctx, 80);
        nk_layout_row_template_push_dynamic(ctx);
        nk_layout_row_template_push_static(ctx, 24);
        nk_layout_row_template_end(ctx);
        nk_label(ctx, "Rename to", NK_TEXT_LEFT);
        if (find_focus) { nk_edit_focus(ctx, 0); find_focus = false; }
        nk_flags ev = nk_edit_string_zero_terminated(ctx, NK_EDIT_FIELD | NK_EDIT_SIG_ENTER, rename_text, (int)sizeof rename_text, nk_filter_default);
        bool go = nk_button_label(ctx, "Rename") || (ev & NK_EDIT_COMMITED);
        nk_label_colored(ctx, rename_error, NK_TEXT_LEFT, nk_rgb(240, 100, 90));
        bool close = nk_button_symbol(ctx, NK_SYMBOL_X) || escape_in(ev);
        if (go) {
            char err[160] = "";
            if (ScriptIde_Rename(d, rename_at, rename_text, err, sizeof err) > 0) close = true;
            else snprintf(rename_error, sizeof rename_error, "%s", err);
        }
        if (close) close_bar();
        return row;
    }
    if (find_mode == FIND_GOTO) {
        nk_layout_row_template_begin(ctx, BAR_H);
        nk_layout_row_template_push_static(ctx, 80);
        nk_layout_row_template_push_static(ctx, 90);
        nk_layout_row_template_push_static(ctx, 44);
        nk_layout_row_template_push_dynamic(ctx);
        nk_layout_row_template_push_static(ctx, 24);
        nk_layout_row_template_end(ctx);
        nk_label(ctx, "Go to line", NK_TEXT_LEFT);
        if (find_focus) { nk_edit_focus(ctx, 0); find_focus = false; }
        nk_flags ev = nk_edit_string_zero_terminated(ctx, NK_EDIT_FIELD | NK_EDIT_SIG_ENTER, goto_text, (int)sizeof goto_text, nk_filter_decimal);
        bool go = nk_button_label(ctx, "Go") || (ev & NK_EDIT_COMMITED);
        char info[32];
        snprintf(info, sizeof info, "of %d", TextBuffer_LineCount(d->text));
        nk_label_colored(ctx, info, NK_TEXT_LEFT, nk_rgb(140, 140, 140));
        bool close = nk_button_symbol(ctx, NK_SYMBOL_X) || escape_in(ev);
        if (go && atoi(goto_text) > 0) { go_to_line(d, atoi(goto_text)); close = true; }
        if (close) close_bar();
        return row;
    }
    nk_layout_row_template_begin(ctx, BAR_H);
    nk_layout_row_template_push_static(ctx, 60);
    nk_layout_row_template_push_dynamic(ctx);
    nk_layout_row_template_push_static(ctx, 26);
    nk_layout_row_template_push_static(ctx, 26);
    nk_layout_row_template_push_static(ctx, 36);
    nk_layout_row_template_push_static(ctx, 96);
    nk_layout_row_template_push_static(ctx, 24);
    nk_layout_row_template_end(ctx);
    nk_label(ctx, "Find", NK_TEXT_LEFT);
    if (find_focus) { nk_edit_focus(ctx, 0); find_focus = false; }
    nk_flags ev = nk_edit_string_zero_terminated(ctx, NK_EDIT_FIELD | NK_EDIT_SIG_ENTER, find_text, (int)sizeof find_text, nk_filter_default);
    if (strcmp(find_text, find_seen) != 0) {           // as it is typed: the first match from here
        snprintf(find_seen, sizeof find_seen, "%s", find_text);
        size_t from, to, at = 0;
        TextBuffer_Selection(d->text, &from, &to);
        find_note[0] = 0;
        if (find_text[0] && TextBuffer_Find(d->text, find_text, from, true, match_case, &at)) {
            TextBuffer_Select(d->text, at, at + strlen(find_text));
            ScriptView_Center();
        }
    }
    if (ev & NK_EDIT_COMMITED) { find_step(!shift); find_focus = true; }   // Enter: next (Shift: previous)
    if (nk_button_symbol(ctx, NK_SYMBOL_TRIANGLE_UP)) find_step(false);
    if (nk_button_symbol(ctx, NK_SYMBOL_TRIANGLE_DOWN)) find_step(true);
    match_case = nk_select_label(ctx, "Aa", NK_TEXT_CENTERED, match_case);
    char info[64];
    if (find_note[0]) snprintf(info, sizeof info, "%s", find_note);
    else if (find_text[0]) { int n = count_matches(d->text); snprintf(info, sizeof info, n ? "%d found" : "none", n); }
    else info[0] = 0;
    nk_label_colored(ctx, info, NK_TEXT_LEFT, nk_rgb(140, 140, 140));
    bool close = nk_button_symbol(ctx, NK_SYMBOL_X) || escape_in(ev);
    float used = row;
    if (find_mode == FIND_REPLACE && !close) {
        nk_layout_row_template_begin(ctx, BAR_H);
        nk_layout_row_template_push_static(ctx, 60);
        nk_layout_row_template_push_dynamic(ctx);
        nk_layout_row_template_push_static(ctx, 70);
        nk_layout_row_template_push_static(ctx, 100);
        nk_layout_row_template_push_static(ctx, 40);
        nk_layout_row_template_end(ctx);
        nk_label(ctx, "Replace", NK_TEXT_LEFT);
        nk_flags rev = nk_edit_string_zero_terminated(ctx, NK_EDIT_FIELD | NK_EDIT_SIG_ENTER, repl_text, (int)sizeof repl_text, nk_filter_default);
        if (nk_button_label(ctx, "Replace") || (rev & NK_EDIT_COMMITED)) replace_one();
        if (nk_button_label(ctx, "Replace all")) replace_all();
        nk_spacing(ctx, 1);
        close |= escape_in(rev);
        used += row;
    }
    if (close) close_bar();
    return used;
}

static void live_check(ScriptDoc *d) {
    unsigned v = TextBuffer_Version(d->text);
    if (checked != d->text) { checked = d->text; checked_ver = v; check_due = 0; check_pending = true; }
    else if (v != checked_ver) { checked_ver = v; check_due = GetTime() + CHECK_DELAY; check_pending = true; }
    if (!check_pending || GetTime() < check_due) return;
    check_pending = false;
    char err[256], path[256];
    if (!ScriptEdit_Checked(d->rel) || Script_CheckSyntax(TextBuffer_Text(d->text), d->rel, err, sizeof err)) { syntax[0] = 0; syntax_line = 0; return; }
    snprintf(syntax, sizeof syntax, "%s", err);
    if (!ExternalEditor_FindLocation(err, path, sizeof path, &syntax_line)) syntax_line = 0;
}


// An error as the status line shows it: "Line 8: ..." for "assets/x.lua:8: ..." (the tab
// already names the file)
static const char *short_message(const char *msg) {
    static char out[512];
    char path[256];
    int line;
    if (!ExternalEditor_FindLocation(msg, path, sizeof path, &line)) return msg;
    const char *p = strstr(msg, path);
    if (!p) return msg;
    p += strlen(path) + 1;
    const char *digits = p;
    while (*p >= '0' && *p <= '9') p++;
    if (p == digits || *p != ':') return msg;
    snprintf(out, sizeof out, "Line %.*s:%s", (int)(p - digits), digits, p + 1);
    return out;
}

static void status_bar(struct nk_context *ctx, ScriptDoc *d) {
    TextBuffer *t = d->text;
    size_t cur = TextBuffer_Cursor(t), from, to;
    TextBuffer_Selection(t, &from, &to);
    int line = TextBuffer_LineOf(t, cur), col = 1;
    const char *s = TextBuffer_Text(t);
    for (size_t p = TextBuffer_LineStart(t, line); p < cur; p++) col += ((unsigned char)s[p] & 0xC0) != 0x80;
    char where[64];
    if (from != to) snprintf(where, sizeof where, "Ln %d, Col %d (%d selected)", line + 1, col, (int)(to - from));
    else snprintf(where, sizeof where, "Ln %d, Col %d", line + 1, col);
    nk_layout_row_template_begin(ctx, STATUS_H);
    nk_layout_row_template_push_static(ctx, 200);
    nk_layout_row_template_push_static(ctx, 60);
    nk_layout_row_template_push_dynamic(ctx);
    nk_layout_row_template_end(ctx);
    struct nk_color grey = nk_rgb(140, 140, 140), red = nk_rgb(240, 100, 90);
    nk_label_colored(ctx, where, NK_TEXT_LEFT, grey);
    nk_label_colored(ctx, TextBuffer_IndentUnit(t)[0] == '\t' ? "Tabs" : "Spaces", NK_TEXT_LEFT, grey);
    const char *msg = d->mark[0] ? d->mark : syntax[0] ? syntax : NULL;
    int at = d->mark[0] ? d->mark_line : syntax_line;
    struct nk_rect b = nk_widget_bounds(ctx);
    if (msg) {
        nk_label_colored(ctx, short_message(msg), NK_TEXT_LEFT, red);
        if (at > 0 && nk_input_mouse_clicked(&ctx->input, NK_BUTTON_LEFT, b) && ScriptView_MouseFree(ctx)) go_to_line(d, at);
        if (nk_input_is_mouse_hovering_rect(&ctx->input, b) && ScriptView_MouseFree(ctx)) {
            char tip[600];
            snprintf(tip, sizeof tip, at > 0 ? "%s  (click: go to the line)" : "%s", msg);
            nk_tooltip(ctx, tip);
        }
    } else {
        char info[320];
        if (ScriptIde_Note()[0]) snprintf(info, sizeof info, "%s", ScriptIde_Note());
        else snprintf(info, sizeof info, "%s%s", d->rel, d->missing ? "  (deleted: saving writes it again)" : "");
        nk_label_colored(ctx, info, NK_TEXT_LEFT, grey);
    }
}

static void menu_item(struct nk_context *ctx, const char *label, const char *action, void (*run)(void)) {
    char text[96];
    const char *keys = Actions_KeyText(action);
    snprintf(text, sizeof text, keys[0] ? "%s  (%s)" : "%s", label, keys);
    if (nk_contextual_item_label(ctx, text, NK_TEXT_LEFT)) run();
}

static void context_menu(struct nk_context *ctx, struct nk_rect r) {
    if (!nk_contextual_begin(ctx, 0, nk_vec2(270, 400), r)) return;
    nk_layout_row_dynamic(ctx, 22, 1);
    menu_item(ctx, "Undo", "script.undo", NkScript_Undo);
    menu_item(ctx, "Redo", "script.redo", NkScript_Redo);
    menu_item(ctx, "Cut", "script.cut", NkScript_Cut);
    menu_item(ctx, "Copy", "script.copy", NkScript_Copy);
    menu_item(ctx, "Paste", "script.paste", NkScript_Paste);
    menu_item(ctx, "Select all", "script.select_all", NkScript_SelectAll);
    menu_item(ctx, "Comment / uncomment", "script.comment", NkScript_Comment);
    menu_item(ctx, "Duplicate lines", "script.duplicate", NkScript_Duplicate);
    menu_item(ctx, "Find", "script.find", NkScript_Find);
    menu_item(ctx, "Replace", "script.replace", NkScript_Replace);
    menu_item(ctx, "Go to line", "script.goto_line", NkScript_GotoLine);
    if (ScriptIde_Enabled(doc())) {
        menu_item(ctx, "Go to definition", "script.goto_definition", NkScript_GotoDefinition);
        menu_item(ctx, "Find uses", "script.find_uses", NkScript_FindUses);
        if (ScriptIde_Debuggable(doc())) {
            menu_item(ctx, "Rename", "script.rename", NkScript_Rename);
            menu_item(ctx, "Toggle breakpoint", "script.toggle_breakpoint", NkScript_ToggleBreakpoint);
        }
    }
    menu_item(ctx, "Save", "script.save", NkScript_Save);
    nk_contextual_end(ctx);
}

// The uses of a name, found by Find uses: a click goes there
static void uses_panel(struct nk_context *ctx) {
    nk_layout_row_dynamic(ctx, USES_H, 1);
    if (!nk_group_begin(ctx, "script_uses", NK_WINDOW_BORDER)) return;
    nk_layout_row_template_begin(ctx, 22);
    nk_layout_row_template_push_dynamic(ctx);
    nk_layout_row_template_push_static(ctx, 24);
    nk_layout_row_template_end(ctx);
    char head[160];
    snprintf(head, sizeof head, "%d use%s of '%s'", uses_n, uses_n == 1 ? "" : "s", uses_name);
    nk_label_colored(ctx, head, NK_TEXT_LEFT, nk_rgb(140, 140, 140));
    bool close = nk_button_symbol(ctx, NK_SYMBOL_X);
    for (int i = 0; i < uses_n && !close; i++) {
        nk_layout_row_dynamic(ctx, 20, 1);
        char row[420];
        snprintf(row, sizeof row, "%s:%d   %s", uses[i].rel, uses[i].line, uses[i].text);
        if (nk_select_label(ctx, row, NK_TEXT_LEFT, false)) {
            ScriptDoc *d = doc();
            if (d) jump_to(d, uses[i].rel, uses[i].line, uses[i].col);
        }
    }
    nk_group_end(ctx);
    if (close) uses_n = 0;
}

// While a script is stopped at a breakpoint: the buttons, the calls and the values
static void debug_panel(struct nk_context *ctx) {
    const ScriptDebugStop *st = ScriptIde_DebugStop();
    nk_layout_row_dynamic(ctx, USES_H + 30, 1);
    if (!nk_group_begin(ctx, "script_debug", NK_WINDOW_BORDER)) return;
    nk_layout_row_template_begin(ctx, 26);
    nk_layout_row_template_push_static(ctx, 150);
    nk_layout_row_template_push_static(ctx, 120);
    nk_layout_row_template_push_static(ctx, 120);
    nk_layout_row_template_push_static(ctx, 130);
    nk_layout_row_template_push_dynamic(ctx);
    nk_layout_row_template_end(ctx);
    if (nk_button_label(ctx, TextFormat("Continue  %s", Actions_KeyText("script.debug_continue")))) NkScript_DebugContinue();
    if (nk_button_label(ctx, TextFormat("Step in  %s", Actions_KeyText("script.debug_into")))) NkScript_DebugInto();
    if (nk_button_label(ctx, TextFormat("Step over  %s", Actions_KeyText("script.debug_over")))) NkScript_DebugOver();
    if (nk_button_label(ctx, TextFormat("Step out  %s", Actions_KeyText("script.debug_out")))) NkScript_DebugOut();
    char head[200];
    snprintf(head, sizeof head, "Stopped in %s, line %d (the game paused after the frame)", st->function, st->line);
    nk_label_colored(ctx, head, NK_TEXT_LEFT, nk_rgb(230, 190, 90));
    nk_layout_row_dynamic(ctx, USES_H - 10, 2);
    if (nk_group_begin(ctx, "debug_values", 0)) {
        nk_layout_row_dynamic(ctx, 20, 1);
        nk_label_colored(ctx, "Values", NK_TEXT_LEFT, nk_rgb(140, 140, 140));
        if (!st->var_count) nk_label(ctx, "(no local values here)", NK_TEXT_LEFT);
        for (int i = 0; i < st->var_count; i++) {
            nk_layout_row_template_begin(ctx, 20);
            nk_layout_row_template_push_static(ctx, 140);
            nk_layout_row_template_push_dynamic(ctx);
            nk_layout_row_template_end(ctx);
            nk_label(ctx, st->vars[i].name, NK_TEXT_LEFT);
            nk_label_colored(ctx, st->vars[i].value, NK_TEXT_LEFT, nk_rgb(120, 180, 255));
        }
        nk_group_end(ctx);
    }
    if (nk_group_begin(ctx, "debug_stack", 0)) {
        nk_layout_row_dynamic(ctx, 20, 1);
        nk_label_colored(ctx, "Calls", NK_TEXT_LEFT, nk_rgb(140, 140, 140));
        for (int i = 0; i < st->stack_count; i++) nk_label(ctx, st->stack[i], NK_TEXT_LEFT);
        nk_group_end(ctx);
    }
    nk_group_end(ctx);
}

void NkScript_Panel(struct nk_context *ctx) {
    drawn_frame = NkShell_FrameNumber();
    snprintf(window, sizeof window, "%s", ctx->current->name_string);
    int n = ScriptDocs_Count();
    if (active >= n) active = n - 1;
    if (active < 0 && n) active = 0;
    struct nk_rect area = nk_window_get_content_region(ctx);
    const struct nk_input *in = &ctx->input;
    float sp = ctx->style.window.spacing.y;
    // A press in the panel gives the script the keyboard; one anywhere else takes it away
    bool press = (in->mouse.buttons[NK_BUTTON_LEFT].clicked && in->mouse.buttons[NK_BUTTON_LEFT].down) ||
                 (in->mouse.buttons[NK_BUTTON_RIGHT].clicked && in->mouse.buttons[NK_BUTTON_RIGHT].down);
    if (press) focused = nk_input_is_mouse_hovering_rect(in, area) && ScriptView_MouseFree(ctx);
    tab_bar(ctx, area.w);
    ScriptDoc *d = doc();
    if (!d) { empty_page(ctx, area.h - TAB_H - sp); return; }
    float used = TAB_H + sp;
    if (d->disk_changed) used += disk_banner(ctx, d);
    if (find_mode != FIND_NONE) used += find_bar(ctx, d);
    d = doc();                                       // (a bar may have changed it)
    if (!d) return;
    bool stopped = ScriptIde_DebugStopped();
    float uh = stopped ? USES_H + 30 + sp : uses_n ? USES_H + sp : 0;
    float text_h = area.h - used - STATUS_H - 2 * sp - uh;
    if (text_h < 40) text_h = 40;
    nk_layout_row_dynamic(ctx, text_h, 1);
    struct nk_rect r;
    if (nk_widget(&r, ctx) != NK_WIDGET_INVALID) {
        live_check(d);
        bool keys = NkScript_Focused() && !NkShell_TextEditing() && !Editor_ModalOpen() && closing < 0;
        if (keys && IsKeyPressed(KEY_ESCAPE)) {
            if (find_mode != FIND_NONE) find_mode = FIND_NONE;
            else TextBuffer_SetCursor(d->text, TextBuffer_Cursor(d->text), false);
        }
        bool finding = find_mode == FIND_FIND || find_mode == FIND_REPLACE;
        ScriptViewMarks marks = { finding ? find_text : NULL, match_case, d->mark[0] ? d->mark_line : syntax_line };
        ScriptView_Draw(ctx, d, r, keys, &marks);
        size_t at;
        if (ScriptView_TakeGoto(&at)) goto_definition_at(at);
        context_menu(ctx, r);
    }
    if (stopped) debug_panel(ctx);
    else if (uses_n) uses_panel(ctx);
    status_bar(ctx, d);
}

// "Save changes?" for a tab closed with unsaved changes, over everything
void NkScript_Window(struct nk_context *ctx, float w, float h) {
    if (raise_window && window[0] && drawn_frame == NkShell_FrameNumber()) nk_window_set_focus(ctx, window);
    raise_window = false;
    ScriptDoc *d = ScriptDocs_At(closing);
    if (!d) { closing = -1; return; }
    struct nk_rect r = nk_rect(w / 2 - 230, h / 2 - 70, 460, 130);
    if (nk_begin(ctx, "Unsaved script", r, NK_WINDOW_BORDER | NK_WINDOW_TITLE | NK_WINDOW_NO_SCROLLBAR)) {
        char line[320];
        snprintf(line, sizeof line, "Save the changes to %s?", GetFileName(d->rel));
        nk_layout_row_dynamic(ctx, 24, 1);
        nk_label(ctx, line, NK_TEXT_LEFT);
        nk_layout_row_dynamic(ctx, 30, 3);
        int i = closing;
        if (nk_button_label(ctx, "Save")) { if (ScriptDocs_Save(i)) close_now(i); else closing = -1; }
        else if (nk_button_label(ctx, "Don't save")) close_now(i);
        else if (nk_button_label(ctx, "Cancel") || IsKeyPressed(KEY_ESCAPE)) closing = -1;
    }
    nk_end(ctx);
    if (closing >= 0) nk_window_set_focus(ctx, "Unsaved script");
}
