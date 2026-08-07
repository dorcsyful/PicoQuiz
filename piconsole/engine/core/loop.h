#ifndef CORE_LOOP_H
#define CORE_LOOP_H
#include "abi.h"

#ifndef TICK_HZ
#define TICK_HZ 60          // fixed update rate; override per build if needed
#endif

// Runs the whole game lifecycle
// Returns when platform_running() goes false.
void core_run(const game_t *game, const engine_t *engine,
              framebuffer_t *fb);

#endif