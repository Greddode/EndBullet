#ifndef RL_INTERNAL_H
#define RL_INTERNAL_H
// Shared by the raylib compatibility layer's files (see ../README.md).
#include "raylib.h"

#define TRACELOG(level, ...) TraceLog(level, __VA_ARGS__)
#define MAX_FILEPATH_LENGTH 4096

static inline char tolower_ascii(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }

#endif
