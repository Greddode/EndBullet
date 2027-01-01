// Assets in the Inspector (inspector.h): the file last picked in the Files panel, when that
// happened after the last change of the entity selection.
//   .mat     its settings (material.h), saved as they change (once the mouse is let go)
//   .theme   a UI theme (gui_theme.h), saved the same way
//   models   their material slots, from the import settings in the .meta file
//            (scene_render.h): a material or a texture for each slot, saved at once
#include "scene/inspector.h"
#include "ui/nk_palette.h"
#include "app/editor.h"
#include "assets/files.h"
#include "assets/material_preview.h"
#include "engine/material.h"
#include "engine/material_kit.h"
#include "engine/graph.h"
#include "engine/gui_theme.h"
#include "engine/vfs.h"
#include "engine/log.h"
#include "ui/nk_config.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char   last_file[1024], shown[1024];
static Entity last_entity;
static int    last_count;
static bool   wanted;

static bool is_model(const char *rel) {
    static const char *ext[] = { ".glb", ".gltf", ".obj", ".fbx", ".iqm", ".vox", ".m3d", ".emesh" };
    for (size_t i = 0; i < sizeof ext / sizeof ext[0]; i++) if (IsFileExtension(rel, ext[i])) return true;
    return false;
}

bool AssetInspector_Wanted(void) {
    const char *f = Files_Selected();
    if (strcmp(f, last_file) != 0) {
        snprintf(last_file, sizeof last_file, "%s", f);
        wanted = f[0] && (IsFileExtension(f, MATERIAL_EXT) || IsFileExtension(f, THEME_EXT) || is_model(f));
    }
    if (Selection_Primary() != last_entity || Selection_Count() != last_count) {
        last_entity = Selection_Primary();
        last_count = Selection_Count();
        if (last_entity) wanted = false;
    }
    return wanted && ed.has_project;
}

// ---------- Materials ----------

static SurfaceMaterial mat;
static long mat_mtime;
static bool mat_dirty;

// A material with a shader graph shows what the graph uses, under the names its nodes have
static GraphShaderSlots slots_now;
static char    slots_of[MATERIAL_PATH_MAX];
static double  slots_at;
static FieldInfo graph_fields[24];
static TypeInfo  graph_type;

static Graph *read_graph(const char *rel) {
    char *text = VirtualFiles_ReadText(Project_Path(&ed.project, rel));
    Graph *g = text ? Graph_FromJson(text, GRAPH_SHADER, NULL, 0) : NULL;
    VirtualFiles_Free(text);
    return g;
}

static const TypeInfo *material_fields(const SurfaceMaterial *m) {
    if (!IsFileExtension(m->shader, SHADERGRAPH_EXT)) return &SurfaceMaterialType;
    if (strcmp(slots_of, m->shader) != 0 || GetTime() - slots_at > 1.0) {
        Graph *g = read_graph(m->shader);
        if (!g) return &SurfaceMaterialType;
        Graph_ShaderSlots(g, &slots_now);
        Graph_Free(g);
        snprintf(slots_of, sizeof slots_of, "%s", m->shader);
        slots_at = GetTime();
    }
    static const char *const keep[] = { "albedo", "opacity", "albedo_map", "roughness_map", "blend", "double_sided", "shader" };
    int n = 0;
    for (int i = 0; i < SurfaceMaterialType.field_count && n < (int)(sizeof graph_fields / sizeof *graph_fields); i++) {
        FieldInfo f = SurfaceMaterialType.fields[i];
        bool use = false;
        for (size_t k = 0; k < sizeof keep / sizeof *keep; k++) use |= strcmp(f.name, keep[k]) == 0;
        for (int k = 0; k < 4; k++) {
            if (strcmp(f.name, TextFormat("param%d", k)) == 0 && slots_now.param[k].used) { use = true; if (slots_now.param[k].name[0]) f.name = slots_now.param[k].name; }
            if (strcmp(f.name, TextFormat("map%d", k)) == 0 && slots_now.map[k].used) { use = true; if (slots_now.map[k].name[0]) f.name = slots_now.map[k].name; }
        }
        if (use) graph_fields[n++] = f;
    }
    graph_type = SurfaceMaterialType;
    graph_type.fields = graph_fields;
    graph_type.field_count = n;
    return &graph_type;
}

