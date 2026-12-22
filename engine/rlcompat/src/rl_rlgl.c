// raylib's rlgl on eb_render: the matrix stack, render state and the immediate mode
// (rlBegin / rlVertex / rlEnd) that raylib's shapes, textures and text draw through. The
// modelview and projection rlgl edits are eb_render's view and projection; vertices go to
// eb_render's batch (quads as two triangles, pushed matrices applied on the CPU as rlgl does),
// which draws them in order with meshes. Matrix semantics follow rlgl exactly.
#include "rl_gfx.h"
#include "rlgl.h"
#include "raymath.h"
#include <string.h>

#define STACK_SIZE 32

enum { CUR_PROJECTION, CUR_VIEW, CUR_TRANSFORM };

static struct {
    Matrix transform, stack[STACK_SIZE];
    int cur, mode, depth;
    bool transform_required;

    int prim, prim_count;
    float u, v, z2d;
    uint32_t z2d_flush;                          // the batch's flush count z2d counts from
    unsigned char color[4];
    unsigned tex;
    RenderVertex quad[4];
} B;

void rlc_rlgl_init(void) {
    memset(&B, 0, sizeof B);
    B.transform = MatrixIdentity();
    B.cur = CUR_VIEW;
    B.mode = RL_MODELVIEW;
    B.color[0] = B.color[1] = B.color[2] = B.color[3] = 255;
    B.z2d = -1.0f;
}

void rlc_rlgl_reset(void) {
    B.mode = RL_MODELVIEW;
    B.cur = CUR_VIEW;
}

// --- Shaders (BeginShaderMode) ---

void rlSetShader(unsigned int id, int *locs) {
    Shader s = { id, locs };
    if (locs && id != rlGetShaderIdDefault()) rlc_shader_roles(s);
    Render_SetBatchShader((RenderShader){ locs && id != rlGetShaderIdDefault() ? id : 0 });
}

void BeginShaderMode(Shader shader) { rlSetShader(shader.id, shader.locs); }
void EndShaderMode(void) { rlSetShader(0, NULL); }

// --- Recording ---

static void push(const RenderVertex *v, int n) {
    Render_Vertices(B.prim == RL_LINES ? RENDER_LINES : RENDER_TRIANGLES, (RenderImage){ B.tex }, v, n);
}

void rlBegin(int mode) { B.prim = mode; B.prim_count = 0; }
void rlEnd(void) { B.prim_count = 0; B.z2d += 1.0f / 20000.0f; }

void rlVertex3f(float x, float y, float z) {
    RenderVertex v = { x, y, z, B.u, B.v, B.color[0], B.color[1], B.color[2], B.color[3] };
    if (B.transform_required) {
        const Matrix *t = &B.transform;
        v.x = t->m0 * x + t->m4 * y + t->m8 * z + t->m12;
        v.y = t->m1 * x + t->m5 * y + t->m9 * z + t->m13;
        v.z = t->m2 * x + t->m6 * y + t->m10 * z + t->m14;
    }
    if (B.prim == RL_QUADS) {
        B.quad[B.prim_count++ & 3] = v;
        if ((B.prim_count & 3) == 0) {           // a whole quad: two triangles
            RenderVertex tri[6] = { B.quad[0], B.quad[1], B.quad[2], B.quad[0], B.quad[2], B.quad[3] };
            push(tri, 6);
        }
        return;
    }
    B.prim_count++;
    push(&v, 1);
}

// 2D vertices step toward the viewer with each rlEnd, as rlgl's do; a flush starts again
static float z2d(void) {
    if (B.z2d_flush != Render_FlushCount()) { B.z2d_flush = Render_FlushCount(); B.z2d = -1.0f; }
    return B.z2d;
}

void rlVertex2f(float x, float y) { rlVertex3f(x, y, z2d()); }
void rlVertex2i(int x, int y) { rlVertex3f((float)x, (float)y, z2d()); }
void rlTexCoord2f(float x, float y) { B.u = x; B.v = y; }
void rlNormal3f(float x, float y, float z) { (void)x; (void)y; (void)z; }     // the batch has no lighting
void rlColor4ub(unsigned char r, unsigned char g, unsigned char b, unsigned char a) {
    B.color[0] = r; B.color[1] = g; B.color[2] = b; B.color[3] = a;
}
static unsigned char to_u8(float f) { return (unsigned char)(f <= 0 ? 0 : f >= 1 ? 255 : f * 255.0f + 0.5f); }
void rlColor4f(float r, float g, float b, float a) { rlColor4ub(to_u8(r), to_u8(g), to_u8(b), to_u8(a)); }
void rlColor3f(float r, float g, float b) { rlColor4f(r, g, b, 1.0f); }

void rlSetTexture(unsigned int id) { B.tex = id; }
bool rlCheckRenderBatchLimit(int vCount) { (void)vCount; return false; }     // the batch grows instead
void rlDrawRenderBatchActive(void) { Render_Flush(); }

