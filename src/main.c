/* Genesis Sonar: RP6502_Sonar's main.c, its game states and loop. So far the
 * dive itself (docs/PLAN.md, milestone 2): the title, the sector chart, the
 * quit box and the finale are milestone 3's. */
#include <genesis.h>
#include "game.h"
#include "input.h"
#include "math_fixed.h"
#include "sfx.h"
#include "video.h"
#include "world.h"

typedef enum {
    ST_PLAY = 0,
    ST_OVER_DELAY,
    ST_FINALE
} game_state_t;

static uint8_t frame_cnt;
static uint8_t over_timer;
static uint8_t hunt_linger; /* frames / 4 the HUNT! light stays on */
static uint8_t click_cd;
static bool hud_dirty;
static uint8_t hud_state;   /* the hunter's state the HUD shows */
static const char *ticker_msg;
static uint8_t ticker_timer;

/* For the play scripts in tests/: volatile, or LTO drops them. */
volatile uint8_t game_state; /* ST_* */
volatile uint8_t end_reason; /* END_* */
volatile u16 frame_count;
volatile u16 lag_frames;    /* frames the game logic overran */
volatile u16 frame_end_max; /* the latest a frame's logic ended, in lines from the vblank: 262 a frame */
volatile u8 test_lit;       /* 1: every wall lit, and no fade */
volatile u8 test_goto;      /* poke a screen's number + 1: the sub goes there, where it is */
volatile u8 test_dive;      /* poke 1: a new dive in the cave of g_world.seed */
static volatile u16 vint_count;

static void on_vint(void)
{
    vint_count++;
}

#ifdef PROFILE
/* The slowest frames, over PROF_MIN lines: the line each part of the frame
 * ended on (past 262 is the next frame's). PROFILE=1 tools/build.sh, then
 * peek {prof_slow} in a play script. */
#define PROF_MIN 215
enum { PF_START, PF_MOVE, PF_SONAR, PF_HUNTER, PF_DECOY, PF_PING, PF_HUD, PF_SPRITES, PF_COMMIT, PF_COUNT };
volatile u16 prof_slow[16][PF_COUNT];
volatile u16 prof_n;
static u16 prof_now[PF_COUNT], prof_vint;
#define PROF(k) prof_now[k] = (u16)(video_line() + (vint_count != prof_vint ? 262 : 0))
static void prof_end(void)
{
    if (prof_now[PF_COMMIT] > PROF_MIN && prof_n < 16)
        memcpy((void *)prof_slow[prof_n++], prof_now, sizeof(prof_now));
}
#else
#define PROF(k)
#define prof_end()
#endif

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

#define HUD_LINE 130 /* of 262 from the vblank */

static void set_ticker(const char *msg, uint8_t frames)
{
    ticker_msg = msg;
    ticker_timer = frames;
    hud_dirty = TRUE;
}

/* ------------------------------------------------------------------ */
/* HUD                                                                */
/* ------------------------------------------------------------------ */

