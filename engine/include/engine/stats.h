#ifndef ENGINE_STATS_H
#define ENGINE_STATS_H
// Stats: named numbers on an entity (health, strength, speed) with modifiers on top.
//
// A Stats component holds up to STATS_MAX stats, each with a BASE value and optional limits, and
// up to STATS_MODS MODIFIERS. A stat's value is worked out as
//
//     (base + sum of FLAT) * (1 + sum of PERCENT) * product of MULT      then a SET overrides it,
//
// and the result is kept within the stat's min and max. A max can also follow another stat
// (hp with max_stat "max_hp"), so a belt that gives +20 max_hp raises the cap and nothing else.
// Modifiers carry a SOURCE name (an item, a spell) so everything one source gave can be taken back
// together, and may expire at a clock tick (gameclock.h).
//
// The component's data is not written to scene files: stats are set up by scripts or by the game's
// content (a monster definition) when the entity is made, and saved with the game's save file.
#include "engine/ecs.h"
#include "engine/reflect.h"
#include <stdbool.h>
#include <stdint.h>

#define STATS_MAX   16
#define STATS_MODS  32
#define STAT_NAME   24

typedef enum { STAT_MOD_FLAT, STAT_MOD_PERCENT, STAT_MOD_MULT, STAT_MOD_SET, STAT_MOD_KINDS } StatModKind;

typedef struct {
    char  name[STAT_NAME];
    float base;
    bool  has_min, has_max;
    float min, max;
    char  max_stat[STAT_NAME];           // "" or the stat whose value is this one's upper limit
} StatEntry;

typedef struct {
    uint32_t id;                         // 0: unused
    int32_t  stat;                       // index into stats
    int32_t  kind;                       // StatModKind
    float    value;
    char     source[STAT_NAME];
    int64_t  expires;                    // clock tick, or -1 for never
} StatMod;

typedef struct {
    int32_t   count;                     // the only field the editor sees
    StatEntry stats[STATS_MAX];
    StatMod   mods[STATS_MODS];
    uint32_t  next_mod;
} CStats;                                // "Stats"

extern EB_DATA const TypeInfo CStatsType;

// ---- Working on one component (no world needed) ----
int   Stats_Find(const CStats *s, const char *name);                  // index, or -1
// Adds a stat or updates an existing one's limits and base. Index, or -1 if there is no room.
int   Stats_Define(CStats *s, const char *name, float base, bool has_min, float min, bool has_max, float max, const char *max_stat);
float Stats_Value(const CStats *s, int stat);                          // base, modifiers and limits
float Stats_Base(const CStats *s, int stat);
void  Stats_SetBase(CStats *s, int stat, float v);                     // kept within the limits
// Adds a modifier; returns its id (> 0) or 0 if there is no room.
uint32_t Stats_AddMod(CStats *s, int stat, StatModKind kind, float value, const char *source, int64_t expires);
int   Stats_RemoveMod(CStats *s, uint32_t id);                         // the stat it was on, or -1
// Removes every modifier from source; bit i of *changed is set for each stat i that lost one. Returns the count.
int   Stats_RemoveSource(CStats *s, const char *source, uint32_t *changed);
// Removes modifiers whose time has come (expires <= now). Same *changed.
int   Stats_Expire(CStats *s, int64_t now, uint32_t *changed);
const char *Stats_ModKindName(StatModKind k);
bool  Stats_ParseModKind(const char *name, StatModKind *out);

#endif
