// The Sprite Sheet panel: a .sheet file's grid, clips and events (engine/sprite2d.h). Click a
// frame of the picture to add it to the picked clip; the clip plays beside its settings.
// It edits the file itself, saving as you go (the editor's undo does not cover it).
#include "ui/nk_panels.h"
#include "ui/nk_palette.h"
#include "ui/nk_dock.h"
#include "app/editor.h"
#include "assets/files.h"
#include "engine/sprite2d.h"
#include "engine/render.h"
#include <stdio.h>
#include <string.h>
#include "ui/nk_config.h"
#include "sokol_app.h"
#include "sokol_gfx.h"
#include "sokol_nuklear.h"

static char        open_rel[256];        // the sheet being edited, "" = none
static SpriteSheet sheet;
static bool        changed;
static int         picked;               // the clip
static Texture2D   picture;
static snk_image_t picture_snk;
static char        picture_path[1200];

static void close_picture(void) {
    if (picture.id) { snk_destroy_image(picture_snk); UnloadTexture(picture); }
    picture = (Texture2D){ 0 };
    picture_path[0] = 0;
}

static void load_picture(void) {
    const char *path = sheet.texture[0] ? Project_Path(&ed.project, sheet.texture) : "";
    if (strcmp(path, picture_path) == 0) return;
    close_picture();
    snprintf(picture_path, sizeof picture_path, "%s", path);
    if (!path[0] || !FileExists(path)) return;
    picture = LoadTexture(path);
    if (!picture.id) return;
    SetTextureFilter(picture, TEXTURE_FILTER_POINT);
    uint32_t view = 0, sampler = 0;
    if (!Render_NativeImage((RenderImage){ picture.id }, &view, &sampler)) { UnloadTexture(picture); picture = (Texture2D){ 0 }; return; }
    picture_snk = snk_make_image(&(snk_image_desc_t){ .texture_view = { view }, .sampler = { sampler } });
}

void NkSheet_Open(const char *rel) {
    static SpriteSheet loaded;
    if (changed && open_rel[0]) SpriteSheet_Save(&sheet, Project_Path(&ed.project, open_rel));
    if (!SpriteSheet_Load(&loaded, Project_Path(&ed.project, rel))) return;
    sheet = loaded;
    snprintf(open_rel, sizeof open_rel, "%s", rel);
    changed = false;
    picked = 0;
    close_picture();                                // read it again
    static bool placed;
    NkDock_ShowWith(NkDock_Find("sheet"), NkDock_Find("viewport"), !placed);
    placed = true;
}

// A new sheet beside an image, with one clip of its first frame
void NkSheet_New(const char *image) {
    char rel[256];
    const char *dot = strrchr(image, '.');
    int stem = dot ? (int)(dot - image) : (int)strlen(image);
    if (snprintf(rel, sizeof rel, "%.*s.sheet", stem, image) >= (int)sizeof rel) return;
    for (int i = 2; FileExists(Project_Path(&ed.project, rel)) && i < 100; i++) snprintf(rel, sizeof rel, "%.*s%d.sheet", stem, image, i);
    static SpriteSheet made;
    made = (SpriteSheet){ .columns = 1, .rows = 1, .clip_count = 1 };
    snprintf(made.texture, sizeof made.texture, "%s", image);
    made.clips[0] = (SpriteClip){ .name = "idle", .frames = { 0 }, .frame_count = 1, .fps = 8, .loop = true };
    if (!SpriteSheet_Save(&made, Project_Path(&ed.project, rel))) return;
    Files_Refresh();
    changed = false;
    open_rel[0] = 0;
    NkSheet_Open(rel);
}

void NkSheet_CloseAll(void) {
    close_picture();
    open_rel[0] = 0;
    changed = false;
}

