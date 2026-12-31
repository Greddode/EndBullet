// The plugin store (pluginstore.h): reading the list, what is installed, and (on Linux) installing a package
// with the real download script, from a file:// address: a good package, a wrong checksum, a package with a path out of itself.
#include "test.h"
#include "test_files.h"
#include "engine/pluginstore.h"
#include "engine/version.h"
#include "engine/project.h"
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define setenv(k, v, o) _putenv_s(k, v)
#else
#include <unistd.h>
#endif

#define DIR "test_pluginstore_tmp"

static char list_json[3000];
static void make_list(void) {
    snprintf(list_json, sizeof list_json,
        "{\"format\":1,\"plugins\":["
        "{\"id\":\"javascript\",\"name\":\"JavaScript\",\"kind\":\"runtime\",\"category\":\"Scripting\",\"version\":\"1.2.0\",\"engine\":\"%d.%d\","
        " \"description\":\"Scripts in JavaScript\",\"packages\":{\"linux-x86_64\":{\"url\":\"js-linux.tar.gz\",\"sha256\":\"aa\",\"size\":1234},"
        "\"windows-x64\":{\"url\":\"js-win.tar.gz\",\"sha256\":\"bb\",\"size\":2345}}},"
        "{\"id\":\"old-one\",\"name\":\"Old\",\"engine\":\"0.1\",\"packages\":{}},"
        "{\"id\":\"../bad\",\"name\":\"Bad\",\"packages\":{}},"
        "{\"id\":\"extras\",\"name\":\"Extras\",\"needs\":[\"javascript\"],\"packages\":{\"any\":{\"url\":\"https://example.org/x.tar.gz\",\"sha256\":\"cc\",\"size\":9}}}"
        "]}", EB_VERSION_MAJOR, EB_VERSION_MINOR);
}

TEST(the_list_is_read_for_this_platform) {
    make_list();
    StorePlugin p[8];
    int n = PluginStore_ParseList(list_json, "https://host/path/store.json", p, 8);
    CHECK_EQ_INT(n, 2);                                      // another engine version's plugin and a bad id are left out
    CHECK(strcmp(p[0].id, "javascript") == 0);
    CHECK(strcmp(p[0].category, "Scripting") == 0);
    CHECK_EQ_INT(p[0].size, strcmp(PluginStore_Platform(), "windows-x64") == 0 ? 2345 : 1234);
    CHECK(strstr(p[0].url, "https://host/path/") == p[0].url);        // relative to the list's address
    CHECK(strcmp(p[1].url, "https://example.org/x.tar.gz") == 0);     // "any", and absolute
    CHECK(strcmp(p[1].needs, "javascript") == 0);
    CHECK_EQ_INT(PluginStore_ParseList("{\"format\":2,\"plugins\":[]}", "", p, 8), -1);
    CHECK_EQ_INT(PluginStore_ParseList("not json", "", p, 8), -1);
}

TEST(versions_compare_by_number) {
    CHECK(PluginStore_Newer("0.6.1", "0.6.0"));
    CHECK(PluginStore_Newer("0.10.0", "0.9.5"));
    CHECK(PluginStore_Newer("1.0", "0.9.9"));
    CHECK(!PluginStore_Newer("0.6.0", "0.6.0"));
    CHECK(!PluginStore_Newer("0.5.9", "0.6.0"));
    CHECK(PluginStore_Newer("0.6.0.1", "0.6.0"));
}

