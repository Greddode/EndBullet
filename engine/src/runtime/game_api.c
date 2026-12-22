#include "engine/game_api.h"
#include "engine/log.h"

// What hosts do with a game's component types (see game_api.h)

void Game_ApplyTypes(const GameAPI *api, World *world) {
    if (!api || !api->types) return;
    for (int i = 0; api->types[i]; i++) {
        const TypeInfo *owned = Reflect_Own(api->types[i]);
        if (!owned) { Log_Error("Game type %d could not be registered", i); continue; }
        if (world && World_FindComponent(world, owned->name) == COMPONENT_NONE) World_RegisterComponent(world, owned);
    }
    if (world) World_UpdateTypes(world);
}
