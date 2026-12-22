// The components as C++ and Rust structs (editor/script/native_types.c). That they compile and have the engine's
// layout is checked by the compiler, when test_native_scripts builds a project.
#include "test.h"
#include "script/native_types.h"
#include "engine/scene.h"
#include <raylib.h>
#include <stdlib.h>
#include <string.h>

typedef struct { bool on; float speed; int32_t hidden; int32_t mode; char title[8]; uint32_t target; } Fast;
static const char *const modes[] = { "Walk", "Run fast", "new" };
static const FieldInfo fast_fields[] = {
    REFLECT_FIELD(Fast, on, FIELD_BOOL),
    REFLECT_FIELD(Fast, speed, FIELD_F32, .tooltip = "m/s"),
    REFLECT_FIELD(Fast, mode, FIELD_ENUM, .enum_names = modes, .enum_count = 3),
    REFLECT_FIELD(Fast, title, FIELD_STRING),
    REFLECT_FIELD(Fast, target, FIELD_ENTITY),
};
static const Fast fast_defaults = { true, 2.5f, 0, 1, "a\"b", 0 };
static const TypeInfo fast = REFLECT_NAMED_TYPE(Fast, "Audio", fast_fields, &fast_defaults);

TEST(cpp) {
    World *world = World_Create();
    Scene_Register(world);
    World_RegisterComponent(world, &fast);
    char *text = NativeTypes_Cpp("struct Audio {\n};\nstruct TransformFunctions {\n};\n");
    CHECK(text != NULL);
    if (text) {
        CHECK(strstr(text, "struct Audio_ {") != NULL);                   // the name is taken by a module
        CHECK(strstr(text, "component_name = \"Audio\"") != NULL);
        CHECK(strstr(text, "bool on{ true };") != NULL);
        CHECK(strstr(text, "// m/s\n    float speed{ 2.5f };") != NULL);
        CHECK(strstr(text, "unsigned char engine_0_[4];") != NULL);       // a field that is not described
        CHECK(strstr(text, "enum class Mode : int32_t { Walk = 0, Run_fast = 1, new_ = 2 };") != NULL);
        CHECK(strstr(text, "Mode mode{ Mode(1) };") != NULL);
        CHECK(strstr(text, "Text<8> title{ \"a\\042b\" };") != NULL);
        CHECK(strstr(text, "Entity target{ 0u };") != NULL);
        CHECK(strstr(text, "struct Transform : TransformFunctions {") != NULL);
        CHECK(strstr(text, "static_assert(offsetof(Audio_, mode) == 12") != NULL);
    }
    free(text);
    World_Destroy(world);
}

TEST(rust) {
    World *world = World_Create();
    Scene_Register(world);
    World_RegisterComponent(world, &fast);
    char *text = NativeTypes_Rust("pub struct Audio;\n// with component: Transform\n// with component: Missing\npub struct TransformOptions {\n");
    CHECK(text != NULL);
    if (text) {
        CHECK(strstr(text, "pub struct Audio_ {") != NULL);               // the name is taken by a module
        CHECK(strstr(text, "const NAME: &'static str = \"Audio\";") != NULL);
        CHECK(strstr(text, "    /// m/s\n    pub speed: f32,") != NULL);
        CHECK(strstr(text, "pub engine_0_: [u8; 4],") != NULL);           // a field that is not described
        CHECK(strstr(text, "pub struct Audio_Mode(pub i32);") != NULL);
        CHECK(strstr(text, "pub const Run_fast: Self = Self(1);") != NULL);
        CHECK(strstr(text, "on: true, speed: 2.5, engine_0_: [0; 4], mode: Audio_Mode(1), title: Text([97,34,98,0,0,0,0,0]), target: Entity(0),") != NULL);
        CHECK(strstr(text, "pub struct Transform {") != NULL && strstr(text, "pub struct Transform;") == NULL);
        CHECK(strstr(text, "pub struct Missing;") != NULL);
        CHECK(strstr(text, "size_of::<Audio_>() == 28") != NULL);
    }
    free(text);
    World_Destroy(world);
}

int main(int argc, char **argv) {
    if (argc > 2) {                                                       // writes the file, to look at: <endbullet_api.hpp or .rs> <out>
        World *world = World_Create();
        Scene_Register(world);
        char *api = LoadFileText(argv[1]), *text = !api ? NULL : IsFileExtension(argv[1], ".rs") ? NativeTypes_Rust(api) : NativeTypes_Cpp(api);
        if (text) SaveFileText(argv[2], text);
        return text ? 0 : 1;
    }
    RUN(cpp);
    RUN(rust);
    return TEST_RESULT();
}