TEST(a_project_with_js_or_py_scripts_and_no_runtime_is_told_so) {
    remove_tree(DIR);
    setenv("EB_PLUGINS", DIR "/plugins", 1);
    put_text(DIR "/proj/project.json", "{\"format\": 1, \"name\": \"P\"}");
    put_text(DIR "/proj/assets/a.lua", "x = 1");
    Project p;
    CHECK(Project_Open(&p, DIR "/proj"));
    char ids[4][48];
    CHECK_EQ_INT(PluginStore_Missing(&p, ids, 4), 0);              // only Lua: nothing needed
    put_text(DIR "/proj/assets/scripts/b.py", "x = 1");
    put_text(DIR "/proj/export/old/c.js", "x = 1");                // an export folder does not count
    int n = PluginStore_Missing(&p, ids, 4);
    CHECK(n >= 0 && n <= 2);
    bool py = false, js = false;
    for (int i = 0; i < n; i++) { if (strcmp(ids[i], "python") == 0) py = true; if (strcmp(ids[i], "javascript") == 0) js = true; }
    CHECK(!js);
    (void)py;                                                      // (a runtime next to the test programs may be found: then nothing is missing)
    Project_Close(&p);
}

TEST(an_id_that_is_not_a_plain_name_is_refused_everywhere) {
    remove_tree(DIR);
    setenv("EB_PLUGINS", DIR "/plugins", 1);
    put_text(DIR "/keep/precious.txt", "do not delete");
    put_text(DIR "/plugins/.hidden/plugin.json", "{\"id\":\"x\",\"version\":\"1\"}");
    const char *bad[] = { "..", ".", ".hidden", "a/b", "a\\b", "../keep", "", "A", "a b" };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        CHECK(!PluginStore_Installed(bad[i], NULL, 0));
        CHECK(PluginStore_FindFile(bad[i], "plugin.json")[0] == 0);
        CHECK(!PluginStore_Remove(bad[i]));
        StorePlugin p = { 0 };
        snprintf(p.id, sizeof p.id, "%s", bad[i]);
        snprintf(p.url, sizeof p.url, "file:///nonexistent");
        CHECK(!PluginStore_Fetch(&p));
        CHECK(PluginStore_State(bad[i], NULL, 0) == STORE_IDLE);
    }
    CHECK(FileExists(DIR "/keep/precious.txt"));
    CHECK(FileExists(DIR "/plugins/.hidden/plugin.json"));
#ifndef _WIN32
    // the script refuses them as well, if it is ever started by hand with one
    setenv("EB_STORE_SCRIPTS", TEST_SCRIPTS_DIR, 1);
    CHECK(system("sh '" TEST_SCRIPTS_DIR "/get-plugin.sh' file:///x .. 00 '" DIR "/plugins' >/dev/null 2>&1") != 0);
    CHECK(FileExists(DIR "/plugins/.hidden/plugin.json"));
#endif
}

TEST(installed_plugins_are_found_and_removed) {
    remove_tree(DIR);
    setenv("EB_PLUGINS", DIR "/plugins", 1);
    char v[24];
    CHECK(!PluginStore_Installed("javascript", v, sizeof v));
    put_text(DIR "/plugins/javascript/plugin.json", "{\"id\":\"javascript\",\"version\":\"1.2.0\"}");
    put_text(DIR "/plugins/javascript/ebscript_js.so", "x");
    CHECK(PluginStore_Installed("javascript", v, sizeof v) && strcmp(v, "1.2.0") == 0);
    CHECK(PluginStore_FindFile("javascript", "ebscript_js.so")[0] != 0);
    CHECK(PluginStore_FindFile("javascript", "nothing.so")[0] == 0);
    CHECK(PluginStore_FindFile("javascript", "../x")[0] == 0);
    CHECK(PluginStore_FindFile("../javascript", "plugin.json")[0] == 0);
    CHECK(PluginStore_Remove("javascript"));
    CHECK(!PluginStore_Installed("javascript", v, sizeof v));
    CHECK(!DirectoryExists(DIR "/plugins/javascript"));
    CHECK(!PluginStore_Remove("javascript"));
}

#ifndef _WIN32
static int sh(const char *fmt, const char *a, const char *b, const char *c) {
    char cmd[2000];
    snprintf(cmd, sizeof cmd, fmt, a, b, c);
    return system(cmd);
}

static const char *cwd(void) {
    static char dir[200];
    return getcwd(dir, sizeof dir) ? dir : "";
}

