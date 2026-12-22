#include "script/script_docs.h"
#include "app/editor.h"
#include "engine/asset_deps.h"
#include "engine/log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The open scripts (script_docs.h): reading and writing their files, and noticing changes
// made outside the editor.

#define POLL_EVERY 1.0

static ScriptDoc docs[SCRIPT_DOCS_MAX];
static int count;
static double next_poll;

int ScriptDocs_Count(void) { return count; }
ScriptDoc *ScriptDocs_At(int i) { return i >= 0 && i < count ? &docs[i] : NULL; }

int ScriptDocs_Find(const char *rel) {
    for (int i = 0; i < count; i++) if (strcmp(docs[i].rel, rel) == 0) return i;
    return -1;
}

static const char *full_path(const ScriptDoc *d) { return Project_Path(&ed.project, d->rel); }

static void remember_disk(ScriptDoc *d) {
    d->mtime = GetFileModTime(full_path(d));
    d->size = GetFileLength(full_path(d));
    d->disk_changed = d->missing = false;
}

// The file's text with '\n' line ends and no byte-order mark (malloc'd). False if unreadable.
static bool read_text(ScriptDoc *d, char **out, size_t *len) {
    const char *full = full_path(d);
    if (!FileExists(full)) return false;
    int size = 0;
    unsigned char *data = LoadFileData(full, &size);
    if (!data && size == 0 && GetFileLength(full) != 0) return false;
    char *t = malloc((size_t)size + 1);
    if (!t) { UnloadFileData(data); return false; }
    const char *s = (const char *)data;
    size_t n = 0, i = 0;
    d->bom = size >= 3 && memcmp(s, "\xEF\xBB\xBF", 3) == 0;
    if (d->bom) i = 3;
    d->crlf = false;
    for (; i < (size_t)size; i++) {
        if (s[i] == '\r' && i + 1 < (size_t)size && s[i + 1] == '\n') { d->crlf = true; continue; }
        t[n++] = s[i];
    }
    t[n] = 0;
    UnloadFileData(data);
    *out = t;
    *len = n;
    return true;
}

int ScriptDocs_Open(const char *rel) {
    int i = ScriptDocs_Find(rel);
    if (i >= 0) return i;
    if (count == SCRIPT_DOCS_MAX) { Log_Warning("Script editor: close a tab first (%d are open)", SCRIPT_DOCS_MAX); return -1; }
    if (strlen(rel) >= sizeof docs[0].rel) { Log_Error("Script editor: the path %s is too long", rel); return -1; }
    ScriptDoc *d = &docs[count];
    memset(d, 0, sizeof *d);
    snprintf(d->rel, sizeof d->rel, "%s", rel);
    char *text;
    size_t len;
    if (!read_text(d, &text, &len)) { Log_Error("Script editor: cannot read %s", rel); return -1; }
    d->text = TextBuffer_Create();
    TextBuffer_SetText(d->text, text, len);
    TextBuffer_GuessIndent(d->text);
    free(text);
    remember_disk(d);
    return count++;
}

bool ScriptDocs_Save(int i) {
    ScriptDoc *d = ScriptDocs_At(i);
    if (!d) return false;
    const char *s = TextBuffer_Text(d->text);
    size_t n = TextBuffer_Length(d->text), lines = 0;
    for (size_t k = 0; k < n; k++) lines += s[k] == '\n';
    char *out = malloc(n + (d->crlf ? lines : 0) + 4);
    if (!out) return false;
    size_t o = 0;
    if (d->bom) { memcpy(out, "\xEF\xBB\xBF", 3); o = 3; }
    for (size_t k = 0; k < n; k++) {
        if (s[k] == '\n' && d->crlf) out[o++] = '\r';
        out[o++] = s[k];
    }
    const char *full = full_path(d);
    char dir[PROJECT_PATH_MAX * 2];
    snprintf(dir, sizeof dir, "%s", GetDirectoryPath(full));
    if (!DirectoryExists(dir)) MakeDirectory(dir);              // its folder went away
    bool ok = SaveFileData(full, out, (int)o);
    free(out);
    if (!ok) { Log_Error("Script editor: cannot write %s", d->rel); return false; }
    TextBuffer_MarkSaved(d->text);
    remember_disk(d);
    d->mark_line = 0;                                           // checked again on save
    d->mark[0] = 0;
    ScriptEdit_Saved(d->rel);
    return true;
}

bool ScriptDocs_SaveAll(void) {
    bool ok = true;
    for (int i = 0; i < count; i++) if (ScriptDocs_Modified(i)) ok &= ScriptDocs_Save(i);
    return ok;
}

void ScriptDocs_Reload(int i) {
    ScriptDoc *d = ScriptDocs_At(i);
    char *text;
    size_t len;
    if (!d || !read_text(d, &text, &len)) return;
    size_t cur = TextBuffer_Cursor(d->text);
    TextBuffer_Replace(d->text, 0, TextBuffer_Length(d->text), text);
    TextBuffer_SetCursor(d->text, cur < len ? cur : len, false);
    TextBuffer_MarkSaved(d->text);
    free(text);
    remember_disk(d);
}

void ScriptDocs_Close(int i) {
    if (i < 0 || i >= count) return;
    TextBuffer_Free(docs[i].text);
    memmove(&docs[i], &docs[i + 1], (size_t)(count - i - 1) * sizeof docs[0]);
    count--;
}

void ScriptDocs_CloseAll(void) { while (count) ScriptDocs_Close(count - 1); }

bool ScriptDocs_Modified(int i) {
    const ScriptDoc *d = ScriptDocs_At(i);
    return d && (TextBuffer_Modified(d->text) || d->missing);
}

bool ScriptDocs_AnyModified(void) {
    for (int i = 0; i < count; i++) if (ScriptDocs_Modified(i)) return true;
    return false;
}

void ScriptDocs_Moved(const char *from, const char *to) {
    for (int i = 0; i < count; i++) {
        char moved[sizeof docs[0].rel];
        if (AssetDependencies_MovedPath(docs[i].rel, from, to, moved, sizeof moved)) {
            snprintf(docs[i].rel, sizeof docs[i].rel, "%s", moved);
            remember_disk(&docs[i]);
        }
    }
}

void ScriptDocs_Poll(void) {
    if (!ed.has_project || GetTime() < next_poll) return;
    next_poll = GetTime() + POLL_EVERY;
    for (int i = 0; i < count; i++) {
        ScriptDoc *d = &docs[i];
        const char *full = full_path(d);
        if (!FileExists(full)) {
            if (!d->missing) Log_Warning("Script editor: %s was deleted; saving it writes it again", d->rel);
            d->missing = true;
            continue;
        }
        if (d->missing) { d->missing = false; d->mtime = -1; }     // back: compare it
        if (GetFileModTime(full) == d->mtime && GetFileLength(full) == d->size) continue;
        if (!TextBuffer_Modified(d->text)) {
            ScriptDocs_Reload(i);
            Log_Info("Script editor: %s changed on disk, read it again", d->rel);
        } else {
            d->disk_changed = true;
            d->mtime = GetFileModTime(full);                    // asked once per change
            d->size = GetFileLength(full);
        }
    }
}
