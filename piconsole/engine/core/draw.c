#include "draw.h"
#define GLYPH_WIDTH   5
#define GLYPH_HEIGHT   8
#define GLYPH_WIDTH_WITH_SPACING 6

extern const uint8_t glcd_font[];

static const uint8_t *glyph_for(char ch) {
    return &glcd_font[(unsigned char)ch * GLYPH_WIDTH];
}
static inline int compare_min(int a, int b) { return a < b ? a : b; }
static inline int compare_max(int a, int b) { return a > b ? a : b; }

void draw_clear(framebuffer_t *fb, uint16_t c) {
    for (int y = 0; y < fb->h; y++) {
        uint16_t *row = fb->data + (size_t)y * fb->stride;
        for (int x = 0; x < fb->w; x++) row[x] = c;
    }
}

void draw_rect(framebuffer_t *fb, uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t c) {
    //clip to framebuffer bounds
    int x0 = compare_max(x, 0);
    int y0 = compare_max(y, 0);
    int x1 = compare_min(x + w, fb->w);
    int y1 = compare_min(y + h, fb->h);
    for (int py = y0; py < y1; py++) {
        uint16_t *row = fb->data + (size_t)py * fb->stride;  // index with stride
        for (int px = x0; px < x1; px++) row[px] = c;
    }
}

void draw_text(framebuffer_t *fb, uint16_t x, uint16_t y, const char *s, uint16_t c) {
    int px0 = (int)x;
    for (const char *ch = s; *ch; ch++, px0 += GLYPH_WIDTH_WITH_SPACING) {
        const uint8_t *glyph = glyph_for(*ch);
        int gx0 = compare_max(px0, 0);
        int gx1 = compare_min(px0 + GLYPH_WIDTH, fb->w);
        int gy1 = compare_min((int)y + GLYPH_HEIGHT, fb->h);
        for (int col = gx0; col < gx1; col++) {
            uint8_t bits = glyph[col - px0];
            for (int row = compare_max((int)y, 0); row < gy1; row++) {
                if (bits & (1u << (row - (int)y)))
                    fb->data[(size_t)row * fb->stride + col] = c;
            }
        }
    }
}

void draw_shape(framebuffer_t *fb, const uint16_t *src, uint16_t sw, uint16_t sh,
               uint16_t dx, uint16_t dy, uint16_t key) {
    //clip to framebuffer bounds
    int x0 = compare_max(dx, 0); 
    int y0 = compare_max(dy, 0);
    int x1 = compare_min(dx + sw, fb->w);
    int y1 = compare_min(dy + sh, fb->h);
    for (int py = y0; py < y1; py++) {
        uint16_t       *drow = fb->data + (size_t)py * fb->stride;
        const uint16_t *srow = src + (size_t)(py - dy) * sw;   // matching source row
        for (int px = x0; px < x1; px++) {
            uint16_t p = srow[px - dx];
            if (key < 0 || (int)p != key) drow[px] = p;        // transparency
        }
    }
}