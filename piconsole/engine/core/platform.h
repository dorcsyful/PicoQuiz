#ifndef CORE_PLATFORM_H
#define CORE_PLATFORM_H
#include "abi.h"
#include <stdbool.h>

uint32_t platform_now_microseconds(void);
uint32_t platform_poll_buttons(void);    //scans buttons and returns a bitmask of which are pressed
void platform_show(const framebuffer_t *fb);  //display the framebuffer on the screen
bool platform_is_running(void);
bool platform_home(void);
#endif