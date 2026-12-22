/* Genesis Sonar: RP6502_Sonar's main.c, its game states and loop. So far
 * milestone 1 (docs/PLAN.md): the sub moves through a cave that is lit. */
#include <genesis.h>
#include "game.h"
#include "input.h"
#include "math_fixed.h"
#include "video.h"
#include "world.h"

static uint8_t frame_cnt;

/* For the play scripts in tests/: volatile, or LTO drops them. */
volatile u16 frame_count;
volatile u16 lag_frames;   /* frames the game logic overran, cave making aside */
volatile u16 cpu_peak;     /* the highest SYS_getCPULoad(), percent */
volatile u8 test_lit = 1;  /* light every wall; until pings can (milestone 2) */
volatile u8 test_goto;     /* poke a screen's number + 1: the sub goes there, where it is */
volatile u8 test_dive;     /* poke 1: a new dive in the cave of g_world.seed */
static volatile u16 vint_count;

static void on_vint(void)
{
    vint_count++;
}

static void light_all(void)
{
    for (u8 y = 0; y < CAVE_ROWS; y++)
        for (u8 x = 0; x < MAP_COLS; x++) {
            u8 c = cave_map[y][x], sh = (u8)(c >> 2);
            if (c && sh != SH_SURF && sh != SH_ROCK)
                cave_map[y][x] = (u8)(c | 3u);
        }
    cave_mark_all();
}

static void draw_game_hud(void)
{
    ui_clear_row(ROW_TOP);
    ui_str(3, ROW_TOP, "SONAR");
    ui_str(12, ROW_TOP, "CAVE");
    for (u8 i = 0; i < 4; i++)
        ui_char((u8)(17u + i), ROW_TOP, (char)('0' + g_world.seed[i]));
    ui_str(24, ROW_TOP, g_son.sy <= 2u ? "SHALLOW" : (g_son.sy <= 5u ? "MIDCAVE" : "ABYSS"));

    ui_clear_row(ROW_INST);
    ui_tile(3, ROW_INST, UI_ICO_GEM);
    ui_num(4, ROW_INST, g_son.held, 2, FALSE);
    ui_tile(9, ROW_INST, UI_ICO_HOME);
    ui_num(10, ROW_INST, g_son.back, 2, FALSE);
    ui_char(12, ROW_INST, '/');
    ui_num(13, ROW_INST, NPRIZES, 2, FALSE);
    ui_tile(23, ROW_INST, UI_ICO_SECTOR);
    ui_char(24, ROW_INST, (char)('A' + g_son.sx));
    ui_char(25, ROW_INST, (char)('0' + g_son.sy));
}

static void render_game_sprites(void)
{
    s16 sx = (s16)(g_son.sub_x >> 8), sy = (s16)(g_son.sub_y >> 8);
    u8 f = g_son.joy ? (u8)((frame_cnt >> 2) & 1u) : (u8)((frame_cnt >> 4) & 1u);
    spr_place(SPR_SUB, SPR(SUB, f, g_son.face), sx, (s16)(sy + PLAY_Y0));
    for (u8 i = 0; i < PRIZE_SLOTS; i++) {
        if (g_son.p_id[i] != 0xFFu && test_lit) {
            u8 gf = (u8)(((frame_cnt >> 3) + i) & 3u);
            spr_place((u8)(SPR_GEM_BASE + i), SPR(GEM, gf, FALSE), (s16)g_son.p_x[i], (s16)(g_son.p_y[i] + PLAY_Y0));
        } else {
            spr_hide((u8)(SPR_GEM_BASE + i));
        }
    }
}

static void start_dive(void)
{
    sonar_init_dive();
    if (test_lit)
        light_all();
    draw_game_hud();
}

int main(bool hard)
{
    (void)hard;
    static const uint8_t first_cave[4] = {0, 4, 2, 7};
    SYS_setVIntCallback(on_vint);
    input_init();
    video_init();
    world_init();
    memcpy(g_world.seed, first_cave, 4);
    hud_bg_init_game();
    start_dive();

    u16 last = vint_count;
    for (;;) {
        video_commit();
        SYS_doVBlankProcess();
        u16 now = vint_count;
        if (frame_count)
            lag_frames += (u16)(now - last - 1u);
        last = now;
        frame_count++;
        frame_cnt++;

        input_update();
        if (test_dive) {
            start_dive();
            last = vint_count;
            test_dive = 0;
        }
        u8 scr = g_son.scr;
        if (test_goto) {
            world_load_screen((u8)(test_goto - 1u));
            g_son.event = EV_HUD;
            test_goto = 0;
        }
        g_son.joy = (uint8_t)(in_held & 0x0Fu);
        sonar_move();
        if (g_son.scr != scr && test_lit)
            light_all();
        if (g_son.event != EV_NONE) {
            g_son.event = EV_NONE;
            draw_game_hud();
        }
        render_game_sprites();

        u16 load = SYS_getCPULoad();
        if (load > cpu_peak)
            cpu_peak = load;
    }
    return 0;
}