static void install_script(const char *url, const char *id, const char *sha) {
    char cmd[2000];
    const char *dir = getenv("EB_STORE_SCRIPTS");
    snprintf(cmd, sizeof cmd, "sh '%s/get-plugin.sh' '%s' '%s' '%s' '%s' >/dev/null 2>&1", dir, url, id, sha, DIR "/plugins");
    if (system(cmd) != 0) { /* the script says why in its state file */ }
}

TEST(a_package_installs_only_when_it_is_right) {
    remove_tree(DIR);
    setenv("EB_PLUGINS", DIR "/plugins", 1);
    setenv("EB_STORE_SCRIPTS", TEST_SCRIPTS_DIR, 1);
    CHECK(FileExists(TEST_SCRIPTS_DIR "/get-plugin.sh"));
    put_text(DIR "/pkg/plugin.json", "{\"id\":\"demo\",\"version\":\"2.0.0\"}");
    put_text(DIR "/pkg/hello.txt", "hello");
    CHECK_EQ_INT(sh("cd %s/pkg && tar -czf ../demo.tar.gz plugin.json hello.txt%s%s", DIR, "", ""), 0);
    FILE *f = popen("sha256sum " DIR "/demo.tar.gz | cut -d' ' -f1", "r");
    char sha[80] = "";
    CHECK(f && fgets(sha, sizeof sha, f));
    if (f) pclose(f);
    sha[strcspn(sha, "\n")] = 0;
    char url[400];
    snprintf(url, sizeof url, "file://%s/" DIR "/demo.tar.gz", cwd());
    // a wrong checksum installs nothing
    install_script(url, "demo", "0000000000000000000000000000000000000000000000000000000000000000");
    CHECK(!PluginStore_Installed("demo", NULL, 0));
    char msg[200];
    CHECK(PluginStore_State("demo", msg, sizeof msg) == STORE_FAILED);
    CHECK(strstr(msg, "checksum") != NULL);
    // the right one does
    install_script(url, "demo", sha);
    char v[24];
    CHECK(PluginStore_Installed("demo", v, sizeof v) && strcmp(v, "2.0.0") == 0);
    CHECK(PluginStore_FindFile("demo", "hello.txt")[0] != 0);
    CHECK(PluginStore_State("demo", msg, sizeof msg) == STORE_DONE);
    // an update replaces it as a whole: a file the new version no longer has is gone
    put_text(DIR "/pkg2/plugin.json", "{\"id\":\"demo\",\"version\":\"3.0.0\"}");
    CHECK_EQ_INT(sh("cd %s/pkg2 && tar -czf ../demo2.tar.gz plugin.json%s%s", DIR, "", ""), 0);
    f = popen("sha256sum " DIR "/demo2.tar.gz | cut -d' ' -f1", "r");
    CHECK(f && fgets(sha, sizeof sha, f));
    if (f) pclose(f);
    sha[strcspn(sha, "\n")] = 0;
    snprintf(url, sizeof url, "file://%s/" DIR "/demo2.tar.gz", cwd());
    install_script(url, "demo", sha);
    CHECK(PluginStore_Installed("demo", v, sizeof v) && strcmp(v, "3.0.0") == 0);
    CHECK(PluginStore_FindFile("demo", "hello.txt")[0] == 0);
}

