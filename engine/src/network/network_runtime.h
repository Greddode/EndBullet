#ifndef ENGINE_NETWORK_RUNTIME_H
#define ENGINE_NETWORK_RUNTIME_H
#include "engine/game_api.h"

// The running game's multiplayer session, driven by the game runtime (runtime/game_runtime.c).
// load_level: a client has to go to the host's level ("" is the project's main scene); false if
// that is no scene file.
void Network_Open(GameHost *host, bool (*load_level)(const char *name, void *user));   // after the scripts' other modules
void Network_Close(void);
void Network_BeginFrame(void);                  // what came in; before the scripts' update
void Network_EndFrame(void);                    // what changed; after physics
void Network_LevelGone(void);                   // the old level's entities are gone
void Network_LevelHere(const char *name);       // the new one's scene is loaded

#endif
