#define _POSIX_C_SOURCE 200809L

#include "abi.h"
#include "loop.h"
#include "loader.h"
#include "platform.h"
#include "draw.h"
#include "menu.h"
#include <SDL2/SDL.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define FB_W 240
#define FB_H 240
#define SCALE 3

//Simple SDL platform renderer for the framebuffer, with a fixed size and scale

static SDL_Window   *game_win;
static SDL_Renderer *game_ren;
static SDL_Texture  *game_tex;
static uint16_t      game_pixels[FB_W * FB_H];
static bool          game_running = true;
static bool          game_quit = false;
static bool          game_home = false;

 bool platform_home(void)
 {
    return game_home;
 }

uint32_t platform_now_microseconds(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000000 + ts.tv_nsec / 1000);
}
uint32_t platform_poll_buttons(void)
{
    const Uint8 *k = SDL_GetKeyboardState(NULL);
    uint32_t b = 0;
    // map keys to button bits. bit layout is your console's convention.
    if (k[SDL_SCANCODE_LEFT])  b |= BTN_LEFT;
    if (k[SDL_SCANCODE_RIGHT]) b |= BTN_RIGHT;
    if (k[SDL_SCANCODE_UP])    b |= BTN_UP;
    if (k[SDL_SCANCODE_DOWN])  b |= BTN_DOWN;
    if (k[SDL_SCANCODE_SPACE]) b |= BTN_CENTER; // "Select"
    if (k[SDL_SCANCODE_A])     b |= BTN_A;   // "A"
    if (k[SDL_SCANCODE_B])     b |= BTN_B;   // "B"
    if (k[SDL_SCANCODE_C])     b |= BTN_C;   // "C"
    if (k[SDL_SCANCODE_D])     b |= BTN_EXIT;   // "D"
    
    return b;
}
void platform_show(const framebuffer_t *fb)
{
    SDL_UpdateTexture(game_tex, NULL, fb->data, fb->stride * sizeof(uint16_t));
    SDL_RenderClear(game_ren);
    SDL_RenderCopy(game_ren, game_tex, NULL, NULL);
    SDL_RenderPresent(game_ren);
}

bool platform_is_running(void)
{
    SDL_Event e;
    while (SDL_PollEvent(&e))
        if (e.type == SDL_QUIT) game_running = false;
        if(e.type == SDL_KEYDOWN && e.key.keysym.sym == SDL_SCANCODE_D) {
            game_running = false;
            game_home = true;
        };
    return game_running;
}

static uint32_t convert_to_milliseconds(void) { return platform_now_microseconds() / 1000u; }
static uint32_t game_rng(void)   { return (uint32_t)rand(); }
static void     game_log(const char *m) { fprintf(stderr, "[game] %s\n", m); }

int main(int argc,char *argv[])
{
    SDL_Init(SDL_INIT_VIDEO);
    game_win = SDL_CreateWindow("Pico console", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, FB_W * SCALE, FB_H * SCALE, 0);
    game_ren = SDL_CreateRenderer(game_win, -1, SDL_RENDERER_ACCELERATED);
    game_tex = SDL_CreateTexture(game_ren, SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STREAMING, FB_W, FB_H);

    framebuffer_t fb = { .data = game_pixels, .w = FB_W, .h = FB_H, .stride = FB_W };

    //Match function pointers to the ABI, so the game can call them without linking to SDL or other platform code
    static engine_t engine = {
        .version = ABI_VERSION,
        .rng = game_rng,
        .milis = convert_to_milliseconds,
        .log = game_log,
        .memory_save = NULL, // not implemented
        .memory_load = NULL, // not implemented
        .draw_clear = draw_clear,
        .draw_rect = draw_rect,
        .draw_text = draw_text,
        .draw_shape = draw_shape,
        .memory_pool = NULL, // not implemented
        .memory_pool_size = 0
    };

    if (argc >= 2) { //names a specific game file to load and run, skipping the menu
        const game_t *g = loader_open(argv[1]);
        if (g) { core_run(g, &engine, &fb); loader_close(); }
    } else {                                         // menu mode
        loader_init();                               // scan for games
        while (platform_is_running()) {
            int choice = menu_run(&fb);
            if (choice < 0) break;                   // player quit
            const game_t *g = loader_open_game_by_index(choice);
            if (!g) continue;                        // failed to load: back to menu
            game_home = false;
            core_run(g, &engine, &fb);
            loader_close();
        }
    }
    loader_close();
    SDL_DestroyTexture(game_tex);
    SDL_DestroyRenderer(game_ren);
    SDL_DestroyWindow(game_win);
    SDL_Quit();
    return 0;
}