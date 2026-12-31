// Effect areas (postfx.h): which look applies where the eye is: the scene's PostFx, and over it those of the PostFxAreas the
// eye is in, each as far as it is inside.
#include "postfx_internal.h"
#include "engine/scene.h"
#include "engine/sky.h"
#include <raymath.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static const FieldInfo fields[] = {
    REFLECT_FIELD(CPostFxArea, size, FIELD_VEC3, .min = 0.01f, .max = 100000, .step = 0.1f, .tooltip = "The box, metres"),
    REFLECT_FIELD(CPostFxArea, blend, FIELD_F32, .min = 0, .max = 10000, .step = 0.05f,
                  .tooltip = "Metres inside the box's sides over which its look comes in. 0: at once"),
    REFLECT_FIELD(CPostFxArea, order, FIELD_I32, .min = -100, .max = 100, .tooltip = "Where areas overlap, the higher one lies over the lower"),
};
static const CPostFxArea defaults = { .size = { 10, 5, 10 }, .blend = 1.5f, .order = 0 };
const TypeInfo CPostFxAreaType = REFLECT_NAMED_TYPE(CPostFxArea, "PostFxArea", fields, &defaults,
                                                    .tooltip = "The PostFx and PostEffect on this entity only apply while the camera is in this box");

static Vector3 eye_set;
static bool have_eye;
void PostFx_LookFrom(const Vector3 *eye) {
    have_eye = eye != NULL;
    if (eye) eye_set = *eye;
}

static Vector3 eye_of(const World *world) {
    if (have_eye) return eye_set;
    Camera3D cam = { 0 };
    Scene_MainCamera(world, &cam);
    return cam.position;
}

static float inside(const CPostFxArea *a, Matrix m, Vector3 eye) {
    Vector3 p = Vector3Transform(eye, MatrixInvert(m));
    float x = (a->size.x * 0.5f - fabsf(p.x)) * Vector3Length((Vector3){ m.m0, m.m1, m.m2 });
    float y = (a->size.y * 0.5f - fabsf(p.y)) * Vector3Length((Vector3){ m.m4, m.m5, m.m6 });
    float z = (a->size.z * 0.5f - fabsf(p.z)) * Vector3Length((Vector3){ m.m8, m.m9, m.m10 });
    float edge = fminf(x, fminf(y, z));
    if (!(edge > 0)) return 0;
    if (edge >= a->blend) return 1;
    float t = edge / a->blend;
    return t * t * (3 - 2 * t);
}

float PostFx_AreaWeight(const World *world, Entity entity) {
    ComponentId id = world ? World_FindComponent(world, CPostFxAreaType.name) : COMPONENT_NONE;
    const CPostFxArea *a = id == COMPONENT_NONE ? NULL : World_GetRaw((World *)world, entity, id);
    if (!a) return 1;
    ComponentId at = World_FindComponent(world, "WorldTransform");
    const CWorldTransform *t = at == COMPONENT_NONE ? NULL : World_GetRaw((World *)world, entity, at);
    return t ? inside(a, t->matrix, eye_of(world)) : 0;
}

// ---------- One look over another ----------

// What is switched on as a whole: its settings begin with its name, and with this one at 0 it does nothing
static const struct { const char *on; uint32_t at, strength; } groups[] = {
#define GROUP(name, how_much) { #name "_", (uint32_t)offsetof(CPostFx, name), (uint32_t)offsetof(CPostFx, how_much) }
    GROUP(bloom, bloom_intensity), GROUP(vignette, vignette_intensity), GROUP(fog, fog_density), GROUP(occlusion, occlusion_intensity),
    GROUP(focus, focus_blur), GROUP(sun_rays, sun_rays_intensity), GROUP(motion_blur, motion_blur_amount), GROUP(mist, mist_density),
    GROUP(flares, flares_intensity),
#undef GROUP
};

static void copy_settings(CPostFx *to, const CPostFx *from, const char *begin) {
    for (int i = 0; i < CPostFxType.field_count; i++) {
        const FieldInfo *f = &CPostFxType.fields[i];
        if (strncmp(f->name, begin, strlen(begin)) == 0) memcpy((char *)to + f->offset, (const char *)from + f->offset, f->size);
    }
}

static unsigned char mix8(unsigned char a, unsigned char b, float t) { return (unsigned char)((float)a + ((float)b - (float)a) * t + 0.5f); }