static void material(struct nk_context *ctx, const char *rel) {
    const char *full = Project_Path(&ed.project, rel);
    long mtime = GetFileModTime(full);
    if (strcmp(shown, rel) != 0 || (!mat_dirty && mtime != mat_mtime)) {
        snprintf(shown, sizeof shown, "%s", rel);
        Material_Load(&mat, full);
        mat_mtime = mtime;
        mat_dirty = false;
    }
    nk_layout_row_dynamic(ctx, 24, 1);
    nk_label(ctx, GetFileName(rel), NK_TEXT_LEFT);
    MaterialPreview_Draw(ctx, PREVIEW_INSPECTOR, rel, mat.shader[0] != 0);
    if (NkInspector_Fields(ctx, material_fields(&mat), &mat)) {
        mat_dirty = true;
        Material_Show(ed.project.root, rel, &mat);       // the preview and the scene follow a drag
        MaterialPreview_Changed();
    }
    bool held = ctx->input.mouse.buttons[NK_BUTTON_LEFT].down;
    if (mat_dirty && !held) {                       // a drag ends: write it once
        if (Material_Save(&mat, full)) mat_mtime = GetFileModTime(full);
        mat_dirty = false;
    }
    nk_layout_row_dynamic(ctx, 20, 1);
    nk_label_colored(ctx, "Saved as you edit. Drop it on a Model's Material, or on a model's slot.",
                     NK_TEXT_LEFT, Pal()->overlay1);
}

void AssetInspector_GraphMaterial(const struct Graph *g, const char *graph_rel, SurfaceMaterial *m) {
    GraphShaderSlots s;
    Graph_ShaderSlots(g, &s);
    Material_Defaults(m);
    snprintf(m->shader, sizeof m->shader, "%.*s", (int)sizeof m->shader - 1, graph_rel);
    Vector4 *param[] = { &m->param0, &m->param1, &m->param2, &m->param3 };
    char *map[] = { m->map0, m->map1, m->map2, m->map3 };
    for (int k = 0; k < 4; k++) {
        *param[k] = (Vector4){ s.param[k].value[0], s.param[k].value[1], s.param[k].value[2], s.param[k].value[3] };
        snprintf(map[k], MATERIAL_PATH_MAX, "%s", s.map[k].file);
    }
}

bool AssetInspector_MaterialFromGraph(const char *graph_rel, char *rel, size_t size) {
    Graph *g = ed.has_project ? read_graph(graph_rel) : NULL;
    if (!g) return false;
    const char *folder = "assets/materials";
    MakeDirectory(Project_Path(&ed.project, folder));
    char name[128];
    snprintf(name, sizeof name, "%s", GetFileNameWithoutExt(graph_rel));
    for (int i = 1; i < 1000; i++) {
        if (i == 1) snprintf(rel, size, "%s/%s.mat", folder, name);
        else snprintf(rel, size, "%s/%s%d.mat", folder, name, i);
        if (!FileExists(Project_Path(&ed.project, rel))) break;
    }
    SurfaceMaterial m;
    AssetInspector_GraphMaterial(g, graph_rel, &m);
    Graph_Free(g);
    return Material_Save(&m, Project_Path(&ed.project, rel));
}

bool AssetInspector_NewMaterial(char *rel, size_t size) {
    if (!ed.has_project) return false;
    const char *folder = "assets/materials";
    MakeDirectory(Project_Path(&ed.project, folder));
    for (int i = 1; i < 1000; i++) {
        if (i == 1) snprintf(rel, size, "%s/Material.mat", folder);
        else snprintf(rel, size, "%s/Material%d.mat", folder, i);
        if (!FileExists(Project_Path(&ed.project, rel))) break;
    }
    SurfaceMaterial m;
    Material_Defaults(&m);
    return Material_Save(&m, Project_Path(&ed.project, rel));
}

// ---------- UI themes ----------

static Theme theme;
static long theme_mtime;
static bool theme_dirty;

static void theme_panel(struct nk_context *ctx, const char *rel) {
    const char *full = Project_Path(&ed.project, rel);
    long mtime = GetFileModTime(full);
    if (strcmp(shown, rel) != 0 || (!theme_dirty && mtime != theme_mtime)) {
        snprintf(shown, sizeof shown, "%s", rel);
        Theme_Load(&theme, full);
        theme_mtime = mtime;
        theme_dirty = false;
    }
    nk_layout_row_dynamic(ctx, 24, 1);
    nk_label(ctx, GetFileName(rel), NK_TEXT_LEFT);
    if (NkInspector_Fields(ctx, &ThemeType, &theme)) theme_dirty = true;
    bool held = ctx->input.mouse.buttons[NK_BUTTON_LEFT].down;
    if (theme_dirty && !held) {
        if (Theme_Save(&theme, full)) theme_mtime = GetFileModTime(full);
        theme_dirty = false;
    }
    nk_layout_row_dynamic(ctx, 20, 1);
    nk_label_colored(ctx, "Saved as you edit. Set it as a Canvas's Theme.", NK_TEXT_LEFT, Pal()->overlay1);
}