static void draw_game_hud(void)
{
    ui_clear_row(ROW_TOP);
    ui_str(3, ROW_TOP, "SONAR");
    ui_str(12, ROW_TOP, "CAVE");
    for (uint8_t i = 0; i < 4; i++)
        ui_char((uint8_t)(17u + i), ROW_TOP, (char)('0' + g_world.seed[i]));

    const char *zone;
    if (g_son.at_surface && g_son.sy == 0u) zone = "SURFACE";
    else if (g_son.sy <= 2u)                zone = "SHALLOW";
    else if (g_son.sy <= 5u)                zone = "MIDCAVE";
    else                                    zone = "ABYSS  ";
    ui_str(24, ROW_TOP, zone);

    /* Threat LED + short tag */
    uint8_t led = UI_LED_GREEN;
    const char *st = "QUIET";
    if (end_reason == END_CAUGHT) {
        led = UI_LED_RED;
        st = "LOST!";
    } else if (end_reason == END_AIR) {
        led = UI_LED_RED;
        st = "NOAIR";
    } else if (end_reason == END_WIN) {
        led = UI_LED_CYAN;
        st = "CLEAR";
    } else if (g_hun.state == HS_CHASE || g_hun.state == HS_HUNT || hunt_linger > 0u) {
        /* (RPS tested bit 3, which is always 0 when the blink redraws.) */
        led = (frame_cnt & 16u) ? UI_LED_RED : UI_LED_OFF;
        st = "HUNT!";
    } else if (g_hun.state == HS_DECOY) {
        led = UI_LED_CYAN;
        st = "DECOY";
    } else if (g_hun.state == HS_SEARCH) {
        led = UI_LED_GOLD;
        st = "SRCH ";
    }
    ui_tile(32, ROW_TOP, led);
    ui_str(33, ROW_TOP, st);

    /* Primary submarine instrument readouts */
    ui_clear_row(ROW_INST);
    ui_tile(3, ROW_INST, UI_ICO_GEM);
    ui_num(4, ROW_INST, g_son.held, 2, FALSE);

    ui_tile(9, ROW_INST, UI_ICO_HOME);
    ui_num(10, ROW_INST, g_son.back, 2, FALSE);
    ui_char(12, ROW_INST, '/');
    ui_num(13, ROW_INST, NPRIZES, 2, FALSE);

    ui_tile(18, ROW_INST, UI_ICO_DECOY);
    ui_num(19, ROW_INST, g_dec.left, 1, TRUE);

    ui_tile(23, ROW_INST, UI_ICO_SECTOR);
    ui_char(24, ROW_INST, (char)('A' + g_son.sx));
    ui_char(25, ROW_INST, (char)('0' + g_son.sy));

    ui_tile(29, ROW_INST, UI_ICO_AIR);
    ui_draw_air_bar(30, ROW_INST, 8, g_son.air, AIR_MAX, (g_son.air < 40u) && (frame_cnt & 16u));

    /* Contextual status ticker */
    const char *line = "B:PING  A:DECOY  C:CHART  START:QUIT";
    if (ticker_timer > 0u && ticker_msg)
        line = ticker_msg;
    else if (g_son.filling)
        line = "AIR POCKET - REFILLING TANKS...";
    else if (g_son.air < 40u)
        line = "WARNING: AIR LOW! FIND SURFACE/POCKET";
    else if (g_hun.state == HS_CHASE)
        line = "ALERT: HUNTER IN PURSUIT! OUTRUN IT!";
    ui_center(ROW_TICK, line);

    hud_state = g_hun.state;
    hud_dirty = FALSE;
}

/* ------------------------------------------------------------------ */
/* Gameplay: events, sprites                                          */
/* ------------------------------------------------------------------ */

static void update_music_director(void)
{
    /* RPS also picks the music and its layers here (milestone 4). */
    if (g_hun.state == HS_CHASE || g_hun.state == HS_HUNT)
        hunt_linger = 30u; /* 30 * 4 = 120 frames (2 seconds) */
    else if (hunt_linger > 0u && --hunt_linger == 0u)
        hud_dirty = TRUE;
}

static void trigger_dive_end(uint8_t why)
{
    end_reason = why;
    over_timer = 150u; /* 2.5s dramatic beat before the finale */
    game_state = ST_OVER_DELAY;
    g_hun.blip_t = 0u;

    if (why == END_WIN) {
        sfx_player(SFX_VICTORY, 9u);
        set_ticker("ALL 40 PRIZES HOME! WELL DONE!", 160u);
    } else {
        sfx_enemy(SFX_CAUGHT, 9u);
        set_ticker(why == END_CAUGHT ? "SOMETHING IN THE DARK FOUND YOU!" : "OUT OF AIR! THE DIVE IS OVER!", 160u);
    }
}

