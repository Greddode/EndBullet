#ifndef EDITOR_TIMELINE_EDIT_H
#define EDITOR_TIMELINE_EDIT_H
// The timeline open in the editor (a .timeline file, engine/timeline.h): its data, the view,
// saving, undo, and the preview. nk_timeline.c draws it.
//
// Edits change doc->tl directly; TimelineEdit_Commit records what changed since the last
// commit as one undo step (the history keeps the file's text before and after).
//
// The preview sets the edited scene to the playhead's time (Timeline_Preview) and puts it back
// (Timeline_Restore) when the playhead moves again, the panel is hidden, the scene is saved or
// Play starts, so the scene file never holds what a timeline did to it.
#include "engine/timeline.h"
#include <stdbool.h>
#include <stddef.h>

typedef struct {
    char   rel[256];             // the file, relative to the project
    Timeline *tl;
    char  *committed;            // the text of the last committed state
    char  *saved;                // the text last read or written
    float  time;                 // the playhead
    bool   playing;              // the playhead runs
    bool   preview;              // the scene shows the playhead's moment
    bool   record;               // changing an animated property in the scene sets a key at the playhead
    float  scroll, scale;        // the view: seconds at the left edge, pixels per second
    int    track, key;           // selected (-1: none)
} TimelineDoc;

TimelineDoc *TimelineEdit_Doc(void);                // the open one, NULL if none
bool  TimelineEdit_Open(const char *rel);           // saves the open one first; false (logged) if it cannot
void  TimelineEdit_CloseAll(void);                  // the project closes
bool  TimelineEdit_Modified(void);
bool  TimelineEdit_Save(void);                      // true if there was nothing to save
// A new file (assets/timelines/TimelineN.timeline), saved; rel gets its path
bool  TimelineEdit_New(char *rel, size_t size);
void  TimelineEdit_Moved(const char *from, const char *to);   // a file or folder renamed in the project

void  TimelineEdit_Commit(bool join);               // records the change as an undo step (join: with the last, for a drag)
void  TimelineEdit_Touch(void);                     // the panel was drawn this frame
void  TimelineEdit_Frame(float dt);                 // each frame: the playhead runs, the preview follows it
void  TimelineEdit_ClearPreview(void);              // the scene as it was (before saving it, playing it, closing it)
void  TimelineEdit_Reapply(void);                   // the preview again, after an edit or a new time
// The entity whose Timeline plays this file (the selected one if it does), ENTITY_NULL if none
Entity TimelineEdit_Owner(void);
bool  TimelineEdit_AddProperty(const char *target, const char *component, const char *field);   // a new track; false if the field cannot be animated
void  TimelineEdit_AddKeyAtPlayhead(void);          // on the selected track, from the scene's value for a property track
void  TimelineEdit_DeleteKey(void);
void  TimelineEdit_DeleteTrack(void);

#endif
