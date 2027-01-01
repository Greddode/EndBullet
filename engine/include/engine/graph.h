#ifndef ENGINE_GRAPH_H
#define ENGINE_GRAPH_H
// Node graphs: the data behind the editor's node editor, and visual scripting on top of it.
//
// A Graph is plain data: nodes (a type, a position, a few text properties), links between
// nodes' pins, and variables. It is saved as JSON (.vcode for a visual script, .animgraph
// for an animation graph, see animgraph.h, .shadergraph for a material's shader) and edited by the editor's node canvas, which
// knows nothing about what a graph means: it draws what Graph_NodeDef describes.
//
// VISUAL SCRIPTS (GRAPH_SCRIPT) compile to Lua (Graph_CompileLua). A .vcode file can be
// given to an entity's Script component like a .lua file: the engine compiles it when the
// script loads and reloads it when the file changes. So there is one runtime, one set of
// errors, and every Lua function is available as a node:
//
//   - event nodes (Start, Update, Stop, Method) are the entry points: one function each in
//     the script module that Lua produces ("Method" is any function an engine event calls:
//     on_pressed, on_collision ...)
//   - white "flow" pins (exec) run left to right: Branch, Sequence, For, While, Wait ...
//   - coloured data pins carry values; an unlinked data input uses the value typed on it
//   - one node per engine function marked EB_SCRIPT (script.h: Script_FunctionAt), plus
//     component get/set, variables, maths, comparisons, vectors, "Call function" for Lua
//     functions the game defines
//   - Wait suspends the event's flow for some seconds (a Lua coroutine)
//
// SHADER GRAPHS (GRAPH_SHADER, .shadergraph) compile to a material's own shader, for OpenGL and
// Direct3D alike (Graph_CompileShader). A material names the file in its `shader` field. All pins
// are data; the "Surface" node takes the results.
//
// A pin's kind is one letter: > flow, n number, b bool, s string, e entity, 3 vector (or colour),
// L array (a Lua list), M map (a Lua table keyed by anything), S struct (a table with named fields),
// 2 two numbers (shader graphs), a any value (shader graphs: a number, 2 or 3; what goes in decides). Flow pins link to flow pins and data pins to data pins. A flow output has
// one link; a data output may feed many inputs, a data input takes one link.
#include <stdbool.h>
#include <stddef.h>

typedef enum { GRAPH_SCRIPT, GRAPH_ANIM, GRAPH_SHADER } GraphKind;

#define GRAPH_EXT      ".vcode"
#define ANIMGRAPH_EXT  ".animgraph"
#define SHADERGRAPH_EXT ".shadergraph"

#define GRAPH_MAX_PROPS 16
#define GRAPH_MAX_PINS  16

typedef struct { char key[24]; char value[96]; } GraphProp;

typedef struct {
    int       id;                       // unique in the graph, never reused
    char      type[48];                 // "event.update", "fn:Terrain.HeightAt" ...
    float     x, y;                     // where the editor draws it
    GraphProp props[GRAPH_MAX_PROPS];
    int       prop_count;
} GraphNode;

typedef struct {
    int       from; char from_pin[24];  // output pin of node 'from'
    int       to;   char to_pin[24];    // input pin of node 'to'
    GraphProp props[4];                 // animation graphs: when, fade, min_time
    int       prop_count;
} GraphLink;

typedef struct {
    char name[32];
    char type[12];                      // script: number, string, bool. animation: float, bool, trigger
    char value[48];                     // its starting value, as text
} GraphVar;

#define GRAPH_MAX_VARS 64

typedef struct Graph {
    GraphKind  kind;
    GraphNode *nodes;   int node_count, node_cap;
    GraphLink *links;   int link_count, link_cap;
    GraphVar   vars[GRAPH_MAX_VARS]; int var_count;
    int        next_id;
} Graph;

Graph *Graph_New(GraphKind kind);
void   Graph_Free(Graph *g);
// JSON text: Graph_ToJson returns malloc'd text (free it); Graph_FromJson is NULL (with the
// reason in err, may be NULL) if the text is not a graph.
char  *Graph_ToJson(const Graph *g);
Graph *Graph_FromJson(const char *json, GraphKind kind, char *err, size_t err_size);
Graph *Graph_Load(const char *path, char *err, size_t err_size);     // through vfs.h
bool   Graph_Save(const Graph *g, const char *path);
GraphKind Graph_KindOfPath(const char *path);                         // by extension

// ---------- Editing ----------

GraphNode *Graph_FindNode(const Graph *g, int id);
// A new node with the type's default properties; -1 if the type is unknown.
int    Graph_AddNode(Graph *g, const char *type, float x, float y);
void   Graph_RemoveNode(Graph *g, int id);                            // and its links
const char *Graph_Prop(const GraphNode *n, const char *key);         // "" if not set
void   Graph_SetProp(GraphNode *n, const char *key, const char *value);
const char *Graph_LinkProp(const GraphLink *l, const char *key);
void   Graph_SetLinkProp(GraphLink *l, const char *key, const char *value);
// Links an output pin to an input pin. False (and nothing changes) if the pins do not exist
// or their kinds do not fit. An input takes one link: an older one is replaced. A flow
// output has one link (script graphs).
bool   Graph_Connect(Graph *g, int from, const char *from_pin, int to, const char *to_pin);
void   Graph_Disconnect(Graph *g, int link_index);
// The link into a node's input pin (index), or -1.
int    Graph_LinkInto(const Graph *g, int to, const char *to_pin);
GraphVar *Graph_FindVar(Graph *g, const char *name);
GraphVar *Graph_AddVar(Graph *g, const char *name, const char *type, const char *value);
void   Graph_RemoveVar(Graph *g, const char *name);

// ---------- Node types ----------