void postfx_lay_over(PostLook *look, const CPostFx *area, float w) {
    if (w <= 0) return;
    if (w >= 1) { *look = (PostLook){ .fx = *area, .auto_strength = area->auto_exposure ? 1.0f : 0.0f }; return; }
    CPostFx *a = &look->fx, b = *area;
    // What only one of the two has fades in or out
    for (size_t i = 0; i < sizeof groups / sizeof *groups; i++) {
        bool *on_a = (bool *)((char *)a + groups[i].at), *on_b = (bool *)((char *)&b + groups[i].at);
        if (*on_a == *on_b) continue;
        if (*on_a) copy_settings(&b, a, groups[i].on); else copy_settings(a, &b, groups[i].on);
        *(float *)((char *)(*on_a ? &b : a) + groups[i].strength) = 0;
        *on_a = *on_b = true;
    }
    if (a->auto_exposure != b.auto_exposure) {
        if (a->auto_exposure) copy_settings(&b, a, "auto_exposure"); else copy_settings(a, &b, "auto_exposure");
    }
    look->auto_strength += ((area->auto_exposure ? 1.0f : 0.0f) - look->auto_strength) * w;
    // The curve and the colour table cannot be mixed as numbers: the picture is made with both. Of three, the one that shows most stays
    if (look->tonemap_t > 0.5f) a->tonemap = look->tonemap2;
    int32_t curve = a->tonemap;
    look->tonemap2 = b.tonemap;
    look->tonemap_t = w;
    if (look->lut2_amount > a->lut_amount && look->lut2[0]) { memcpy(a->lut, look->lut2, sizeof a->lut); a->lut_amount = look->lut2_amount; }
    char table[sizeof a->lut];
    memcpy(table, a->lut, sizeof table);
    float table_amount = a->lut_amount * (1 - w);
    memcpy(look->lut2, b.lut, sizeof look->lut2);
    look->lut2_amount = b.lut_amount * w;
    if (strcmp(table, b.lut) == 0) { table_amount += look->lut2_amount; look->lut2[0] = 0; look->lut2_amount = 0; }
    for (int i = 0; i < CPostFxType.field_count; i++) {
        const FieldInfo *f = &CPostFxType.fields[i];
        char *x = (char *)a + f->offset;
        const char *y = (const char *)&b + f->offset;
        if (f->kind == FIELD_F32) *(float *)x += (*(const float *)y - *(float *)x) * w;
        else if (f->kind == FIELD_COLOR) {
            Color *c = (Color *)x;
            const Color *d = (const Color *)y;
            *c = (Color){ mix8(c->r, d->r, w), mix8(c->g, d->g, w), mix8(c->b, d->b, w), mix8(c->a, d->a, w) };
        } else if (w >= 0.5f) memcpy(x, y, f->size);
    }
    a->tonemap = curve;
    memcpy(a->lut, table, sizeof table);
    a->lut_amount = table_amount;
}

typedef struct { const CPostFx *fx; float w; int order; Entity entity; } Area;
static int by_order(const void *a, const void *b) {
    const Area *x = a, *y = b;
    return x->order != y->order ? (x->order < y->order ? -1 : 1) : (x->entity > y->entity) - (x->entity < y->entity);
}

// (a Sky's colour for the fog differs from no other look's, so it can be mixed)
static CPostFx plain_fog(const World *world, const CPostFx *p) {
    CPostFx c = *p;
    const CSky *sky = c.fog && c.fog_sky_color ? Sky_Find(world) : NULL;
    if (sky) { c.fog_color = Sky_Horizon(sky); c.fog_sky_color = false; }
    return c;
}

bool postfx_look(const World *world, PostLook *look) {
    const CPostFx *base = PostFx_Find(world);
    CPostFx none = *(const CPostFx *)CPostFxType.defaults, first;
    none.tonemap = TONEMAP_NONE;
    none.bloom = false;
    first = base ? plain_fog(world, base) : none;
    *look = (PostLook){ .fx = first, .auto_strength = first.auto_exposure ? 1.0f : 0.0f };
    if (!world) return false;
    ComponentId ids[] = { World_FindComponent(world, CPostFxAreaType.name), World_FindComponent(world, CPostFxType.name), World_FindComponent(world, "WorldTransform") };
    if (ids[0] == COMPONENT_NONE || ids[1] == COMPONENT_NONE || ids[2] == COMPONENT_NONE) return base != NULL;
    Area in[16];
    int n = 0;
    Vector3 eye = eye_of(world);
    for (Query q = World_Query((World *)world, ids, 3); Query_Next(&q);) {
        const CPostFx *p = q.data[1];
        const CPostFxArea *a = q.data[0];
        float w = p->enabled && n < 16 ? inside(a, ((const CWorldTransform *)q.data[2])->matrix, eye) : 0;
        if (w > 0) in[n++] = (Area){ p, w, a->order, q.entity };
    }
    qsort(in, (size_t)n, sizeof *in, by_order);
    for (int i = 0; i < n; i++) {
        CPostFx p = plain_fog(world, in[i].fx);
        postfx_lay_over(look, &p, in[i].w);
    }
    return base || n;
}
