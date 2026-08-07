// snake.c — a cartridge for the gameconsole ABI.
// Includes ONLY abi.h. No engine or platform headers. No malloc.
// State is one static struct; update() is a deterministic function of
// (state, input), with an internal PRNG seeded once at init — so a fixed
// seed replays identically, which is what the headless validator relies on.

#include "abi.h"
#include <string.h>   // memmove only

// ---- board geometry -------------------------------------------------------
// 240x240 screen: a 24px HUD strip on top, then a 20x18 grid of 12px cells.
//   HUD_H + ROWS*CELL = 24 + 18*12 = 240 ;  COLS*CELL = 20*12 = 240
#define CELL   12
#define COLS   20
#define ROWS   18
#define HUD_H  24
#define MAXLEN (COLS * ROWS)

// ---- colors (RGB565) ------------------------------------------------------
#define RGB565(r,g,b) ((uint16_t)((((r)&0xF8)<<8)|(((g)&0xFC)<<3)|((b)>>3)))
#define C_BG    RGB565(18,18,28)
#define C_GRID  RGB565(30,30,44)
#define C_SNAKE RGB565(60,200,75)
#define C_HEAD  RGB565(130,255,140)
#define C_FOOD  RGB565(230,60,50)
#define C_HUD   RGB565(230,230,240)
#define C_DIM   RGB565(120,120,150)

// ---- state ----------------------------------------------------------------
typedef struct { int16_t x, y; } cell;
typedef enum { ST_READY, ST_PLAYING, ST_DEAD, ST_WIN } mode_t;

typedef struct {
    cell     body[MAXLEN];   // body[0] = head
    int      len;
    int      dir;            // committed direction, index into DIRS
    int      next_dir;       // pending direction (applied at next step)
    cell     food;
    int      apples;
    int      step_ticks;     // ticks between moves (smaller = faster)
    int      tick_accum;     // counts up to step_ticks
    uint32_t frame;          // total update ticks, for blinking prompts
    uint32_t rng;            // xorshift state — never zero
    mode_t   mode;
} snake_t;

static snake_t st;
static const engine_t *con;   // stashed at init; all engine calls go through it

// direction index: 0=LEFT 1=RIGHT 2=UP 3=DOWN. opposite(d) == d^1.
static const cell DIRS[4] = { {-1,0}, {1,0}, {0,-1}, {0,1} };

// ---- helpers --------------------------------------------------------------
static uint32_t rng_next(void) {
    uint32_t x = st.rng;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;   // xorshift32
    st.rng = x;
    return x;
}

static int occupied(int x, int y) {
    for (int i = 0; i < st.len; i++)
        if (st.body[i].x == x && st.body[i].y == y) return 1;
    return 0;
}

static void place_food(void) {
    if (COLS * ROWS - st.len <= 0) { st.mode = ST_WIN; return; }
    for (int t = 0; t < 128; t++) {                 // rejection sampling
        int fx = rng_next() % COLS, fy = rng_next() % ROWS;
        if (!occupied(fx, fy)) { st.food.x = fx; st.food.y = fy; return; }
    }
    for (int y = 0; y < ROWS; y++)                  // fallback: first free cell
        for (int x = 0; x < COLS; x++)
            if (!occupied(x, y)) { st.food.x = x; st.food.y = y; return; }
}

static void reset_game(void) {
    int cx = COLS / 2, cy = ROWS / 2;
    st.len = 3;
    st.body[0] = (cell){ cx,     cy };
    st.body[1] = (cell){ cx - 1, cy };
    st.body[2] = (cell){ cx - 2, cy };
    st.dir = st.next_dir = 1;      // RIGHT
    st.apples = 0;
    st.step_ticks = 8;             // ~7.5 moves/sec at 60Hz
    st.tick_accum = 0;
    st.mode = ST_READY;
    place_food();
}

