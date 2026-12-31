// Add-on packages: packing a folder, installing it, and refusing bad ones.
#include "test.h"
#include "addons/addon_pack.h"
#include "addons/addon_loader.h"
#include "engine/savefile.h"
#include <raylib.h>
#include <stdio.h>
#include <string.h>

static void write_text(const char *path, const char *text) {
    FILE *f = fopen(path, "wb");
    if (f) { fputs(text, f); fclose(f); }
}

static void make_addon(const char *folder, const char *id) {
    char p[300], json[200];
    snprintf(p, sizeof p, "%s/lib", folder);
    SaveFile_MakeFolder(p);
    snprintf(p, sizeof p, "%s/addon.json", folder);
    snprintf(json, sizeof json, "{ \"id\": \"%s\", \"name\": \"Packed\", \"version\": \"2.0\", \"script\": \"main.lua\" }", id);
    write_text(p, json);
    snprintf(p, sizeof p, "%s/main.lua", folder);
    write_text(p, "editor.log('hi')\n");
    snprintf(p, sizeof p, "%s/lib/util.lua", folder);
    write_text(p, "return {}\n");
}

TEST(round_trip) {
    AddonPack_RemoveTree("pack_test");
    make_addon("pack_test/src/packed", "packed");
    char why[256] = "";
    CHECK(AddonPack_Create("pack_test/src/packed", "pack_test/packed.ebaddon", why, sizeof why));
    char id[64] = "";
    CHECK(AddonPack_Install("pack_test/packed.ebaddon", "pack_test/project/addons", false, id, why, sizeof why));
    CHECK(strcmp(id, "packed") == 0);
    CHECK(FileExists("pack_test/project/addons/packed/main.lua"));
    CHECK(FileExists("pack_test/project/addons/packed/lib/util.lua"));
    CHECK(!DirectoryExists("pack_test/project/addons/.incoming"));
    AddonManifest m;
    CHECK(AddonLoader_ReadManifest("pack_test/project/addons/packed", &m, why, sizeof why));
    CHECK(strcmp(m.version, "2.0") == 0);
    // already installed: refused, replaced when asked
    CHECK(!AddonPack_Install("pack_test/packed.ebaddon", "pack_test/project/addons", false, id, why, sizeof why));
    CHECK(strstr(why, "already installed") != NULL);
    CHECK(AddonPack_Install("pack_test/packed.ebaddon", "pack_test/project/addons", true, id, why, sizeof why));
}

TEST(refuses_unsafe_and_damaged) {
    char why[256] = "";
    // a path that climbs out of the folder
    write_text("pack_test/evil.ebaddon", "EBADDON1\n2 ../escape.txt\nhi\nend\n");
    CHECK(!AddonPack_Install("pack_test/evil.ebaddon", "pack_test/project/addons", false, NULL, why, sizeof why));
    CHECK(strstr(why, "unsafe") != NULL);
    CHECK(!FileExists("pack_test/project/escape.txt") && !FileExists("pack_test/project/addons/escape.txt"));
    write_text("pack_test/abs.ebaddon", "EBADDON1\n2 /tmp/escape.txt\nhi\nend\n");
    CHECK(!AddonPack_Install("pack_test/abs.ebaddon", "pack_test/project/addons", false, NULL, why, sizeof why));
    write_text("pack_test/win.ebaddon", "EBADDON1\n2 a\\b.txt\nhi\nend\n");
    CHECK(!AddonPack_Install("pack_test/win.ebaddon", "pack_test/project/addons", false, NULL, why, sizeof why));
    // cut short, no end, no manifest, not a package
    write_text("pack_test/cut.ebaddon", "EBADDON1\n500 addon.json\nhi\n");
    CHECK(!AddonPack_Install("pack_test/cut.ebaddon", "pack_test/project/addons", false, NULL, why, sizeof why));
    write_text("pack_test/noend.ebaddon", "EBADDON1\n2 a.txt\nhi\n");
    CHECK(!AddonPack_Install("pack_test/noend.ebaddon", "pack_test/project/addons", false, NULL, why, sizeof why));
    write_text("pack_test/nomanifest.ebaddon", "EBADDON1\n2 a.txt\nhi\nend\n");
    CHECK(!AddonPack_Install("pack_test/nomanifest.ebaddon", "pack_test/project/addons", false, NULL, why, sizeof why));
    write_text("pack_test/text.ebaddon", "hello\n");
    CHECK(!AddonPack_Install("pack_test/text.ebaddon", "pack_test/project/addons", false, NULL, why, sizeof why));
    CHECK(!DirectoryExists("pack_test/project/addons/.incoming"));
}

TEST(needs_a_manifest_to_pack) {
    SaveFile_MakeFolder("pack_test/src/bare");
    write_text("pack_test/src/bare/readme.txt", "x");
    char why[256] = "";
    CHECK(!AddonPack_Create("pack_test/src/bare", "pack_test/bare.ebaddon", why, sizeof why));
    CHECK(!FileExists("pack_test/bare.ebaddon"));
}

TEST(refuses_folder_names_as_id) {
    char why[256] = "";
    AddonPack_RemoveTree("id_test");
    SaveFile_MakeFolder("id_test/project/addons");
    write_text("id_test/project/keep.txt", "x");
    write_text("id_test/dots.ebaddon", "EBADDON1\n62 addon.json\n{ \"id\": \"..\", \"name\": \"X\", \"version\": \"1\", \"script\": \"m.lua\" }\n3 m.lua\nhi\n\nend\n");
    CHECK(!AddonPack_Install("id_test/dots.ebaddon", "id_test/project/addons", true, NULL, why, sizeof why));
    CHECK(FileExists("id_test/project/keep.txt"));
    AddonPack_RemoveTree("id_test");
}

int main(void) {
    RUN(refuses_folder_names_as_id);
    RUN(round_trip);
    RUN(refuses_unsafe_and_damaged);
    RUN(needs_a_manifest_to_pack);
    AddonPack_RemoveTree("pack_test");
    return TEST_RESULT();
}
