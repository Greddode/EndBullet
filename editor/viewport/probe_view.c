#include "app/editor.h"
#include "ui/nk_palette.h"
#include "engine/draw3d.h"
#include "engine/reflection_probe.h"
#include "engine/light_volume.h"
#include "engine/decal.h"
#include "engine/mist.h"
#include "engine/postfx.h"
#include <raymath.h>
#include <math.h>

// Reflection probes in the viewport: a small ball where the picture is taken; a selected one shows the box it
// lights, and inside it, thinner, where it has faded in all the way.

static void box(Matrix m, Vector3 half, Color c) {
    Vector3 p[8];
    for (int i = 0; i < 8; i++)
        p[i] = Vector3Transform((Vector3){ i & 1 ? half.x : -half.x, i & 2 ? half.y : -half.y, i & 4 ? half.z : -half.z }, m);
    for (int i = 0; i < 8; i++)
        for (int b = 1; b < 8; b <<= 1) if (!(i & b)) Draw3D_Line(p[i], p[i | b], c);
}

// Boxes of baked light: a small cube in the middle; a selected one shows its box and, if they are not too many, its points
static void volumes(void) {
    ComponentId ids[] = { World_FindComponent(ed.world, "LightVolume"), ed.ids.world_transform };
    if (ids[0] == COMPONENT_NONE) return;
    for (Query q = World_Query(ed.world, ids, 2); Query_Next(&q);) {
        const CLightVolume *v = q.data[0];
        Matrix m = ((const CWorldTransform *)q.data[1])->matrix;
        bool selected = Selection_Has(q.entity);
        Color c = selected ? Pal_Raylib(Pal()->yellow) : Pal_Raylib(Pal_Alpha(Pal()->orange, 200));
        box(MatrixTranslate(m.m12, m.m13, m.m14), (Vector3){ 0.15f, 0.15f, 0.15f }, c);
        if (!selected) continue;
        Vector3 half = Vector3Scale(v->size, 0.5f);
        box(m, half, c);
        int n[3], all = LightVolume_Points(v, &m, n);
        for (int i = 0; i < all && all <= 8000; i++) {
            Vector3 p = { ((float)(i % n[0]) / (float)(n[0] - 1) * 2 - 1) * half.x, ((float)(i / n[0] / n[2]) / (float)(n[1] - 1) * 2 - 1) * half.y,
                          ((float)(i / n[0] % n[2]) / (float)(n[2] - 1) * 2 - 1) * half.z };
            p = Vector3Transform(p, m);
            Draw3D_Line((Vector3){ p.x, p.y - 0.02f, p.z }, (Vector3){ p.x, p.y + 0.02f, p.z }, (Color){ c.r, c.g, c.b, 150 });
        }
    }
}

// Boxes of mist: a small flat cube; a selected one shows its box and, thinner, where it is at its full density
static void mists(void) {
    ComponentId ids[] = { World_FindComponent(ed.world, "MistVolume"), ed.ids.world_transform };
    if (ids[0] == COMPONENT_NONE) return;
    for (Query q = World_Query(ed.world, ids, 2); Query_Next(&q);) {
        const CMistVolume *v = q.data[0];
        Matrix m = ((const CWorldTransform *)q.data[1])->matrix;
        if (!Selection_Has(q.entity)) { box(MatrixTranslate(m.m12, m.m13, m.m14), (Vector3){ 0.2f, 0.08f, 0.2f }, Pal_Raylib(Pal_Alpha(Pal()->text, 180))); continue; }
        Color c = { 215, 225, 240, 255 };
        Vector3 half = Vector3Scale(v->size, 0.5f);
        box(m, half, c);
        Vector3 in = { half.x - v->blend / fmaxf(Vector3Length((Vector3){ m.m0, m.m1, m.m2 }), 1e-4f), half.y - v->blend / fmaxf(Vector3Length((Vector3){ m.m4, m.m5, m.m6 }), 1e-4f),
                       half.z - v->blend / fmaxf(Vector3Length((Vector3){ m.m8, m.m9, m.m10 }), 1e-4f) };
        if (v->blend > 0 && in.x > 0 && in.y > 0 && in.z > 0) box(m, in, (Color){ c.r, c.g, c.b, 80 });
    }
}

