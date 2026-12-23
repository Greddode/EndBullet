// The physics world: component descriptions, reading colliders out of the ECS, and the
// bounding volume tree over them.
#include "physics/physics_internal.h"
#include "engine/profiler.h"
#include "engine/scene.h"
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define BVH_LEAF      4      // colliders per leaf
#define BVH_STACK     64
#define REBUILD_AFTER 120    // refits with movement before the tree is rebuilt for quality

// ---------- Components ----------

static const char *const shape_names[] = { "Sphere", "Capsule", "Box", "Mesh" };

static const FieldInfo collider_fields[] = {
    REFLECT_FIELD(CCollider, shape, FIELD_ENUM, .enum_names = shape_names, .enum_count = PHYS_SHAPE_COUNT,
                  .tooltip = "Sphere, Capsule, Box: a simple shape (fast). Mesh: the exact triangles of a model, for ramps and level geometry; it follows the entity's position, rotation and scale, but only as scenery (a Rigid Body falls as its Box instead)"),
    REFLECT_FIELD(CCollider, radius, FIELD_F32, .min = 0, .max = 100, .step = 0.05f, .tooltip = "Sphere and capsule", .visible_if = "shape==Sphere|Capsule"),
    REFLECT_FIELD(CCollider, half_height, FIELD_F32, .min = 0, .max = 100, .step = 0.05f,
                  .tooltip = "Capsule: half the straight part, along local Y", .visible_if = "shape==Capsule"),
    REFLECT_FIELD(CCollider, half_extents, FIELD_VEC3, .min = 0, .max = 1000, .step = 0.05f, .tooltip = "Box (and a dynamic Mesh body)", .visible_if = "shape==Box|Mesh"),
    REFLECT_FIELD(CCollider, offset, FIELD_VEC3, .step = 0.05f, .tooltip = "Centre, in the entity's own space", .visible_if = "shape!=Mesh"),
    REFLECT_FIELD(CCollider, is_trigger, FIELD_BOOL, .tooltip = "Found by overlap queries; nothing collides with it"),
    REFLECT_FIELD(CCollider, layer, FIELD_U32, .tooltip = "Layer bits it is on", .drawer = "layers"),
    REFLECT_FIELD(CCollider, mask, FIELD_U32, .tooltip = "Layer bits a rigid body collides with", .drawer = "layers"),
    REFLECT_FIELD(CCollider, mesh, FIELD_ASSET, .tooltip = "Mesh: the model whose triangles collide (empty: this entity's Model). A dynamic body uses the Box instead", .visible_if = "shape==Mesh"),
};
static const CCollider collider_defaults = {
    .shape = PHYS_SHAPE_BOX, .radius = 0.5f, .half_height = 0.5f, .half_extents = { 0.5f, 0.5f, 0.5f },
    .layer = PHYS_LAYER_DEFAULT, .mask = PHYS_LAYER_ALL,
};

