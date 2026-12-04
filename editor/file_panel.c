// The Files panel on raygui (the model is files.c).
//
//   click: select   double-click: open a folder, place a model, open a script or text file
//   drag a model or prefab: into the viewport (placed where it lands) or onto an Inspector asset field
//   F2 / Rename, Del / Delete, New folder
#include "editor.h"
#include "files.h"
#include "raygui.h"
#include <raymath.h>
#include <stdio.h>
#include <string.h>

#define PATH_MAX_ 1024

static int    scroll;
static bool   hovered;
static bool   renaming;
static char   rename_buf[256];
static double delete_armed;                        // time "Delete" was pressed once

static char   drag[PATH_MAX_];                     // being dragged ("" none)
static Vector2 press_at;
static char   pressed[PATH_MAX_];
static char   payload[PATH_MAX_];                  // dropped this frame or the last
static int    payload_frames;

static double last_click;
static char   last_click_rel[PATH_MAX_];

// ---------- Drag and drop ----------

const char *FilePanel_TakeDrop(Rectangle target) {
    if (!payload_frames || !payload[0] || !CheckCollisionPointRec(GetMousePosition(), target)) return NULL;
    payload_frames = 0;                                 // taken
    return payload;
}

bool FilePanel_Dragging(void) { return drag[0] != '\0'; }
bool FilePanel_Hovered(void) { return hovered; }

void FilePanel_EndFrame(void) {
    if (payload_frames && --payload_frames == 0) payload[0] = '\0';
    if (pressed[0] && !drag[0] && IsMouseButtonDown(MOUSE_BUTTON_LEFT) &&
        Vector2Distance(press_at, GetMousePosition()) > 6) snprintf(drag, sizeof drag, "%s", pressed);
    if (drag[0]) {
        Vector2 m = GetMousePosition();
        const char *name = GetFileName(drag);
        float w = (float)MeasureText(name, (int)Ed_TextSize()) + 16;
        DrawRectangleRec((Rectangle){ m.x + 12, m.y + 8, w, ROW_H }, Fade(Ed_Color(BASE_COLOR_PRESSED), 0.9f));
        Ed_Text(name, m.x + 20, m.y + 12, Ed_Color(TEXT_COLOR_PRESSED));
    }
    if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
        if (drag[0]) {
            Rectangle view;
            snprintf(payload, sizeof payload, "%s", drag);
            payload_frames = 2;                          // the Inspector looks during the next frame
            if (Files_Placeable(drag) && Viewport_ScreenRect(&view) && CheckCollisionPointRec(GetMousePosition(), view)) {
                Ray r = Viewport_MouseRay();               // dropped into the view: where it lands
                Vector3 at = Viewport_PlacePoint();
                if (ed.terrain && Terrain_Raycast(ed.terrain, r, 4000.0f, &at)) { /* on the ground */ }
                else if (r.direction.y < -1e-4f) at = Vector3Add(r.position, Vector3Scale(r.direction, -r.position.y / r.direction.y));
                Files_Place(drag, at);
                payload_frames = 0;
            }
        }
        drag[0] = pressed[0] = '\0';
    }
}

// ---------- The panel ----------

static void info_line(Rectangle r) {
    char text[PATH_MAX_ + 64];
    bool error;
    Files_Info(text, sizeof text, &error);
    Ed_TextIn(text, r, error ? (Color){ 240, 110, 100, 255 } : Ed_Color(Files_Selected()[0] ? TEXT_COLOR_NORMAL : TEXT_COLOR_DISABLED));
}

static void start_rename(void) {
    snprintf(rename_buf, sizeof rename_buf, "%s", GetFileName(Files_Selected()));
    renaming = true;
}

