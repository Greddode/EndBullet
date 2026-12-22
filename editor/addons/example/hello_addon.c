// A small native add-on: the starting point for your own (addon_api.h). Built as
// hello_addon.so / .dll; put it in <project>/addons/hello/ with addon.json:
//     { "id": "hello", "name": "Hello", "version": "1.0", "library": "hello_addon" }
// and turn it on in the editor's Add-ons panel. It adds Tools > Say hello, and a component.
#include "addons/addon_api.h"
#include <stdio.h>

static const EditorAPI *api;

// A component of its own: plain data, saved with scenes, shown in the inspector
typedef struct { float speed; int count; } CHello;
static const FieldInfo hello_fields[] = {
    REFLECT_FIELD(CHello, speed, FIELD_F32, .min = 0, .max = 10),
    REFLECT_FIELD(CHello, count, FIELD_I32),
};
static const TypeInfo hello_type = REFLECT_NAMED_TYPE(CHello, "Hello", hello_fields, NULL, .tooltip = "From the Hello add-on");

static void say(void) {
    char text[128];
    snprintf(text, sizeof text, "Hello from an add-on: %d entities selected", api->selection_count());
    api->log(0, text);
}

static bool init(const EditorAPI *a) {
    if (a->version != EB_ADDON_API_VERSION) return false;
    api = a;
    static const Action hello = { "hello.say", "Say hello", say, NULL, { { 0, 0 }, { 0, 0 } }, NULL };
    api->add_action(&hello);
    api->add_menu_item("Tools", "Say hello", "hello.say");
    api->add_component_type(&hello_type);
    return true;
}

static const AddonInfo info = {
    .id = "hello", .name = "Hello", .version = "1.0", .description = "An example add-on",
    .api_version = EB_ADDON_API_VERSION, .init = init,
};

EB_ADDON_EXPORT const AddonInfo *EndBullet_Addon(void) { return &info; }