// Pin kinds that go together: flow to flow, a 't' transition pin to another, any data to any data.
bool   Graph_PinsFit(char out_kind, char in_kind);

typedef struct {
    char name[24];
    char kind;               // '>' flow, n b s e 3 a data; animation graphs: 't' a transition pin
    bool output;
    char fallback[40];       // inputs: the Lua value used when nothing is linked ("0", "self.entity")
} GraphPin;

typedef struct {
    char      type[48];
    char      title[48];
    char      category[24];
    GraphPin  pins[GRAPH_MAX_PINS];  int pin_count;
    GraphProp props[GRAPH_MAX_PROPS]; int prop_count;     // properties with their default values
    bool      from_function;         // made from an engine function (EB_SCRIPT)
    bool      per_graph;             // a call of something the graph defines: the add menu lists those through Graph_UserDefAt
} GraphNodeDef;

// The description of a node type; false if there is none (a graph of a newer version).
bool   Graph_FindDef(GraphKind kind, const char *type, GraphNodeDef *out);
int    Graph_DefCount(GraphKind kind);                                  // for the add-node menu
bool   Graph_DefAt(GraphKind kind, int index, GraphNodeDef *out);
const GraphPin *Graph_DefPin(const GraphNodeDef *d, const char *name);

// The description of one node of this graph. Like Graph_FindDef, but for the nodes whose pins
// depend on what the graph holds or on the node's own properties (the pins are written in its
// text properties as "name:kind name:kind"):
//   func.define   "Function": name, params (its data outputs), returns
//   func.return   "Return": the returns of the graph's function (property `of`, or the only one)
//   func.call     "Call function": fn = a function's name
//   macro.entry   "Macro": name, inputs, outputs (data), exits (names of the flow exits, "then" if none)
//   macro.exit    "Macro exit": macro, exit (which flow exit it is), the macro's outputs as inputs
//   macro.call    "Use macro": macro = a macro's name
//   event.custom  "Custom event": name, params;  event.call "Call event": event = a custom event's name
//   struct.make / struct.break: fields
// A macro is drawn once and used many times: it is written out where it is used, so it may have
// several flow exits and may Wait. A function runs as a function: one flow out, and its values
// come back through Return. Nodes with an unknown name keep their properties' pins.
// The node that defines a function, macro or custom event (type func.define, macro.entry or event.custom) by name, NULL if there is none.
// An empty name finds the only one of its type.
const GraphNode *Graph_FindDefinition(const Graph *g, const char *definition_type, const char *name);
bool   Graph_NodeDef(const Graph *g, const GraphNode *n, GraphNodeDef *out);
// What the graph defines, for the add-node menu: kind 'f' functions, 'm' macros, 'e' custom
// events. index 0..; false past the end. title is "Call name" / "Use name"; the node is `type`
// with `prop`=`name`.
typedef struct { char type[24]; char prop[8]; char name[32]; char title[48]; } GraphUserDef;
bool   Graph_UserDefAt(const Graph *g, int index, GraphUserDef *out);
// A function, macro or custom event is renamed: the nodes that use it follow.
void   Graph_RenameUser(Graph *g, const char *definition_type, const char *old_name, const char *new_name);

// ---------- Copy and paste ----------

// The nodes `ids` with the links among them as JSON text (malloc'd; free it).
char  *Graph_CopyNodes(const Graph *g, const int *ids, int count);
// Adds what Graph_CopyNodes wrote, moved by (dx, dy) and with new ids (which go to new_ids, up to
// max). Returns how many nodes were added, 0 if the text is not a copy of nodes of this kind of graph.
int    Graph_PasteNodes(Graph *g, const char *json, float dx, float dy, int *new_ids, int max);

// ---------- Checking ----------

typedef struct { int node; char message[96]; } GraphIssue;
// What is broken in a visual script, before it runs: unknown nodes, wires to pins that are gone,
// calls to functions, macros and events that do not exist, names defined twice. One issue per
// node at most. Returns how many went to out (up to max).
int    Graph_Validate(const Graph *g, GraphIssue *out, int max);

// ---------- Compiling ----------

// For each line of the Lua text, the node it came from (0: none), to show a Lua error on
// the graph.
typedef struct { int *node; int count; } GraphLineMap;
void   Graph_FreeLineMap(GraphLineMap *m);
// The Lua module for a visual script (malloc'd, free it): a table with start, update, stop
// and the Method functions, as an entity script returns. NULL with a reason in err if the
// graph cannot be compiled (a loop in the data, an unknown node).
char  *Graph_CompileLua(const Graph *g, GraphLineMap *map, char *err, size_t err_size);
// With tracing on (the editor does this), compiled scripts count each flow node's runs in
// the Lua table GraphHits[<the .vcode file's path>][<node id>], for the editor to show what
// ran. Off by default: exported games carry no counting code. The line map has the same
// lines either way.
void   Graph_SetTrace(bool on);
// The shader file (docs/extension-points.md: a //@vertex and a //@fragment section) for a shader
// graph (malloc'd, free it), in GLSL or HLSL. NULL with a reason in err ("node 12: ...") if it cannot be made.
char  *Graph_CompileShader(const Graph *g, bool hlsl, char *err, size_t err_size);
// What the graph's "Material values" and "Texture" nodes say about the material's param0..3 and map0..3:
// the name to show, and what a new material starts with. used: a node reads it.
typedef struct {
    struct { bool used; char name[32]; float value[4]; } param[4];
    struct { bool used; char name[32]; char file[64]; } map[4];
} GraphShaderSlots;
void   Graph_ShaderSlots(const Graph *g, GraphShaderSlots *out);
// A .vcode file's compiled Lua (through vfs.h); what the script runtime loads.
char  *Graph_CompileFile(const char *path, char *err, size_t err_size);

#endif