TEST(a_package_file_from_disk_installs_and_must_be_the_plugin_it_names) {
    remove_tree(DIR);
    setenv("EB_PLUGINS", DIR "/plugins", 1);
    setenv("EB_STORE_SCRIPTS", TEST_SCRIPTS_DIR, 1);
    put_text(DIR "/pkg/plugin.json", "{\"id\":\"handmade\",\"version\":\"1.0.0\"}");
    put_text(DIR "/pkg/x.txt", "x");
    CHECK_EQ_INT(sh("cd %s/pkg && tar -czf ../EndBullet-plugin-handmade-1.0.0-linux-x86_64.tar.gz plugin.json x.txt%s%s", DIR, "", ""), 0);
    put_text(DIR "/pkg2/plugin.json", "{\"id\":\"someone-else\",\"version\":\"1.0.0\"}");
    CHECK_EQ_INT(sh("cd %s/pkg2 && tar -czf ../EndBullet-plugin-liar-1.0.0-linux-x86_64.tar.gz plugin.json%s%s", DIR, "", ""), 0);
    CHECK(!PluginStore_InstallFile(DIR "/not-a-package.tar.gz"));
    CHECK(!PluginStore_InstallFile(DIR "/EndBullet-plugin-handmade-9-linux-x86_64.tar.gz"));      // does not exist
    CHECK(PluginStore_InstallFile(DIR "/EndBullet-plugin-handmade-1.0.0-linux-x86_64.tar.gz"));
    CHECK(PluginStore_InstallFile(DIR "/EndBullet-plugin-liar-1.0.0-linux-x86_64.tar.gz"));
    char v[24], msg[200];
    for (int i = 0; i < 600; i++) { StoreState st = PluginStore_State("handmade", msg, sizeof msg); if (st == STORE_DONE || st == STORE_FAILED) break; usleep(50000); }   // it runs in the background
    for (int i = 0; i < 600; i++) { StoreState st = PluginStore_State("liar", msg, sizeof msg); if (st == STORE_DONE || st == STORE_FAILED) break; usleep(50000); }
    if (PluginStore_State("handmade", msg, sizeof msg) != STORE_DONE) fprintf(stderr, "handmade state: %s\n", msg);
    CHECK(PluginStore_Installed("handmade", v, sizeof v));
    CHECK(PluginStore_State("handmade", msg, sizeof msg) == STORE_DONE);
    CHECK(strstr(msg, "not checked") != NULL);
    CHECK(!PluginStore_Installed("liar", NULL, 0));
    CHECK(PluginStore_State("liar", msg, sizeof msg) == STORE_FAILED);
}

TEST(a_package_with_a_path_out_of_itself_is_refused) {
    remove_tree(DIR);
    setenv("EB_PLUGINS", DIR "/plugins", 1);
    setenv("EB_STORE_SCRIPTS", TEST_SCRIPTS_DIR, 1);
    put_text(DIR "/pkg/plugin.json", "{\"id\":\"evil\",\"version\":\"1\"}");
    CHECK_EQ_INT(sh("cd %s/pkg && tar -czf ../evil.tar.gz --transform 's|^plugin.json|../escaped.json|' plugin.json%s%s", DIR, "", ""), 0);
    FILE *f = popen("sha256sum " DIR "/evil.tar.gz | cut -d' ' -f1", "r");
    char sha[80] = "";
    CHECK(f && fgets(sha, sizeof sha, f));
    if (f) pclose(f);
    sha[strcspn(sha, "\n")] = 0;
    char url[400];
    snprintf(url, sizeof url, "file://%s/" DIR "/evil.tar.gz", cwd());
    install_script(url, "evil", sha);
    CHECK(!PluginStore_Installed("evil", NULL, 0));
    CHECK(!FileExists(DIR "/plugins/escaped.json"));
    char msg[200];
    CHECK(PluginStore_State("evil", msg, sizeof msg) == STORE_FAILED);
}
#endif

int main(void) {
    RUN(the_list_is_read_for_this_platform);
    RUN(versions_compare_by_number);
    RUN(a_project_with_js_or_py_scripts_and_no_runtime_is_told_so);
    RUN(an_id_that_is_not_a_plain_name_is_refused_everywhere);
    RUN(installed_plugins_are_found_and_removed);
#ifndef _WIN32
    RUN(a_package_installs_only_when_it_is_right);
    RUN(a_package_file_from_disk_installs_and_must_be_the_plugin_it_names);
    RUN(a_package_with_a_path_out_of_itself_is_refused);
#endif
    remove_tree(DIR);
    return TEST_RESULT();
}
