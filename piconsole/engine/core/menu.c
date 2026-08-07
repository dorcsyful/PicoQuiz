#include "menu.h"
#include "draw.h"
#include "input.h"
#include "platform.h"
#include "loader.h"

//I'm not sure what magic this is but I will trust the internet
#define RGB565(r,g,b) ((uint16_t)((((r)&0xF8)<<8)|(((g)&0xFC)<<3)|((b)>>3)))
#define C_BG     RGB565(16,16,26)
#define C_TITLE  RGB565(120,200,255)
#define C_TXT    RGB565(200,200,210)
#define C_SEL    RGB565(40,90,160)
#define C_SELTXT RGB565(255,255,255)

#define TOP_Y    32
#define ROW_H    16
#define ROWS_MAX ((240 - TOP_Y) / ROW_H)

int menu_run(framebuffer_t *fb) {
    int count = loader_game_count();
    if (count <= 0) {
        while (platform_is_running()) {
            draw_clear(fb, C_BG);
            draw_text(fb, 36, 100, "NO GAMES FOUND", C_TXT);
            platform_show(fb);
        }
        return -1;
    }

    input_data_t input_data;
    input_data_init(&input_data);
    input_t in = {0};
    int selected = 0, top = 0;

    while (platform_is_running()) {
        uint32_t raw = platform_poll_buttons();
        input_update(&input_data, raw, &in);

        if (in.pressed & BTN_UP)              selected = (selected - 1 + count) % count;
        if (in.pressed & BTN_DOWN)            selected = (selected + 1) % count;
        if (in.pressed & (BTN_CENTER))        return selected;         // launch this one

        if (selected < top)             top = selected;                     // keep selected on screen
        if (selected >= top + ROWS_MAX) top = selected - ROWS_MAX + 1;

        draw_clear(fb, C_BG);
        draw_text(fb, 70, 10, "SELECT GAME", C_TITLE);
        for (int i = 0; i < ROWS_MAX && top + i < count; i++) {
            int idx = top + i, y = TOP_Y + i * ROW_H;
            if (idx == selected) draw_rect(fb, 4, y - 2, fb->w - 8, ROW_H - 2, C_SEL);
            draw_text(fb, 12, y, loader_game_title(idx), idx == selected ? C_SELTXT : C_TXT);
        }
        platform_show(fb);
    }
    return -1;   // window/app closed
}