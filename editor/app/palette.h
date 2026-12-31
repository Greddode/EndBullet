#ifndef EDITOR_PALETTE_H
#define EDITOR_PALETTE_H
// The command palette's search: which actions match what was typed, best first.
// Typed letters must appear in the label in order, not next to each other ("ndup" finds
// "Duplicate entity"); runs of letters, and letters that start a word, count for more.
// Knows nothing of the window, so it can be tested on its own.
#include <stddef.h>

// How well query matches text: below 0 for no match, higher is better. An empty query matches everything with 0.
int Palette_Score(const char *query, const char *text);
// The ids of the actions that can run now and match query, best first (ties keep their registered order). Returns how many were put in ids.
int Palette_Search(const char *query, const char **ids, int max);
#endif
