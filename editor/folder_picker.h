#ifndef EDITOR_FOLDER_PICKER_H
#define EDITOR_FOLDER_PICKER_H
#include <stdbool.h>
#include <stddef.h>

// A small folder browser drawn over the editor (raygui has no file dialogs). Open it with
// the text field it fills; Select writes the chosen folder there and closes it.
void FolderPicker_Open(const char *title, char *target, size_t cap);
bool FolderPicker_IsOpen(void);
void FolderPicker_Draw(void);        // each frame, last (it is on top); does nothing when closed

#endif
