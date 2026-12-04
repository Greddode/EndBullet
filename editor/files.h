#ifndef FILES_H
#define FILES_H
// The Files panel's model, shared by its views (file_panel.c on raygui, nk_files.c on
// Nuklear): the project folder as a list of rows, the selection, and the file operations.
// An asset moves with its .meta, so its GUID and every reference to it survive. Meta files,
// the import cache, build folders and names starting with '.' are not listed.
#include <stdbool.h>
#include <stddef.h>
#include <raylib.h>

typedef struct {
    char *rel;                 // relative to the project, '/' separated
    int   depth;
    bool  folder;
} FileItem;

void            Files_Update(void);                 // each frame: lists the folder again when due
void            Files_Refresh(void);                // files changed: list them at the next update
int             Files_Count(void);
const FileItem *Files_At(int i);
const char     *Files_Selected(void);               // "" for none
void            Files_Select(const char *rel);
bool            Files_IsOpen(const char *rel);
void            Files_SetOpen(const char *rel, bool open);

// A three-letter tag for the file's kind ("" for none) and its colour
const char *Files_Tag(const char *rel, bool folder, Color *color);
bool        Files_HasError(const char *rel);        // its import failed or it misses files
bool        Files_Placeable(const char *rel);       // a model or prefab
void        Files_Info(char *out, size_t size, bool *error);   // about the selection

// Double-click: opens or closes a folder, places a model or prefab, opens anything else
// with the system's program
void Files_Activate(const char *rel);
void Files_Place(const char *rel, Vector3 at);
void Files_Rename(const char *new_name);            // the selection
void Files_Delete(void);                            // the selection, folders with everything in them
bool Files_NewFolder(void);                         // next to (or in) the selection; then selected
#endif
