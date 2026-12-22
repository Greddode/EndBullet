// Native add-ons on disk: addon.json, finding them, loading the example add-on's library.
#include "test.h"
#include "addons/addon_loader.h"
#include "engine/savefile.h"
#include <raylib.h>
#include <stdio.h>
#include <string.h>

static void write_text(const char *path, const char *text) {
    FILE *f = fopen(path, "wb");
    if (f) { fputs(text, f); fclose(f); }
}

static bool copy_file(const char *from, const char *to) {
    int size = 0;
    unsigned char *data = LoadFileData(from, &size);
    if (!data) return false;
    bool ok = SaveFileData(to, data, size);
    UnloadFileData(data);
    return ok;
}

TEST(manifests) {
    SaveFile_MakeFolder("addon_test/addons/hello");
    SaveFile_MakeFolder("addon_test/addons/broken");
    SaveFile_MakeFolder("addon_test/addons/empty");
    write_text("addon_test/addons/hello/addon.json", "{ \"id\": \"hello\", \"name\": \"Hello\", \"version\": \"1.0\", \"library\": \"hello_addon\" }");
    char lib[600];                                // left over from an earlier run
    snprintf(lib, sizeof lib, "addon_test/addons/hello/hello_addon%s", AddonLoader_LibrarySuffix());
    remove(lib);
    write_text("addon_test/addons/broken/addon.json", "{ \"name\": \"No id\" }");
    AddonManifest m;
    char why[256];
    CHECK(AddonLoader_ReadManifest("addon_test/addons/hello", &m, why, sizeof why));
    CHECK(strcmp(m.id, "hello") == 0 && strcmp(m.version, "1.0") == 0);
    CHECK(strstr(m.library, "hello_addon") != NULL);
    CHECK(!AddonLoader_ReadManifest("addon_test/addons/broken", &m, why, sizeof why));
    CHECK(why[0] != '\0');
    CHECK(!AddonLoader_ReadManifest("addon_test/addons/empty", &m, why, sizeof why));
    AddonManifest found[8];
    CHECK_EQ_INT(AddonLoader_Find("addon_test/addons", found, 8), 1);     // only the valid one
    CHECK_EQ_INT(AddonLoader_Find("no_such_folder", found, 8), 0);
    // a library that is not there
    void *h;
    CHECK(AddonLoader_Load(&found[0], &h, why, sizeof why) == NULL);
    CHECK(strstr(why, "build it first") != NULL);
}

TEST(lua_manifests) {
    SaveFile_MakeFolder("addon_test/lua_addons/lua_one");
    write_text("addon_test/lua_addons/lua_one/addon.json", "{ \"id\": \"lua_one\", \"script\": \"sub/main.lua\" }");
    AddonManifest m;
    CHECK(AddonLoader_ReadManifest("addon_test/lua_addons/lua_one", &m, NULL, 0));
    CHECK(strstr(m.script, "lua_one/sub/main.lua") != NULL && m.library[0] == '\0');
    // a script path may not leave the add-on's folder
    write_text("addon_test/lua_addons/lua_one/addon.json", "{ \"id\": \"lua_one\", \"script\": \"../hello/x.lua\" }");
    CHECK(AddonLoader_ReadManifest("addon_test/lua_addons/lua_one", &m, NULL, 0));
    CHECK(m.script[0] == '\0');
    write_text("addon_test/lua_addons/lua_one/addon.json", "{ \"id\": \"lua_one\", \"script\": \"/etc/x.lua\" }");
    CHECK(AddonLoader_ReadManifest("addon_test/lua_addons/lua_one", &m, NULL, 0) && m.script[0] == '\0');
}

TEST(loads_the_example) {
    char to[600];
    snprintf(to, sizeof to, "addon_test/addons/hello/hello_addon%s", AddonLoader_LibrarySuffix());
    remove(to);                                   // a new file, not one rewritten in place
    CHECK(copy_file(HELLO_ADDON, to));
    AddonManifest m;
    CHECK(AddonLoader_ReadManifest("addon_test/addons/hello", &m, NULL, 0));
    void *h = NULL;
    char why[256];
    const AddonInfo *info = AddonLoader_Load(&m, &h, why, sizeof why);
    if (!info) printf("    %s\n", why);
    CHECK(info != NULL);
    CHECK(info && strcmp(info->id, "hello") == 0 && info->api_version == EB_ADDON_API_VERSION && info->init);
    AddonLoader_Unload(h);
    // the manifest's id must match the library's
    snprintf(m.id, sizeof m.id, "other");
    CHECK(AddonLoader_Load(&m, &h, why, sizeof why) == NULL);
    CHECK(h == NULL);
}

int main(void) {
    RUN(manifests);
    RUN(lua_manifests);
    RUN(loads_the_example);
    return TEST_RESULT();
}