static struct nk_image frame_image(int frame) {
    float w = (float)picture.width / (float)sheet.columns, h = (float)picture.height / (float)sheet.rows;
    frame %= sheet.columns * sheet.rows;
    struct nk_image img = { .handle = snk_nkhandle(picture_snk), .w = (nk_ushort)picture.width, .h = (nk_ushort)picture.height };
    img.region[0] = (nk_ushort)((float)(frame % sheet.columns) * w);
    img.region[1] = (nk_ushort)((float)(frame / sheet.columns) * h);
    img.region[2] = (nk_ushort)w;
    img.region[3] = (nk_ushort)h;
    return img;
}

// The whole picture with its grid; a click adds that frame to the clip
static void grid(struct nk_context *ctx, SpriteClip *clip) {
    float width = nk_window_get_content_region(ctx).w - 24;
    float scale = width / (float)picture.width;
    if (scale > 320.0f / (float)picture.height) scale = 320.0f / (float)picture.height;
    nk_layout_row_static(ctx, (float)picture.height * scale, (int)((float)picture.width * scale), 1);
    struct nk_rect r = nk_widget_bounds(ctx);
    bool clicked = nk_input_is_mouse_click_in_rect(&ctx->input, NK_BUTTON_LEFT, r) && !ctx->input.mouse.buttons[NK_BUTTON_LEFT].down;
    nk_image(ctx, (struct nk_image){ .handle = snk_nkhandle(picture_snk), .w = (nk_ushort)picture.width, .h = (nk_ushort)picture.height,
                                     .region = { 0, 0, (nk_ushort)picture.width, (nk_ushort)picture.height } });
    struct nk_command_buffer *canvas = nk_window_get_canvas(ctx);
    float fw = r.w / (float)sheet.columns, fh = r.h / (float)sheet.rows;
    for (int i = 0; i <= sheet.columns; i++) nk_stroke_line(canvas, r.x + i * fw, r.y, r.x + i * fw, r.y + r.h, 1, Pal_Alpha(Pal()->text, 110));
    for (int i = 0; i <= sheet.rows; i++) nk_stroke_line(canvas, r.x, r.y + i * fh, r.x + r.w, r.y + i * fh, 1, Pal_Alpha(Pal()->text, 110));
    if (clicked && clip && clip->frame_count < SHEET_FRAMES) {
        int x = (int)((ctx->input.mouse.pos.x - r.x) / fw), y = (int)((ctx->input.mouse.pos.y - r.y) / fh);
        if (x >= 0 && x < sheet.columns && y >= 0 && y < sheet.rows) { clip->frames[clip->frame_count++] = y * sheet.columns + x; changed = true; }
    }
}

static bool text_field(struct nk_context *ctx, char *text, int size) {
    char before[128];
    snprintf(before, sizeof before, "%s", text);
    nk_edit_string_zero_terminated(ctx, NK_EDIT_FIELD, text, size, nk_filter_default);
    return strcmp(before, text) != 0;
}

