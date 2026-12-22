// Animation graphs (animgraph.h): reading an .animgraph into states, transitions and
// parameters, and the system that runs them on entities.
#include "engine/profiler.h"
#include "engine/animgraph.h"
#include "engine/graph.h"
#include "engine/scene.h"
#include "engine/assets.h"
#include "engine/vfs.h"
#include "engine/log.h"
#include <ctype.h>
#include <math.h>
#include <raylib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------- The component ----------

static const FieldInfo fields[] = {
    REFLECT_FIELD(CAnimGraph, path, FIELD_ASSET, .tooltip = "An .animgraph file: a state machine that picks the Animator's clip"),
    REFLECT_FIELD(CAnimGraph, enabled, FIELD_BOOL),
    REFLECT_FIELD(CAnimGraph, started, FIELD_BOOL, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
    REFLECT_FIELD(CAnimGraph, state, FIELD_I32, .flags = FIELD_READONLY | FIELD_TRANSIENT),
    REFLECT_FIELD(CAnimGraph, time, FIELD_F32, .flags = FIELD_READONLY | FIELD_TRANSIENT),
    REFLECT_FIELD(CAnimGraph, params, FIELD_F32, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
};
static const CAnimGraph defaults = { "", true, false, 0, 0, { 0 } };
const TypeInfo CAnimGraphType = REFLECT_NAMED_TYPE(CAnimGraph, "AnimGraph", fields, &defaults,
    .tooltip = "Runs an animation graph (state machine) on this entity's Animator");

ComponentId AnimationGraph_Register(World *world) { return World_RegisterComponent(world, &CAnimGraphType); }

// ---------- Graphs as the system reads them ----------

#define MAX_STATES 64
#define MAX_TRANS  128
#define MAX_CONDS  6

typedef enum { OP_TRUE, OP_FALSE, OP_GT, OP_LT, OP_GE, OP_LE, OP_EQ, OP_NE } Op;       // OP_TRUE: the parameter is set (non-zero)
typedef struct { int param; Op op; float value; } Cond;
typedef struct {
    char  name[64], clip[64], clip_b[64];
    bool  blend, loop;
    int   param;                      // blend
    float min, max, speed;
} State;
typedef struct {
    int   from, to;                   // state numbers; from -1: any state
    Cond  conds[MAX_CONDS]; int cond_count;
    bool  valid;
    float fade, min_time;
} Trans;
typedef struct { char name[32]; int kind; float value; } Param;      // kind: 0 float, 1 bool, 2 trigger
typedef struct {
    Param params[ANIMGRAPH_MAX_PARAMS]; int param_count;
    State states[MAX_STATES];           int state_count;
    Trans trans[MAX_TRANS];             int trans_count;
    int   entry;
} Def;

static int param_index(const Def *d, const char *name) {
    for (int i = 0; i < d->param_count; i++) if (strcmp(d->params[i].name, name) == 0) return i;
    return -1;
}

static void trim(char *s) {
    char *a = s;
    while (isspace((unsigned char)*a)) a++;
    size_t n = strlen(a);
    while (n && isspace((unsigned char)a[n - 1])) n--;
    memmove(s, a, n);
    s[n] = 0;
}

static bool parse_term(const Def *d, char *term, Cond *c) {
    trim(term);
    if (!term[0]) return true;                    // an empty piece between separators: ignore
    bool neg = false;
    if (term[0] == '!') { neg = true; memmove(term, term + 1, strlen(term)); trim(term); }
    else if (strncmp(term, "not ", 4) == 0) { neg = true; memmove(term, term + 4, strlen(term) - 3); trim(term); }
    char name[40] = "";
    size_t n = 0;
    while (term[n] && (isalnum((unsigned char)term[n]) || term[n] == '_') && n + 1 < sizeof name) { name[n] = term[n]; n++; }
    name[n] = 0;
    c->param = param_index(d, name);
    if (c->param < 0) { Log_Warning("AnimGraph: the condition '%s' names no parameter", term); return false; }
    char *rest = term + n;
    trim(rest);
    c->value = 0;
    if (!rest[0]) { c->op = neg ? OP_FALSE : OP_TRUE; return true; }
    static const struct { const char *s; Op op; } ops[] = { { ">=", OP_GE }, { "<=", OP_LE }, { "==", OP_EQ }, { "!=", OP_NE }, { ">", OP_GT }, { "<", OP_LT } };
    for (size_t i = 0; i < sizeof ops / sizeof *ops; i++) {
        size_t l = strlen(ops[i].s);
        if (strncmp(rest, ops[i].s, l) != 0) continue;
        char *v = rest + l;
        trim(v);
        c->op = ops[i].op;
        c->value = strcmp(v, "true") == 0 ? 1.0f : strcmp(v, "false") == 0 ? 0.0f : (float)atof(v);
        return true;
    }
    Log_Warning("AnimGraph: cannot read the condition '%s'", term);
    return false;
}

static void parse_when(const Def *d, const char *when, Trans *t) {
    char buf[96];
    snprintf(buf, sizeof buf, "%s", when);
    // "and" and "," are "&"
    for (char *p = buf; *p; p++) if (*p == ',') *p = '&';
    char *and_word;
    while ((and_word = strstr(buf, " and ")) != NULL) { *and_word = ' '; and_word[1] = '&'; and_word[2] = ' '; and_word[3] = ' '; }
    t->valid = true;
    for (char *tok = strtok(buf, "&"); tok; tok = strtok(NULL, "&")) {
        Cond c;
        if (strspn(tok, " \t") == strlen(tok)) continue;
        if (t->cond_count >= MAX_CONDS) { t->valid = false; break; }
        if (!parse_term(d, tok, &c)) { t->valid = false; break; }
        t->conds[t->cond_count++] = c;
    }
}

static bool read_bool(const char *s, bool fallback) {
    if (!s[0]) return fallback;
    return strcmp(s, "false") != 0 && strcmp(s, "0") != 0;
}

static Def *build(const Graph *g) {
    Def *d = calloc(1, sizeof *d);
    if (!d) return NULL;
    for (int i = 0; i < g->var_count && d->param_count < ANIMGRAPH_MAX_PARAMS; i++) {
        Param *p = &d->params[d->param_count++];
        snprintf(p->name, sizeof p->name, "%s", g->vars[i].name);
        p->kind = strcmp(g->vars[i].type, "trigger") == 0 ? 2 : strcmp(g->vars[i].type, "bool") == 0 ? 1 : 0;
        p->value = strcmp(g->vars[i].value, "true") == 0 ? 1.0f : (float)atof(g->vars[i].value);
    }
    int *index = calloc((size_t)g->next_id + 1, sizeof *index);        // node id -> state number + 1
    int entry_node = 0, any_node = 0;
    for (int i = 0; i < g->node_count && index; i++) {
        const GraphNode *n = &g->nodes[i];
        if (strcmp(n->type, "anim.entry") == 0) entry_node = n->id;
        else if (strcmp(n->type, "anim.any") == 0) any_node = n->id;
        else if ((strcmp(n->type, "anim.state") == 0 || strcmp(n->type, "anim.blend") == 0) && d->state_count < MAX_STATES) {
            State *s = &d->states[d->state_count];
            bool blend = strcmp(n->type, "anim.blend") == 0;
            s->blend = blend;
            snprintf(s->name, sizeof s->name, "%s", Graph_Prop(n, "name"));
            snprintf(s->clip, sizeof s->clip, "%s", Graph_Prop(n, blend ? "clip_a" : "clip"));
            snprintf(s->clip_b, sizeof s->clip_b, "%s", Graph_Prop(n, "clip_b"));
            s->loop = read_bool(Graph_Prop(n, "loop"), true);
            s->speed = Graph_Prop(n, "speed")[0] ? (float)atof(Graph_Prop(n, "speed")) : 1.0f;
            s->param = blend ? param_index(d, Graph_Prop(n, "param")) : -1;
            s->min = (float)atof(Graph_Prop(n, "min"));
            s->max = Graph_Prop(n, "max")[0] ? (float)atof(Graph_Prop(n, "max")) : 1.0f;
            if (!s->name[0]) { memcpy(s->name, s->clip, sizeof s->name); s->name[sizeof s->name - 1] = 0; }
            index[n->id] = ++d->state_count;
        }
    }
    for (int i = 0; i < g->link_count && index; i++) {
        const GraphLink *l = &g->links[i];
        int to = index[l->to] - 1;
        if (to < 0) continue;
        if (l->from == entry_node && entry_node) { d->entry = to; continue; }
        int from = l->from == any_node && any_node ? -1 : index[l->from] - 1;
        if (from == -2 || (from < 0 && l->from != any_node) || d->trans_count >= MAX_TRANS) continue;
        Trans *t = &d->trans[d->trans_count++];
        memset(t, 0, sizeof *t);
        t->from = from;
        t->to = to;
        t->fade = Graph_LinkProp(l, "fade")[0] ? (float)atof(Graph_LinkProp(l, "fade")) : 0.2f;
        t->min_time = (float)atof(Graph_LinkProp(l, "min_time"));
        parse_when(d, Graph_LinkProp(l, "when"), t);
    }
    free(index);
    return d;
}

// ---------- Loaded graphs ----------

#define CACHE_MAX 32
static struct { char key[512]; long mtime; double checked; Def *def; } cache[CACHE_MAX];
static char base_dir[512];

void AnimationGraph_SetBaseDir(const char *dir) { snprintf(base_dir, sizeof base_dir, "%s", dir ? dir : ""); }

void AnimationGraph_Unload(void) {
    for (int i = 0; i < CACHE_MAX; i++) { free(cache[i].def); memset(&cache[i], 0, sizeof cache[i]); }
}

static const Def *find_def(const char *base, const char *stored) {
    if (!stored[0]) return NULL;
    const char *rel = Asset_IsRef(stored) ? Assets_Resolve(base, stored) : stored;
    if (!rel) return NULL;
    char full[512];
    if (!base[0] || rel[0] == '/' || (rel[0] && rel[1] == ':')) snprintf(full, sizeof full, "%s", rel);
    else snprintf(full, sizeof full, "%s/%s", base, rel);
    int slot = -1, free_slot = -1;
    for (int i = 0; i < CACHE_MAX; i++) {
        if (cache[i].def && strcmp(cache[i].key, full) == 0) { slot = i; break; }
        if (!cache[i].def && free_slot < 0) free_slot = i;
    }
    double now = GetTime();
    if (slot >= 0 && now - cache[slot].checked < 0.5) return cache[slot].def;
    long mtime = VirtualFiles_Exists(full) ? VirtualFiles_ModTime(full) : 0;
    if (slot >= 0 && cache[slot].mtime == mtime) { cache[slot].checked = now; return cache[slot].def; }
    if (slot < 0) slot = free_slot >= 0 ? free_slot : 0;
    char err[128];
    Graph *g = VirtualFiles_Exists(full) ? Graph_Load(full, err, sizeof err) : NULL;
    Def *d = g ? build(g) : NULL;
    if (!g) Log_Error("AnimGraph: cannot read %s", full);
    Graph_Free(g);
    free(cache[slot].def);
    snprintf(cache[slot].key, sizeof cache[slot].key, "%s", full);
    cache[slot].mtime = mtime;
    cache[slot].checked = now;
    cache[slot].def = d;
    return d;
}

// ---------- The system ----------

static bool holds(const Cond *c, const float *params) {
    float v = params[c->param];
    switch (c->op) {
    case OP_TRUE:  return v != 0;
    case OP_FALSE: return v == 0;
    case OP_GT: return v > c->value;
    case OP_LT: return v < c->value;
    case OP_GE: return v >= c->value;
    case OP_LE: return v <= c->value;
    case OP_EQ: return fabsf(v - c->value) < 1e-4f;
    case OP_NE: return fabsf(v - c->value) >= 1e-4f;
    }
    return false;
}

static void enter(const Def *d, CAnimGraph *ag, CAnimator *a, int state, float fade) {
    const State *s = &d->states[state];
    ag->state = state;
    ag->time = 0;
    a->speed = s->speed;
    a->loop = s->loop;
    if (s->blend) {
        if (strcmp(a->clip, s->clip_b) != 0) {
            snprintf(a->from, sizeof a->from, "%s", s->clip);
            snprintf(a->clip, sizeof a->clip, "%s", s->clip_b);
            a->time = a->from_time = 0;
        }
        a->fade = 1000.0f;           // held by the weight each frame, never finishing on its own
        a->playing = true;
    } else {
        a->fade = a->fade_time = 0;  // a blend's held crossfade ends
        if (a->from[0] && fade <= 0) a->from[0] = 0;
        // Play from here on its own: Animator_Play needs the world, so do what it does
        if (strcmp(a->clip, s->clip) != 0) {
            if (fade > 0 && a->playing) {
                snprintf(a->from, sizeof a->from, "%s", a->clip);
                a->from_time = a->time;
                a->fade = fade;
                a->fade_time = 0;
            }
            snprintf(a->clip, sizeof a->clip, "%s", s->clip);
            a->time = 0;
        }
        a->playing = true;
    }
}

static void update_graphs(World *world, const char *base, float dt) {
    ComponentId ag_id = World_FindComponent(world, "AnimGraph"), an_id = World_FindComponent(world, "Animator");
    if (ag_id == COMPONENT_NONE || an_id == COMPONENT_NONE) return;
    AnimationGraph_SetBaseDir(base);
    ComponentId ids[2] = { ag_id, an_id };
    for (Query q = World_Query(world, ids, 2); Query_Next(&q);) {
        CAnimGraph *ag = q.data[0];
        CAnimator *a = q.data[1];
        if (!ag->enabled) continue;
        const Def *d = find_def(base, ag->path);
        if (!d || d->state_count == 0) continue;
        if (!ag->started || ag->state < 0 || ag->state >= d->state_count) {
            for (int i = 0; i < ANIMGRAPH_MAX_PARAMS; i++) ag->params[i] = i < d->param_count ? d->params[i].value : 0;
            ag->started = true;
            enter(d, ag, a, d->entry, 0);
        }
        const State *cur = &d->states[ag->state];
        ag->time += dt * (cur->speed > 0 ? cur->speed : 1.0f);
        for (int i = 0; i < d->trans_count; i++) {
            const Trans *t = &d->trans[i];
            if (!t->valid || (t->from != ag->state && t->from != -1) || t->to == ag->state) continue;
            if (ag->time < t->min_time) continue;
            bool ok = true;
            for (int k = 0; k < t->cond_count && ok; k++) ok = holds(&t->conds[k], ag->params);
            if (!ok) continue;
            for (int k = 0; k < t->cond_count; k++)
                if (d->params[t->conds[k].param].kind == 2) ag->params[t->conds[k].param] = 0;     // a trigger is used up
            enter(d, ag, a, t->to, t->fade);
            cur = &d->states[ag->state];
            break;
        }
        if (cur->blend) {
            float span = cur->max - cur->min, p = cur->param >= 0 ? ag->params[cur->param] : 0;
            float wgt = span != 0 ? (p - cur->min) / span : 0;
            wgt = wgt < 0 ? 0 : wgt > 0.999f ? 0.999f : wgt;
            a->fade = 1000.0f;
            a->fade_time = wgt * 1000.0f;
        }
    }
}

void AnimationGraph_Update(World *world, const char *base, float dt) {
    PROFILE_ZONE(z, "Animation");
    Profiler_Begin(z);
    update_graphs(world, base, dt);
    Profiler_End(z);
}

// ---------- Lua API ----------

static CAnimGraph *graph_of(const World *world, Entity entity) {
    return World_GetRaw((World *)world, entity, World_FindComponent(world, "AnimGraph"));
}

static int find_param(const CAnimGraph *ag, const char *name, const Def **out) {
    const Def *d = find_def(base_dir, ag->path);
    if (!d) return -1;
    *out = d;
    return param_index(d, name);
}

static bool set_param(World *world, Entity entity, const char *name, float v) {
    CAnimGraph *ag = graph_of(world, entity);
    const Def *d;
    int i = ag ? find_param(ag, name, &d) : -1;
    if (i < 0) return false;
    if (!ag->started) return false;       // not running yet: the first update loads the defaults, which would overwrite it
    ag->params[i] = v;
    return true;
}

bool AnimationGraph_SetFloat(World *world, Entity entity, const char *name, float value) { return set_param(world, entity, name, value); }
bool AnimationGraph_SetBool(World *world, Entity entity, const char *name, bool value) { return set_param(world, entity, name, value ? 1.0f : 0.0f); }
bool AnimationGraph_Trigger(World *world, Entity entity, const char *name) { return set_param(world, entity, name, 1.0f); }

float AnimationGraph_GetFloat(const World *world, Entity entity, const char *name) {
    const CAnimGraph *ag = graph_of(world, entity);
    const Def *d;
    int i = ag ? find_param(ag, name, &d) : -1;
    return i >= 0 ? ag->params[i] : 0.0f;
}

const char *AnimationGraph_State(const World *world, Entity entity) {
    const CAnimGraph *ag = graph_of(world, entity);
    const Def *d = ag && ag->started ? find_def(base_dir, ag->path) : NULL;
    return d && ag->state >= 0 && ag->state < d->state_count ? d->states[ag->state].name : "";
}
