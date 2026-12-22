// The UV Editor panel: the selected faces' UVs (all faces when none are selected) on a
// checker square of 0..1. Click or box-select corners and drag them; a corner picks up the
// corners of the next faces that share its vertex and its UV, so seams stay joined. Buttons
// unwrap (planar, box), fit into 0..1, turn, flip and scale. A face whose UVs are moved here
// gets its own UVs (it no longer projects them); Reset sends it back to the projection.
// Each change is one undo step. (mesh_tool.h)
#include "addons/mesh_tool/mesh_tool.h"
#include "ui/nk_config.h"
#include "ui/nk_panels.h"
#include <raymath.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define UV_MAX_SEL 4096
#define PICK_PX 7.0f

typedef struct { int face, corner; } UVCorner;
typedef enum { UV_IDLE, UV_BOX, UV_MOVE, UV_PAN } UVDrag;

static struct {
    UVCorner sel[UV_MAX_SEL]; int ns;
    char     ref[128];        // the mesh the selection is on
    float    zoom;            // 1: the 0..1 square fills the canvas
    Vector2  pan;             // the UV at the canvas's top-left corner
    UVDrag   drag;
    struct nk_vec2 press;
    EditMesh *before;         // MOVE: the mesh at the press
    Vector2  *start;          // MOVE: the selected corners' UVs at the press
} uv = { .zoom = 0.9f, .pan = { -0.06f, -0.06f } };

void MeshTool_UVReset(void) {
    EditMesh_Free(uv.before);
    free(uv.start);
    uv.before = NULL;
    uv.start = NULL;
    uv.drag = UV_IDLE;
    uv.ns = 0;
    uv.ref[0] = '\0';
}

static const struct nk_color GREY = { 150, 150, 150, 255 };

// The faces shown: the selected ones in face mode, else all of them; *all says which
static int shown_faces(const EditMesh *mesh, int **out, bool *all) {
    *out = malloc(((size_t)mesh->face_count + 1) * sizeof **out);
    if (!*out) return 0;
    int n = 0;
    *all = !(mt.mode == MT_FACE && mt.nf > 0);
    if (*all) for (int f = 0; f < mesh->face_count; f++) (*out)[n++] = f;
    else for (int i = 0; i < mt.nf; i++) if (mt.faces[i] < mesh->face_count) (*out)[n++] = mt.faces[i];
    return n;
}

static bool is_shown(const int *faces, int n, int f) { for (int i = 0; i < n; i++) if (faces[i] == f) return true; return false; }

static int find_sel(int f, int c) { for (int i = 0; i < uv.ns; i++) if (uv.sel[i].face == f && uv.sel[i].corner == c) return i; return -1; }

static void add_sel(int f, int c) { if (find_sel(f, c) < 0 && uv.ns < UV_MAX_SEL) uv.sel[uv.ns++] = (UVCorner){ f, c }; }

// The corner and the shown corners on the same vertex with the same UV
static void add_sticky(const EditMesh *mesh, const int *faces, int n, int f, int c) {
    int v = EditMesh_FaceVertex(mesh, f, c);
    Vector2 at = EditMesh_CornerUV(mesh, f, c);
    add_sel(f, c);
    for (int i = 0; i < n; i++)
        for (int k = 0; k < mesh->faces[faces[i]].count; k++)
            if (EditMesh_FaceVertex(mesh, faces[i], k) == v && Vector2Distance(EditMesh_CornerUV(mesh, faces[i], k), at) < 1e-5f) add_sel(faces[i], k);
}

static void drop_stale(const EditMesh *mesh, const int *faces, int n) {
    int w = 0;
    for (int i = 0; i < uv.ns; i++) {
        UVCorner s = uv.sel[i];
        if (s.face < mesh->face_count && s.corner < mesh->faces[s.face].count && is_shown(faces, n, s.face)) uv.sel[w++] = s;
    }
    uv.ns = w;
}

