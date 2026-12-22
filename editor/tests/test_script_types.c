// endbullet.d.ts and jsconfig.json, and Python's stubs, written into projects (editor/script/script_types.c)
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
    remove(DIR "/endbullet.pyi");
    remove(DIR "/__builtins__.pyi");
    ScriptTypes_Update(DIR, true, true);
    char *text = FileExists(DIR "/endbullet.d.ts") ? LoadFileText(DIR "/endbullet.d.ts") : NULL;
    CHECK(text != NULL);
    if (text) {
        CHECK(strstr(text, "declare const Physics: {") != NULL);
        CHECK(strstr(text, "\"Transform\": {") != NULL);
        CHECK(strstr(text, "position: Vector3;") != NULL);
        UnloadFileText(text);
    }
    CHECK(FileExists(DIR "/jsconfig.json"));
    text = FileExists(DIR "/endbullet.pyi") ? LoadFileText(DIR "/endbullet.pyi") : NULL;
    CHECK(text != NULL);
    if (text) {
        CHECK(strstr(text, "Physics: _ModulePhysics") != NULL);
        CHECK(strstr(text, "class Component_Transform(Component):") != NULL);
        CHECK(strstr(text, "position: _Vector3Field") != NULL);
        CHECK(strstr(text, "type: Literal[\"Transform\"]) -> Component_Transform | None") != NULL);
        UnloadFileText(text);
    }
    CHECK(FileExists(DIR "/__builtins__.pyi"));
    // One of the project's own stays as it is
    SaveFileText(DIR "/jsconfig.json", "{}");
    ScriptTypes_Update(DIR "/.", true, true);
    text = LoadFileText(DIR "/jsconfig.json");
    CHECK(text && strcmp(text, "{}") == 0);
    if (text) UnloadFileText(text);
    remove(DIR "/endbullet.d.ts");
    remove(DIR "/jsconfig.json");
    remove(DIR "/endbullet.pyi");
    remove(DIR "/__builtins__.pyi");
    remove(DIR);
    World_Destroy(world);
}

int main(void) {
    RUN(types_and_config);
    return TEST_RESULT();
}
