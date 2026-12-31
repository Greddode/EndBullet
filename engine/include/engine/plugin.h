#ifndef ENGINE_PLUGIN_H
#define ENGINE_PLUGIN_H
#include <stdbool.h>
#include "engine/project.h"

// PLUGINS. Features for one kind of game are plugins of the engine, so the core stays general-purpose. A plugin
// is switched on or off per project and is kept apart from the core: its script libraries are loaded, and its
// code runs each frame, only while it is on.
//
//     project.json    "plugins": ["strategy", "inventory"]      (the plugins this game uses)
//
// A project with no "plugins" setting (every project made before plugins existed) has ALL the official plugins
// on, so it runs as it always did. Exporting such a project writes the list of the plugins it really uses into
// the exported copy (found by Plugin_Detect), so the game loads nothing else. A plugin's component types are
// always registered, so scenes and saves that hold their data load either way.
//
// The official plugins are listed in plugin.c. Each says which plugins it needs; turning one on turns those on.

typedef struct {
    const char *id;                 // "strategy"
    const char *name;               // "Strategy tools"
    const char *description;        // one line
    const char *needs;              // ids this one cannot work without, separated by spaces ("" = none)
    const char *markers;            // names in scenes and scripts that show a project uses it, separated by spaces
} PluginInfo;

int               Plugin_Count(void);
const PluginInfo *Plugin_At(int index);
const PluginInfo *Plugin_Find(const char *id);

// Whether the plugin is on for this project (NULL project: on). Counts what its dependents need.
bool Plugin_Enabled(const Project *project, const char *id);
// Whether the project lists its plugins itself (false: an older project, everything on)
bool Plugin_Listed(const Project *project);
// Turns a plugin on or off in the project's list (in memory; Project_Save writes it). The first change makes the list
// explicit, starting from everything that is on now.
void Plugin_Set(Project *project, const char *id, bool on);
// Which plugins the project's scenes, scripts and content files use (a marker name appears in them): ids into
// 'out', at most 'max'; returns how many. Plugins they need are included.
int  Plugin_Detect(const Project *project, const char **out, int max);

#endif
