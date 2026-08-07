// invaders.c — a cartridge for the gameconsole ABI.
// Includes ONLY abi.h + string.h (memset). No malloc. update() is a
// deterministic function of (state, input); PRNG is seeded once in init()
// from console->milis(), matching the fixed-timestep validator's replay.

#include "abi.h"
#include <string.h>   // memset

// ---- screen -----------------------------------------------------------
#define SCREEN_W   240
#define SCREEN_H   240
#define HUD_H      16

// ---- alien grid ---------------------------------------------------------
#define ALIEN_ROWS   5
#define ALIEN_COLS   8
#define ALIEN_W      16
#define ALIEN_H      8
#define ALIEN_SP_X   24
#define ALIEN_SP_Y   16
#define ALIEN_BASE_X ((SCREEN_W - ALIEN_COLS * ALIEN_SP_X) / 2)
#define ALIEN_BASE_Y (HUD_H + 8)
#define ALIEN_MOVE_INTERVAL_BASE 30
#define ALIEN_MOVE_INTERVAL_MIN  8

// ---- player ---------------------------------------------------------------
#define PLAYER_W   16
#define PLAYER_H   6
#define PLAYER_Y   (SCREEN_H - PLAYER_H - 4)
#define PLAYER_MOVE_INTERVAL 2   // 1px per 2 ticks
#define PLAYER_LIVES_START   3
#define PLAYER_INVINCIBLE_TICKS 60

// ---- bullets / bombs --------------------------------------------------
#define MAX_BULLETS   4
#define BULLET_W      2
#define BULLET_H      6

#define MAX_BOMBS     2
#define BOMB_W        2
#define BOMB_H        6
#define BOMB_MOVE_INTERVAL 3     // 1px per 3 ticks
#define BOMB_SPAWN_INTERVAL 120

#define SCORE_PER_ALIEN 10

// ---- colors (RGB565) -------------------------------------------------
#define RGB565(r,g,b) ((uint16_t)((((r)&0xF8)<<8)|(((g)&0xFC)<<3)|((b)>>3)))
#define C_BG      RGB565(10,10,18)
#define C_GRID    RGB565(30,30,44)
#define C_HUD     RGB565(230,230,240)
#define C_DIM     RGB565(120,120,150)
#define C_PLAYER  RGB565(60,200,255)
#define C_PLAYER_INV RGB565(120,140,160)
#define C_BULLET  RGB565(255,255,120)
#define C_BOMB    RGB565(255,90,60)
#define C_ALIEN   RGB565(90,220,110)
#define C_GAMEOVER RGB565(230,60,50)

typedef enum { MODE_PLAYING, MODE_GAMEOVER } mode_t;

typedef struct { int active, x, y; } bullet_t;
typedef struct { int active, x, y, accum; } bomb_t;

typedef struct {
    // aliens
    uint8_t alive[ALIEN_ROWS][ALIEN_COLS];
    int block_x, block_y;
    int dir;                 // +1 right, -1 left
    int move_accum;
    int move_interval;
    int total_kills;
    int wave_index;

    // player
    int player_x;
    int player_move_accum;
    int lives;
    int invincible_timer;

    // weapons
    bullet_t bullets[MAX_BULLETS];
    bomb_t   bombs[MAX_BOMBS];
    int bomb_spawn_timer;

    int score;
    uint32_t frame;
    uint32_t rng;
    mode_t mode;
} inv_t;

static inv_t st;
static const engine_t *con;

// ---- prng ---------------------------------------------------------------
static uint32_t rng_next(void) {
    uint32_t x = st.rng;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    st.rng = x;
    return x;
}

// ---- helpers --------------------------------------------------------------
static int overlap(int ax, int ay, int aw, int ah, int bx, int by, int bw, int bh) {
    return ax < bx + bw && ax + aw > bx && ay < by + bh && ay + ah > by;
}

static int alien_x(int col) { return st.block_x + col * ALIEN_SP_X; }
static int alien_y(int row) { return st.block_y + row * ALIEN_SP_Y; }