// ---------- Changes ----------

// The selected corners, or every corner of the shown faces; malloc'd
static int targets(const EditMesh *mesh, const int *faces, int n, UVCorner **out) {
    int cap = uv.ns;
    if (!cap) for (int i = 0; i < n; i++) cap += mesh->faces[faces[i]].count;
    *out = malloc(((size_t)cap + 1) * sizeof **out);
    if (!*out) return 0;
    if (uv.ns) { memcpy(*out, uv.sel, (size_t)uv.ns * sizeof **out); return uv.ns; }
    int k = 0;
    for (int i = 0; i < n; i++) for (int c = 0; c < mesh->faces[faces[i]].count; c++) (*out)[k++] = (UVCorner){ faces[i], c };
    return k;
}

static void own_uvs_of(EditMesh *mesh, const UVCorner *t, int n) {
    for (int i = 0; i < n; i++) if (!mesh->faces[t[i].face].own_uvs) EditMesh_MakeOwnUVs(mesh, &t[i].face, 1);
}

// The corners' UVs put through a 2x2 matrix round their middle
static void transform(OpenMesh *o, const int *faces, int n, float a, float b, float c, float d, const char *label) {
    EditMesh *mesh = o->mesh;
    UVCorner *t;
    int k = targets(mesh, faces, n, &t);
    if (!k) { free(t); return; }
    EditMesh *before = EditMesh_Copy(mesh);
    own_uvs_of(mesh, t, k);
    Vector2 mid = { 0 };
    for (int i = 0; i < k; i++) mid = Vector2Add(mid, mesh->corners[mesh->faces[t[i].face].start + t[i].corner].uv);
    mid = Vector2Scale(mid, 1.0f / (float)k);
    for (int i = 0; i < k; i++) {
        Vector2 *u = &mesh->corners[mesh->faces[t[i].face].start + t[i].corner].uv;
        Vector2 q = Vector2Subtract(*u, mid);
        *u = (Vector2){ mid.x + a * q.x + b * q.y, mid.y + c * q.x + d * q.y };
    }
    mesh->version++;
    free(t);
    MeshTool_Record(o, before, label);
}

static void faces_op(OpenMesh *o, const int *faces, int n, int which) {
    EditMesh *mesh = o->mesh;
    EditMesh *before = EditMesh_Copy(mesh);
    static const char *labels[4] = { "UV: planar unwrap", "UV: box unwrap", "UV: fit", "UV: reset to projection" };
    if (which == 0) EditMesh_UnwrapFaces(mesh, faces, n, EDITMESH_UNWRAP_PLANAR);
    else if (which == 1) EditMesh_UnwrapFaces(mesh, faces, n, EDITMESH_UNWRAP_BOX);
    else if (which == 2) EditMesh_FitUVs(mesh, faces, n);
    else EditMesh_SetFaceUV(mesh, faces, n, NULL);
    MeshTool_Record(o, before, labels[which]);
}

// ---------- The canvas ----------

static struct nk_vec2 to_px(struct nk_rect b, float scale, Vector2 u) {
    return nk_vec2(b.x + (u.x - uv.pan.x) * scale, b.y + (u.y - uv.pan.y) * scale);
}
static Vector2 to_uv(struct nk_rect b, float scale, struct nk_vec2 p) {
    return (Vector2){ uv.pan.x + (p.x - b.x) / scale, uv.pan.y + (p.y - b.y) / scale };
}