static const FieldInfo body_fields[] = {
    REFLECT_FIELD(CRigidBody, mass, FIELD_F32, .min = 0, .max = 100000, .step = 0.1f, .tooltip = "kg; 0 = kinematic"),
    REFLECT_FIELD(CRigidBody, velocity, FIELD_VEC3, .step = 0.1f),
    REFLECT_FIELD(CRigidBody, angular_velocity, FIELD_VEC3, .step = 0.1f, .tooltip = "rad/s"),
    REFLECT_FIELD(CRigidBody, restitution, FIELD_F32, .min = 0, .max = 1, .step = 0.05f, .drawer = "slider", .tooltip = "Bounciness"),
    REFLECT_FIELD(CRigidBody, friction, FIELD_F32, .min = 0, .max = 1, .step = 0.05f, .drawer = "slider"),
    REFLECT_FIELD(CRigidBody, gravity_scale, FIELD_F32, .min = -10, .max = 10, .step = 0.1f),
    REFLECT_FIELD(CRigidBody, linear_damping, FIELD_F32, .min = 0, .max = 10, .step = 0.01f),
    REFLECT_FIELD(CRigidBody, angular_damping, FIELD_F32, .min = 0, .max = 10, .step = 0.01f),
    REFLECT_FIELD(CRigidBody, sleeping, FIELD_BOOL, .flags = FIELD_READONLY | FIELD_TRANSIENT),
    REFLECT_FIELD(CRigidBody, sleep_time, FIELD_F32, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
};
static const CRigidBody body_defaults = {
    .mass = 1, .restitution = 0.1f, .friction = 0.6f, .gravity_scale = 1,
    .linear_damping = 0.05f, .angular_damping = 0.1f,
};

static const char *const joint_names[] = { "Fixed", "Ball", "Hinge", "Slider", "Rope", "Spring" };

static const FieldInfo joint_fields[] = {
    REFLECT_FIELD(CJoint, type, FIELD_ENUM, .enum_names = joint_names, .enum_count = PHYS_JOINT_COUNT,
                  .tooltip = "Fixed: welded. Ball: free to turn. Hinge: turns about the joint's Y axis (door, wheel). Slider: moves along Y (drawer, lift). Rope: no further apart than Distance Max. Spring: pulls to its rest length"),
    REFLECT_FIELD(CJoint, a, FIELD_ENTITY, .tooltip = "The first body (none: the world)"),
    REFLECT_FIELD(CJoint, b, FIELD_ENTITY, .tooltip = "The second body (none: the world). One without a Rigid Body stays where it is"),
    REFLECT_FIELD(CJoint, collide_connected, FIELD_BOOL, .tooltip = "Off: A and B pass through each other, so a door can sit in its frame"),
    REFLECT_FIELD(CJoint, limit, FIELD_BOOL, .tooltip = "Keep it between the minimum and the maximum", .visible_if = "type==Hinge|Slider"),
    REFLECT_FIELD(CJoint, angle_min, FIELD_F32, .flags = FIELD_ANGLE, .min = -3.14159f, .max = 3.14159f, .step = 0.02f,
                  .tooltip = "Lowest angle from the rest pose (within -180 to 180 degrees)", .visible_if = "type==Hinge"),
    REFLECT_FIELD(CJoint, angle_max, FIELD_F32, .flags = FIELD_ANGLE, .min = -3.14159f, .max = 3.14159f, .step = 0.02f,
                  .tooltip = "Highest angle from the rest pose", .visible_if = "type==Hinge"),
    REFLECT_FIELD(CJoint, distance_min, FIELD_F32, .min = -1000, .max = 1000, .step = 0.05f,
                  .tooltip = "Slider: lowest position along the axis. Rope: shortest length", .visible_if = "type==Slider|Rope"),
    REFLECT_FIELD(CJoint, distance_max, FIELD_F32, .min = -1000, .max = 1000, .step = 0.05f,
                  .tooltip = "Slider: highest position along the axis. Rope: longest length (0: how far apart they start)", .visible_if = "type==Slider|Rope"),
    REFLECT_FIELD(CJoint, motor, FIELD_BOOL, .tooltip = "Drive it toward the motor speed", .visible_if = "type==Hinge|Slider"),
    REFLECT_FIELD(CJoint, motor_speed, FIELD_F32, .step = 0.1f, .tooltip = "rad/s (hinge) or m/s (slider) of A relative to B", .visible_if = "type==Hinge|Slider"),
    REFLECT_FIELD(CJoint, motor_force, FIELD_F32, .min = 0, .max = 1e7f, .step = 1, .tooltip = "The most the motor pushes with: N*m (hinge) or N (slider)", .visible_if = "type==Hinge|Slider"),
    REFLECT_FIELD(CJoint, anchor_b, FIELD_VEC3, .step = 0.05f, .tooltip = "Where the far end is, in B's own space (the world when B is none)", .visible_if = "type==Rope|Spring"),
    REFLECT_FIELD(CJoint, rest_length, FIELD_F32, .min = 0, .max = 1000, .step = 0.05f, .tooltip = "Length at rest (0: how far apart they start)", .visible_if = "type==Spring"),
    REFLECT_FIELD(CJoint, frequency, FIELD_F32, .min = 0.05f, .max = 30, .step = 0.05f, .tooltip = "Stiffness as swings per second: 0.5 soft, 5 stiff", .visible_if = "type==Spring"),
    REFLECT_FIELD(CJoint, damping_ratio, FIELD_F32, .min = 0, .max = 4, .step = 0.05f, .tooltip = "0 swings on, 1 settles without overshoot", .visible_if = "type==Spring"),
    REFLECT_FIELD(CJoint, break_force, FIELD_F32, .min = 0, .max = 1e9f, .step = 10, .tooltip = "Breaks when it holds more than this many N (0: never)"),
    REFLECT_FIELD(CJoint, break_torque, FIELD_F32, .min = 0, .max = 1e9f, .step = 10, .tooltip = "The same for the turning force, N*m (0: never)"),
    REFLECT_FIELD(CJoint, broken, FIELD_BOOL, .tooltip = "A broken joint holds nothing. Clear it to mend it"),
    REFLECT_FIELD(CJoint, force, FIELD_F32, .flags = FIELD_READONLY | FIELD_TRANSIENT, .tooltip = "How hard it held in the last step, N"),
    REFLECT_FIELD(CJoint, torque, FIELD_F32, .flags = FIELD_READONLY | FIELD_TRANSIENT, .tooltip = "How hard it turned in the last step, N*m"),
    REFLECT_FIELD(CJoint, ready, FIELD_BOOL, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
    REFLECT_FIELD(CJoint, seen_a, FIELD_ENTITY, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
    REFLECT_FIELD(CJoint, seen_b, FIELD_ENTITY, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
    REFLECT_FIELD(CJoint, local_a, FIELD_VEC3, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
    REFLECT_FIELD(CJoint, local_b, FIELD_VEC3, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
    REFLECT_FIELD(CJoint, frame_a, FIELD_QUAT, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
    REFLECT_FIELD(CJoint, frame_b, FIELD_QUAT, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
    REFLECT_FIELD(CJoint, length0, FIELD_F32, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
    REFLECT_FIELD(CJoint, lin, FIELD_VEC3, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
    REFLECT_FIELD(CJoint, ang, FIELD_VEC3, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
    REFLECT_FIELD(CJoint, limit_lo, FIELD_F32, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
    REFLECT_FIELD(CJoint, limit_hi, FIELD_F32, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
    REFLECT_FIELD(CJoint, motor_impulse, FIELD_F32, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
};
static const CJoint joint_defaults = {
    .type = PHYS_JOINT_HINGE, .angle_min = -0.7854f, .angle_max = 0.7854f, .distance_min = -1, .distance_max = 1,
    .motor_force = 1000, .frequency = 2, .damping_ratio = 0.3f,
    .frame_a = { 0, 0, 0, 1 }, .frame_b = { 0, 0, 0, 1 },
};

const TypeInfo CColliderType  = REFLECT_NAMED_TYPE(CCollider, "Collider", collider_fields, &collider_defaults,
                                                 .tooltip = "A shape for physics: with a RigidBody it moves, without one it is static");
const TypeInfo CRigidBodyType = REFLECT_NAMED_TYPE(CRigidBody, "RigidBody", body_fields, &body_defaults,
                                                 .tooltip = "Moved by physics; needs a Collider");

const TypeInfo CJointType = REFLECT_NAMED_TYPE(CJoint, "Joint", joint_fields, &joint_defaults,
                                             .tooltip = "Ties two Rigid Bodies together, or one to the world. Put this entity where the joint is: its Y axis is the hinge or slide direction");

PhysicsIds Physics_Register(World *world) {
    Scene_Register(world);
    PhysicsIds ids;
    ids.collider   = World_RegisterComponent(world, &CColliderType);
    ids.rigid_body = World_RegisterComponent(world, &CRigidBodyType);
    ids.joint      = World_RegisterComponent(world, &CJointType);
    return ids;
}

// ---------- Life ----------

PhysicsWorld *Physics_Create(World *world) {
    PhysicsWorld *physics = calloc(1, sizeof *physics);
    if (!physics) return NULL;
    physics->world = world;
    PhysicsIds ids = Physics_Register(world);
    physics->collider_id  = ids.collider;
    physics->body_id      = ids.rigid_body;
    physics->joint_id     = ids.joint;
    physics->transform_id = World_FindComponent(world, "Transform");
    physics->world_id     = World_FindComponent(world, "WorldTransform");
    physics->hierarchy_id = World_FindComponent(world, "Hierarchy");
    physics->model_id     = World_FindComponent(world, "Model");
    physics->terrain_layer = PHYS_LAYER_DEFAULT;
    physics->voxel_layer = PHYS_LAYER_DEFAULT;
    physics->gravity = (Vector3){ 0, -9.81f, 0 };
    return physics;
}

void Physics_Destroy(PhysicsWorld *physics) {
    if (!physics) return;
    bodies_free(physics);
    free(physics->cols);
    free(physics->prev_entities);
    free(physics->mesh_prev);
    free(physics->mesh_cur);
    free(physics->bvh.nodes);
    free(physics->bvh.items);
    free(physics);
}

World *Physics_World(const PhysicsWorld *physics) { return physics->world; }

void Physics_SetTerrain(PhysicsWorld *physics, const Terrain *terrain, uint32_t layer) {
    physics->terrain = terrain;
    physics->terrain_layer = layer;
}

void Physics_SetVoxels(PhysicsWorld *physics, const ChunkMap *voxels, uint32_t layer) {
    physics->voxels = voxels;
    physics->voxel_layer = layer;
}

const ChunkMap *Physics_Voxels(const PhysicsWorld *physics) { return physics->voxels; }

const Terrain *Physics_Terrain(const PhysicsWorld *physics) { return physics->terrain; }

void Physics_SetMeshSource(PhysicsWorld *physics, PhysicsMeshFn fn, void *user) {
    physics->mesh_fn = fn;
    physics->mesh_user = user;
}

PhysicsStats Physics_GetStats(const PhysicsWorld *physics) {
    PhysicsStats s = { 0 };
    s.colliders = physics->col_count;
    s.bodies = physics->body_count;
    s.bvh_nodes = physics->bvh.node_count;
    s.bvh_depth = physics->bvh.depth;
    s.rebuilds = physics->rebuilds;
    s.refits = physics->refits;
    s.contacts = physics->last_contacts;
    s.joints = physics->joint_count;
    World *world = physics->world;
    for (int i = 0; i < physics->col_count; i++) {
        if (physics->cols[i].body < 0) continue;
        CRigidBody *rb = World_GetRaw(world, physics->cols[i].e, physics->body_id);
        if (rb && !rb->sleeping) s.awake_bodies++;
    }
    return s;
}

// ---------- Colliders from the ECS ----------

static bool grow(void **ptr, int *cap, int need, size_t elem) {
    if (need <= *cap) return true;
    int c = *cap ? *cap : 64;
    while (c < need) c *= 2;
    void *n = realloc(*ptr, (size_t)c * elem);
    if (!n) return false;
    *ptr = n;
    *cap = c;
    return true;
}

// The collider's world shape. See physics.h for how scale is treated.
static PShape world_shape(const CCollider *cc, Matrix m) {
    Vector3 col[3] = { { m.m0, m.m1, m.m2 }, { m.m4, m.m5, m.m6 }, { m.m8, m.m9, m.m10 } };
    float sc[3];
    Vector3 ax[3];
    for (int i = 0; i < 3; i++) sc[i] = Vector3Length(col[i]);
    // Square the axes up (drops shear); keep the scaled lengths
    ax[0] = sc[0] > 1e-12f ? Vector3Scale(col[0], 1.0f / sc[0]) : (Vector3){ 1, 0, 0 };
    Vector3 y = Vector3Subtract(col[1], Vector3Scale(ax[0], Vector3DotProduct(col[1], ax[0])));
    float yl = Vector3Length(y);
    ax[1] = yl > 1e-12f ? Vector3Scale(y, 1.0f / yl) : Vector3Normalize(Vector3Perpendicular(ax[0]));
    ax[2] = Vector3CrossProduct(ax[0], ax[1]);

    PShape s = { 0 };
    Vector3 c = Vector3Transform(cc->offset, m);
    switch (cc->shape) {
    case PHYS_SHAPE_CAPSULE: {
        float hh = fabsf(cc->half_height) * sc[1];
        s.type = PS_CAPSULE;
        s.r = fabsf(cc->radius) * fmaxf(sc[0], sc[2]);
        s.a = Vector3Subtract(c, Vector3Scale(ax[1], hh));
        s.b = Vector3Add(c, Vector3Scale(ax[1], hh));
        break;
    }
    case PHYS_SHAPE_BOX:
        s.type = PS_BOX;
        s.c = s.a = s.b = c;
        for (int i = 0; i < 3; i++) s.ax[i] = ax[i];
        s.he = (Vector3){ fabsf(cc->half_extents.x) * sc[0], fabsf(cc->half_extents.y) * sc[1],
                          fabsf(cc->half_extents.z) * sc[2] };
        break;
    default:
        s.type = PS_SPHERE;
        s.a = s.b = c;
        s.r = fabsf(cc->radius) * fmaxf(sc[0], fmaxf(sc[1], sc[2]));
        break;
    }
    return s;
}

PhysicsShape Physics_ColliderShape(const CCollider *cc, Matrix m) {
    if (cc->shape == PHYS_SHAPE_MESH) return PhysicsShape_Sphere(Vector3Transform(cc->offset, m), 0);
    PShape s = world_shape(cc, m);
    switch (s.type) {
    case PS_CAPSULE: return PhysicsShape_Capsule(s.a, s.b, s.r);
    case PS_BOX: {
        Matrix r = { s.ax[0].x, s.ax[1].x, s.ax[2].x, 0, s.ax[0].y, s.ax[1].y, s.ax[2].y, 0,
                     s.ax[0].z, s.ax[1].z, s.ax[2].z, 0, 0, 0, 0, 1 };
        return PhysicsShape_Box(s.c, QuaternionFromMatrix(r), s.he);
    }
    default: return PhysicsShape_Sphere(s.a, s.r);
    }
}

// ---------- Bounding volume tree ----------

static float centroid(const PCollider *c, int axis) {
    return axis == 0 ? c->mn.x + c->mx.x : axis == 1 ? c->mn.y + c->mx.y : c->mn.z + c->mx.z;
}

// Puts the k-th smallest (by centroid) at items[k], smaller before, larger after
static void select_nth(const PCollider *cols, int *items, int lo, int hi, int k, int axis) {
    while (hi - lo > 1) {
        int mid = lo + (hi - lo) / 2;
        float pivot = centroid(&cols[items[mid]], axis);
        int i = lo, j = hi - 1;
        while (i <= j) {
            while (centroid(&cols[items[i]], axis) < pivot) i++;
            while (centroid(&cols[items[j]], axis) > pivot) j--;
            if (i <= j) { int t = items[i]; items[i] = items[j]; items[j] = t; i++; j--; }
        }
        if (k <= j) hi = j + 1;
        else if (k >= i) lo = i;
        else return;
    }
}

static void node_bounds(PhysicsWorld *physics, BvhNode *n) {
    Vector3 mn = { FLT_MAX, FLT_MAX, FLT_MAX }, mx = { -FLT_MAX, -FLT_MAX, -FLT_MAX };
    for (int i = 0; i < n->count; i++) {
        const PCollider *c = &physics->cols[physics->bvh.items[n->first + i]];
        mn = Vector3Min(mn, c->mn);
        mx = Vector3Max(mx, c->mx);
    }
    n->mn = mn;
    n->mx = mx;
}

static void build_node(PhysicsWorld *physics, int node, int begin, int end, int depth) {
    Bvh *b = &physics->bvh;
    if (depth > b->depth) b->depth = depth;
    if (end - begin <= BVH_LEAF) {
        b->nodes[node].first = begin;
        b->nodes[node].count = end - begin;
        node_bounds(physics, &b->nodes[node]);
        return;
    }
    Vector3 cmn = { FLT_MAX, FLT_MAX, FLT_MAX }, cmx = { -FLT_MAX, -FLT_MAX, -FLT_MAX };
    for (int i = begin; i < end; i++) {
        const PCollider *c = &physics->cols[b->items[i]];
        Vector3 ctr = { c->mn.x + c->mx.x, c->mn.y + c->mx.y, c->mn.z + c->mx.z };
        cmn = Vector3Min(cmn, ctr);
        cmx = Vector3Max(cmx, ctr);
    }
    Vector3 ext = Vector3Subtract(cmx, cmn);
    int axis = ext.x >= ext.y && ext.x >= ext.z ? 0 : ext.y >= ext.z ? 1 : 2;
    int mid = begin + (end - begin) / 2;
    select_nth(physics->cols, b->items, begin, end, mid, axis);
    int left = b->node_count;
    b->node_count += 2;
    b->nodes[node].first = left;
    b->nodes[node].count = 0;
    build_node(physics, left, begin, mid, depth + 1);
    build_node(physics, left + 1, mid, end, depth + 1);
    BvhNode *n = &b->nodes[node];
    n->mn = Vector3Min(b->nodes[left].mn, b->nodes[left + 1].mn);
    n->mx = Vector3Max(b->nodes[left].mx, b->nodes[left + 1].mx);
}

static void bvh_build(PhysicsWorld *physics) {
    Bvh *b = &physics->bvh;
    int n = physics->col_count;
    b->node_count = 0;
    b->depth = 0;
    if (n == 0) return;
    if (!grow((void **)&b->items, &b->item_cap, n, sizeof(int)) ||
        !grow((void **)&b->nodes, &b->node_cap, 2 * n, sizeof(BvhNode))) { physics->col_count = 0; return; }
    for (int i = 0; i < n; i++) b->items[i] = i;
    b->node_count = 1;
    build_node(physics, 0, 0, n, 1);
    physics->rebuilds++;
    physics->moves_since_build = 0;
}

// Children always come after their parent, so one backwards pass refits everything
static void bvh_refit(PhysicsWorld *physics) {
    Bvh *b = &physics->bvh;
    for (int i = b->node_count - 1; i >= 0; i--) {
        BvhNode *n = &b->nodes[i];
        if (n->count > 0) { node_bounds(physics, n); continue; }
        n->mn = Vector3Min(b->nodes[n->first].mn, b->nodes[n->first + 1].mn);
        n->mx = Vector3Max(b->nodes[n->first].mx, b->nodes[n->first + 1].mx);
    }
    physics->refits++;
}

static inline bool boxes_touch(Vector3 amn, Vector3 amx, Vector3 bmn, Vector3 bmx) {
    return amn.x <= bmx.x && amx.x >= bmn.x && amn.y <= bmx.y && amx.y >= bmn.y && amn.z <= bmx.z && amx.z >= bmn.z;
}

void bvh_query(const PhysicsWorld *physics, Vector3 mn, Vector3 mx, BvhVisit fn, void *user) {
    const Bvh *b = &physics->bvh;
    if (b->node_count == 0) return;
    int stack[BVH_STACK], sp = 0;
    stack[sp++] = 0;
    while (sp) {
        const BvhNode *n = &b->nodes[stack[--sp]];
        if (!boxes_touch(mn, mx, n->mn, n->mx)) continue;
        if (n->count > 0) {
            for (int i = 0; i < n->count; i++) {
                int c = b->items[n->first + i];
                if (boxes_touch(mn, mx, physics->cols[c].mn, physics->cols[c].mx) && !fn(physics, c, user)) return;
            }
        } else if (sp + 2 <= BVH_STACK) {
            stack[sp++] = n->first;
            stack[sp++] = n->first + 1;
        }
    }
}

static inline float ray_box(Vector3 o, Vector3 inv, Vector3 mn, Vector3 mx, float max_dist) {
    float tx1 = (mn.x - o.x) * inv.x, tx2 = (mx.x - o.x) * inv.x;
    float t0 = fminf(tx1, tx2), t1 = fmaxf(tx1, tx2);
    float ty1 = (mn.y - o.y) * inv.y, ty2 = (mx.y - o.y) * inv.y;
    t0 = fmaxf(t0, fminf(ty1, ty2)); t1 = fminf(t1, fmaxf(ty1, ty2));
    float tz1 = (mn.z - o.z) * inv.z, tz2 = (mx.z - o.z) * inv.z;
    t0 = fmaxf(t0, fminf(tz1, tz2)); t1 = fminf(t1, fmaxf(tz1, tz2));
    if (t1 < fmaxf(t0, 0.0f) || t0 > max_dist) return FLT_MAX;
    return fmaxf(t0, 0.0f);
}

void bvh_raycast(const PhysicsWorld *physics, Vector3 o, Vector3 d, float max_dist, BvhRayVisit fn, void *user) {
    const Bvh *b = &physics->bvh;
    if (b->node_count == 0) return;
    Vector3 inv = { 1.0f / d.x, 1.0f / d.y, 1.0f / d.z };     // +-inf on a zero axis is what the slabs want
    struct { int node; float t; } stack[BVH_STACK];
    int sp = 0;
    float t = ray_box(o, inv, b->nodes[0].mn, b->nodes[0].mx, max_dist);
    if (t == FLT_MAX) return;
    stack[sp].node = 0; stack[sp].t = t; sp++;
    while (sp) {
        sp--;
        if (stack[sp].t > max_dist) continue;
        const BvhNode *n = &b->nodes[stack[sp].node];
        if (n->count > 0) {
            for (int i = 0; i < n->count; i++) {
                int c = b->items[n->first + i];
                if (ray_box(o, inv, physics->cols[c].mn, physics->cols[c].mx, max_dist) == FLT_MAX) continue;
                float m = fn(physics, c, user);
                if (m < max_dist) max_dist = m;
            }
            continue;
        }
        int l = n->first, r = n->first + 1;
        float tl = ray_box(o, inv, b->nodes[l].mn, b->nodes[l].mx, max_dist);
        float tr = ray_box(o, inv, b->nodes[r].mn, b->nodes[r].mx, max_dist);
        if (tl > tr) { int ti = l; l = r; r = ti; float tf = tl; tl = tr; tr = tf; }
        if (sp + 2 > BVH_STACK) continue;
        if (tr != FLT_MAX) { stack[sp].node = r; stack[sp].t = tr; sp++; }    // the far one waits
        if (tl != FLT_MAX) { stack[sp].node = l; stack[sp].t = tl; sp++; }
    }
}

bool filter_accepts(const PhysicsWorld *physics, const PhysicsFilter *f, const PCollider *c) {
    (void)physics;
    if (!(c->layer & f->mask)) return false;
    if (f->ignore && c->e == f->ignore) return false;
    if (c->trigger && !(f->flags & PHYS_QUERY_TRIGGERS)) return false;
    if (c->body >= 0 && (f->flags & PHYS_QUERY_NO_BODIES)) return false;
    if (c->body < 0 && (f->flags & PHYS_QUERY_NO_STATIC)) return false;
    return true;
}

// ---------- Sync ----------

// One slot in p->cols for the next collider; notes whether its bounds moved since last time
static PCollider *next_col(PhysicsWorld *physics, int *n, bool *moved, Entity entity, const CCollider *cc, PShape shape) {
    if (!grow((void **)&physics->cols, &physics->col_cap, *n + 1, sizeof(PCollider))) return NULL;
    bool had = *n < physics->prev_count;               // this slot held a collider last time
    PCollider *c = &physics->cols[(*n)++];
    Vector3 omn = had ? c->mn : (Vector3){ 0 }, omx = had ? c->mx : (Vector3){ 0 };
    c->e = entity;
    c->shape = shape;
    pshape_bounds(&c->shape, &c->mn, &c->mx);
    c->layer = cc->layer;
    c->mask = cc->mask;
    c->trigger = cc->is_trigger;
    c->body = -1;
    if (had && !*moved && (omn.x != c->mn.x || omn.y != c->mn.y || omn.z != c->mn.z ||
                           omx.x != c->mx.x || omx.y != c->mx.y || omx.z != c->mx.z)) *moved = true;
    return c;
}

// A Mesh collider: one triangle collider each
static void add_mesh(PhysicsWorld *physics, int *n, bool *moved, Entity entity, const CCollider *cc, Matrix m) {
    const char *path = cc->mesh;
    if (!path[0] && physics->model_id) {
        const CModel *model = World_GetRaw(physics->world, entity, physics->model_id);
        path = model ? model->path : "";
    }
    const Vector3 *v = NULL;
    int count = 0;
    if (!physics->mesh_fn || !path[0] || !physics->mesh_fn(path, &v, &count, physics->mesh_user) || !v) return;

    MeshSlot s = { .e = entity, .m = m, .tris = v, .count = count, .first = *n,
                   .layer = cc->layer, .mask = cc->mask, .trigger = cc->is_trigger };
    if (count > 0) { s.probe[0] = v[0]; s.probe[1] = v[3 * count - 1]; }
    int k = physics->mesh_cur_n;
    if (grow((void **)&physics->mesh_cur, &physics->mesh_cur_cap, k + 1, sizeof(MeshSlot))) physics->mesh_cur[physics->mesh_cur_n++] = s;
    if (k < physics->mesh_prev_n) {
        const MeshSlot *o = &physics->mesh_prev[k];
        if (o->e == s.e && o->tris == s.tris && o->count == s.count && o->first == s.first &&
            o->layer == s.layer && o->mask == s.mask && o->trigger == s.trigger &&
            !memcmp(&o->m, &s.m, sizeof(Matrix)) && !memcmp(o->probe, s.probe, sizeof s.probe) &&
            s.first + count <= physics->prev_count) {
            *n += count;                 // the same triangles are still in cols, in place
            return;
        }
    }
    for (int i = 0; i < count; i++) {        // already in the model's own space: no offset
        Vector3 a = Vector3Transform(v[3 * i], m), b = Vector3Transform(v[3 * i + 1], m),
                c = Vector3Transform(v[3 * i + 2], m);
        if (!next_col(physics, n, moved, entity, cc, pshape_triangle_wound(a, b, c))) return;
    }
}

static void sync_colliders(PhysicsWorld *physics) {
    World *world = physics->world;
    int n = 0;
    bool moved = false;
    physics->mesh_cur_n = 0;
    ComponentId ids[1] = { physics->collider_id };
    for (Query q = World_Query(world, ids, 1); Query_Next(&q);) {
        const CCollider *cc = q.data[0];
        Matrix m = entity_matrix(physics, q.entity);
        CCollider box;
        if (cc->shape == PHYS_SHAPE_MESH) {
            // Triangles only collide as static or kinematic scenery; a dynamic body uses
            // the collider's fitted box instead
            const CRigidBody *rb = World_GetRaw(world, q.entity, physics->body_id);
            if (!rb || rb->mass <= 0) { add_mesh(physics, &n, &moved, q.entity, cc, m); continue; }
            box = *cc;
            box.shape = PHYS_SHAPE_BOX;
            cc = &box;
        }
        if (!next_col(physics, &n, &moved, q.entity, cc, world_shape(cc, m))) break;
    }
    physics->col_count = n;
    {
        MeshSlot *t = physics->mesh_prev; physics->mesh_prev = physics->mesh_cur; physics->mesh_cur = t;
        int tc = physics->mesh_prev_cap; physics->mesh_prev_cap = physics->mesh_cur_cap; physics->mesh_cur_cap = tc;
        physics->mesh_prev_n = physics->mesh_cur_n;
    }
    bodies_gather(physics);

    // Same colliders in the same order: refit. Otherwise (or after a lot of moving) rebuild.
    bool same = n == physics->prev_count && physics->bvh.node_count > 0;
    for (int i = 0; same && i < n; i++) same = physics->prev_entities[i] == physics->cols[i].e;
    if (same && !(moved && ++physics->moves_since_build >= REBUILD_AFTER)) {
        if (moved) bvh_refit(physics);
    } else {
        bvh_build(physics);
    }
    if (grow((void **)&physics->prev_entities, &physics->prev_cap, n, sizeof(Entity))) {
        for (int i = 0; i < n; i++) physics->prev_entities[i] = physics->cols[i].e;
        physics->prev_count = n;
    }
}

void Physics_Sync(PhysicsWorld *physics) {
    PROFILE_ZONE(z, "Physics sync");
    Profiler_Begin(z);
    sync_colliders(physics);
    Profiler_End(z);
}
