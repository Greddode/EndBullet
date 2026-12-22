#ifndef EDITOR_ADDON_TRUST_H
#define EDITOR_ADDON_TRUST_H
// Which add-ons the user has allowed to run. Add-ons that are not built into the editor run
// code of their own (native libraries, Lua scripts), so each must be allowed once, and again
// whenever any file in its folder changes (the hash covers every file).
//
// The decision is kept for the user, in the editor's settings folder (addon_trust.cfg), not in
// the project: a project can ask for an add-on to be on (project.json), but cannot grant it
// trust. Knows nothing of the rest of the editor, so it can be tested on its own.
#include <stdbool.h>

#define ADDON_HASH_LEN 17           // 16 hex digits and a terminator

void AddonTrust_SetFile(const char *path);                   // where decisions are kept ("" : only in memory)
// A hash of every file under folder (names and bytes). False if the folder cannot be read.
bool AddonTrust_Hash(const char *folder, char out[ADDON_HASH_LEN]);
bool AddonTrust_Is(const char *id, const char *hash);        // allowed, with exactly these files
void AddonTrust_Grant(const char *id, const char *hash);
void AddonTrust_Revoke(const char *id);
#endif