static int max_block_y_base(void) {
    // bottom row must stay at least 2 row-heights above the player
    return PLAYER_Y - 2 * ALIEN_SP_Y - (ALIEN_ROWS - 1) * ALIEN_SP_Y - ALIEN_H;
}

static void fill_grid(void) {
    for (int r = 0; r < ALIEN_ROWS; r++)
        for (int c = 0; c < ALIEN_COLS; c++)
            st.alive[r][c] = 1;
}

static void start_wave(int first) {
    fill_grid();
    st.block_x = ALIEN_BASE_X;
    int by = ALIEN_BASE_Y + st.wave_index * ALIEN_SP_Y;
    int cap = max_block_y_base();
    if (by > cap) by = cap;
    if (by < ALIEN_BASE_Y) by = ALIEN_BASE_Y;
    st.block_y = by;
    st.dir = 1;
    st.move_accum = 0;
    if (!first) st.wave_index++;
    for (int i = 0; i < MAX_BULLETS; i++) st.bullets[i].active = 0;
    for (int i = 0; i < MAX_BOMBS; i++) st.bombs[i].active = 0;
    st.bomb_spawn_timer = 0;
}

static void reset_player(void) {
    st.player_x = (SCREEN_W - PLAYER_W) / 2;
    st.player_move_accum = 0;
}

static void reset_game(void) {
    st.lives = PLAYER_LIVES_START;
    st.score = 0;
    st.total_kills = 0;
    st.wave_index = 0;
    st.move_interval = ALIEN_MOVE_INTERVAL_BASE;
    st.invincible_timer = 0;
    reset_player();
    start_wave(1);
    st.mode = MODE_PLAYING;
}

// ---- ABI: init / update / render / teardown --------------------------------
static void s_init(const engine_t *engine) {
    con = engine;
    st.rng = (con->milis() | 1u);
    reset_game();
}

