#ifndef HAPPY_LIST_H
#define HAPPY_LIST_H

#include <stddef.h>

// The slot that leaving the game saves to. The game's own menu has 0 to 5.
#define HAPPY_CONTINUE_SLOT 8

// doom-<kind> --list: tells the launcher what there is to play
int happy_list(void);
// where a game file's saves and settings are, inside of the plugin's data folder
void happy_game_folder(char *to, size_t size, const char *data, const char *file);

#endif
