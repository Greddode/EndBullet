// Add-on trust: hashes follow the files, decisions are kept for the user.
#include "test.h"
#include "addons/addon_trust.h"
#include "addons/addon_pack.h"
#include "engine/savefile.h"
#include <raylib.h>
#include <stdio.h>
#include <string.h>

static void write_text(const char *path, const char *text) {
    FILE *f = fopen(path, "wb");
    if (f) { fputs(text, f); fclose(f); }
}

TEST(hash_follows_the_files) {
    AddonPack_RemoveTree("trust_test");
    SaveFile_MakeFolder("trust_test/a/sub");
    write_text("trust_test/a/addon.json", "{}");
    write_text("trust_test/a/sub/x.lua", "one");
    char h1[ADDON_HASH_LEN], h2[ADDON_HASH_LEN], h3[ADDON_HASH_LEN];
    CHECK(AddonTrust_Hash("trust_test/a", h1));
    CHECK(AddonTrust_Hash("trust_test/a", h2));
    CHECK(strcmp(h1, h2) == 0 && strlen(h1) == 16);
    write_text("trust_test/a/sub/x.lua", "two");
    CHECK(AddonTrust_Hash("trust_test/a", h3));
    CHECK(strcmp(h1, h3) != 0);
    write_text("trust_test/a/sub/y.lua", "new file");
    char h4[ADDON_HASH_LEN];
    CHECK(AddonTrust_Hash("trust_test/a", h4));
    CHECK(strcmp(h3, h4) != 0);
    CHECK(!AddonTrust_Hash("trust_test/missing", h1));
}

TEST(decisions_are_kept) {
    AddonTrust_SetFile("trust_test/addon_trust.cfg");
    CHECK(!AddonTrust_Is("tool", "00ff00ff00ff00ff"));
    AddonTrust_Grant("tool", "00ff00ff00ff00ff");
    CHECK(AddonTrust_Is("tool", "00ff00ff00ff00ff"));
    CHECK(!AddonTrust_Is("tool", "1111111111111111"));          // the files changed
    CHECK(!AddonTrust_Is("other", "00ff00ff00ff00ff"));         // another add-on
    CHECK(!AddonTrust_Is("tool", ""));
    AddonTrust_SetFile("trust_test/addon_trust.cfg");           // read again from disk
    CHECK(AddonTrust_Is("tool", "00ff00ff00ff00ff"));
    AddonTrust_Revoke("tool");
    CHECK(!AddonTrust_Is("tool", "00ff00ff00ff00ff"));
    AddonTrust_SetFile("trust_test/addon_trust.cfg");
    CHECK(!AddonTrust_Is("tool", "00ff00ff00ff00ff"));
}

int main(void) {
    RUN(hash_follows_the_files);
    RUN(decisions_are_kept);
    AddonPack_RemoveTree("trust_test");
    return TEST_RESULT();
}