// one grid move: turn, check wall/self, then advance (growing if on food).
static void snake_step(void) {
    st.dir = st.next_dir;
    cell d  = DIRS[st.dir];
    int nx = st.body[0].x + d.x;
    int ny = st.body[0].y + d.y;

    if (nx < 0 || nx >= COLS || ny < 0 || ny >= ROWS) { st.mode = ST_DEAD; return; }

    int grow = (nx == st.food.x && ny == st.food.y);
    // if not growing the tail vacates, so colliding with the last cell is legal
    int check = grow ? st.len : st.len - 1;
    for (int i = 0; i < check; i++)
        if (st.body[i].x == nx && st.body[i].y == ny) { st.mode = ST_DEAD; return; }

    int shift = grow ? st.len : st.len - 1;
    memmove(&st.body[1], &st.body[0], sizeof(cell) * shift);  // shift, drop tail unless growing
    st.body[0].x = (int16_t)nx;
    st.body[0].y = (int16_t)ny;

    if (grow) {
        st.len++;
        st.apples++;
        st.step_ticks = 8 - st.apples / 4;                   // speed up over time
        if (st.step_ticks < 3) st.step_ticks = 3;
        place_food();                                        // may flip mode to ST_WIN
    }
}

// ---- ABI: init / update / render / teardown -------------------------------
static void s_init(const engine_t *engine) {
    con = engine;
    st.rng = (con->milis() | 1u);   // nonzero seed; deterministic thereafter
    reset_game();
}

static void s_update(const input_t *in) {
    st.frame++;

    int req = -1;
    if (in->held & BTN_LEFT)  req = 0;
    if (in->held & BTN_RIGHT) req = 1;
    if (in->held & BTN_UP)    req = 2;
    if (in->held & BTN_DOWN)  req = 3;   // last held wins if several are down

    if (st.mode == ST_READY && req != -1) st.mode = ST_PLAYING;

    // accept a turn only if it isn't a direct reversal of the committed dir
    if (st.mode == ST_PLAYING && req != -1 && req != (st.dir ^ 1))
        st.next_dir = req;

    if (st.mode == ST_PLAYING) {
        if (++st.tick_accum >= st.step_ticks) { st.tick_accum = 0; snake_step(); }
    } else if (st.mode == ST_DEAD || st.mode == ST_WIN) {
        if (in->pressed & (BTN_A)) reset_game();
    }
}

static void draw_cell(framebuffer_t *fb, int cx, int cy, uint16_t c, int inset) {
    con->draw_rect(fb, cx * CELL + inset, HUD_H + cy * CELL + inset,
              CELL - 2 * inset, CELL - 2 * inset, c);
}

static void ctext(framebuffer_t *fb, int y, const char *s, uint16_t c) {
    int n = 0; while (s[n]) n++;
    con->draw_text(fb, (fb->w - n * 6) / 2, y, s, c);   // glyph advance is 6px
}

static void s_render(framebuffer_t *fb) {
    con->draw_clear(fb, C_BG);
    con->draw_rect(fb, 0, HUD_H - 1, fb->w, 1, C_GRID);   // HUD divider

    // score line: "SCORE " + apples, formatted by hand (no sprintf)
    char buf[24]; int k = 0;
    const char *lbl = "SCORE ";
    while (lbl[k]) { buf[k] = lbl[k]; k++; }
    uint32_t v = (uint32_t)st.apples;
    char tmp[10]; int t = 0;
    if (v == 0) tmp[t++] = '0';
    while (v) { tmp[t++] = (char)('0' + v % 10); v /= 10; }
    while (t) buf[k++] = tmp[--t];
    buf[k] = 0;
    con->draw_text(fb, 6, 8, buf, C_HUD);

    draw_cell(fb, st.food.x, st.food.y, C_FOOD, 2);
    for (int i = st.len - 1; i >= 0; i--)            // head drawn last, on top
        draw_cell(fb, st.body[i].x, st.body[i].y, i == 0 ? C_HEAD : C_SNAKE, 1);

    int blink = ((st.frame / 30) & 1) == 0;          // ~1Hz
    if (st.mode == ST_READY) {
        ctext(fb, 96, "SNAKE", C_HUD);
        if (blink) ctext(fb, 128, "PRESS ARROW", C_DIM);
    } else if (st.mode == ST_DEAD) {
        ctext(fb, 92, "GAME OVER", C_FOOD);
        if (blink) ctext(fb, 140, "PRESS START", C_DIM);
    } else if (st.mode == ST_WIN) {
        ctext(fb, 100, "YOU WIN", C_HEAD);
        if (blink) ctext(fb, 140, "PRESS START", C_DIM);
    }
}

static void s_teardown(void) { /* nothing to free — all static */ }

// ---- the one required export ----------------------------------------------
static const game_t SNAKE = {
    .version = ABI_VERSION,
    .name  = "SNAKE",
    .width = 240, .height = 240,
    .init = s_init, .update = s_update, .draw = s_render, .destroy = s_teardown,
};

const game_t *get_game(void) { return &SNAKE; }