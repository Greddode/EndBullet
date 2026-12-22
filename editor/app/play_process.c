#include "app/play_process.h"
#include "app/child_process.h"
#include "app/play_windows.h"
#include "engine/log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static ChildProcess *game;
static char          game_program[1200], game_project[1024];
static int           waiting_players;

static void set_variable(const char *name, const char *value) {        // NULL: none
#ifdef _WIN32
    char text[2048];
    snprintf(text, sizeof text, "%s=%s", name, value ? value : "");
    _putenv(text);
#else
    if (value) setenv(name, value, 1);
    else unsetenv(name);
#endif
}

static void take_line(void *user, const char *line) {
    (void)user;
    if (strncmp(line, "[ERROR] ", 8) == 0) Log_Error("%s", line + 8);
    else if (strncmp(line, "[WARNING] ", 10) == 0) Log_Warning("%s", line + 10);
    else if (strncmp(line, "[INFO] ", 7) == 0) Log_Info("%s", line + 7);
    else Log_Info("%s", line);
    static const char hosting[] = "Network: hosting on UDP port ";
    const char *port = waiting_players ? strstr(line, hosting) : NULL;
    if (!port) return;
    int count = waiting_players;
    waiting_players = 0;
    PlayWindows_Open(count, game_program, game_project, atoi(port + sizeof hosting - 1));
}

bool PlayProcess_Start(const char *program, const char *project, const char *scene, int players) {
    PlayProcess_Stop();
    snprintf(game_program, sizeof game_program, "%s", program);
    snprintf(game_project, sizeof game_project, "%s", project);
    waiting_players = players > 1 ? players - 1 : 0;
    set_variable("EB_PROJECT", project);
    set_variable("EB_PLAY", "1");
    if (scene[0]) set_variable("EB_SCENE", scene);
    if (players > 1) { set_variable("EB_NETWORK", "host"); set_variable("EB_NETWORK_NAME", "Player 1"); }
    game = ChildProcess_Program(program, NULL, take_line, NULL);
    static const char *const names[] = { "EB_PROJECT", "EB_PLAY", "EB_SCENE", "EB_NETWORK", "EB_NETWORK_NAME" };
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) set_variable(names[i], NULL);
    return game != NULL;
}

bool PlayProcess_Poll(void) {
    int code = 0;
    if (!game) return false;
    if (ChildProcess_Poll(game, &code)) return true;
    ChildProcess_Close(game);
    game = NULL;
    PlayWindows_Close();
    if (code == 0) Log_Info("The game was closed");
#ifdef _WIN32
    else if (code < 0) Log_Error("The game crashed (0x%08X). What it wrote last is above", (unsigned)code);
#else
    else if (code < 0) Log_Error("The game crashed (signal %d). What it wrote last is above", -code);
#endif
    else Log_Error("The game ended with an error (%d)", code);
    return false;
}

void PlayProcess_Stop(void) {
    if (!game) return;
    ChildProcess_Close(game);
    game = NULL;
    waiting_players = 0;
    PlayWindows_Close();
}
