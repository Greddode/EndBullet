// The World Cells panel: how a scene would be cut into cells, and the button that does it (cell_view.c draws the grid).
#include "ui/nk_panels.h"
#include "app/editor.h"
#include "ui/nk_config.h"
#include "engine/worldcells.h"
#include "engine/vfs.h"
#include <raylib.h>
#include <stdio.h>
#include <string.h>

#define ROW 24

static const struct nk_color dim = { 150, 150, 150, 255 };

static void line(struct nk_context *ctx, const char *text, struct nk_color color) {
    nk_layout_row_dynamic(ctx, ROW - 4, 1);
    nk_label_colored(ctx, text, NK_TEXT_LEFT, color);
}

static int files_in(const char *folder) {
    const char *full = Project_Path(&ed.project, folder);
    if (!DirectoryExists(full)) return 0;
    FilePathList list = LoadDirectoryFiles(full);
    int n = 0;
    for (unsigned i = 0; i < list.count; i++) {
        const char *name = GetFileName(list.paths[i]);
        if (name[0] == 'c' && IsFileExtension(name, ".scene")) n++;
    }
    UnloadDirectoryFiles(list);
    return n;
}

void NkCells_Panel(struct nk_context *ctx, void *user) {
    (void)user;
    static char message[160];
    static bool remove_cut = true;
    ComponentId id = ed.world ? World_FindComponent(ed.world, "WorldCells") : COMPONENT_NONE;
    bool any = false;
    for (Query q = id == COMPONENT_NONE ? (Query){ 0 } : World_Query(ed.world, &id, 1); id != COMPONENT_NONE && Query_Next(&q);) {
        any = true;
        const CWorldCells *c = q.data[0];
        char text[200];
        snprintf(text, sizeof text, "%s: %s, %.0f m cells", Scene_Name(ed.world, q.entity), c->folder, c->cell_size);
        line(ctx, text, nk_rgb(120, 170, 240));
        int used, densest, dx, dz;
        if (CellView_Stats(q.entity, &used, &densest, &dx, &dz)) {
            snprintf(text, sizeof text, "This scene would fill %d cells; the fullest (%d, %d) gets %d entities.", used, dx, dz, densest);
            line(ctx, text, used ? nk_rgb(220, 220, 220) : dim);
        }
        int files = files_in(c->folder);
        snprintf(text, sizeof text, "%d cell files in the folder.", files);
        line(ctx, text, dim);
        nk_layout_row_dynamic(ctx, ROW, 1);
        {
            nk_bool v = remove_cut;
            nk_checkbox_label(ctx, "Take the cut entities out of this scene", &v);
            remove_cut = v;
        }
        nk_layout_row_dynamic(ctx, ROW, 1);
        if (nk_button_label(ctx, "Cut this scene into cells")) {
            if (files > 0) snprintf(message, sizeof message, "The folder already has cell files. Remove them first.");
            else {
                int n = WorldCells_CutScene(ed.world, c->folder, c->cell_size, c->axis, remove_cut);
                if (n < 0) snprintf(message, sizeof message, "Could not cut the scene.");
                else snprintf(message, sizeof message, "Wrote %d cell files.", n);
                if (n > 0 && remove_cut) { Selection_Validate(); SceneEdit_Save(); }
            }
        }
        break;                                               // the first one; more are drawn in the view
    }
    if (!any) {
        line(ctx, "The scene has no WorldCells.", dim);
        line(ctx, "Add one to an entity (Add component).", dim);
        return;
    }
    if (message[0]) line(ctx, message, nk_rgb(240, 200, 120));
    line(ctx, "Squares in the view: grey empty, teal some,", dim);
    line(ctx, "yellow 2000+, red 5000+. Green inside: has a file.", dim);
    line(ctx, "Entities of the whole scene (camera, lights, sky) stay.", dim);
}
