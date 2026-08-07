#include "abi.h"
#include "loop.h"
#include "loader.h"
#include "platform.h"
#include "draw.h"
#include "menu.h"
#include "st7789.h"

#include "pico/stdlib.h"
#include "pico/rand.h"
#include "hardware/gpio.h"
#include <stdio.h>

#define FB_W 240
#define FB_H 240

// Buttons on the Waveshare Pico-LCD-1.3: a 5-way joystick plus 4 user keys
// (A/B/X/Y). All pins idle high and are pulled to GND when pressed.
// https://www.waveshare.com/wiki/Pico-LCD-1.3
#define PIN_JOY_UP     2
#define PIN_JOY_CTRL   3
#define PIN_KEY_A     15
#define PIN_JOY_LEFT  16
#define PIN_KEY_B     17
#define PIN_JOY_DOWN  18
#define PIN_KEY_X     19
#define PIN_JOY_RIGHT 20
#define PIN_KEY_Y     21

static uint16_t game_pixels[FB_W * FB_H];
static bool     game_running = true;
static bool     game_home    = false;

static void buttons_init(void) {
    const uint pins[] = { PIN_JOY_UP, PIN_JOY_CTRL, PIN_KEY_A, PIN_JOY_LEFT,
                           PIN_KEY_B, PIN_JOY_DOWN, PIN_KEY_X, PIN_JOY_RIGHT, PIN_KEY_Y };
    for (unsigned i = 0; i < sizeof(pins) / sizeof(pins[0]); i++) {
        gpio_init(pins[i]);
        gpio_set_dir(pins[i], GPIO_IN);
        gpio_pull_up(pins[i]);
    }
}

uint32_t platform_now_microseconds(void) { return time_us_32(); }

uint32_t platform_poll_buttons(void) {
    uint32_t b = 0;
    // active low
    if (!gpio_get(PIN_JOY_LEFT))  b |= BTN_LEFT;
    if (!gpio_get(PIN_JOY_RIGHT)) b |= BTN_RIGHT;
    if (!gpio_get(PIN_JOY_UP))    b |= BTN_UP;
    if (!gpio_get(PIN_JOY_DOWN))  b |= BTN_DOWN;
    if (!gpio_get(PIN_JOY_CTRL))  b |= BTN_CENTER;
    if (!gpio_get(PIN_KEY_A))     b |= BTN_A;
    if (!gpio_get(PIN_KEY_B))     b |= BTN_B;
    if (!gpio_get(PIN_KEY_X))     b |= BTN_C;
    if (!gpio_get(PIN_KEY_Y))     b |= BTN_EXIT; // "Y" doubles as home/exit

    if (b & BTN_EXIT) { game_running = false; game_home = true; }
    return b;
}

void platform_show(const framebuffer_t *fb) { st7789_write_framebuffer(fb); }
bool platform_is_running(void) { return game_running; }
bool platform_home(void)       { return game_home; }

static uint32_t game_rng(void)          { return get_rand_32(); }
static uint32_t game_milis(void)        { return to_ms_since_boot(get_absolute_time()); }
static void     game_log(const char *m) { printf("[game] %s\n", m); }

int main(void) {
    stdio_init_all();
    buttons_init();
    st7789_init();

    framebuffer_t fb = { .data = game_pixels, .w = FB_W, .h = FB_H, .stride = FB_W };

    // Match function pointers to the ABI, so the game can call them without linking to the SDK directly.
    static engine_t engine = {
        .version = ABI_VERSION,
        .rng = game_rng,
        .milis = game_milis,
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

    loader_init();
    while (platform_is_running()) {
        int choice = menu_run(&fb);
        if (choice < 0) break;                   // player quit
        const game_t *g = loader_open_game_by_index(choice);
        if (!g) continue;                        // failed to load: back to menu
        game_home = false;
        core_run(g, &engine, &fb);
        loader_close();
    }
    loader_close();
    return 0;
}
