#ifndef EDITOR_PLAY_PROCESS_H
#define EDITOR_PLAY_PROCESS_H
// Play for a project with compiled scripts (C++): the game runs as a program of its own, in its own window,
// so that a crash in a script ends the game and not the editor. What it prints comes into the editor's log.
//
// It is told what to do in its environment: EB_PROJECT, EB_SCENE and EB_PLAY (engine/project.h), EB_NETWORK.
#include <stdbool.h>

// program: the game. scene: a file that is played in place of the project's main scene, "" for none.
// players: above 1 it hosts, and the others open when it does (play_windows.h).
bool PlayProcess_Start(const char *program, const char *project, const char *scene, int players);
bool PlayProcess_Poll(void);                 // every frame; false once it has ended or none runs
void PlayProcess_Stop(void);
#endif
