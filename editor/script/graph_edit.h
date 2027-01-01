#ifndef EDITOR_GRAPH_EDIT_H
#define EDITOR_GRAPH_EDIT_H
// The graphs open in the editor (.vcode visual scripts, .animgraph animation graphs and .shadergraph shaders):
// their data (engine/graph.h), the view each has, saving, and undo. nk_graph.c draws them.
//
// Edits change doc->graph directly; GraphEdit_Commit then records what changed since the
// last commit as one undo step (the history keeps the graph's text before and after).
#include "engine/graph.h"
#include <stdbool.h>
#include <stddef.h>

#define GRAPH_DOCS_MAX 16
#define GRAPH_SELECT_MAX 128
#define GRAPH_BREAK_MAX 64

typedef struct {
    char    rel[256];                 // the file, relative to the project
    Graph  *graph;
    char   *committed;                // the text of the last committed state
    char   *saved;                    // the text last read or written
    float   pan_x, pan_y;             // the view
    int     selected[GRAPH_SELECT_MAX]; int selected_count;
    int     selected_link;            // index of the selected link, -1 for none
    GraphIssue issues[32]; int issue_count;   // broken nodes (Graph_Validate), marked on the canvas
    char    error[256];               // why a visual script or a shader does not compile ("" if it does)
    int     error_node;               // the node it points at (0: none)
    bool    shown;                    // has a tab
    float   zoom;                     // the view's scale (1: normal)
    int     breakpoints[GRAPH_BREAK_MAX]; int breakpoint_count;   // nodes Play pauses on (kept while the editor runs)
    char   *shader;                   // a shader graph's text as it is now...
    double  shader_at;                // ...when it last changed (0: the scene and the preview show it already)
} GraphDoc;

int       GraphEdit_Count(void);
GraphDoc *GraphEdit_At(int i);
int       GraphEdit_Find(const char *rel);
int       GraphEdit_Open(const char *rel);          // loads it if needed; -1 (logged) if it cannot
void      GraphEdit_Close(int i);                   // the tab closes; unsaved changes stay in memory for undo
void      GraphEdit_CloseAll(void);                 // the project closes
bool      GraphEdit_Modified(const GraphDoc *d);
bool      GraphEdit_AnyModified(void);
bool      GraphEdit_Save(GraphDoc *d);
bool      GraphEdit_SaveAll(void);
// Records the change since the last commit as one undo step (join: with the previous one
// of this graph, for a drag or typing). Checks that a visual script still compiles.
void      GraphEdit_Commit(GraphDoc *d, bool join);
void      GraphEdit_Recheck(GraphDoc *d);           // the compile check alone, and Graph_Validate
const char *GraphEdit_IssueAt(const GraphDoc *d, int node);   // why a node is marked broken, NULL if it is not
void      GraphEdit_WarnBeforePlay(void);           // Play starts: the open visual scripts that have broken nodes are named in the Log
void      GraphEdit_Paste(GraphDoc *d, float x, float y);       // what Ctrl+C put on the clipboard, at a place (graph coordinates)
void      GraphEdit_Copy(GraphDoc *d, bool cut);              // the selected nodes to the clipboard
// A new graph file (assets/graphs/GraphN.vcode AnimationN.animgraph or ShaderN.shadergraph), saved, with a starting
// node or two. rel gets its path.
bool      GraphEdit_New(GraphKind kind, char *rel, size_t size);
// Once a frame, before anything is drawn: changed shader graphs show in the preview and the scene before they are saved
void      GraphEdit_ShowShaders(void);
// Writes the visual script's Lua next to it (Name.vcode -> Name.lua) for reading or for
// leaving the graph behind. rel gets the .lua's path.
bool      GraphEdit_ExportLua(GraphDoc *d, char *rel, size_t size);
void      GraphEdit_Moved(const char *from, const char *to);   // a file or folder renamed in the project
void      GraphEdit_Poll(void);                     // once in a while: files changed outside are read again

// Selection
bool      GraphEdit_IsSelected(const GraphDoc *d, int node);
void      GraphEdit_Select(GraphDoc *d, int node, bool add);   // node 0: clears
void      GraphEdit_DeleteSelected(GraphDoc *d);

// Breakpoints: Play pauses after the frame in which a marked node ran, and the Graph panel
// shows the values at that node. (A visual script runs as Lua, so the rest of that frame has
// run by the time Play pauses.)
bool      GraphEdit_HasBreakpoint(const GraphDoc *d, int node);
void      GraphEdit_ToggleBreakpoint(GraphDoc *d, int node);
typedef struct { char rel[256]; int node; int count; char name[32][32]; char value[32][64]; bool is_var[32]; } GraphBreak;
const GraphBreak *GraphEdit_Break(void);                // the node Play stopped on; NULL when not stopped at one
void      GraphEdit_ClearBreak(void);
// Called by Play around each update: the first hands the marked nodes to the scripts; the
// second looks for one that ran, shows its graph, and pauses Play (true when it did).
struct ScriptVM;
void      GraphEdit_SyncBreakpoints(struct ScriptVM *vm);
bool      GraphEdit_PollBreak(struct ScriptVM *vm);

// Opens the graph in the Graph panel (nk_graph.c)
bool      NkGraph_Open(const char *rel);
#endif
