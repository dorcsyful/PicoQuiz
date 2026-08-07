#ifndef CORE_DRAW_H
#define CORE_DRAW_H
#include "abi.h"

// Signatures match abi.h
void draw_clear(framebuffer_t *fb, uint16_t c);
void draw_rect (framebuffer_t *fb, uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t c);
void draw_text (framebuffer_t *fb, uint16_t x, uint16_t y, const char *s, uint16_t c);
void draw_shape (framebuffer_t *fb, const uint16_t *src, uint16_t sw, uint16_t sh,
                uint16_t dx, uint16_t dy, uint16_t key);

#endif