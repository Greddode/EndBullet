#ifndef ENGINE_GRAPH_INTERNAL_H
#define ENGINE_GRAPH_INTERNAL_H
// What graph_nodes.c tells graph_lua.c: how each node type becomes Lua.
#include "engine/graph.h"

// The Lua template of a script node type (NULL if unknown; also for fn: nodes, which the
// compiler writes itself). Starts with:
//   '#'  a node the compiler writes itself (event, branch, sequence, for, while, each,
//        wait, call): "#event" ...
//   '!'  a statement (a node with flow pins); the rest is the template
//   else an expression, one per output pin separated by '|'
// In a template: %pin is the input pin's value (Lua expression), $prop the property as a
// name (letters, digits, '_' and '.'), $$prop as a quoted string, $#prop as a number,
// @pin the variable that holds the flow node's data output.
const char *GraphNode_Template(const char *type);

// The same for a shader node type: "setup~output|output", in HLSL's words. %pin is an input's value, %# the
// node's id, $prop a property as a name. '#' first: the compiler (graph_shader.c) writes it itself.
const char *GraphNode_ShaderTemplate(const char *type);

// "Module.Name" of an fn: node type, or NULL
const char *GraphNode_FunctionName(const char *type);
// Its description in the engine's function list (script.h), NULL if there is none
const struct ScriptFunction *GraphNode_FindFunction(const char *module_dot_name);

#endif