static void canvas(struct nk_context *ctx, OpenMesh *o, const int *faces, int n, struct nk_rect b) {
    EditMesh *mesh = o->mesh;
    struct nk_command_buffer *out = nk_window_get_canvas(ctx);
    struct nk_input *in = &ctx->input;
    float scale = fminf(b.w, b.h) * uv.zoom;
    struct nk_rect old_clip = out->clip;
    nk_push_scissor(out, b);
    nk_fill_rect(out, b, 0, nk_rgb(32, 34, 38));
    // the checker square, 8 x 8
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 8; x++) {
            struct nk_vec2 p0 = to_px(b, scale, (Vector2){ (float)x / 8.0f, (float)y / 8.0f }), p1 = to_px(b, scale, (Vector2){ (float)(x + 1) / 8.0f, (float)(y + 1) / 8.0f });
            nk_fill_rect(out, nk_rect(p0.x, p0.y, p1.x - p0.x, p1.y - p0.y), 0, (x + y) & 1 ? nk_rgb(70, 72, 78) : nk_rgb(96, 98, 104));
        }
    struct nk_vec2 o0 = to_px(b, scale, (Vector2){ 0, 0 }), o1 = to_px(b, scale, (Vector2){ 1, 1 });
    nk_stroke_rect(out, nk_rect(o0.x, o0.y, o1.x - o0.x, o1.y - o0.y), 0, 1, nk_rgb(200, 200, 200));
    // the faces
    struct nk_color edge = { 120, 200, 255, 255 }, own = { 160, 230, 140, 255 }, sel = { 255, 170, 40, 255 };
    for (int i = 0; i < n; i++) {
        int f = faces[i], cnt = mesh->faces[f].count;
        for (int c = 0; c < cnt; c++) {
            struct nk_vec2 p = to_px(b, scale, EditMesh_CornerUV(mesh, f, c)), q = to_px(b, scale, EditMesh_CornerUV(mesh, f, (c + 1) % cnt));
            bool both = find_sel(f, c) >= 0 && find_sel(f, (c + 1) % cnt) >= 0;
            nk_stroke_line(out, p.x, p.y, q.x, q.y, both ? 2.0f : 1.0f, both ? sel : mesh->faces[f].own_uvs ? own : edge);
        }
    }
    for (int i = 0; i < n; i++)
        for (int c = 0; c < mesh->faces[faces[i]].count; c++) {
            struct nk_vec2 p = to_px(b, scale, EditMesh_CornerUV(mesh, faces[i], c));
            bool on = find_sel(faces[i], c) >= 0;
            float r = on ? 3.5f : 2.5f;
            nk_fill_rect(out, nk_rect(p.x - r, p.y - r, r * 2, r * 2), 0, on ? sel : nk_rgb(230, 230, 230));
        }

    // --- input ---
    if (mt_api->playing()) { nk_push_scissor(out, old_clip); return; }
    bool over = nk_input_is_mouse_hovering_rect(in, b) && nk_window_is_hovered(ctx);
    const struct nk_mouse_button *left = &in->mouse.buttons[NK_BUTTON_LEFT];
    bool pressed = over && left->clicked && left->down && NK_INBOX(left->clicked_pos.x, left->clicked_pos.y, b.x, b.y, b.w, b.h);
    bool shift = nk_input_is_key_down(in, NK_KEY_SHIFT), ctrl = nk_input_is_key_down(in, NK_KEY_CTRL);
    struct nk_vec2 mp = in->mouse.pos;
    if (over && in->mouse.scroll_delta.y != 0) {             // the wheel zooms round the mouse
        Vector2 at = to_uv(b, scale, mp);
        uv.zoom = Clamp(uv.zoom * powf(1.15f, in->mouse.scroll_delta.y), 0.05f, 100.0f);
        float ns = fminf(b.w, b.h) * uv.zoom;
        uv.pan = (Vector2){ at.x - (mp.x - b.x) / ns, at.y - (mp.y - b.y) / ns };
        scale = ns;
    }
    if (uv.drag == UV_IDLE && over &&
        ((in->mouse.buttons[NK_BUTTON_RIGHT].clicked && in->mouse.buttons[NK_BUTTON_RIGHT].down) ||
         (in->mouse.buttons[NK_BUTTON_MIDDLE].clicked && in->mouse.buttons[NK_BUTTON_MIDDLE].down))) {
        uv.drag = UV_PAN;
    }
    if (uv.drag == UV_PAN) {
        if (!nk_input_is_mouse_down(in, NK_BUTTON_RIGHT) && !nk_input_is_mouse_down(in, NK_BUTTON_MIDDLE)) uv.drag = UV_IDLE;
        else uv.pan = Vector2Subtract(uv.pan, (Vector2){ in->mouse.delta.x / scale, in->mouse.delta.y / scale });
    }
    if (pressed && uv.drag == UV_IDLE) {
        int best_f = -1, best_c = -1;
        float best = PICK_PX;
        for (int i = 0; i < n; i++)
            for (int c = 0; c < mesh->faces[faces[i]].count; c++) {
                struct nk_vec2 p = to_px(b, scale, EditMesh_CornerUV(mesh, faces[i], c));
                float d = sqrtf((p.x - mp.x) * (p.x - mp.x) + (p.y - mp.y) * (p.y - mp.y));
                if (d < best) { best = d; best_f = faces[i]; best_c = c; }
            }
        uv.press = mp;
        if (best_f >= 0) {
            int at = find_sel(best_f, best_c);
            if (shift && at >= 0) {                              // Shift+click a selected corner: off
                uv.sel[at] = uv.sel[--uv.ns];
            } else {
                if (at < 0 && !shift) uv.ns = 0;
                add_sticky(mesh, faces, n, best_f, best_c);
                // start moving them
                uv.before = EditMesh_Copy(mesh);
                own_uvs_of(mesh, uv.sel, uv.ns);
                uv.start = malloc(((size_t)uv.ns + 1) * sizeof *uv.start);
                if (uv.before && uv.start) {
                    for (int i = 0; i < uv.ns; i++) uv.start[i] = mesh->corners[mesh->faces[uv.sel[i].face].start + uv.sel[i].corner].uv;
                    uv.drag = UV_MOVE;
                } else { EditMesh_Free(uv.before); free(uv.start); uv.before = NULL; uv.start = NULL; }
            }
        } else {
            uv.drag = UV_BOX;
        }
    }
    if (uv.drag == UV_MOVE) {
        Vector2 d = { (mp.x - uv.press.x) / scale, (mp.y - uv.press.y) / scale };
        if (ctrl) { d.x = roundf(d.x * 32) / 32; d.y = roundf(d.y * 32) / 32; }   // Ctrl: steps of 1/32
        for (int i = 0; i < uv.ns; i++) mesh->corners[mesh->faces[uv.sel[i].face].start + uv.sel[i].corner].uv = Vector2Add(uv.start[i], d);
        mesh->version++;
        MeshTool_Changed(o);
        if (!nk_input_is_mouse_down(in, NK_BUTTON_LEFT)) {
            EditMesh *before = uv.before;
            uv.before = NULL;
            free(uv.start);
            uv.start = NULL;
            uv.drag = UV_IDLE;
            MeshTool_Record(o, before, "UV: move");               // nothing if it did not move
        }
    } else if (uv.drag == UV_BOX) {
        struct nk_rect r = nk_rect(fminf(uv.press.x, mp.x), fminf(uv.press.y, mp.y), fabsf(mp.x - uv.press.x), fabsf(mp.y - uv.press.y));
        nk_stroke_rect(out, r, 0, 1, nk_rgb(255, 255, 255));
        if (!nk_input_is_mouse_down(in, NK_BUTTON_LEFT)) {
            if (!shift) uv.ns = 0;
            for (int i = 0; i < n; i++)
                for (int c = 0; c < mesh->faces[faces[i]].count; c++) {
                    struct nk_vec2 p = to_px(b, scale, EditMesh_CornerUV(mesh, faces[i], c));
                    if (NK_INBOX(p.x, p.y, r.x, r.y, r.w, r.h)) add_sel(faces[i], c);
                }
            uv.drag = UV_IDLE;
        }
    }
    nk_push_scissor(out, old_clip);
}

