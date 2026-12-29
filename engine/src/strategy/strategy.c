// Strategy components, the baked minimap picture and the game's speed (strategy.h).
#include "engine/strategy.h"
#include "engine/paint.h"
#include "engine/gui.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

// ---------- Components ----------

static const FieldInfo vision_fields[] = {
    REFLECT_FIELD(CVision, team, FIELD_I32, .min = 0, .max = FOG_MAX_TEAMS - 1, .tooltip = "Which side's map this uncovers"),
    REFLECT_FIELD(CVision, radius, FIELD_F32, .min = 0, .max = 1000, .step = 0.5f, .tooltip = "How far it sees, metres; hills block the view"),
    REFLECT_FIELD(CVision, eye_height, FIELD_F32, .min = 0, .max = 100, .step = 0.1f, .tooltip = "Metres above its place that the eyes are"),
    REFLECT_FIELD(CVision, hide_in_fog, FIELD_BOOL, .tooltip = "Its model is hidden while the viewing team cannot see where it stands"),
};
static const CVision vision_defaults = { .team = 0, .radius = 20, .eye_height = 1.6f, .hide_in_fog = false };
const TypeInfo CVisionType = REFLECT_NAMED_TYPE(CVision, "Vision", vision_fields, &vision_defaults,
    .tooltip = "Uncovers the fog of war around the entity for its team");

static const FieldInfo icon_fields[] = {
    REFLECT_FIELD(CMapIcon, color, FIELD_COLOR),
    REFLECT_FIELD(CMapIcon, size, FIELD_F32, .min = 1, .max = 64, .step = 0.5f, .tooltip = "Pixels on the minimap"),
    REFLECT_FIELD(CMapIcon, team, FIELD_I32, .min = 0, .max = FOG_MAX_TEAMS - 1),
    REFLECT_FIELD(CMapIcon, hide_in_fog, FIELD_BOOL, .tooltip = "Not shown where the viewing team cannot see (other teams' units)"),
    REFLECT_FIELD(CMapIcon, square, FIELD_BOOL, .tooltip = "A square (a building) instead of a dot"),
};
static const CMapIcon icon_defaults = { .color = { 255, 255, 255, 255 }, .size = 4 };
const TypeInfo CMapIconType = REFLECT_NAMED_TYPE(CMapIcon, "MapIcon", icon_fields, &icon_defaults,
    .tooltip = "A marker for this entity on the Minimap");

static const FieldInfo selectable_fields[] = {
    REFLECT_FIELD(CSelectable, team, FIELD_I32, .min = 0, .max = FOG_MAX_TEAMS - 1, .tooltip = "Whose it is: players select only their own"),
    REFLECT_FIELD(CSelectable, radius, FIELD_F32, .min = 0.1f, .max = 50, .step = 0.1f, .tooltip = "Metres: the ring under it when selected"),
    REFLECT_FIELD(CSelectable, type, FIELD_STRING, .tooltip = "What it is, for selecting all of one type (empty: its content id or model)"),
};
static const CSelectable selectable_defaults = { .team = 0, .radius = 1.0f };
const TypeInfo CSelectableType = REFLECT_NAMED_TYPE(CSelectable, "Selectable", selectable_fields, &selectable_defaults,
    .tooltip = "The player can pick this with a click or a box (Selection)");

void Strategy_Register(World *world) {
    World_RegisterComponent(world, &CSelectableType);
    World_RegisterComponent(world, &COverheadCameraType);
    World_RegisterComponent(world, &CVisionType);
    World_RegisterComponent(world, &CMapIconType);
}

// ---------- The baked map ----------

static Image   map_image;
static int     map_version;
static float   map_x, map_z, map_sx, map_sz;
static bool    map_on;

void Minimap_Clear(void) {
    if (map_on) free(map_image.data);
    memset(&map_image, 0, sizeof map_image);
    map_on = false;
    map_version++;
}

static Color ramp(float t) {
    static const Color stops[4] = { { 56, 92, 52, 255 }, { 98, 130, 66, 255 }, { 150, 140, 90, 255 }, { 226, 224, 218, 255 } };
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    float f = t * 3.0f;
    int i = (int)f;
    if (i > 2) i = 2;
    float k = f - (float)i;
    Color a = stops[i], b = stops[i + 1];
    return (Color){ (unsigned char)(a.r + (b.r - a.r) * k), (unsigned char)(a.g + (b.g - a.g) * k), (unsigned char)(a.b + (b.b - a.b) * k), 255 };
}