static void s_update(const input_t *in) {
    st.frame++;

    if (st.mode == MODE_GAMEOVER) {
        if (in->pressed & BTN_A) reset_game();
        return;
    }

    if (st.invincible_timer > 0) st.invincible_timer--;

    // --- player movement ---
    int dx = 0;
    if (in->held & BTN_LEFT)  dx -= 1;
    if (in->held & BTN_RIGHT) dx += 1;
    if (dx != 0) {
        if (++st.player_move_accum >= PLAYER_MOVE_INTERVAL) {
            st.player_move_accum = 0;
            st.player_x += dx;
            if (st.player_x < 0) st.player_x = 0;
            if (st.player_x > SCREEN_W - PLAYER_W) st.player_x = SCREEN_W - PLAYER_W;
        }
    } else {
        st.player_move_accum = 0;
    }

    // --- fire ---
    if (in->pressed & BTN_A) {
        for (int i = 0; i < MAX_BULLETS; i++) {
            if (!st.bullets[i].active) {
                st.bullets[i].active = 1;
                st.bullets[i].x = st.player_x + PLAYER_W / 2 - BULLET_W / 2;
                st.bullets[i].y = PLAYER_Y - BULLET_H;
                break;
            }
        }
    }

    // --- move bullets ---
    for (int i = 0; i < MAX_BULLETS; i++) {
        if (!st.bullets[i].active) continue;
        st.bullets[i].y -= 1;
        if (st.bullets[i].y < HUD_H) st.bullets[i].active = 0;
    }

    // --- move bombs ---
    for (int i = 0; i < MAX_BOMBS; i++) {
        if (!st.bombs[i].active) continue;
        if (++st.bombs[i].accum >= BOMB_MOVE_INTERVAL) {
            st.bombs[i].accum = 0;
            st.bombs[i].y += 1;
        }
        if (st.bombs[i].y > SCREEN_H) st.bombs[i].active = 0;
    }

    // --- bomb spawn attempt ---
    if (++st.bomb_spawn_timer >= BOMB_SPAWN_INTERVAL) {
        st.bomb_spawn_timer = 0;
        int free_slot = -1;
        for (int i = 0; i < MAX_BOMBS; i++) if (!st.bombs[i].active) { free_slot = i; break; }
        if (free_slot >= 0) {
            int cand_col[ALIEN_COLS], cand_row[ALIEN_COLS], n = 0;
            for (int c = 0; c < ALIEN_COLS; c++) {
                int br = -1;
                for (int r = ALIEN_ROWS - 1; r >= 0; r--) {
                    if (st.alive[r][c]) { br = r; break; }
                }
                if (br >= 0) { cand_col[n] = c; cand_row[n] = br; n++; }
            }
            if (n > 0) {
                int pick = (int)(rng_next() % (uint32_t)n);
                int c = cand_col[pick], r = cand_row[pick];
                st.bombs[free_slot].active = 1;
                st.bombs[free_slot].accum = 0;
                st.bombs[free_slot].x = alien_x(c) + ALIEN_W / 2 - BOMB_W / 2;
                st.bombs[free_slot].y = alien_y(r) + ALIEN_H;
            }
        }
    }

    // --- alien block movement ---
    if (++st.move_accum >= st.move_interval) {
        st.move_accum = 0;
        st.block_x += st.dir;
        int min_x = SCREEN_W, max_x = 0;
        int any = 0;
        for (int r = 0; r < ALIEN_ROWS; r++) {
            for (int c = 0; c < ALIEN_COLS; c++) {
                if (!st.alive[r][c]) continue;
                any = 1;
                int ax = alien_x(c);
                if (ax < min_x) min_x = ax;
                if (ax + ALIEN_W > max_x) max_x = ax + ALIEN_W;
            }
        }
        if (any && (min_x < 0 || max_x > SCREEN_W)) {
            st.block_x -= st.dir;
            st.dir = -st.dir;
            st.block_y += ALIEN_SP_Y;
        }
    }

    // --- bullets vs aliens ---
    for (int i = 0; i < MAX_BULLETS; i++) {
        if (!st.bullets[i].active) continue;
        for (int r = 0; r < ALIEN_ROWS && st.bullets[i].active; r++) {
            for (int c = 0; c < ALIEN_COLS; c++) {
                if (!st.alive[r][c]) continue;
                if (overlap(st.bullets[i].x, st.bullets[i].y, BULLET_W, BULLET_H,
                            alien_x(c), alien_y(r), ALIEN_W, ALIEN_H)) {
                    st.alive[r][c] = 0;
                    st.bullets[i].active = 0;
                    st.score += SCORE_PER_ALIEN;
                    st.total_kills++;
                    int mi = ALIEN_MOVE_INTERVAL_BASE - st.total_kills / 4;
                    if (mi < ALIEN_MOVE_INTERVAL_MIN) mi = ALIEN_MOVE_INTERVAL_MIN;
                    st.move_interval = mi;
                    break;
                }
            }
        }
    }

    // --- bombs vs player ---
    if (st.invincible_timer == 0) {
        for (int i = 0; i < MAX_BOMBS; i++) {
            if (!st.bombs[i].active) continue;
            if (overlap(st.bombs[i].x, st.bombs[i].y, BOMB_W, BOMB_H,
                        st.player_x, PLAYER_Y, PLAYER_W, PLAYER_H)) {
                st.bombs[i].active = 0;
                st.lives--;
                if (st.lives <= 0) {
                    st.mode = MODE_GAMEOVER;
                } else {
                    reset_player();
                    st.invincible_timer = PLAYER_INVINCIBLE_TICKS;
                }
                break;
            }
        }
    }

    if (st.mode == MODE_GAMEOVER) return;

    // --- wave clear check ---
    int alive_any = 0;
    for (int r = 0; r < ALIEN_ROWS && !alive_any; r++)
        for (int c = 0; c < ALIEN_COLS; c++)
            if (st.alive[r][c]) { alive_any = 1; break; }
    if (!alive_any) {
        start_wave(0);
        return;
    }

    // --- aliens reached player row ---
    for (int r = 0; r < ALIEN_ROWS; r++) {
        for (int c = 0; c < ALIEN_COLS; c++) {
            if (!st.alive[r][c]) continue;
            if (alien_y(r) + ALIEN_H >= PLAYER_Y) {
                st.mode = MODE_GAMEOVER;
                return;
            }
        }
    }
}

