// What the UI's big-data widgets cost a frame: a sortable DataTable of 10,000 rows scrolling, a NodeView of
// 400 nodes and a LineChart of 100,000 points, all showing at once. Needs a display.
//
//   ./bench_ui [--rows 10000] [--frames 300] [--shot out.png] [--only table|graph|chart]
//
// "UI ms" is Gui_Update plus Gui_Draw per frame (measured around the calls: it does not include the GPU).
#include "engine/app.h"
#include "engine/gui.h"
#include "engine/scene.h"
#include <raylib.h>
#include "eb_platform.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int rows = 10000, frames = 300, frame;
static const char *shot, *only;
static Entity table, graph, chart;
static double total_ms, worst_ms;

static void cell(Entity t, int row, int col, char *out, size_t cap, void *user) {
    (void)t; (void)user;
    if (col == 0) snprintf(out, cap, "Row %d", row);
    else if (col == 1) snprintf(out, cap, "%d", (row * 7919) % 100000);
    else snprintf(out, cap, "%.2f", (double)(row % 1000) / 10.0);
}

static void on_init(World *w) {
    Entity canvas = Gui_CreateCanvas(w, "UI", ENTITY_NULL);
    table = Gui_Create(w, GUI_KIND_DATATABLE, "Table", canvas);
    graph = Gui_Create(w, GUI_KIND_NODEVIEW, "Graph", canvas);
    chart = Gui_Create(w, GUI_KIND_LINECHART, "Chart", canvas);
    ComponentId table_id = World_FindComponent(w, "DataTable"), nodeview_id = World_FindComponent(w, "NodeView"), chart_id = World_FindComponent(w, "LineChart");
    CControl *c = World_GetRaw(w, table, World_FindComponent(w, "Control"));
    c->offset_left = 10; c->offset_top = 10; c->offset_right = 520; c->offset_bottom = 700;
    c = World_GetRaw(w, graph, World_FindComponent(w, "Control"));
    c->offset_left = 530; c->offset_top = 10; c->offset_right = 1270; c->offset_bottom = 400;
    c = World_GetRaw(w, chart, World_FindComponent(w, "Control"));
    c->offset_left = 530; c->offset_top = 410; c->offset_right = 1270; c->offset_bottom = 700;
    if (only) {                                                  // hide the others
        Entity all[3] = { table, graph, chart };
        const char *names[3] = { "table", "graph", "chart" };
        for (int i = 0; i < 3; i++)
            if (strcmp(only, names[i]) != 0) ((CControl *)World_GetRaw(w, all[i], World_FindComponent(w, "Control")))->visible = false;
    }
    CDataTable *t = World_GetRaw(w, table, table_id);
    snprintf(t->columns, sizeof t->columns, "Name:200\nPopulation:150\nGrowth:120");
    t->row_count = rows;
    Gui_SetTableProvider(w, table, cell, NULL);
    int n = 400;
    GuiNode *nodes = calloc((size_t)n, sizeof *nodes);
    GuiLink *links = calloc((size_t)n, sizeof *links);
    for (int i = 0; i < n; i++) {
        nodes[i] = (GuiNode){ .id = i, .x = (float)(i % 20) * 220, .y = (float)(i / 20) * 80, .w = 160, .h = 48 };
        snprintf(nodes[i].text, sizeof nodes[i].text, "Tech %d", i);
        links[i] = (GuiLink){ .from = i, .to = (i * 7 + 3) % n };
    }
    Gui_SetNodes(w, graph, nodes, n, links, n);
    ((CNodeView *)World_GetRaw(w, graph, nodeview_id))->fit = true;
    free(nodes); free(links);
    float *v = malloc(sizeof *v * 100000), *u = malloc(sizeof *u * 100000);
    for (int i = 0; i < 100000; i++) { v[i] = sinf((float)i / 3000) * 50 + 60 + (float)(rand() % 100) / 50; u[i] = (float)i / 1500; }
    Gui_SetChartSeries(w, chart, 0, "Gold", (Color){ 240, 210, 90, 255 }, v, 100000);
    Gui_SetChartSeries(w, chart, 1, "Food", (Color){ 110, 210, 130, 255 }, u, 100000);
    free(v); free(u);
    CLineChart *lc = World_GetRaw(w, chart, chart_id);
    lc->legend = true;
    snprintf(lc->title, sizeof lc->title, "Treasury");
}

static void on_update(World *w, float dt) {
    CDataTable *t = World_GetRaw(w, table, World_FindComponent(w, "DataTable"));
    t->scroll_y = (float)((frame * 97) % (rows * 26 > 700 ? rows * 26 - 700 : 1));   // fast scrolling
    double a = GetTime();
    Gui_Update(w, 1280, 720, dt);
    total_ms += (GetTime() - a) * 1000;
    if (frame == 0) t->selected = 3;
}

static void on_draw(World *w) {
    ClearBackground((Color){ 24, 28, 36, 255 });
    double a = GetTime();
    Gui_Draw(w, 1280, 720);
    double ms = (GetTime() - a) * 1000;
    total_ms += ms;
    if (frame > 5 && ms > worst_ms) worst_ms = ms;
    if (shot && frame == 20) TakeScreenshot(shot);
    if (++frame >= frames) App_RequestQuit();
}

int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--rows") == 0 && i + 1 < argc) rows = atoi(argv[++i]);
        else if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) frames = atoi(argv[++i]);
        else if (strcmp(argv[i], "--only") == 0 && i + 1 < argc) only = argv[++i];
        else if (strcmp(argv[i], "--shot") == 0 && i + 1 < argc) shot = argv[++i];
        else { printf("Unknown option %s (see the top of bench_ui.c)\n", argv[i]); return 1; }
    }
    AppConfig cfg = { .title = "EndBullet UI bench", .width = 1280, .height = 720, .on_init = on_init, .on_update = on_update, .on_draw = on_draw };
    App_Run(&cfg);
    printf("%d rows, %d frames: UI %.3f ms a frame on average (update + draw calls), worst draw %.3f ms\n", rows, frame, total_ms / (frame ? frame : 1), worst_ms);
    return 0;
}