void FilePanel_Panel(Rectangle area, void *user) {
    (void)user;
    hovered = CheckCollisionPointRec(GetMousePosition(), area) && !GuiIsLocked();
    if (!ed.has_project) return;
    Files_Update();
    const char *selected = Files_Selected();
    int count = Files_Count();

    // Toolbar
    Rectangle bar = { area.x, area.y, area.width, ROW_H };
    float bw = (bar.width - 8) / 3;
    if (GuiButton((Rectangle){ bar.x, bar.y, bw, bar.height }, "New folder") && Files_NewFolder()) start_rename();
    if (GuiButton((Rectangle){ bar.x + bw + 4, bar.y, bw, bar.height }, "Rename") && selected[0]) start_rename();
    bool armed = delete_armed > 0 && GetTime() - delete_armed < 3.0;
    if (GuiButton((Rectangle){ bar.x + 2 * (bw + 4), bar.y, bw, bar.height }, armed ? "Really delete?" : "Delete") && selected[0]) {
        if (armed) { Files_Delete(); delete_armed = 0; } else delete_armed = GetTime();
    }
    if (hovered && !Editor_TextEditing() && selected[0]) {
        if (IsKeyPressed(KEY_F2)) start_rename();
        if (IsKeyPressed(KEY_DELETE)) { if (armed) { Files_Delete(); delete_armed = 0; } else delete_armed = GetTime(); }
    }

    // The tree
    Rectangle list = { area.x, area.y + ROW_H + 6, area.width, area.height - 2 * ROW_H - 12 };
    int rows = (int)(list.height / ROW_H);
    if (hovered && CheckCollisionPointRec(GetMousePosition(), list)) scroll -= (int)GetMouseWheelMove() * 3;
    if (scroll > count - rows) scroll = count - rows;
    if (scroll < 0) scroll = 0;
    Vector2 m = GetMousePosition();
    for (int i = scroll; i < count && i < scroll + rows; i++) {
        const FileItem *it = Files_At(i);
        Rectangle row = { list.x, list.y + (float)(i - scroll) * ROW_H, list.width, ROW_H };
        bool sel = strcmp(it->rel, selected) == 0, over = hovered && CheckCollisionPointRec(m, row);
        if (sel) DrawRectangleRec(row, Ed_Color(BASE_COLOR_PRESSED));
        else if (over) DrawRectangleRec(row, Fade(Ed_Color(BASE_COLOR_FOCUSED), 0.5f));
        float x = row.x + 4 + it->depth * 14.0f;
        if (it->folder) Ed_TextIn(Files_IsOpen(it->rel) ? "v" : ">", (Rectangle){ x, row.y, 12, row.height }, Ed_Color(TEXT_COLOR_DISABLED));
        Color tag_color;
        const char *tag = Files_Tag(it->rel, it->folder, &tag_color);
        float nx = x + 16;
        if (tag[0]) {
            float tw = Ed_TextSize() * 2.4f;               // room for three letters
            Ed_TextIn(tag, (Rectangle){ nx, row.y, tw, row.height }, tag_color);
            nx += tw + 4;
        }
        Color tc = !it->folder && Files_HasError(it->rel) ? (Color){ 240, 110, 100, 255 } : Ed_Color(sel ? TEXT_COLOR_PRESSED : TEXT_COLOR_NORMAL);
        if (sel && renaming) {
            bool editing = true;
            if (Ed_TextBox((Rectangle){ nx, row.y + 1, row.width - (nx - row.x) - 4, row.height - 2 }, rename_buf, sizeof rename_buf, &editing)) { renaming = false; Files_Rename(rename_buf); }
            else if (!editing || IsKeyPressed(KEY_ESCAPE)) renaming = false;
            continue;
        }
        Ed_TextIn(GetFileName(it->rel), (Rectangle){ nx, row.y, row.width - (nx - row.x), row.height }, tc);
        if (over && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
            bool twice = GetTime() - last_click < 0.35 && strcmp(last_click_rel, it->rel) == 0;
            Files_Select(it->rel);
            snprintf(last_click_rel, sizeof last_click_rel, "%s", it->rel);
            last_click = GetTime();
            renaming = false;
            if (!it->folder) { snprintf(pressed, sizeof pressed, "%s", it->rel); press_at = m; }
            if (it->folder && (twice || m.x < x + 14)) Files_SetOpen(it->rel, !Files_IsOpen(it->rel));
            else if (twice) Files_Activate(it->rel);
        }
    }
    if (!count) Ed_TextIn("(empty project)", (Rectangle){ list.x + 4, list.y, list.width, ROW_H }, Ed_Color(TEXT_COLOR_DISABLED));
    info_line((Rectangle){ area.x, area.y + area.height - ROW_H, area.width, ROW_H });
}