static bool new_asset(const char *folder, const char *stem, const char *ext, char *rel, size_t size) {
    if (!ed.has_project) return false;
    MakeDirectory(Project_Path(&ed.project, folder));
    for (int i = 1; i < 1000; i++) {
        if (i == 1) snprintf(rel, size, "%s/%s%s", folder, stem, ext);
        else snprintf(rel, size, "%s/%s%d%s", folder, stem, i, ext);
        if (!FileExists(Project_Path(&ed.project, rel))) return true;
    }
    return false;
}

bool AssetInspector_NewTheme(char *rel, size_t size) {
    Theme t;
    Theme_Defaults(&t);
    return new_asset("assets/ui", "Theme", THEME_EXT, rel, size) && Theme_Save(&t, Project_Path(&ed.project, rel));
}

bool AssetInspector_NewStrings(char *rel, size_t size) {
    return new_asset("assets/ui", "strings", ".csv", rel, size) &&
           SaveFileText(Project_Path(&ed.project, rel), "key,en\nmenu.play,Play\nmenu.quit,Quit\n");
}

// ---------- Model slots ----------

typedef struct { char material[128]; char texture[128]; } Slot;
static const FieldInfo slot_fields[] = {
    REFLECT_FIELD(Slot, material, FIELD_ASSET, .tooltip = "A .mat for this slot (empty: the file's own)"),
    REFLECT_FIELD(Slot, texture, FIELD_ASSET, .tooltip = "Or just another colour texture for it"),
};
static const TypeInfo SlotType = REFLECT_NAMED_TYPE(Slot, "Slot", slot_fields, NULL);

#define MAX_SLOTS 32
static Slot slots[MAX_SLOTS];
static int  slot_n;
static char slot_names[MAX_SLOTS][64];
static int  slot_named;

static void read_slots(const char *meta) {
    memset(slots, 0, sizeof slots);
    slot_n = 0;
    cJSON *doc = VirtualFiles_LoadJSON(meta);
    const cJSON *list = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(doc, "settings"), "slots");
    for (int i = 0; cJSON_IsArray(list) && i < cJSON_GetArraySize(list) && i < MAX_SLOTS; i++) {
        const cJSON *it = cJSON_GetArrayItem(list, i);
        const char *m = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(it, "material"));
        const char *t = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(it, "texture"));
        snprintf(slots[i].material, sizeof slots[i].material, "%s", m ? m : "");
        snprintf(slots[i].texture, sizeof slots[i].texture, "%s", t ? t : "");
        slot_n = i + 1;
    }
    cJSON_Delete(doc);
}

static int simplify_mode;                      // far-away copies of the shown model: 0 the project's setting, 1 on, 2 off

static void read_simplify(const char *meta) {
    cJSON *doc = VirtualFiles_LoadJSON(meta);
    const char *how = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(doc, "settings"), "simplify"));
    simplify_mode = how && strcmp(how, "on") == 0 ? 1 : how && strcmp(how, "off") == 0 ? 2 : 0;
    cJSON_Delete(doc);
}

static void write_simplify(const char *meta) {
    cJSON *doc = VirtualFiles_LoadJSON(meta);
    if (!doc) doc = cJSON_CreateObject();
    cJSON *settings = cJSON_GetObjectItemCaseSensitive(doc, "settings");
    if (!cJSON_IsObject(settings)) { cJSON_DeleteItemFromObject(doc, "settings"); settings = cJSON_AddObjectToObject(doc, "settings"); }
    cJSON_DeleteItemFromObject(settings, "simplify");
    if (simplify_mode) cJSON_AddStringToObject(settings, "simplify", simplify_mode == 1 ? "on" : "off");
    char *text = cJSON_Print(doc);
    cJSON_Delete(doc);
    if (text && !SaveFileText(meta, text)) Log_Error("Cannot write %s", meta);
    free(text);
}