void MeshTool_UVPanel(struct nk_context *ctx, void *user) {
    (void)user;
    OpenMesh *o = mt_api->has_project() ? MeshTool_Target() : NULL;
    if (!o) {
        nk_layout_row_dynamic(ctx, 18, 1);
        nk_label_colored(ctx, "Select a mesh entity (made with the Mesh Tool) to see its UVs.", NK_TEXT_LEFT, GREY);
        if (uv.ns || uv.drag != UV_IDLE) MeshTool_UVReset();
        return;
    }
    if (strcmp(uv.ref, o->ref) != 0) { MeshTool_UVReset(); snprintf(uv.ref, sizeof uv.ref, "%s", o->ref); }
    EditMesh *mesh = o->mesh;
    bool all = true;
    int *faces, n = shown_faces(mesh, &faces, &all);
    if (uv.drag != UV_MOVE) drop_stale(mesh, faces, n);
    bool can = !mt_api->playing() && n > 0;
    char text[320];
    nk_layout_row_dynamic(ctx, 18, 1);
    snprintf(text, sizeof text, "%s: %d faces shown%s, %d corners selected", o->ref, n, all ? " (all; select faces in Face mode for fewer)" : "", uv.ns);
    nk_label_colored(ctx, text, NK_TEXT_LEFT, GREY);
    nk_layout_row_dynamic(ctx, 24, 4);
    if (nk_button_label(ctx, "Planar") && can) faces_op(o, faces, n, 0);
    if (nk_button_label(ctx, "Box") && can) faces_op(o, faces, n, 1);
    if (nk_button_label(ctx, "Fit 0..1") && can) faces_op(o, faces, n, 2);
    if (nk_button_label(ctx, "Reset") && can) faces_op(o, faces, n, 3);
    nk_layout_row_dynamic(ctx, 24, 6);
    if (nk_button_label(ctx, "Turn -90") && can) transform(o, faces, n, 0, 1, -1, 0, "UV: turn");
    if (nk_button_label(ctx, "Turn 90") && can) transform(o, faces, n, 0, -1, 1, 0, "UV: turn");
    if (nk_button_label(ctx, "Flip U") && can) transform(o, faces, n, -1, 0, 0, 1, "UV: flip");
    if (nk_button_label(ctx, "Flip V") && can) transform(o, faces, n, 1, 0, 0, -1, "UV: flip");
    if (nk_button_label(ctx, "Scale x2") && can) transform(o, faces, n, 2, 0, 0, 2, "UV: scale");
    if (nk_button_label(ctx, "Scale /2") && can) transform(o, faces, n, 0.5f, 0, 0, 0.5f, "UV: scale");
    nk_layout_row_dynamic(ctx, 24, 3);
    if (nk_button_label(ctx, "Select all")) { uv.ns = 0; for (int i = 0; i < n; i++) for (int c = 0; c < mesh->faces[faces[i]].count; c++) add_sel(faces[i], c); }
    if (nk_button_label(ctx, "Select none")) uv.ns = 0;
    if (nk_button_label(ctx, "Frame 0..1")) { uv.zoom = 0.9f; uv.pan = (Vector2){ -0.06f, -0.06f }; }
    nk_layout_row_dynamic(ctx, 18, 1);
    nk_label_colored(ctx, "Drag corners to move (Ctrl: steps), drag empty space to box-select, right-drag pans, wheel zooms.", NK_TEXT_LEFT, GREY);
    struct nk_rect region = nk_window_get_content_region(ctx);
    float h = region.w - 8;
    if (h < 160) h = 160;
    nk_layout_row_dynamic(ctx, h, 1);
    struct nk_rect b;
    nk_widget(&b, ctx);
    if (can || n > 0) canvas(ctx, o, faces, n, b);
    free(faces);
}