// --- State: eb_render's ---

#define SET_STATE(field, value) do { RenderState s_ = Render_GetState(); s_.field = (value); Render_SetState(s_); } while (0)
void rlEnableDepthTest(void)       { SET_STATE(depth_test, true); }
void rlDisableDepthTest(void)      { SET_STATE(depth_test, false); }
void rlEnableDepthMask(void)       { SET_STATE(depth_write, true); }
void rlDisableDepthMask(void)      { SET_STATE(depth_write, false); }
void rlEnableWireMode(void)        { SET_STATE(wire, true); }     // meshes only (rl_model.c)
void rlDisableWireMode(void)       { SET_STATE(wire, false); }

static bool cull_on = true, cull_front;
static void apply_cull(void) { SET_STATE(cull, !cull_on ? RENDER_CULL_NONE : cull_front ? RENDER_CULL_FRONT : RENDER_CULL_BACK); }
void rlEnableBackfaceCulling(void) { cull_on = true; apply_cull(); }
void rlDisableBackfaceCulling(void){ cull_on = false; apply_cull(); }
void rlSetCullFace(int mode)       { cull_front = mode == RL_CULL_FACE_FRONT; apply_cull(); }

// Scissor rectangle in target pixels, top-left origin (BeginScissorMode)
void rlEnableScissorTest(void) { SET_STATE(scissor, true); }
void rlDisableScissorTest(void) { SET_STATE(scissor, false); }
void rlScissor(int x, int y, int width, int height) {
    RenderState s = Render_GetState();
    s.sx = x; s.sy = y; s.sw = width; s.sh = height;
    Render_SetState(s);
}

// --- Matrices (rlgl's semantics) ---

static Matrix get(void) {
    return B.cur == CUR_PROJECTION ? Render_Projection() : B.cur == CUR_TRANSFORM ? B.transform : Render_View();
}

static void set(Matrix m) {
    if (B.cur == CUR_PROJECTION) Render_SetProjection(m);
    else if (B.cur == CUR_TRANSFORM) B.transform = m;
    else Render_SetView(m);
}

void rlMatrixMode(int mode) {
    if (mode == RL_PROJECTION) B.cur = CUR_PROJECTION;
    else if (mode == RL_MODELVIEW) B.cur = CUR_VIEW;
    B.mode = mode;
}

void rlPushMatrix(void) {
    if (B.depth >= STACK_SIZE) { TRACELOG(LOG_ERROR, "RLGL: Matrix stack overflow"); return; }
    if (B.mode == RL_MODELVIEW) {
        B.transform_required = true;
        B.cur = CUR_TRANSFORM;
    }
    B.stack[B.depth++] = get();
}

void rlPopMatrix(void) {
    if (B.depth > 0) set(B.stack[--B.depth]);
    if (B.depth == 0 && B.mode == RL_MODELVIEW) {
        B.cur = CUR_VIEW;
        B.transform_required = false;
    }
}

static void apply(Matrix m) { set(MatrixMultiply(m, get())); }
void rlLoadIdentity(void) { set(MatrixIdentity()); }
void rlTranslatef(float x, float y, float z) { apply(MatrixTranslate(x, y, z)); }
void rlScalef(float x, float y, float z) { apply(MatrixScale(x, y, z)); }
void rlRotatef(float angle, float x, float y, float z) {
    Vector3 axis = { x, y, z };
    float len2 = x * x + y * y + z * z;
    if (len2 != 0.0f && len2 != 1.0f) axis = Vector3Scale(axis, 1.0f / sqrtf(len2));
    apply(MatrixRotate(axis, angle * DEG2RAD));
}
void rlMultMatrixf(const float *f) {
    Matrix m = { f[0], f[4], f[8], f[12], f[1], f[5], f[9], f[13],
                 f[2], f[6], f[10], f[14], f[3], f[7], f[11], f[15] };
    apply(m);
}

void rlFrustum(double left, double right, double bottom, double top, double znear, double zfar) {
    set(MatrixMultiply(get(), MatrixFrustum(left, right, bottom, top, znear, zfar)));
}
void rlOrtho(double left, double right, double bottom, double top, double znear, double zfar) {
    set(MatrixMultiply(get(), MatrixOrtho(left, right, bottom, top, znear, zfar)));
}

Matrix rlGetMatrixModelview(void) { return Render_View(); }
Matrix rlGetMatrixProjection(void) { return Render_Projection(); }
Matrix rlGetMatrixTransform(void) { return B.transform_required ? B.transform : MatrixIdentity(); }
void rlSetMatrixModelview(Matrix m) { Render_SetView(m); }
void rlSetMatrixProjection(Matrix m) { Render_SetProjection(m); }
void rlViewport(int x, int y, int width, int height) { (void)x; (void)y; (void)width; (void)height; }  // always the whole target
// OpenGL 4.3 core is what sokol asks for; Direct3D 11 (shader model 5) gives the same features
int rlGetVersion(void) { return RL_OPENGL_43; }
