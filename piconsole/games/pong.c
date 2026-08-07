// pong.c — a cartridge for the gameconsole ABI.
// Includes ONLY abi.h. No engine or platform headers. No malloc, no floats.
//
// All positions and velocities are 16ths-of-a-pixel fixed point integers.
// update() is a pure function of (state, input); the only entropy is an
// internal xorshift PRNG seeded once in init() from engine->milis(), so a
// fixed seed replays identically for the headless validator.

#include "abi.h"

// ---- screen / field geometry ---------------------------------------------
#define SCREEN_W    240
#define SCREEN_H    240
#define HUD_H       22                 // score strip; play field is below it
#define FIELD_TOP   HUD_H
#define FIELD_BOT   SCREEN_H

#define SUB         16                 // fixed point: 1 pixel == SUB units
#define MAX_SUBSTEP (2 * SUB)          // ball moves <=2px per collision substep

#define PAD_W       5
#define PAD_H       34
#define P1_X        10
#define P2_X        (SCREEN_W - 10 - PAD_W)
#define BALL_SZ     5

#define NET_X       ((SCREEN_W - 3) / 2)
#define NET_SEG     8
#define NET_GAP     8

// ---- gameplay tuning ------------------------------------------------------
#define PADDLE_SPEED     56            // player paddle, subpixels per tick
#define AI_SPEED         46            // CPU paddle is a touch slower
#define AI_DEADZONE      (5 * SUB)     // CPU ignores tiny alignment errors
#define AI_WAKE_X        (SCREEN_W / 4)// CPU only tracks past this ball x

#define BALL_SPEED_START 34
#define BALL_SPEED_STEP  3             // added per paddle hit
#define BALL_SPEED_MAX   92
#define VY_NUM           3             // max |vy| == speed * VY_NUM / VY_DEN
#define VY_DEN           2

#define SERVE_DELAY      54            // ticks of countdown before a serve
#define FLASH_FRAMES     24            // scoring-side flash after a point
#define WIN_SCORE        7

// ---- colors (RGB565) ------------------------------------------------------
#define RGB565(r,g,b) ((uint16_t)((((r)&0xF8)<<8)|(((g)&0xFC)<<3)|((b)>>3)))
#define C_BG     RGB565(10,14,22)
#define C_NET    RGB565(38,48,66)
#define C_LINE   RGB565(60,74,98)
#define C_P1     RGB565(90,200,255)
#define C_P2     RGB565(255,150,80)
#define C_HOT    RGB565(255,255,255)
#define C_BALL   RGB565(240,244,255)
#define C_HUD    RGB565(220,228,245)
#define C_DIM    RGB565(110,124,150)

// ---- state ----------------------------------------------------------------
typedef enum { ST_MENU, ST_SERVE, ST_PLAY, ST_OVER } mode_t;

typedef struct {
    int32_t  bx, by;        // ball top-left, subpixels
    int32_t  bvx, bvy;      // ball velocity, subpixels per tick
    int32_t  speed;         // current |vx| magnitude
    int32_t  p1y, p2y;      // paddle tops, subpixels
    int      s1, s2;
    int      serve_timer;
    int      serve_dir;     // -1 serves toward P1, +1 toward P2
    int      rally;
    int      ai_off;        // CPU aim jitter, subpixels
    int      flash;         // countdown after a point
    int      flash_side;    // 1 = P1 scored, 2 = P2 scored
    int      two_player;
    int      winner;        // 1 or 2 in ST_OVER
    uint32_t frame;
    uint32_t rng;           // xorshift32, never zero
    mode_t   mode;
} pong_t;

static pong_t st;
static const engine_t *con;   // stashed at init; all engine calls go through it

// ---- small helpers --------------------------------------------------------
static uint32_t rng_next(void) {
    uint32_t x = st.rng;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;   // xorshift32
    st.rng = x;
    return x;
}

static int32_t iabs32(int32_t v) { return v < 0 ? -v : v; }