bool Minimap_Bake(const Terrain *terrain, int size, float x, float z, float size_x, float size_z) {
    if (size < 8) size = 8;
    if (size > 1024) size = 1024;
    if (size_x <= 0 || size_z <= 0) return false;
    float *h = malloc(sizeof(float) * (size_t)size * (size_t)size);
    unsigned char *px = malloc((size_t)size * (size_t)size * 4);
    if (!h || !px) { free(h); free(px); return false; }
    float lo = 1e9f, hi = -1e9f;
    for (int j = 0; j < size; j++)
        for (int i = 0; i < size; i++) {
            float v = terrain ? Terrain_HeightAt(terrain, x + ((float)i + 0.5f) / (float)size * size_x, z + ((float)j + 0.5f) / (float)size * size_z) : 0.0f;
            h[j * size + i] = v;
            if (v < lo) lo = v;
            if (v > hi) hi = v;
        }
    float span = hi - lo > 1e-3f ? hi - lo : 1.0f;
    float cell = size_x / (float)size;                                    // metres a pixel, for the slope
    for (int j = 0; j < size; j++)
        for (int i = 0; i < size; i++) {
            float c = h[j * size + i];
            float l = h[j * size + (i > 0 ? i - 1 : i)], r = h[j * size + (i < size - 1 ? i + 1 : i)];
            float u = h[(j > 0 ? j - 1 : j) * size + i], d = h[(j < size - 1 ? j + 1 : j) * size + i];
            float shade = 1.0f + ((l - r) + (u - d)) / (4.0f * cell) * 1.2f;       // light from the top left
            shade = shade < 0.55f ? 0.55f : shade > 1.4f ? 1.4f : shade;
            Color col = Paint_Shade(ramp((c - lo) / span), shade);
            unsigned char *o = px + ((size_t)j * (size_t)size + (size_t)i) * 4;
            o[0] = col.r; o[1] = col.g; o[2] = col.b; o[3] = 255;
        }
    free(h);
    Minimap_Clear();
    map_image = (Image){ .data = px, .width = size, .height = size, .mipmaps = 1, .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
    map_x = x; map_z = z; map_sx = size_x; map_sz = size_z;
    map_on = true;
    map_version++;
    return true;
}

const Image *Minimap_Image(int *version) {
    if (version) *version = map_version;
    return map_on ? &map_image : NULL;
}

bool Minimap_Rect(float *x, float *z, float *size_x, float *size_z) {
    if (!map_on) return false;
    *x = map_x; *z = map_z; *size_x = map_sx; *size_z = map_sz;
    return true;
}

void Strategy_ViewSize(float *width, float *height) {
    Rectangle v = Gui_ViewArea();
    if (v.width <= 0 || v.height <= 0) v = (Rectangle){ 0, 0, (float)GetScreenWidth(), (float)GetScreenHeight() };
    *width = v.width; *height = v.height;
}

// ---------- Game speed ----------

static float speed = 1.0f;
static bool  paused;
static bool  step_once;

void  GameSpeed_Set(float s) { speed = s < 0 ? 0 : s > 16 ? 16 : s; }
float GameSpeed_Get(void) { return speed; }
void  GameSpeed_Pause(bool p) { paused = p; }
bool  GameSpeed_Paused(void) { return paused || speed == 0; }
float GameSpeed_Scale(void) { return GameSpeed_Paused() ? 0.0f : speed; }
void  GameSpeed_Step(void) { step_once = true; }

static float  frame_scale = 1.0f;
static double real_time;

double GameSpeed_RealTime(void) { return real_time; }

float GameSpeed_Begin(float dt) {
    real_time += dt;
    float scaled = dt * GameSpeed_Scale();
    if (step_once && GameSpeed_Paused()) { step_once = false; scaled = 1.0f / 60.0f; }
    frame_scale = dt > 0 ? scaled / dt : GameSpeed_Scale();
    return scaled;
}

float GameSpeed_FrameScale(void) { return frame_scale; }

void GameSpeed_Reset(void) {
    speed = frame_scale = 1.0f;
    paused = step_once = false;
}
