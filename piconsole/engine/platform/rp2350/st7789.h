#ifndef RP2350_ST7789_H
#define RP2350_ST7789_H
#include "abi.h"

// Driver for the ST7789VW panel on the Waveshare Pico-LCD-1.3
// (https://www.waveshare.com/wiki/Pico-LCD-1.3). Not part of the ABI —
// platform.c's platform_show() is the only caller.

void st7789_init(void);
void st7789_write_framebuffer(const framebuffer_t *fb);

#endif
