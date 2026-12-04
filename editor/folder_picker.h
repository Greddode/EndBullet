#ifndef EDITOR_FOLDER_PICKER_H
#define EDITOR_FOLDER_PICKER_H
#include <stdbool.h>
#include <stddef.h>

// A small folder browser drawn over the editor (neither raygui nor Nuklear has file dialogs). Open it with
// the text field it fills; Select writes the chosen folder there and closes it.
void FolderPicker_Open(const char *title, char *target, size_t cap);
bool FolderPicker_IsOpen(void);
void FolderPicker_Draw(void);        // each frame, last (it is on top); does nothing when closed

// For other views of it (nk_start.c): the folder shown, its subfolders, and moving about
const char *FolderPicker_Title(void);
const char *FolderPicker_Current(void);
int  FolderPicker_Count(void);
const char *FolderPicker_Name(int i);
bool FolderPicker_IsProject(int i);  // holds a project.json
void FolderPicker_Enter(int i);
void FolderPicker_Up(void);
void FolderPicker_Home(void);
void FolderPicker_Close(bool select);  // select: the shown folder goes into the text field

#endif
