// A second native add-on example: a panel and a viewport tool (addon_api.h).
// "Marker Rows" adds a panel with a spacing slider and a tool that drops a marker where you click the ground.
// Build it with the row_tool target; put the library in <project>/addons/row_tool/ with
//     { "id": "row_tool", "name": "Marker Rows", "version": "1.0", "library": "row_tool" }
#include <stdio.h>
#include <math.h>
// A panel is drawn with Nuklear. The add-on compiles its own copy, with the editor's settings (ui/nk_config.h), which
// works on the context the editor passes in. nk_config.h asks for one number-to-text function (EbNk_Dtoa) that the editor
// itself defines, so the add-on provides its own.
char *EbNk_Dtoa(char *s, double n) { snprintf(s, 64, "%g", n); return s; }   // 64 is Nuklear's number buffer
#define NK_IMPLEMENTATION
#include "ui/nk_config.h"
#include "addons/addon_api.h"

static const EditorAPI *api;
static float spacing = 2.0f;
static int   placed;

static Vector3 ground_hit(const AddonView *v) {          // where the mouse ray meets y = 0 (the ground)
    Ray r = v->mouse_ray;
    if (fabsf(r.direction.y) < 1e-4f) return api->place_point();
    float t = -r.position.y / r.direction.y;
    return t > 0 ? (Vector3){ r.position.x + r.direction.x * t, 0, r.position.z + r.direction.z * t } : api->place_point();
}

static void tool_frame(const AddonView *v) {
    if (!v->hovered || v->busy || !IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) return;
    char name[48];
    snprintf(name, sizeof name, "Marker %d", ++placed);
    api->select(api->create_entity(name, ENTITY_NULL, ground_hit(v)));     // one undo step
}

static void tool_draw3d(const AddonView *v) {
    if (v->hovered) DrawSphere(ground_hit(v), 0.2f, YELLOW);
}

static void make_row(void) {
    api->begin("Marker row");                                // everything between begin and end is one undo step
    Vector3 p = api->place_point();
    for (int i = 0; i < 5; i++) {
        char name[48];
        snprintf(name, sizeof name, "Marker %d", ++placed);
        api->create_entity(name, ENTITY_NULL, (Vector3){ p.x + i * spacing, p.y, p.z });
    }
    api->end();
}

static void panel(struct nk_context *ctx, void *user) {
    (void)user;
    nk_layout_row_dynamic(ctx, 24, 1);
    nk_property_float(ctx, "Spacing", 0.5f, &spacing, 10.0f, 0.5f, 0.1f);
    if (nk_button_label(ctx, "Make a row of 5")) make_row();
    if (nk_button_label(ctx, "Click-to-place tool")) api->activate_tool("row_tool.place");
}

static bool init(const EditorAPI *a) {
    if (a->version != EB_ADDON_API_VERSION) return false;
    api = a;
    static const Action row = { "row_tool.row", "Make a row of markers", make_row, NULL, { { 0, 0 }, { 0, 0 } }, NULL };
    api->add_action(&row);
    api->add_menu_item("Tools", "Make a row of markers", "row_tool.row");
    api->add_panel("row_tool.panel", "Marker Rows", panel, NULL);
    static const AddonTool tool = { "row_tool.place", "Place markers", "Click the ground to drop a marker", NULL, NULL, tool_frame, tool_draw3d };
    api->add_tool(&tool);
    return true;
}

static const AddonInfo info = {
    .id = "row_tool", .name = "Marker Rows", .version = "1.0", .description = "Markers in rows, and a click-to-place tool",
    .api_version = EB_ADDON_API_VERSION, .init = init,
};

EB_ADDON_EXPORT const AddonInfo *EndBullet_Addon(void) { return &info; }