void NkSheet_Panel(struct nk_context *ctx, void *user) {
    (void)user;
    if (!ed.has_project || !open_rel[0]) {
        nk_layout_row_dynamic(ctx, 60, 1);
        nk_label_wrap(ctx, "No sprite sheet open. Double-click a .sheet file in Files, or right click an image there > New sprite sheet.");
        return;
    }
    load_picture();
    if (changed && !ctx->input.mouse.buttons[NK_BUTTON_LEFT].down) {     // every change is written
        SpriteSheet_Save(&sheet, Project_Path(&ed.project, open_rel));
        changed = false;
    }
    nk_layout_row_dynamic(ctx, 20, 1);
    nk_label(ctx, open_rel, NK_TEXT_LEFT);

    int columns = sheet.columns, rows = sheet.rows;
    nk_layout_row_dynamic(ctx, 24, 2);
    nk_property_int(ctx, "Columns", 1, &sheet.columns, 256, 1, 0.2f);
    nk_property_int(ctx, "Rows", 1, &sheet.rows, 256, 1, 0.2f);
    if (columns != sheet.columns || rows != sheet.rows) changed = true;

    if (picked >= sheet.clip_count) picked = sheet.clip_count - 1;
    if (picked < 0) picked = 0;
    SpriteClip *clip = sheet.clip_count ? &sheet.clips[picked] : NULL;
    if (picture.id) grid(ctx, clip);
    else { nk_layout_row_dynamic(ctx, 24, 1); nk_label(ctx, "The picture could not be loaded.", NK_TEXT_LEFT); }

    nk_layout_row_dynamic(ctx, 24, 3);
    for (int i = 0; i < sheet.clip_count; i++) {
        nk_bool on = i == picked;
        if (nk_selectable_label(ctx, sheet.clips[i].name[0] ? sheet.clips[i].name : "(no name)", NK_TEXT_CENTERED, &on)) picked = i;
    }
    nk_layout_row_dynamic(ctx, 24, 2);
    if (nk_button_label(ctx, "Add clip") && sheet.clip_count < SHEET_CLIPS) {
        SpriteClip *added = &sheet.clips[sheet.clip_count];
        *added = (SpriteClip){ .fps = 8, .loop = true };
        snprintf(added->name, sizeof added->name, "clip %d", sheet.clip_count + 1);
        picked = sheet.clip_count++;
        changed = true;
        return;
    }
    if (nk_button_label(ctx, "Remove clip") && clip) {
        memmove(clip, clip + 1, (size_t)(sheet.clip_count - picked - 1) * sizeof *clip);
        sheet.clip_count--;
        changed = true;
        return;
    }
    if (!clip) return;

    float fps = clip->fps;
    bool loop = clip->loop;
    nk_layout_row_dynamic(ctx, 24, 3);
    if (text_field(ctx, clip->name, sizeof clip->name)) changed = true;
    nk_property_float(ctx, "FPS", 0.1f, &clip->fps, 120, 1, 0.2f);
    nk_bool looping = clip->loop;
    nk_checkbox_label(ctx, "Loop", &looping);
    clip->loop = looping;
    if (fps != clip->fps || loop != clip->loop) changed = true;

    char frames[640];
    int n = snprintf(frames, sizeof frames, "Frames:");
    for (int i = 0; i < clip->frame_count && n < (int)sizeof frames - 8; i++) n += snprintf(frames + n, sizeof frames - (size_t)n, " %d", clip->frames[i]);
    nk_layout_row_dynamic(ctx, 36, 1);
    nk_label_wrap(ctx, clip->frame_count ? frames : "No frames: click them in the picture above.");
    nk_layout_row_dynamic(ctx, 24, 2);
    if (nk_button_label(ctx, "Remove last frame") && clip->frame_count) { clip->frame_count--; changed = true; }
    if (nk_button_label(ctx, "Clear frames") && clip->frame_count) { clip->frame_count = 0; changed = true; }

    if (picture.id && clip->frame_count) {                       // the clip, playing
        int step = (int)(GetTime() * clip->fps) % clip->frame_count;
        float h = 96, w = h * ((float)picture.width / (float)sheet.columns) / ((float)picture.height / (float)sheet.rows);
        nk_layout_row_static(ctx, h, (int)w, 1);
        nk_image(ctx, frame_image(clip->frames[step]));
    }

    nk_layout_row_dynamic(ctx, 20, 1);
    nk_label(ctx, "Events (the script hears on_animation_event)", NK_TEXT_LEFT);
    for (int i = 0; i < clip->event_count; i++) {
        SpriteEvent *e = &clip->events[i];
        int at = e->at;
        nk_layout_row_dynamic(ctx, 24, 3);
        nk_property_int(ctx, "At step", 0, &e->at, SHEET_FRAMES - 1, 1, 0.2f);
        if (at != e->at || text_field(ctx, e->name, sizeof e->name)) changed = true;
        if (nk_button_label(ctx, "Remove")) {
            memmove(e, e + 1, (size_t)(clip->event_count - i - 1) * sizeof *e);
            clip->event_count--;
            changed = true;
            break;
        }
    }
    nk_layout_row_dynamic(ctx, 24, 1);
    if (nk_button_label(ctx, "Add event") && clip->event_count < SHEET_EVENTS) {
        clip->events[clip->event_count++] = (SpriteEvent){ .name = "step" };
        changed = true;
    }
}
