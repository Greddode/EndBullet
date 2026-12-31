#ifndef EDITOR_STORE_WINDOW_H
#define EDITOR_STORE_WINDOW_H
// The Plugin Store opens in a window of its own: a second ebeditor process started with --store (a program has one window, so
// the store is a program too). The two share no memory: what the store installs lands in the plugin folder
// (engine/pluginstore.h), and the editor notices it there (StoreWindow_Poll).
#include <stdbool.h>

// Starts the store window, with the plugin of this id selected ("" or NULL: none). False: it could not be started.
bool PluginStoreWindow_Open(const char *select_id);
// Each frame of the editor: has something been installed or removed since the last time? Then the script runtimes are looked
// for again, so a language installed in the store works without a restart.
void PluginStoreWindow_Poll(void);
#endif