static void dispatch_events(void)
{
    uint8_t ev = g_son.event;
    if (ev == EV_NONE)
        return;
    g_son.event = EV_NONE;

    switch (ev) {
    case EV_PRIZE_GET:
        sfx_player(SFX_PRIZE_GET, 6u);
        set_ticker("PRIZE ABOARD! BRING IT TO SURFACE", 120u);
        break;
    case EV_PRIZE_HOME:
        sfx_player(SFX_PRIZE_HOME, 7u);
        set_ticker("PRIZES BANKED AT SURFACE!", 120u);
        break;
    case EV_WIN:
        trigger_dive_end(END_WIN);
        break;
    case EV_HUD:
        hud_dirty = TRUE;
        break;
    case EV_CAUGHT:
        trigger_dive_end(END_CAUGHT);
        break;
    case EV_NO_AIR:
        trigger_dive_end(END_AIR);
        break;
    case EV_HUN_ENTER:
        sfx_enemy(SFX_DREAD, 5u);
        hud_dirty = TRUE;
        break;
    case EV_FIRST_SEEN:
        sfx_enemy(SFX_STING, 7u);
        set_ticker("CONTACT! SOMETHING MOVES IN THE DARK!", 130u);
        break;
    case EV_PRIZE_GLINT:
        sfx_player(SFX_PRIZE_GLINT, 2u);
        break;
    case EV_DECOY_PING:
        sfx_player(SFX_DECOY_PING, 3u);
        break;
    case EV_HUN_FOUND:
        sfx_enemy(SFX_STING, 8u);
        set_ticker("SONAR LOCK! HUNTER FOUND YOU!", 130u);
        break;
    case EV_DECOY_DROP:
        sfx_player(SFX_DECOY_DROP, 5u);
        set_ticker("DECOY DEPLOYED - GET CLEAR!", 100u);
        break;
    case EV_BOOM:
        sfx_enemy(SFX_BOOM, 8u);
        set_ticker("DECOY DETONATED - HUNTER DESTROYED!", 140u);
        break;
    case EV_BUMP:
        sfx_enemy(SFX_BUMP, 1u);
        break;
    default:
        break;
    }
}

