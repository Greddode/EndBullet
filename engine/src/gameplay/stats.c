#include "engine/stats.h"
#include <string.h>

static const FieldInfo fields[] = {
    REFLECT_FIELD(CStats, count, FIELD_I32, .flags = FIELD_READONLY | FIELD_TRANSIENT,
                  .tooltip = "Stats are made by scripts at run time (Stats.define in Lua)"),
};
static const CStats defaults = { 0 };

const TypeInfo CStatsType = REFLECT_NAMED_TYPE(CStats, "Stats", fields, &defaults,
                                               .tooltip = "Named numbers with modifiers: health, strength, speed");

static const char *const kind_names[] = { "flat", "percent", "mult", "set" };

const char *Stats_ModKindName(StatModKind k) { return k >= 0 && k < STAT_MOD_KINDS ? kind_names[k] : "?"; }

bool Stats_ParseModKind(const char *name, StatModKind *out) {
    for (int i = 0; i < STAT_MOD_KINDS; i++)
        if (strcmp(name, kind_names[i]) == 0) { *out = (StatModKind)i; return true; }
    return false;
}

int Stats_Find(const CStats *s, const char *name) {
    for (int i = 0; i < s->count; i++) if (strcmp(s->stats[i].name, name) == 0) return i;
    return -1;
}

int Stats_Define(CStats *s, const char *name, float base, bool has_min, float min, bool has_max, float max, const char *max_stat) {
    int i = Stats_Find(s, name);
    if (i < 0) {
        if (s->count >= STATS_MAX || !name[0] || strlen(name) >= STAT_NAME) return -1;
        i = s->count++;
        memset(&s->stats[i], 0, sizeof s->stats[i]);
        strcpy(s->stats[i].name, name);
    }
    StatEntry *e = &s->stats[i];
    e->has_min = has_min; e->min = min;
    e->has_max = has_max; e->max = max;
    memset(e->max_stat, 0, sizeof e->max_stat);
    if (max_stat) strncpy(e->max_stat, max_stat, STAT_NAME - 1);
    Stats_SetBase(s, i, base);
    return i;
}

// The value of a stat without looking at its max_stat (so two stats naming each other cannot loop)
static float raw_value(const CStats *s, int stat, bool apply_limits) {
    const StatEntry *e = &s->stats[stat];
    float flat = 0, pct = 0, mult = 1, set = 0;
    bool has_set = false;
    uint32_t set_id = 0;
    for (int i = 0; i < STATS_MODS; i++) {
        const StatMod *m = &s->mods[i];
        if (!m->id || m->stat != stat) continue;
        switch (m->kind) {
        case STAT_MOD_FLAT: flat += m->value; break;
        case STAT_MOD_PERCENT: pct += m->value; break;
        case STAT_MOD_MULT: mult *= m->value; break;
        case STAT_MOD_SET: if (m->id > set_id) { set_id = m->id; set = m->value; has_set = true; } break;   // the newest SET wins
        }
    }
    float v = (e->base + flat) * (1.0f + pct) * mult;
    if (has_set) v = set;
    if (apply_limits) {
        if (e->has_min && v < e->min) v = e->min;
        if (e->has_max && v > e->max) v = e->max;
    }
    return v;
}

static bool upper_limit(const CStats *s, const StatEntry *e, float *out) {
    bool have = false;
    float lim = 0;
    if (e->has_max) { lim = e->max; have = true; }
    if (e->max_stat[0]) {
        int k = Stats_Find(s, e->max_stat);
        if (k >= 0) {
            float m = raw_value(s, k, true);
            if (!have || m < lim) lim = m;
            have = true;
        }
    }
    *out = lim;
    return have;
}

float Stats_Value(const CStats *s, int stat) {
    if (stat < 0 || stat >= s->count) return 0;
    const StatEntry *e = &s->stats[stat];
    float v = raw_value(s, stat, false), lim;
    if (e->has_min && v < e->min) v = e->min;
    if (upper_limit(s, e, &lim) && v > lim) v = lim;
    return v;
}

float Stats_Base(const CStats *s, int stat) { return stat >= 0 && stat < s->count ? s->stats[stat].base : 0; }

void Stats_SetBase(CStats *s, int stat, float v) {
    if (stat < 0 || stat >= s->count) return;
    StatEntry *e = &s->stats[stat];
    float lim;
    if (e->has_min && v < e->min) v = e->min;
    if (upper_limit(s, e, &lim) && v > lim) v = lim;
    e->base = v;
}

uint32_t Stats_AddMod(CStats *s, int stat, StatModKind kind, float value, const char *source, int64_t expires) {
    if (stat < 0 || stat >= s->count) return 0;
    for (int i = 0; i < STATS_MODS; i++) {
        StatMod *m = &s->mods[i];
        if (m->id) continue;
        memset(m, 0, sizeof *m);
        m->id = ++s->next_mod;
        m->stat = stat; m->kind = kind; m->value = value; m->expires = expires;
        if (source) strncpy(m->source, source, STAT_NAME - 1);
        return m->id;
    }
    return 0;
}

int Stats_RemoveMod(CStats *s, uint32_t id) {
    for (int i = 0; id && i < STATS_MODS; i++)
        if (s->mods[i].id == id) { int st = s->mods[i].stat; s->mods[i].id = 0; return st; }
    return -1;
}

int Stats_RemoveSource(CStats *s, const char *source, uint32_t *changed) {
    int n = 0;
    for (int i = 0; i < STATS_MODS; i++) {
        StatMod *m = &s->mods[i];
        if (!m->id || strcmp(m->source, source) != 0) continue;
        if (changed) *changed |= 1u << m->stat;
        m->id = 0;
        n++;
    }
    return n;
}

int Stats_Expire(CStats *s, int64_t now, uint32_t *changed) {
    int n = 0;
    for (int i = 0; i < STATS_MODS; i++) {
        StatMod *m = &s->mods[i];
        if (!m->id || m->expires < 0 || m->expires > now) continue;
        if (changed) *changed |= 1u << m->stat;
        m->id = 0;
        n++;
    }
    return n;
}