// Effect areas: a small cube; a selected one shows its box and, thinner, where it applies in full
static void areas(void) {
    ComponentId ids[] = { World_FindComponent(ed.world, "PostFxArea"), ed.ids.world_transform };
    if (ids[0] == COMPONENT_NONE) return;
    for (Query q = World_Query(ed.world, ids, 2); Query_Next(&q);) {
        const CPostFxArea *a = q.data[0];
        Matrix m = ((const CWorldTransform *)q.data[1])->matrix;
        if (!Selection_Has(q.entity)) { box(MatrixTranslate(m.m12, m.m13, m.m14), (Vector3){ 0.12f, 0.12f, 0.12f }, Pal_Raylib(Pal_Alpha(Pal()->orange, 180))); continue; }
        Color c = { 255, 185, 100, 255 };
        Vector3 half = Vector3Scale(a->size, 0.5f);
        box(m, half, c);
        Vector3 in = { half.x - a->blend / fmaxf(Vector3Length((Vector3){ m.m0, m.m1, m.m2 }), 1e-4f), half.y - a->blend / fmaxf(Vector3Length((Vector3){ m.m4, m.m5, m.m6 }), 1e-4f),
                       half.z - a->blend / fmaxf(Vector3Length((Vector3){ m.m8, m.m9, m.m10 }), 1e-4f) };
        if (a->blend > 0 && in.x > 0 && in.y > 0 && in.z > 0) box(m, in, (Color){ c.r, c.g, c.b, 80 });
    }
}

// Decals: a small square where one is; a selected one shows its box, and an arrow the way it is laid on
static void decals(void) {
    ComponentId ids[] = { World_FindComponent(ed.world, "Decal"), ed.ids.world_transform };
    if (ids[0] == COMPONENT_NONE) return;
    for (Query q = World_Query(ed.world, ids, 2); Query_Next(&q);) {
        const CDecal *d = q.data[0];
        Matrix m = ((const CWorldTransform *)q.data[1])->matrix;
        if (!Selection_Has(q.entity)) { box(m, (Vector3){ 0.06f, 0, 0.06f }, Pal_Raylib(Pal_Alpha(Pal()->pink, 160))); continue; }
        Color c = { 255, 150, 230, 255 };
        Vector3 half = Vector3Scale(d->size, 0.5f), tip = { 0, -half.y, 0 };
        box(m, half, c);
        Vector3 end = Vector3Transform(tip, m);
        float head = fminf(half.x, half.y) * 0.3f;
        Draw3D_Line(Vector3Transform((Vector3){ 0, half.y, 0 }, m), end, c);
        Draw3D_Line(Vector3Transform((Vector3){ head, head - half.y, 0 }, m), end, c);
        Draw3D_Line(Vector3Transform((Vector3){ -head, head - half.y, 0 }, m), end, c);
    }
}

void ProbeView_Draw(void) {
    volumes();
    decals();
    mists();
    areas();
    ComponentId id = World_FindComponent(ed.world, "ReflectionProbe");
    if (id == COMPONENT_NONE) return;
    ComponentId ids[] = { id, ed.ids.world_transform };
    for (Query q = World_Query(ed.world, ids, 2); Query_Next(&q);) {
        const CReflectionProbe *p = q.data[0];
        Matrix m = ((const CWorldTransform *)q.data[1])->matrix;
        bool selected = Selection_Has(q.entity);
        Color c = selected ? Pal_Raylib(Pal()->blue) : Pal_Raylib(Pal_Alpha(Pal()->blue, 200));
        Vector3 at = { m.m12, m.m13, m.m14 }, axis[3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
        for (int a = 0; a < 3; a++)                                  // three rings
            for (int i = 0; i < 16; i++) {
                float t = (float)i * PI / 8, u = (float)(i + 1) * PI / 8;
                Vector3 x = Vector3Scale(axis[a], 0.2f), y = Vector3Scale(axis[(a + 1) % 3], 0.2f);
                Draw3D_Line(Vector3Add(at, Vector3Add(Vector3Scale(x, cosf(t)), Vector3Scale(y, sinf(t)))),
                            Vector3Add(at, Vector3Add(Vector3Scale(x, cosf(u)), Vector3Scale(y, sinf(u)))), c);
            }
        if (!selected) continue;
        Vector3 half = Vector3Scale(p->size, 0.5f);
        box(m, half, c);
        float len[3] = { Vector3Length((Vector3){ m.m0, m.m1, m.m2 }), Vector3Length((Vector3){ m.m4, m.m5, m.m6 }), Vector3Length((Vector3){ m.m8, m.m9, m.m10 }) };
        Vector3 in = { half.x - p->blend / fmaxf(len[0], 1e-4f), half.y - p->blend / fmaxf(len[1], 1e-4f), half.z - p->blend / fmaxf(len[2], 1e-4f) };
        if (p->blend > 0 && in.x > 0 && in.y > 0 && in.z > 0) box(m, in, (Color){ c.r, c.g, c.b, 80 });
    }
}