static void render_game_sprites(bool caught_flash)
{
    int16_t sx = (int16_t)(g_son.sub_x >> 8);
    int16_t sy = (int16_t)((g_son.sub_y >> 8) + PLAY_Y0);

    /* 0. Player submarine (animated propeller) */
    uint8_t sframe = g_son.joy ? (uint8_t)((frame_cnt >> 2) & 1u) : (uint8_t)((frame_cnt >> 4) & 1u);
    spr_place(SPR_SUB, SPR(SUB, sframe, g_son.face), sx, sy);

    /* 1. Hunter submarine blip */
    if (caught_flash && end_reason == END_CAUGHT && (frame_cnt & 4u))
        spr_place(SPR_HUNTER, SPR(HUNTER, 0, FALSE), sx, sy);
    else if (g_hun.blip_t > 0u && (g_hun.blip_t >= 20u || (frame_cnt & 2u) == 0u))
        spr_place(SPR_HUNTER, SPR(HUNTER, (frame_cnt >> 2) & 1u, g_hun.blip_f),
                  (int16_t)g_hun.blip_x, (int16_t)(g_hun.blip_y + PLAY_Y0));
    else
        spr_hide(SPR_HUNTER);
    /* Caught: hunter and sub flash in turn. */
    if (caught_flash && end_reason == END_CAUGHT && (frame_cnt & 4u))
        spr_hide(SPR_SUB);

    /* 2..5. Gold treasure gems (sparkling 4-frame animation) */
    for (uint8_t i = 0; i < PRIZE_SLOTS; i++) {
        uint8_t pt = g_son.p_t[i];
        if (pt > 0u && (pt >= 25u || (frame_cnt & 2u) == 0u))
            spr_place((uint8_t)(SPR_GEM_BASE + i), SPR(GEM, ((frame_cnt >> 3) + i) & 3u, FALSE),
                      (int16_t)g_son.p_x[i], (int16_t)(g_son.p_y[i] + PLAY_Y0));
        else
            spr_hide((uint8_t)(SPR_GEM_BASE + i));
    }

    /* 6..8. Decoy beacons in the current screen */
    for (uint8_t i = 0; i < DECOY_MAX; i++) {
        const decoy_t *d = &g_dec.slot[i];
        if (d->on && d->scr == g_son.scr)
            spr_place((uint8_t)(SPR_DEC_BASE + i), SPR(DECOY, d->flash ? 2u : ((frame_cnt >> 4) & 1u), FALSE),
                      (int16_t)d->x, (int16_t)(d->y + PLAY_Y0));
        else
            spr_hide((uint8_t)(SPR_DEC_BASE + i));
    }

    /* 9..12. Off-screen hunter ping bearing pips (1..4 crimson radar dots) */
    bool show_bear = (g_hun.b_t > 0u) && (g_hun.b_t >= 30u || (frame_cnt & 2u) == 0u);
    for (uint8_t i = 0; i < 4u; i++) {
        if (show_bear && i < g_hun.b_n) /* larger pips closer, smaller farther */
            spr_place((uint8_t)(SPR_BEAR_BASE + i), SPR(PIP, i < 2u ? 0u : 1u, FALSE),
                      g_hun.b_x[i], (int16_t)(g_hun.b_y[i] + PLAY_Y0));
        else
            spr_hide((uint8_t)(SPR_BEAR_BASE + i));
    }

    /* 13. Underwater decoy detonation shockwave (4 frames of 6) */
    if (g_hun.boom_t > 0u) {
        uint8_t t = (uint8_t)(24u - g_hun.boom_t);
        spr_place(SPR_BOOM, SPR(BOOM, t < 6u ? 0u : (t < 12u ? 1u : (t < 18u ? 2u : 3u)), FALSE),
                  g_hun.boom_x, (int16_t)(g_hun.boom_y + PLAY_Y0));
    } else {
        spr_hide(SPR_BOOM);
    }

    /* 14..19. Rising engine wake & air-pocket bubbles */
    for (uint8_t i = 0; i < MAX_BUBBLES; i++) {
        const bubble_t *b = &g_son.bubbles[i];
        if (b->life > 0u)
            spr_place((uint8_t)(SPR_BUB_BASE + i), SPR(BUBBLE, b->big ? 1u : 0u, FALSE), b->x, (int16_t)(b->y + PLAY_Y0));
        else
            spr_hide((uint8_t)(SPR_BUB_BASE + i));
    }

    /* 20..35. Live expanding 16-spark sonar wavefront ring */
    uint8_t rframe = (g_son.ping_dist > 36u) ? 1u : 0u;
    uint16_t rattr = SPR_ATTR(RING_GREEN, rframe, FALSE);
    if (g_son.ping_kind == PING_HUNTER)
        rattr = SPR_ATTR(RING_RED, rframe, FALSE);
    else if (g_son.ping_kind == PING_DECOY)
        rattr = SPR_ATTR(RING_CYAN, rframe, FALSE);
    for (uint8_t k = 0; k < 16u; k++) {
        uint8_t ri = (uint8_t)(k << 2);
        if (g_son.ping_steps > 0u && g_son.ralive[ri])
            spr_place((uint8_t)(SPR_RING_BASE + k), rattr, RING_GREEN_SIZE,
                      (int16_t)(g_son.rx[ri] >> 8), (int16_t)((g_son.ry[ri] >> 8) + PLAY_Y0));
        else
            spr_hide((uint8_t)(SPR_RING_BASE + k));
    }
}

static void start_dive(void)
{
    sonar_init_dive();
    if (test_lit)
        light_all();
    end_reason = END_NONE;
    hunt_linger = 0u;
    click_cd = 0u;
    ticker_timer = 0u;
    ticker_msg = NULL;
    game_state = ST_PLAY;
    draw_game_hud();
}