static int32_t clamp32(int32_t v, int32_t lo, int32_t hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

// paddle tops live in [FIELD_TOP, FIELD_BOT - PAD_H] (subpixels)
#define PAD_MIN_Y ((int32_t)FIELD_TOP * SUB)
#define PAD_MAX_Y ((int32_t)(FIELD_BOT - PAD_H) * SUB)
#define BALL_MIN_Y ((int32_t)FIELD_TOP * SUB)
#define BALL_MAX_Y ((int32_t)(FIELD_BOT - BALL_SZ) * SUB)

// ---- setup ----------------------------------------------------------------
static void center_paddles(void) {
    int32_t mid = ((int32_t)(FIELD_TOP + FIELD_BOT) * SUB - (int32_t)PAD_H * SUB) / 2;
    st.p1y = mid;
    st.p2y = mid;
}

static void park_ball(void) {
    st.bx = ((int32_t)(SCREEN_W - BALL_SZ) * SUB) / 2;
    st.by = ((int32_t)(FIELD_TOP + FIELD_BOT) * SUB - (int32_t)BALL_SZ * SUB) / 2;
    st.bvx = 0;
    st.bvy = 0;
}

static void begin_serve(int dir) {
    st.serve_dir  = dir;
    st.serve_timer = SERVE_DELAY;
    st.speed = BALL_SPEED_START;
    st.rally = 0;
    park_ball();
    st.mode = ST_SERVE;
}

// launch with a shallow random vertical component
static void launch_ball(void) {
    int32_t span = (st.speed * VY_NUM) / (VY_DEN * 2);        // half of max |vy|
    int32_t vy = (int32_t)(rng_next() % (uint32_t)(2 * span + 1)) - span;
    st.bvx = st.serve_dir * st.speed;
    st.bvy = vy;
    st.ai_off = (int32_t)(rng_next() % (uint32_t)(PAD_H / 2)) * SUB - (PAD_H / 4) * SUB;
    st.mode = ST_PLAY;
}

static void reset_match(int two_player) {
    st.two_player = two_player;
    st.s1 = 0;
    st.s2 = 0;
    st.winner = 0;
    st.flash = 0;
    st.flash_side = 0;
    center_paddles();
    begin_serve((rng_next() & 1u) ? 1 : -1);
}

// ---- ball physics ---------------------------------------------------------
static void bounce_off_paddle(int32_t pad_top, int dir) {
    int32_t ball_c = st.by + ((int32_t)BALL_SZ * SUB) / 2;
    int32_t pad_c  = pad_top + ((int32_t)PAD_H * SUB) / 2;
    int32_t rel    = ball_c - pad_c;
    int32_t half   = ((int32_t)PAD_H * SUB + (int32_t)BALL_SZ * SUB) / 2;

    st.speed += BALL_SPEED_STEP;
    if (st.speed > BALL_SPEED_MAX) st.speed = BALL_SPEED_MAX;
    st.rally++;

    int32_t max_vy = (st.speed * VY_NUM) / VY_DEN;
    int32_t vy = (rel * max_vy) / half;
    st.bvy = clamp32(vy, -max_vy, max_vy);
    st.bvx = dir * st.speed;
}

// returns 1 if the ball left the field and a point was scored
static int step_ball_once(int32_t dx, int32_t dy, int32_t *remx, int32_t *remy,
                          int k, int steps) {
    st.bx += dx;
    st.by += dy;

    // top / bottom walls
    if (st.by < BALL_MIN_Y) { st.by = BALL_MIN_Y; st.bvy = -st.bvy; *remy = -*remy; }
    if (st.by > BALL_MAX_Y) { st.by = BALL_MAX_Y; st.bvy = -st.bvy; *remy = -*remy; }

    int32_t bl = st.bx, br = st.bx + (int32_t)BALL_SZ * SUB;
    int32_t bt = st.by, bb = st.by + (int32_t)BALL_SZ * SUB;

    // left paddle
    if (st.bvx < 0 &&
        bl < (int32_t)(P1_X + PAD_W) * SUB && br > (int32_t)P1_X * SUB &&
        bb > st.p1y && bt < st.p1y + (int32_t)PAD_H * SUB) {
        st.bx = (int32_t)(P1_X + PAD_W) * SUB;
        bounce_off_paddle(st.p1y, +1);
        *remx = (st.bvx * (k - 1)) / steps;
        *remy = (st.bvy * (k - 1)) / steps;
        return 0;
    }
    // right paddle
    if (st.bvx > 0 &&
        br > (int32_t)P2_X * SUB && bl < (int32_t)(P2_X + PAD_W) * SUB &&
        bb > st.p2y && bt < st.p2y + (int32_t)PAD_H * SUB) {
        st.bx = (int32_t)(P2_X - BALL_SZ) * SUB;
        bounce_off_paddle(st.p2y, -1);
        *remx = (st.bvx * (k - 1)) / steps;
        *remy = (st.bvy * (k - 1)) / steps;
        return 0;
    }

    if (br < 0)                              return 2;   // P2 scores
    if (bl > (int32_t)SCREEN_W * SUB)        return 1;   // P1 scores
    return 0;
}

static void score_point(int who) {
    if (who == 1) st.s1++; else st.s2++;
    st.flash = FLASH_FRAMES;
    st.flash_side = who;

    if (st.s1 >= WIN_SCORE || st.s2 >= WIN_SCORE) {
        st.winner = (st.s1 >= WIN_SCORE) ? 1 : 2;
        park_ball();
        st.mode = ST_OVER;
        return;
    }
    begin_serve(who == 1 ? -1 : 1);   // loser of the point receives
}

// move the ball for one tick, substepping so it can never tunnel a paddle
static void move_ball(void) {
    int32_t mag = iabs32(st.bvx) > iabs32(st.bvy) ? iabs32(st.bvx) : iabs32(st.bvy);
    int steps = (int)(mag / MAX_SUBSTEP) + 1;
    int32_t remx = st.bvx, remy = st.bvy;

    for (int k = steps; k > 0; k--) {
        int32_t dx = remx / k, dy = remy / k;
        remx -= dx;
        remy -= dy;
        int hit = step_ball_once(dx, dy, &remx, &remy, k, steps);
        if (hit) { score_point(hit); return; }
    }
}

// ---- paddle control -------------------------------------------------------
static void move_paddle(int32_t *y, int32_t delta) {
    *y = clamp32(*y + delta, PAD_MIN_Y, PAD_MAX_Y);
}

static void drive_ai(void) {
    int32_t pad_c = st.p2y + ((int32_t)PAD_H * SUB) / 2;
    int32_t target;

    if (st.bvx > 0 && st.bx > (int32_t)AI_WAKE_X * SUB)
        target = st.by + ((int32_t)BALL_SZ * SUB) / 2 + st.ai_off;   // chase, imperfectly
    else
        target = ((int32_t)(FIELD_TOP + FIELD_BOT) * SUB) / 2;       // else drift home

    int32_t diff = target - pad_c;
    if (iabs32(diff) <= AI_DEADZONE) return;
    int32_t step = diff > 0 ? AI_SPEED : -AI_SPEED;
    if (iabs32(step) > iabs32(diff)) step = diff;
    move_paddle(&st.p2y, step);
}

// ---- ABI: init / update ---------------------------------------------------
static void p_init(const engine_t *engine) {
    con = engine;
    st.rng = (con->milis() | 1u);   // nonzero seed; fully deterministic after this
    st.frame = 0;
    st.two_player = 0;
    st.s1 = st.s2 = 0;
    st.winner = 0;
    st.flash = 0;
    st.flash_side = 0;
    st.speed = BALL_SPEED_START;
    center_paddles();
    park_ball();
    st.mode = ST_MENU;
}

static void p_update(const input_t *in) {
    st.frame++;
    if (st.flash > 0) st.flash--;

    if (st.mode == ST_MENU) {
        if (in->pressed & (BTN_A | BTN_CENTER)) reset_match(0);
        else if (in->pressed & BTN_B)           reset_match(1);
        return;
    }

    if (st.mode == ST_OVER) {
        if (in->pressed & (BTN_A | BTN_CENTER)) reset_match(st.two_player);
        else if (in->pressed & BTN_B)           st.mode = ST_MENU;
        return;
    }

    // --- paddles move during both the countdown and the rally ---
    if (in->held & BTN_UP)   move_paddle(&st.p1y, -PADDLE_SPEED);
    if (in->held & BTN_DOWN) move_paddle(&st.p1y, +PADDLE_SPEED);

    if (st.two_player) {
        if (in->held & BTN_A) move_paddle(&st.p2y, -PADDLE_SPEED);
        if (in->held & BTN_B) move_paddle(&st.p2y, +PADDLE_SPEED);
    } else {
        drive_ai();
    }

    if (st.mode == ST_SERVE) {
        park_ball();
        if (--st.serve_timer <= 0) launch_ball();
        return;
    }

    move_ball();
}

// ---- drawing --------------------------------------------------------------
static void fill(framebuffer_t *fb, int x, int y, int w, int h, uint16_t c) {
    if (w <= 0 || h <= 0) return;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > (int)fb->w) w = (int)fb->w - x;
    if (y + h > (int)fb->h) h = (int)fb->h - y;
    if (w <= 0 || h <= 0) return;
    con->draw_rect(fb, (uint16_t)x, (uint16_t)y, (uint16_t)w, (uint16_t)h, c);
}

