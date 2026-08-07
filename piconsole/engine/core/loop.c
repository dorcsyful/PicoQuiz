#include "loop.h"
#include "input.h"
#include "platform.h"

#define TICK_IN_MICROSECONDS   (1000000u / TICK_HZ)   // exact microsecond period per tick
#define MAX_STEPS 5                            // catch-up cap (spiral-of-death guard)

void core_run(const game_t *game, const engine_t *engine, framebuffer_t *fb) {
    input_data_t input_data;
    input_data_init(&input_data);
    input_t in = {0};

    game->init(engine);

    uint32_t prev = platform_now_microseconds();
    uint32_t acc  = 0;

    while (platform_is_running() && !platform_home()) {
        uint32_t now = platform_now_microseconds();
        uint32_t delta = now - prev;
        prev = now;
        acc += delta;

        int steps = 0;
        while (acc >= TICK_IN_MICROSECONDS && steps < MAX_STEPS) {
            uint32_t raw = platform_poll_buttons();
            input_update(&input_data, raw, &in);
            game->update(&in);
            acc  -= TICK_IN_MICROSECONDS;
            steps++;
        }
        if (steps == MAX_STEPS) acc = 0;
            if(in.pressed & BTN_EXIT) break;

        game->draw(fb);
        platform_show(fb);
    }

    game->destroy();
}