#ifndef CORE_MENU_H
#define CORE_MENU_H
#include "abi.h"
 
// Runs the menu, allowing the player to select a game. Returns the chosen game index (pass to loader_open_index), or -1 to quit.
int menu_run(framebuffer_t *fb);
 
#endif
 