// ---- rendering --------------------------------------------------------
static void put_uint(char *buf, int *k, uint32_t v) {
    char tmp[10]; int t = 0;
    if (v == 0) tmp[t++] = '0';
    while (v) { tmp[t++] = (char)('0' + v % 10); v /= 10; }
    while (t) buf[(*k)++] = tmp[--t];
}

static void ctext(framebuffer_t *fb, int y, const char *s, uint16_t c) {
    int n = 0; while (s[n]) n++;
    con->draw_text(fb, (uint16_t)((fb->w - n * 6) / 2), (uint16_t)y, s, c);
}

static void s_render(framebuffer_t *fb) {
    con->draw_clear(fb, C_BG);
    con->draw_rect(fb, 0, HUD_H - 1, fb->w, 1, C_GRID);

    char buf[32]; int k = 0;
    const char *lbl1 = "LIVES ";
    for (int i = 0; lbl1[i]; i++) buf[k++] = lbl1[i];
    put_uint(buf, &k, (uint32_t)(st.lives < 0 ? 0 : st.lives));
    buf[k] = 0;
    con->draw_text(fb, 4, 4, buf, C_HUD);

    k = 0;
    const char *lbl2 = "SCORE ";
    for (int i = 0; lbl2[i]; i++) buf[k++] = lbl2[i];
    put_uint(buf, &k, (uint32_t)st.score);
    buf[k] = 0;
    con->draw_text(fb, (uint16_t)(fb->w - 6 * k - 4), 4, buf, C_HUD);

    // aliens
    for (int r = 0; r < ALIEN_ROWS; r++)
        for (int c = 0; c < ALIEN_COLS; c++)
            if (st.alive[r][c])
                con->draw_rect(fb, (uint16_t)alien_x(c), (uint16_t)alien_y(r), ALIEN_W, ALIEN_H, C_ALIEN);

    // bullets
    for (int i = 0; i < MAX_BULLETS; i++)
        if (st.bullets[i].active)
            con->draw_rect(fb, (uint16_t)st.bullets[i].x, (uint16_t)st.bullets[i].y, BULLET_W, BULLET_H, C_BULLET);

    // bombs
    for (int i = 0; i < MAX_BOMBS; i++)
        if (st.bombs[i].active)
            con->draw_rect(fb, (uint16_t)st.bombs[i].x, (uint16_t)st.bombs[i].y, BOMB_W, BOMB_H, C_BOMB);

    // player (blink while invincible)
    int show_player = 1;
    if (st.invincible_timer > 0 && ((st.frame / 4) & 1)) show_player = 0;
    if (show_player)
        con->draw_rect(fb, (uint16_t)st.player_x, PLAYER_Y, PLAYER_W, PLAYER_H,
                        st.invincible_timer > 0 ? C_PLAYER_INV : C_PLAYER);

    if (st.mode == MODE_GAMEOVER) {
        ctext(fb, 100, "GAME OVER", C_GAMEOVER);
        if ((st.frame / 30) & 1) ctext(fb, 132, "PRESS A", C_DIM);
    }
}

static void s_teardown(void) { /* nothing to free — all static */ }

// ---- the one required export ----------------------------------------------
static const game_t INVADERS = {
    .version = ABI_VERSION,
    .name  = "SPACE INVADERS",
    .width = SCREEN_W, .height = SCREEN_H,
    .init = s_init, .update = s_update, .draw = s_render, .destroy = s_teardown,
};

const game_t *get_game(void) { return &INVADERS; }
