#ifndef CORE_LOADER_H
#define CORE_LOADER_H
#include "abi.h"

//Loads a game with a given name. 
//Platform-specific code
void loader_init(void);
int loader_game_count(void);
const char *loader_game_title(int i);
const game_t *loader_open_game_by_index(int i);     // load game i to play
const game_t *loader_open(const char *path);// load a specific file (direct/testing)
void loader_close(void);           // unload current game
#endif