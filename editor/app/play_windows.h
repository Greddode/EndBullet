#ifndef EDITOR_PLAY_WINDOWS_H
#define EDITOR_PLAY_WINDOWS_H
// Play with several players: the editor hosts the game it plays, and the other players are
// windows of their own on this computer that join it (engine/network.h). They run the
// project as it is saved, without sound, and close when Play stops.
#include <stdbool.h>

#define PLAY_WINDOWS_MAX 7

// program: the game; project: its folder; port: the host's
bool PlayWindows_Open(int count, const char *program, const char *project, int port);
int  PlayWindows_Running(void);
void PlayWindows_Close(void);
#endif