static void write_slots(const char *meta, int count) {
    cJSON *doc = VirtualFiles_LoadJSON(meta);
    if (!doc) doc = cJSON_CreateObject();
    cJSON *settings = cJSON_GetObjectItemCaseSensitive(doc, "settings");
    if (!cJSON_IsObject(settings)) { cJSON_DeleteItemFromObject(doc, "settings"); settings = cJSON_AddObjectToObject(doc, "settings"); }
    cJSON_DeleteItemFromObject(settings, "slots");
    cJSON *list = cJSON_AddArrayToObject(settings, "slots");
    for (int i = 0; i < count; i++) {
        cJSON *it = cJSON_CreateObject();
        cJSON_AddStringToObject(it, "material", slots[i].material);
        cJSON_AddStringToObject(it, "texture", slots[i].texture);
        cJSON_AddItemToArray(list, it);
    }
    char *text = cJSON_Print(doc);
    cJSON_Delete(doc);
    if (text && !SaveFileText(meta, text)) Log_Error("Cannot write %s", meta);
    free(text);
}

static void model(struct nk_context *ctx, const char *rel) {
    char meta[1100];
    snprintf(meta, sizeof meta, "%s.meta", Project_Path(&ed.project, rel));
    if (strcmp(shown, rel) != 0) { snprintf(shown, sizeof shown, "%s", rel); read_slots(meta); read_simplify(meta); slot_named = MaterialKit_SlotNames(Project_Path(&ed.project, rel), slot_names, MAX_SLOTS); }
    int count = ModelCache_Slots(ed.models, rel);
    if (count > MAX_SLOTS) count = MAX_SLOTS;
    nk_layout_row_dynamic(ctx, 24, 1);
    nk_label(ctx, GetFileName(rel), NK_TEXT_LEFT);
    nk_layout_row_dynamic(ctx, 20, 1);
    nk_label_colored(ctx, "Far away it is drawn from simpler copies of itself, made when it is first seen there.", NK_TEXT_LEFT, Pal()->overlay1);
    nk_layout_row_dynamic(ctx, 26, 1);
    {
        static const char *choices[] = { "Simpler copies: as the project says", "Simpler copies: on, at any size", "Simpler copies: off for this model" };
        int chosen = nk_combo(ctx, choices, 3, simplify_mode, 24, nk_vec2(300, 120));
        if (chosen != simplify_mode) { simplify_mode = chosen; write_simplify(meta); }
    }
    nk_layout_row_dynamic(ctx, 20, 1);
    nk_label_colored(ctx, "Material slots: a material or a texture for each part of the model.", NK_TEXT_LEFT, Pal()->overlay1);
    nk_label_colored(ctx, "Drag a .mat or a picture from the Files panel onto a field.", NK_TEXT_LEFT, Pal()->overlay1);
    if (!count) { nk_label(ctx, "(the model has no materials, or it did not load)", NK_TEXT_LEFT); return; }
    bool changed = false;
    const Model *m = ModelCache_Get(ed.models, rel);
    for (int i = 0; i < count; i++) {
        bool used = false;                          // (an OBJ's slot 0 is a default no mesh uses)
        for (int k = 0; m && k < m->meshCount; k++) used |= (m->meshMaterial ? m->meshMaterial[k] : 0) == i;
        if (!used) continue;
        char head[96];
        snprintf(head, sizeof head, i < slot_named && slot_names[i][0] ? "Slot %d: %s" : "Slot %d", i, slot_names[i]);
        if (nk_tree_push_id(ctx, NK_TREE_TAB, head, NK_MAXIMIZED, i)) {
            Color own = m->materials[i].maps ? m->materials[i].maps[MATERIAL_MAP_DIFFUSE].color : WHITE;
            nk_layout_row_begin(ctx, NK_DYNAMIC, 14, 2);
            nk_layout_row_push(ctx, 0.35f);
            nk_label_colored(ctx, "its own colour:", NK_TEXT_LEFT, Pal()->overlay1);
            nk_layout_row_push(ctx, 0.6f);
            struct nk_rect sw = nk_widget_bounds(ctx);
            nk_spacer(ctx);
            nk_fill_rect(nk_window_get_canvas(ctx), nk_rect(sw.x, sw.y + 2, 40, sw.h - 4), 2, nk_rgb(own.r, own.g, own.b));
            nk_layout_row_end(ctx);
            changed |= NkInspector_Fields(ctx, &SlotType, &slots[i]);
            nk_tree_pop(ctx);
        }
    }
    nk_layout_row_dynamic(ctx, 28, 1);
    if (nk_button_label(ctx, "Clear all slots")) { memset(slots, 0, sizeof slots); changed = true; }
    if (changed) { write_slots(meta, count); if (count > slot_n) slot_n = count; }
}

void AssetInspector_Draw(struct nk_context *ctx) {
    const char *rel = Files_Selected();
    if (IsFileExtension(rel, MATERIAL_EXT)) material(ctx, rel);
    else if (IsFileExtension(rel, THEME_EXT)) theme_panel(ctx, rel);
    else model(ctx, rel);
}
