#include "loader.h"
#include "generated_games.h"

//Can't read folder like Linux so statically linked

void loader_init(void) {}
int loader_game_count(void) { return GENERATED_GAMES_COUNT; }

const char *loader_game_title(int i) {
    if (i < 0 || i >= GENERATED_GAMES_COUNT) return "";
    const game_t *g = GENERATED_GAMES[i]();
    return g ? g->name : "";
}

const game_t *loader_open(const char *path) {
    (void)path; // no filesystem here; games are selected by index
    return NULL;
}

const game_t *loader_open_game_by_index(int i) {
    if (i < 0 || i >= GENERATED_GAMES_COUNT) return NULL;
    const game_t *g = GENERATED_GAMES[i]();
    if (!g || g->version != ABI_VERSION) return NULL;
    return g;
}

void loader_close(void) {}