static int str_len(const char *s) { int n = 0; while (s[n]) n++; return n; }

static void text_at(framebuffer_t *fb, int x, int y, const char *s, uint16_t c) {
    if (y < 0 || y >= (int)fb->h) return;
    con->draw_text(fb, (uint16_t)(x < 0 ? 0 : x), (uint16_t)y, s, c);
}

static void ctext(framebuffer_t *fb, int y, const char *s, uint16_t c) {
    text_at(fb, ((int)fb->w - str_len(s) * 6) / 2, y, s, c);   // 6px glyph advance
}

// hand-rolled unsigned decimal — no sprintf in a cartridge
static int num_to_str(uint32_t v, char *out) {
    char tmp[12];
    int t = 0, k = 0;
    if (v == 0) tmp[t++] = '0';
    while (v) { tmp[t++] = (char)('0' + v % 10); v /= 10; }
    while (t) out[k++] = tmp[--t];
    out[k] = 0;
    return k;
}

static void draw_net(framebuffer_t *fb) {
    for (int y = FIELD_TOP + 4; y < FIELD_BOT - 2; y += NET_SEG + NET_GAP)
        fill(fb, NET_X, y, 3, NET_SEG, C_NET);
}

static void draw_hud(framebuffer_t *fb) {
    char buf[12];

    fill(fb, 0, HUD_H - 2, (int)fb->w, 1, C_LINE);

    text_at(fb, 6, 7, "P1", C_P1);
    const char *r_label = st.two_player ? "P2" : "CPU";
    text_at(fb, SCREEN_W - 6 - str_len(r_label) * 6, 7, r_label, C_P2);

    int n = num_to_str((uint32_t)st.s1, buf);
    text_at(fb, SCREEN_W / 2 - 14 - n * 6, 7, buf, (st.flash && st.flash_side == 1) ? C_HOT : C_HUD);

    num_to_str((uint32_t)st.s2, buf);
    text_at(fb, SCREEN_W / 2 + 14, 7, buf, (st.flash && st.flash_side == 2) ? C_HOT : C_HUD);
}

