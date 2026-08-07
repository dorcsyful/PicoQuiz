//headless validator for one candidate cartridge.
//
// Built by agent.py together with ONE candidate game + core's draw/input, under
// -fsanitize=address,undefined. It is, in effect, a third platform target: it
// reuses core unchanged and supplies fake services (fixed clock, seeded input),
// which is only possible because core is platform-independent and update() is a
// pure function of state + input.
//
// It proves: the cartridge compiles against the real ABI, conforms to the ABI
// contract statically, and survives N frames of fuzzed input with no
// sanitizer-detected memory error, UB, or hang. It does NOT prove the game is
// correct or fun — only that it is safe and well-formed. See agent.py notes.
//
//   ./runner <seed> <frames>   -> prints "PASS ..." and exits 0, or
//                                 "FAIL <reason>" (exit 2), or aborts via sanitizer.

#include "abi.h"
#include "draw.h"      // core's clear/rect/blit/text — the real draw code
#include "input.h"     // core's edge detection
#include <stdio.h>
#include <stdlib.h>

#define FB_W 240
#define FB_H 240

// ---- fake console services -------------------------------------------------
static uint32_t g_clk = 0;
static uint32_t v_millis(void) { return g_clk; }
static uint32_t v_rand(void)   { return (uint32_t)rand(); }
static void     v_log(const char *m) { (void)m; }   // swallow; not under test

// ---- deterministic input fuzz ----------------------------------------------
// Not smart play — breadth, not skill. The goal is to push the game through many
// state transitions so a crash or out-of-bounds surfaces, reproducibly per seed.
static uint32_t fuzz(uint32_t *s) {
    uint32_t x = *s;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;   // xorshift32
    *s = x;
    uint32_t b = 0;
    switch (x & 7) {                            // at most one direction per frame
        case 0: b |= BTN_LEFT;  break;
        case 1: b |= BTN_RIGHT; break;
        case 2: b |= BTN_UP;    break;
        case 3: b |= BTN_DOWN;  break;
        default: break;                         // often no direction
    }
    if (x & 0x0100) b |= BTN_A;
    if (x & 0x0200) b |= BTN_CENTER;
    return b;
}

int main(int argc, char **argv) {
    uint32_t seed   = argc > 1 ? (uint32_t)strtoul(argv[1], 0, 10) : 1u;
    int      frames = argc > 2 ? atoi(argv[2]) : 6000;   // ~100s at 60Hz
    if (seed == 0) seed = 1;

    const game_t *g = get_game();

    // ---- static ABI conformance --------------------------------------------
    if (!g)                                      { printf("FAIL get_game\n");        return 2; }
    if (g->version != ABI_VERSION)   { printf("FAIL abi_version %u\n", g->version); return 2; }
    if (!g->name)                               { printf("FAIL name_null\n");             return 2; }
    if (!g->init || !g->update || !g->draw || !g->destroy)
                                                 { printf("FAIL null_callback\n");          return 2; }
    if (g->width == 0 || g->height == 0 || g->width > FB_W || g->height > FB_H)
                                                 { printf("FAIL frame size %ux%u\n", g->width, g->height); return 2; }

    // ---- real core draw code + fake services -------------------------------
    // pix[] is a global, so ASan wraps it in redzones: a raw out-of-bounds write
    // to fb->pixels by the game lands in a redzone and aborts with a report.
    static uint16_t pix[FB_W * FB_H];
    framebuffer_t fb = { pix, FB_W, FB_H, FB_W };
    engine_t con = {
        .version = ABI_VERSION,
        .milis = v_millis, .rng = v_rand, .log = v_log,
        .draw_clear = draw_clear, .draw_rect = draw_rect, .draw_shape = draw_shape, .draw_text = draw_text,
    };

    input_data_t trk;
    input_data_init(&trk);
    input_t in = {0};
    uint32_t rng = seed;

    g->init(&con);
    for (int f = 0; f < frames; f++) {
        g_clk += 16;                             // advance the fake ~60Hz clock
        uint32_t raw = fuzz(&rng);
        input_update(&trk, raw, &in);            // core's edge detection, same as live
        g->update(&in);
        g->draw(&fb);                          // exercise the draw path every frame
    }
    g->destroy();

    printf("PASS %d frames seed %u\n", frames, seed);
    return 0;
}