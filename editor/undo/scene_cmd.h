#ifndef EDITOR_SCENE_CMD_H
#define EDITOR_SCENE_CMD_H
// Scene commands: each change to a scene's structure as its own undoable command
// (command.h), holding only what that change needs to be done and undone.
//
//   Create     a new subtree (entity and children), kept as its components, put back
//              under the same handles and at the same place among its siblings on redo
//   Delete     a subtree, kept the same way so undo puts it back
//   Reparent   one entity's old and new parent, sibling place and local Transform
//   Add / Remove component   one component's bytes
//   Rename     the Name before and after
//
// Commands reach the World through `w`, where it lives (the editor's ed.world, which Play
// mode replaces with a copy on Stop), so it may be swapped for an identical one. Component
// types must not change under them: the editor clears its history when they may. Run outside a transaction, each is one undo step named as above.
// This module knows nothing of the editor, so it can be tested on its own.
#include "engine/ecs.h"
#include <stdbool.h>

// Records `root` and its children, already made, as created (they are not made again).
bool SceneCmd_Created(World **world, Entity root);
// Deletes root and everything under it.
bool SceneCmd_Delete(World **world, Entity root);
// Scene_SetParent as a command; false if it was refused or changed nothing.
bool SceneCmd_Reparent(World **world, Entity child, Entity parent, Entity before, bool keep_world);
// Adds c with its default value (the caller may then change it with a value command).
bool SceneCmd_AddComponent(World **world, Entity entity, ComponentId c);
bool SceneCmd_RemoveComponent(World **world, Entity entity, ComponentId c);
bool SceneCmd_Rename(World **world, Entity entity, const char *name);

#endif
