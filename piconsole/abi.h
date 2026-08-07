#ifndef ABI_H
#define ABI_H

#include <stdint.h>
#include <stddef.h>

#define ABI_VERSION 1
 
enum {
    BTN_LEFT   = 1u << 0,
    BTN_RIGHT  = 1u << 1,
    BTN_UP     = 1u << 2,
    BTN_DOWN   = 1u << 3,
    BTN_CENTER = 1u << 4,
    BTN_A      = 1u << 5,
    BTN_B      = 1u << 6,
    BTN_C      = 1u << 7,
    BTN_EXIT      = 1u << 8,
};

typedef struct
{
    uint16_t *data; //pixel data in RGB565 format
    uint16_t w, h;
    uint16_t stride; //number of pixels per row, used for indexing: data[y * stride + x] = pixel at (x,y)
} framebuffer_t;

typedef struct
{
    uint32_t held;
    uint32_t pressed;
    uint32_t released;
} input_t;


typedef struct engine 
{
    uint32_t version;

    //So there's no need for dependencies in the binary
    uint32_t (*rng)(void);
    uint32_t (*milis)(void); //returns milliseconds since boot
    void (*log)(const char *msg);

    //Saving/reading game state
    size_t (*memory_save)(const void *data, size_t size);
    size_t (*memory_load)(void *data, size_t size);

    //Draw helpers in case the game doesn't want to use the framebuffer directly
    void (*draw_clear)(framebuffer_t *fb, uint16_t color);
    void (*draw_rect)(framebuffer_t *fb, uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);
    void (*draw_text)(framebuffer_t *fb, uint16_t x, uint16_t y, const char *text, uint16_t color);
    void (*draw_shape)(framebuffer_t *fb, const uint16_t *src, uint16_t sw, uint16_t sh,
                       uint16_t dx, uint16_t dy, uint16_t key);
    //Big pile of memory reserved ahead
    void* memory_pool;
    size_t memory_pool_size;
} engine_t;

typedef struct game
{
    uint32_t version;
    const char *name;
    uint16_t width, height; //expected width and height of the framebuffer, for scaling purposes
    void (*init)(const engine_t *engine);
    void (*update)(const input_t *input);
    void (*draw)(framebuffer_t *fb);
    void (*destroy)(void);
} game_t;

const game_t *get_game(void);

#endif // ABI_H