static void update_play(void)
{
    uint8_t scr = g_son.scr;
    g_son.joy = (uint8_t)(in_held & 0x0Fu);
    sonar_move();
    if (test_lit) {
        g_son.fade_tick = 0; /* never even: no row fades */
        if (g_son.scr != scr)
            light_all();
    }
    PROF(PF_MOVE);
    sonar_tick();
    PROF(PF_SONAR);
    hunter_tick();
    PROF(PF_HUNTER);
    decoy_tick();
    PROF(PF_DECOY);

    if (in_pressed & IN_PING) {
        sonar_ping((uint16_t)(g_son.sub_x >> 8), (uint16_t)(g_son.sub_y >> 8), PING_SUB);
        hunter_hear_sub();
        sfx_player(SFX_PING, 4u);
        hud_dirty = TRUE;
    }
    if (in_pressed & IN_DECOY)
        decoy_drop();

    PROF(PF_PING);
    dispatch_events();

    /* Hunter ping audio */
    if (g_hun.psnd) {
        sfx_enemy(g_hun.psnd == 2u ? SFX_HPING_NEAR : SFX_HPING_FAR, 6u);
        g_hun.psnd = 0u;
    }

    /* Live underwater synthesis: chase clicks, bubbles, low-air pip, cave echoes */
    if (g_hun.state == HS_CHASE || g_hun.state == HS_HUNT) {
        if (click_cd > 0u) {
            click_cd--;
        } else {
            sfx_click();
            click_cd = (uint8_t)((g_hun.hlen >> 1) + 6u);
        }
    } else if (g_son.filling) {
        if ((frame_cnt & 3u) == 0u)
            sfx_bubble(rng_byte());
    } else if (g_son.air < 40u) {
        if ((frame_cnt & 31u) == 0u)
            sfx_air_pip();
    } else if (g_son.ping_hits > 0u) {
        sfx_echo(g_son.ping_dist, g_son.ping_hits);
    }

    if ((frame_cnt & 3u) == 0u && end_reason == END_NONE)
        update_music_director();

    if (ticker_timer > 0u && --ticker_timer == 0u)
        hud_dirty = TRUE;

    /* Blink the air gauge / hunt LED */
    if ((frame_cnt & 15u) == 0u && (g_son.air < 40u || hunt_linger > 0u))
        hud_dirty = TRUE;
    /* RPS left an old threat tag up until something else redrew the HUD. */
    /* It takes 37 lines, so it waits a frame when this one is late already
     * (a new screen, a ping and the hunter's search together). */
    if (g_hun.state != hud_state)
        hud_dirty = TRUE;
    if (hud_dirty && video_line() < HUD_LINE)
        draw_game_hud();
    PROF(PF_HUD);
    render_game_sprites(FALSE);
    PROF(PF_SPRITES);
}

/* ------------------------------------------------------------------ */
/* Main loop                                                          */
/* ------------------------------------------------------------------ */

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
        PROF(PF_COMMIT);
        prof_end();
        if (frame_count) {
            u16 l = video_line();
            if (vint_count == last && l > frame_end_max)
                frame_end_max = l;
        }
        SYS_doVBlankProcess();
        u16 now = vint_count;
        if (frame_count)
            lag_frames += (u16)(now - last - 1u);
        last = now;
        frame_count++;
        frame_cnt++;
#ifdef PROFILE
        prof_vint = now;
#endif
        PROF(PF_START);

        input_update();
        if (test_dive) {
            start_dive();
            last = vint_count;
            test_dive = 0;
        }
        if (test_goto) {
            world_load_screen((u8)(test_goto - 1u));
            if (test_lit)
                light_all();
            g_son.event = EV_HUD;
            test_goto = 0;
        }

        switch (game_state) {
        case ST_PLAY:
            update_play();
            video_animate(frame_cnt);
            break;

        case ST_OVER_DELAY:
            if (hud_dirty)
                draw_game_hud();
            render_game_sprites(TRUE);
            video_animate(frame_cnt);
            if (--over_timer == 0u) {
                /* The finale screen is milestone 3's: until then, a line. */
                ui_center(ROW_TICK, "PRESS B TO DIVE AGAIN");
                game_state = ST_FINALE;
            }
            break;

        case ST_FINALE:
            if (in_pressed & IN_PING) {
                start_dive();
                last = vint_count;
            }
            break;
        }
    }
    return 0;
}
