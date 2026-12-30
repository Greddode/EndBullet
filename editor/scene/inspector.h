#ifndef EDITOR_INSPECTOR_H
#define EDITOR_INSPECTOR_H
// Inspector drawers: custom ways to draw what the Inspector shows (nk_inspector.c).
//
// A field drawer draws a field's value in place of its kind's own widgets. A field picks
// one by name in its reflection data (FieldInfo.drawer, e.g. "slider"), so game code can
// ask for one without linking the editor. A component drawer adds UI under a component's
// fields (by type name), shown when one entity is selected.
//
// Built in: field drawers "slider" (F32/I32 between min and max), "layers" (U32 bits) and
// "multiline" (STRING with line breaks, typed as \n);
// component drawers for Animator (clip buttons), Prefab (Apply, Revert), Control (anchor
// presets, size to content) and Script
// (script_edit.c: pick, New, Edit, its error).
#include "engine/ecs.h"
#include "engine/reflect.h"
#include <stdbool.h>

struct nk_context;

// Draws value (one element of f) on the current row: `parts` widgets after the label,
// sharing width w (a fraction of the row). True if it changed the value.
typedef bool (*InspectorFieldDraw)(struct nk_context *ctx, const FieldInfo *f, void *value, float w);
typedef struct {
    const char        *name;
    unsigned           kinds;      // the field kinds it can draw: 1u << FIELD_F32 | ...
    int                parts;      // widgets it puts on the row
    InspectorFieldDraw draw;
} InspectorFieldDrawer;

// Draws under the component's fields. True if it changed the entity's components or
// deleted it (the Inspector stops drawing it this frame).
typedef bool (*InspectorComponentDraw)(struct nk_context *ctx, Entity e, void *data);

// Registering a name again replaces it. Strings and functions must outlive the editor.
void Inspector_AddFieldDrawer(const InspectorFieldDrawer *d);
void Inspector_AddComponentDrawer(const char *type_name, InspectorComponentDraw draw);
// The drawer for f, if it names one that can draw its kind, else NULL
const InspectorFieldDrawer *Inspector_FieldDrawer(const FieldInfo *f);
InspectorComponentDraw Inspector_ComponentDrawer(const char *type_name);
// The Inspector's widgets for any reflected object; true if a field changed (nk_inspector.c)
bool NkInspector_Fields(struct nk_context *ctx, const TypeInfo *t, void *obj);
// Assets in the Inspector (asset_inspector.c): a file picked in the Files panel more
// recently than an entity is shown instead: a material's settings, a model's slots.
bool AssetInspector_Wanted(void);
void AssetInspector_Draw(struct nk_context *ctx);
bool AssetInspector_NewMaterial(char *rel, size_t size);   // assets/materials/MaterialN.mat
struct Graph; struct SurfaceMaterial;
void AssetInspector_GraphMaterial(const struct Graph *g, const char *graph_rel, struct SurfaceMaterial *m);   // a material for a shader graph, with the values its nodes give
bool AssetInspector_MaterialFromGraph(const char *graph_rel, char *rel, size_t size);                 // ...as a new file, assets/materials/<graph>.mat
bool AssetInspector_NewTheme(char *rel, size_t size);      // assets/ui/ThemeN.theme
bool AssetInspector_NewStrings(char *rel, size_t size);    // assets/ui/stringsN.csv (a string table)

#endif
