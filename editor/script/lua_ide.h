#ifndef EDITOR_LUA_IDE_H
#define EDITOR_LUA_IDE_H
// Help for writing Lua in the script editor: reads a script's text into names and scopes and
// answers from that. Completion, the signature of the call being typed, warnings for likely
// mistakes, and "go to definition / find uses / rename" for names. Knows Lua's own library and
// (when given the list, lua_api.h) everything the engine adds. The same answers are meant for
// the visual scripting editor: names, signatures and types come from here, not from the
// screen code. Stands alone (tested on its own, with no window).
#include "script/lua_api.h"
#include <stdbool.h>

typedef struct LuaIdeDoc LuaIdeDoc;

typedef enum { LUAIDE_WARNING, LUAIDE_HINT } LuaIdeSeverity;
typedef struct {
    int offset, len;               // the text it underlines (bytes)
    int line;                      // 1-based
    LuaIdeSeverity severity;
    char message[200];
} LuaIdeDiag;

typedef enum { LUAIDE_ITEM_KEYWORD, LUAIDE_ITEM_VARIABLE, LUAIDE_ITEM_FUNCTION, LUAIDE_ITEM_MODULE, LUAIDE_ITEM_FIELD, LUAIDE_ITEM_CONSTANT } LuaIdeItemKind;
typedef struct {
    char label[64];                // what is inserted
    char detail[200];              // its signature or type
    const char *doc;               // the API's words for it, or NULL (valid while the LuaApi is)
    LuaIdeItemKind kind;
    bool call;                     // a function: the editor may add "(" after it
} LuaIdeItem;

typedef struct { int offset, len; bool declaration; } LuaIdeSpan;

// Reads the text. api may be NULL (then only Lua's own names are known and the API warnings are off).
LuaIdeDoc *LuaIde_Analyze(const char *text, int len, const LuaApi *api);
// Other languages get a lighter help (no scopes): completion of the engine's names and of the names written in the
// script, the signature of the call being typed, and the warnings about engine functions (unknown member, wrong number of values)
typedef enum { LUAIDE_LUA, LUAIDE_JS, LUAIDE_PYTHON } LuaIdeLang;
LuaIdeDoc *LuaIde_AnalyzeLang(const char *text, int len, const LuaApi *api, const char *const *extra, int extra_count, LuaIdeLang lang);
// The same, told the globals that other scripts of the project define, so that they are not "unknown"
LuaIdeDoc *LuaIde_AnalyzeWith(const char *text, int len, const LuaApi *api, const char *const *extra, int extra_count);
// The globals this text defines (functions and assigned names), for that list. Returns how many (at most max).
int LuaIde_Globals(const LuaIdeDoc *d, char (*names)[64], int max);
void LuaIde_Free(LuaIdeDoc *d);

int LuaIde_DiagCount(const LuaIdeDoc *d);
const LuaIdeDiag *LuaIde_Diag(const LuaIdeDoc *d, int i);

// Choices for the word being typed at offset. *start gets where that word begins (what the
// choice replaces is start..offset). Best matches first. Returns how many (at most max).
int LuaIde_Complete(const LuaIdeDoc *d, int offset, LuaIdeItem *out, int max, int *start);

// The call being typed at offset: its signature, which argument the cursor is in (0-based) and
// its documentation. False when the cursor is not inside a call that is known.
bool LuaIde_Signature(const LuaIdeDoc *d, int offset, char *sig, int size, int *active, const char **doc);

// The name at offset: its text, and whether it is global (else local to this script)
bool LuaIde_NameAt(const LuaIdeDoc *d, int offset, char *name, int size, bool *global);
// Where the name at offset is defined in this text (*def_offset); false if it is not (an API name, a name of another script)
bool LuaIde_Definition(const LuaIdeDoc *d, int offset, int *def_offset);
// Where a global of this name is defined in this text
bool LuaIde_GlobalDefinition(const LuaIdeDoc *d, const char *name, int *def_offset);
// Every place the name at offset stands for the same thing (the definition among them). Returns how many.
int LuaIde_Uses(const LuaIdeDoc *d, int offset, LuaIdeSpan *out, int max);
// Every place a global of this name is used or defined in this text, for finding uses in other scripts
int LuaIde_GlobalUses(const LuaIdeDoc *d, const char *name, LuaIdeSpan *out, int max);
// The text with the name at offset (and every use of it) renamed. Returns a new text (free with
// free) and sets *count; NULL, with why in error, if the new name is no name, is a keyword or
// would clash with another in the same scope.
char *LuaIde_Rename(const LuaIdeDoc *d, const char *text, int len, int offset, const char *new_name, int *count, char *error, int error_size);
// The same for a global by its name, for the other scripts of a project
char *LuaIde_RenameGlobal(const LuaIdeDoc *d, const char *text, int len, const char *old_name, const char *new_name, int *count);

bool LuaIde_IsKeyword(const char *s);
bool LuaIde_ValidName(const char *s);
#endif