static void draw_paddles(framebuffer_t *fb) {
    uint16_t c1 = (st.flash && st.flash_side == 2) ? C_HOT : C_P1;
    uint16_t c2 = (st.flash && st.flash_side == 1) ? C_HOT : C_P2;
    fill(fb, P1_X, (int)(st.p1y / SUB), PAD_W, PAD_H, c1);
    fill(fb, P2_X, (int)(st.p2y / SUB), PAD_W, PAD_H, c2);
}

static void p_render(framebuffer_t *fb) {
    con->draw_clear(fb, C_BG);
    draw_net(fb);
    draw_hud(fb);

    int blink = ((st.frame / 30) & 1) == 0;   // ~1Hz

    if (st.mode == ST_MENU) {
        ctext(fb, 78,  "P O N G", C_HUD);
        ctext(fb, 112, "A - 1 PLAYER", C_P1);
        ctext(fb, 128, "B - 2 PLAYERS", C_P2);
        ctext(fb, 156, "P1 UP/DOWN", C_DIM);
        ctext(fb, 170, "P2 C/D", C_DIM);
        if (blink) ctext(fb, 200, "FIRST TO 7", C_DIM);
        return;
    }

    draw_paddles(fb);

    if (st.mode == ST_PLAY || st.mode == ST_SERVE)
        fill(fb, (int)(st.bx / SUB), (int)(st.by / SUB), BALL_SZ, BALL_SZ, C_BALL);

    if (st.mode == ST_SERVE) {
        char buf[12];
        int c = st.serve_timer / (SERVE_DELAY / 3) + 1;
        if (c > 3) c = 3;
        if (c < 1) c = 1;
        num_to_str((uint32_t)c, buf);
        ctext(fb, FIELD_TOP + 24, buf, C_DIM);
    } else if (st.mode == ST_OVER) {
        fill(fb, 20, 96, SCREEN_W - 40, 52, C_BG);
        fill(fb, 20, 96, SCREEN_W - 40, 1, C_LINE);
        fill(fb, 20, 147, SCREEN_W - 40, 1, C_LINE);
        ctext(fb, 108, st.winner == 1 ? "P1 WINS" : (st.two_player ? "P2 WINS" : "CPU WINS"),
              st.winner == 1 ? C_P1 : C_P2);
        if (blink) ctext(fb, 130, "A REMATCH  B MENU", C_DIM);
    }
}

static void p_teardown(void) { /* nothing to free — all state is static */ }

// ---- the one required export ----------------------------------------------
static const game_t PONG = {
    .version = ABI_VERSION,
    .name  = "PONG",
    .width = 240, .height = 240,
    .init = p_init, .update = p_update, .draw = p_render, .destroy = p_teardown,
};

const game_t *get_game(void) { return &PONG; }
