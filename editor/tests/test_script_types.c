// endbullet.d.ts and jsconfig.json, written into projects with JavaScript (editor/script/script_types.c)
#include "test.h"
#include "script/script_types.h"
#include "engine/scene.h"
#include <raylib.h>
#include <stdio.h>
#include <string.h>

#define DIR "test_script_types_tmp"

TEST(types_and_config) {
    World *world = World_Create();
    Scene_Register(world);
    MakeDirectory(DIR);
    remove(DIR "/endbullet.d.ts");
    remove(DIR "/jsconfig.json");
    ScriptTypes_Update(DIR);
    char *text = FileExists(DIR "/endbullet.d.ts") ? LoadFileText(DIR "/endbullet.d.ts") : NULL;
    CHECK(text != NULL);
    if (text) {
        CHECK(strstr(text, "declare const Physics: {") != NULL);
        CHECK(strstr(text, "\"Transform\": {") != NULL);
        CHECK(strstr(text, "position: Vector3;") != NULL);
        UnloadFileText(text);
    }
    CHECK(FileExists(DIR "/jsconfig.json"));
    // One of the project's own stays as it is
    SaveFileText(DIR "/jsconfig.json", "{}");
    ScriptTypes_Update(DIR "/.");
    text = LoadFileText(DIR "/jsconfig.json");
    CHECK(text && strcmp(text, "{}") == 0);
    if (text) UnloadFileText(text);
    remove(DIR "/endbullet.d.ts");
    remove(DIR "/jsconfig.json");
    remove(DIR);
    World_Destroy(world);
}

int main(void) {
    RUN(types_and_config);
    return TEST_RESULT();
}
