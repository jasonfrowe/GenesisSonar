/* Genesis Sonar: RP6502_Sonar's main.c, its game states and loop. */
#include <genesis.h>
#include "game.h"
#include "input.h"
#include "math_fixed.h"
#include "save.h"
#include "music.h"
#include "sfx.h"
#include "video.h"
#include "world.h"

typedef enum {
    ST_TITLE = 0,
    ST_PLAY,
    ST_CHART,
    ST_QUIT_CONFIRM,
    ST_OVER_DELAY,
    ST_FINALE
} game_state_t;

static uint8_t frame_cnt;
static game_state_t quit_return_state;
static bool new_record;

/* Title screen state */
static uint8_t t_r;
static uint8_t t_pause;
static uint8_t t_hun_t;
static uint8_t t_gem_t;
static uint8_t t_hint;
static uint8_t t_cur_dig;
static uint8_t t_blink;
static uint8_t t_hint_last;

static uint8_t over_timer;
static uint8_t hunt_linger; /* frames / 4 the HUNT! light stays on */
static uint8_t click_cd;
static bool hud_dirty;
static const char *hud_said; /* the status line as last drawn */
static const char *ticker_msg;
static uint8_t ticker_timer;
static ui_color_t ticker_color;

/* For the play scripts in tests/: volatile, or LTO drops them. */
volatile uint8_t game_state; /* ST_* */
volatile uint8_t end_reason; /* END_* */
volatile u16 frame_count;
volatile u16 tick_count; /* the game's steps: 60 a second, on PAL too */
volatile u16 lag_frames;    /* frames the game logic overran */
volatile u16 frame_end_max; /* the latest a frame's logic ended, in lines from the vblank: 262 a frame */
volatile u8 test_lit;       /* 1: every wall lit, and no fade */
volatile u8 test_goto;      /* poke a screen's number + 1: the sub goes there, where it is */
volatile u8 test_dive;      /* poke 1: a new dive in the cave of g_world.seed */
static volatile u16 vint_count;
static u16 last_vint; /* vint_count when this frame began */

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

/* A change of screen, or making a cave: that frame may run over. */
static bool screen_changed;
static void frame_resync(void)
{
    screen_changed = TRUE;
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

#define HUD_LINE 130 /* of 262 from the vblank */
#define HUNTER_LINE 55
/* RPS's game runs at 60 frames a second. At PAL's 50, every fifth frame owes
 * one more step, taken when the frame has room for it: before this line. */
#define PAL_EXTRA_LINE 130

static void set_ticker(ui_color_t color, const char *msg, uint8_t frames)
{
    ticker_color = color;
    ticker_msg = msg;
    ticker_timer = frames;
    hud_dirty = TRUE;
}

static void roll_random_seed(void)
{
    for (uint8_t i = 0; i < 4; i++)
        g_world.seed[i] = rng_mod(10u);
}

/* Copies a cave's four digits into a line of text. */
static void put_seed(char *at)
{
    for (uint8_t i = 0; i < 4; i++)
        at[i] = (char)('0' + g_world.seed[i]);
}

/* A number of two digits, the first blank if it is 0. */
static void put_2(char *at, uint8_t n)
{
    at[0] = (n >= 10u) ? (char)('0' + n / 10u) : ' ';
    at[1] = (char)('0' + n % 10u);
}

/* The sectors seen, of 100, in three places. */
static void put_explored(char *at)
{
    uint8_t vc = g_world.visited_count;
    at[0] = (vc >= 100u) ? '1' : ' ';
    at[1] = (vc >= 10u) ? (char)('0' + vc / 10u % 10u) : ' ';
    at[2] = (char)('0' + vc % 10u);
}

/* ------------------------------------------------------------------ */
/* HUD                                                                */
/* ------------------------------------------------------------------ */

/* What the top line says when no message is up: nothing, if all is quiet. */
static const char *hud_status(ui_color_t *color)
{
    *color = UI_CYAN;
    if (g_son.filling)
        return "AIR POCKET - REFILLING TANKS";
    *color = UI_RED;
    if (g_son.air < 40u)
        return (frame_cnt & 16u) ? "AIR LOW! FIND SURFACE OR POCKET" : "";
    if (g_hun.state == HS_CHASE)
        return "HUNTER IN PURSUIT! OUTRUN IT!";
    if (g_hun.state == HS_HUNT || hunt_linger > 0u)
        return "HUNTER CLOSING IN";
    *color = UI_GOLD;
    if (g_hun.state == HS_SEARCH)
        return "HUNTER SEARCHING";
    *color = UI_CYAN;
    if (g_hun.state == HS_DECOY)
        return "HUNTER DRAWN TO DECOY";
    return "";
}

static void draw_game_hud(void)
{
    ui_color_t color = ticker_color;
    ui_color_t status_color;
    const char *line = hud_said = hud_status(&status_color);
    /* The keys (the only white message) give way to a warning. */
    if (ticker_timer > 0u && ticker_msg && (ticker_color != UI_WHITE || !*line))
        line = ticker_msg;
    else
        color = status_color;
    ui_color(color);
    ui_center(ROW_MSG, line);
    ui_color(UI_WHITE);

    ui_clear_row(ROW_INST);
    ui_tile(2, ROW_INST, UI_ICO_GEM);
    ui_num(3, ROW_INST, g_son.held, g_son.held >= 10u ? 2 : 1, FALSE);

    uint8_t w = g_son.back >= 10u ? 2 : 1;
    ui_tile(8, ROW_INST, UI_ICO_HOME);
    ui_num(9, ROW_INST, g_son.back, w, FALSE);
    ui_char((uint8_t)(9u + w), ROW_INST, '/');
    ui_num((uint8_t)(10u + w), ROW_INST, NPRIZES, 2, FALSE);

    ui_tile(17, ROW_INST, UI_ICO_DECOY);
    ui_num(18, ROW_INST, g_dec.left, 1, TRUE);

    ui_tile(22, ROW_INST, UI_ICO_SECTOR);
    ui_char(23, ROW_INST, (char)('A' + g_son.sx));
    ui_char(24, ROW_INST, (char)('0' + g_son.sy));

    ui_tile(29, ROW_INST, UI_ICO_AIR);
    ui_draw_air_bar(30, ROW_INST, 8, g_son.air, AIR_MAX, (g_son.air < 40u) && !(frame_cnt & 16u));

    hud_dirty = FALSE;
}

/* ------------------------------------------------------------------ */
/* Gameplay: events, sprites                                          */
/* ------------------------------------------------------------------ */

static void update_music_director(void)
{
    if (g_hun.state == HS_CHASE || g_hun.state == HS_HUNT)
        hunt_linger = 30u; /* 30 * 4 = 120 frames (2 seconds) */
    else if (hunt_linger > 0u && --hunt_linger == 0u)
        hud_dirty = TRUE;

    /* More instruments the nearer the hunter, or the deeper the sub */
    if (hunt_linger > 0u) {
        uint8_t d = hunter_dist_to_sub(NULL, NULL);
        music_play(MUS_HUNT, (d < 16u) ? 2u : ((d < 32u) ? 1u : 0u));
    } else {
        music_play(MUS_DIVE, (g_son.sy <= 2u) ? 0u : ((g_son.sy <= 5u) ? 1u : 2u));
    }
}

static void trigger_dive_end(uint8_t why)
{
    end_reason = why;
    over_timer = 150u; /* 2.5s dramatic beat before the finale */
    game_state = ST_OVER_DELAY;
    g_hun.blip_t = 0u;

    if (why == END_WIN) {
        sfx_player(SFX_VICTORY, 9u);
        set_ticker(UI_GREEN, "ALL 40 PRIZES HOME! WELL DONE!", 160u);
    } else {
        music_stop();
        sfx_enemy(SFX_CAUGHT, 9u);
        set_ticker(UI_RED, why == END_CAUGHT ? "SOMETHING IN THE DARK FOUND YOU!" : "OUT OF AIR! THE DIVE IS OVER!", 160u);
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
        set_ticker(UI_GOLD, "PRIZE ABOARD! BRING IT TO SURFACE", 120u);
        break;
    case EV_PRIZE_HOME:
        sfx_player(SFX_PRIZE_HOME, 7u);
        set_ticker(UI_GREEN, "PRIZES BANKED AT SURFACE!", 120u);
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
        set_ticker(UI_RED, "CONTACT! SOMETHING MOVES IN THE DARK!", 130u);
        break;
    case EV_PRIZE_GLINT:
        sfx_player(SFX_PRIZE_GLINT, 2u);
        break;
    case EV_DECOY_PING:
        sfx_player(SFX_DECOY_PING, 3u);
        break;
    case EV_HUN_FOUND:
        sfx_enemy(SFX_STING, 8u);
        set_ticker(UI_RED, "SONAR LOCK! HUNTER FOUND YOU!", 130u);
        break;
    case EV_DECOY_DROP:
        sfx_player(SFX_DECOY_DROP, 5u);
        set_ticker(UI_CYAN, "DECOY DEPLOYED - GET CLEAR!", 100u);
        break;
    case EV_BOOM:
        sfx_enemy(SFX_BOOM, 8u);
        set_ticker(UI_GREEN, "DECOY DETONATED - HUNTER DESTROYED!", 140u);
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

/* The game's screen, over whatever was up: from a new dive, the chart, or the
 * quit box. */
static void show_game(void)
{
    game_state = ST_PLAY;
    hud_bg_init_game();
    ui_clear();
    cave_mark_all();
    draw_game_hud();
    render_game_sprites(FALSE);
    frame_resync();
}

static void start_dive(void)
{
    spr_hide_all();
    video_forget_depth();
    sonar_init_dive();
    if (test_lit)
        light_all();
    memcpy(g_save.last_seed, g_world.seed, 4);
    save_store();
    end_reason = END_NONE;
    new_record = FALSE;
    hunt_linger = 0u;
    click_cd = 0u;
    music_play(MUS_DIVE, 0u);
    set_ticker(UI_WHITE, "B:PING  A:DECOY  C:CHART", 240u);
    show_game();
}

static void enter_chart(void);
static void enter_quit_confirm(game_state_t from);

static void update_play(void)
{
    if (in_pressed & IN_RESET) {
        enter_quit_confirm(ST_PLAY);
        return;
    }
    if (in_pressed & IN_CHART) {
        sfx_player(SFX_MENU_TICK, 3u);
        enter_chart();
        return;
    }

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

    /* Blink the air gauge */
    if ((frame_cnt & 15u) == 0u && g_son.air < 40u)
        hud_dirty = TRUE;
    /* RPS left an old threat tag up until something else redrew the HUD. */
    ui_color_t c;
    if (hud_status(&c) != hud_said)
        hud_dirty = TRUE;
    /* Drawing takes some 35 lines, so it waits a frame when this one is late
     * already (a new screen, a ping and the hunter's search together). */
    if (hud_dirty && video_line() < HUD_LINE + PAL_SLACK)
        draw_game_hud();
    PROF(PF_HUD);
    render_game_sprites(FALSE);
    PROF(PF_SPRITES);
}

/* ------------------------------------------------------------------ */
/* Title                                                              */
/* ------------------------------------------------------------------ */

#define TITLE_CX 160
#define TITLE_CY 108

static void title_draw_cave_line(void)
{
    ui_color(UI_CYAN);
    if (g_world.random_seed) {
        ui_center(22, "CAVE: RANDOM");
    } else {
        char buf[] = "CAVE: 0000";
        put_seed(&buf[6]);
        if (t_blink & 16u)
            buf[6 + t_cur_dig] = '_';
        ui_center(22, buf);
    }
}

static void title_draw_hint(uint8_t idx)
{
    static const char *const hints[5] = {
        "PRESS B TO DIVE",
        "FIND 40 PRIZES, BRING THEM UP",
        "B: PING   A: DECOY   C: CHART",
        "EVERY PING IS HEARD",
        "D-PAD: CAVE NUMBER   A: RANDOM"
    };
    static const uint8_t cols[5] = {UI_GREEN, UI_GOLD, UI_WHITE, UI_RED, UI_CYAN};
    ui_color(cols[idx]);
    if (idx == 0u && (frame_cnt & 32u) == 0u)
        ui_clear_row(20);
    else
        ui_center(20, hints[idx]);
}

static void enter_title(void)
{
    game_state = ST_TITLE;
    end_reason = END_NONE;
    t_r = 0;
    t_pause = 0;
    t_hun_t = 0;
    t_gem_t = 0;
    t_hint = 0;
    t_hint_last = 0xFFu;
    t_blink = 0;

    spr_hide_all();
    video_forget_depth();
    video_set_cave_depth(0);
    ui_clear();
    scope_bg_fill();

    ui_draw_logo(4, 1);
    ui_color(UI_CYAN);
    ui_center(7, "A PING IN THE DARK");
    ui_line(4, 19, 32);
    title_draw_cave_line();
    music_play(MUS_TITLE, 0u);

    char bbuf[] = "BEST DIVE:  0 OF 40";
    put_2(&bbuf[11], g_save.best_dive);
    ui_color(UI_GOLD);
    ui_center(24, bbuf);
    ui_color(UI_GREEN);
    ui_center(26, "GENESIS EDITION - JASON ROWE 2026");
    frame_resync();
}

static void update_title(void)
{
    /* Stir RNG continuously so RANDOM dives depend on exact press timing */
    (void)rng_byte();

    /* Animated sonar ping demo in the middle of the scope (RPS's ring grew to
     * 54 pixels; there is room for 44) */
    if (t_r == 0u && t_pause == 0u)
        sfx_player(SFX_PING, 2u);

    if (t_r < 44u) {
        t_r++;
        bool hidden = (t_r > 36u && (frame_cnt & 1u));
        for (uint8_t k = 0; k < 24u; k++) {
            if (hidden) {
                spr_hide((uint8_t)(SPR_RING_BASE + k));
            } else {
                uint8_t ang = (uint8_t)((uint16_t)(k * 32u) / 3u + (t_r >> 2));
                spr_place((uint8_t)(SPR_RING_BASE + k), SPR(RING_GREEN, t_r > 30u ? 1u : 0u, FALSE),
                          (int16_t)(TITLE_CX + ((cos256(ang) * t_r) >> 8)),
                          (int16_t)(TITLE_CY + ((sin256(ang) * t_r) >> 8)));
            }
        }
        if (t_r == 34u) {
            t_gem_t = 72u;
            sfx_player(SFX_PRIZE_GLINT, 1u);
        }
        if (t_r == 40u)
            t_hun_t = 68u;
    } else {
        for (uint8_t k = 0; k < 24u; k++)
            spr_hide((uint8_t)(SPR_RING_BASE + k));
        if (++t_pause >= 60u) {
            t_pause = 0u;
            t_r = 0u;
        }
    }

    /* Bobbing player submarine */
    int16_t bob = (int16_t)((sin256((uint8_t)(frame_cnt << 1)) * 2) >> 8);
    uint8_t sf = (uint8_t)((frame_cnt >> 3) & 1u);
    spr_place(SPR_SUB, SPR(SUB, sf, FALSE), TITLE_CX, (int16_t)(TITLE_CY + bob));

    /* Glinting gold gem on the left as ring sweeps past */
    if (t_gem_t > 0u)
        t_gem_t--;
    if (t_gem_t >= 20u || (t_gem_t && (frame_cnt & 2u) == 0u))
        spr_place(SPR_GEM_BASE, SPR(GEM, (frame_cnt >> 3) & 3u, FALSE), TITLE_CX - 38, TITLE_CY - 4);
    else
        spr_hide(SPR_GEM_BASE);

    /* Lurking red hunter on the right as ring sweeps past */
    if (t_hun_t > 0u)
        t_hun_t--;
    if (t_hun_t >= 20u || (t_hun_t && (frame_cnt & 2u) == 0u))
        spr_place(SPR_HUNTER, SPR(HUNTER, sf, TRUE), TITLE_CX + 42, (int16_t)(TITLE_CY + 8 - bob));
    else
        spr_hide(SPR_HUNTER);

    /* Rotating hint banner every 128 frames */
    if ((frame_cnt & 127u) == 0u && ++t_hint == 5u)
        t_hint = 0u;
    if ((t_hint == 0u && (frame_cnt & 31u) == 0u) || t_hint != t_hint_last) {
        title_draw_hint(t_hint);
        t_hint_last = t_hint;
    }

    /* Cave seed editing controls */
    bool seed_changed = false;
    uint8_t *dig = &g_world.seed[t_cur_dig];
    if (in_pressed & IN_DECOY) {
        g_world.random_seed = true;
        t_blink = 0u;
        sfx_player(SFX_MENU_TICK, 3u);
        seed_changed = true;
    } else if (in_pressed & (IN_UP | IN_DOWN | IN_LEFT | IN_RIGHT)) {
        t_blink = 180u;
        sfx_player(SFX_MENU_TICK, 3u);
        if (g_world.random_seed) {
            g_world.random_seed = false;
            t_cur_dig = 0u;
        } else if (in_pressed & IN_RIGHT) {
            if (t_cur_dig < 3u) t_cur_dig++;
        } else if (in_pressed & IN_LEFT) {
            if (t_cur_dig > 0u) t_cur_dig--;
        } else if (in_pressed & IN_UP) {
            *dig = (*dig >= 9u) ? 0u : (uint8_t)(*dig + 1u);
        } else {
            *dig = (*dig == 0u) ? 9u : (uint8_t)(*dig - 1u);
        }
        seed_changed = true;
    }
    if (t_blink > 0u) {
        t_blink--;
        if ((t_blink & 15u) == 15u || t_blink == 0u)
            seed_changed = true;
    }
    if (seed_changed)
        title_draw_cave_line();

    /* B dives; so does Start, which a Genesis player tries first */
    if (in_pressed & (IN_PING | IN_RESET)) {
        if (g_world.random_seed)
            roll_random_seed();
        start_dive();
    }
}

/* ------------------------------------------------------------------ */
/* Sector chart                                                       */
/* ------------------------------------------------------------------ */

#define CHART_COL 6 /* sector A0 */
#define CHART_ROW 5

static void enter_chart(void)
{
    game_state = ST_CHART;
    spr_hide_all();
    ui_clear();
    hud_bg_init_chart();

    char hdr[] = "SECTOR CHART   CAVE 0000";
    put_seed(&hdr[20]);
    ui_color(UI_GREEN);
    ui_center(1, hdr);
    ui_line(2, 2, 36);
    ui_color(UI_WHITE);

    /* Column labels A..J (each sector is 2 tiles wide) */
    for (uint8_t c = 0; c < WORLD_COLS; c++)
        ui_char((uint8_t)(CHART_COL + c * 2u), CHART_ROW - 2, (char)('A' + c));

    uint8_t s = 0;
    for (uint8_t r = 0; r < WORLD_ROWS; r++) {
        uint8_t row = (uint8_t)(CHART_ROW + r * 2u);
        ui_char(CHART_COL - 2, row, (char)('0' + r));
        for (uint8_t c = 0; c < WORLD_COLS; c++, s++) {
            uint8_t t = UI_CH_UNVISITED;
            if (s == g_son.scr) {
                t = UI_CH_CUR;
            } else if (g_world.scr_visited[s]) {
                if (s == g_world.start_scr) {
                    t = UI_CH_SURF;
                } else if (g_world.scr_has_prize[s]) {
                    t = UI_CH_PRIZE;
                } else if (g_world.scr_has_air[s]) {
                    t = UI_CH_AIR;
                } else {
                    /* Combine left & right room external openings into N/E/S/W mask */
                    uint8_t ml = g_world.rmask[(uint8_t)(s * 2u)];
                    uint8_t mr = g_world.rmask[(uint8_t)(s * 2u + 1u)];
                    t = (uint8_t)(UI_CH_BASE + (((ml | mr) & 5u) | (mr & 2u) | (ml & 8u)));
                }
            }
            ui_tile((uint8_t)(CHART_COL + c * 2u), row, t);
        }
    }

    /* Legend on the right */
    static const struct { uint8_t tile; const char *name; } legend[6] = {
        {UI_CH_CUR, "YOU"}, {UI_CH_SURF, "SURFACE"}, {UI_CH_PRIZE, "PRIZE"},
        {UI_CH_AIR, "AIR"}, {UI_CH_BASE + 15, "VISITED"}, {UI_CH_UNVISITED, "DARK"},
    };
    for (uint8_t i = 0; i < 6; i++) {
        ui_tile(28, (uint8_t)(CHART_ROW + i * 2u), legend[i].tile);
        ui_str(30, (uint8_t)(CHART_ROW + i * 2u), legend[i].name);
    }
    char home[] = " 0/40", held[] = " 0";
    put_2(home, g_son.back);
    put_2(held, g_son.held);
    ui_tile(28, 19, UI_ICO_HOME);
    ui_str(30, 19, home);
    ui_tile(28, 21, UI_ICO_GEM);
    ui_str(30, 21, held);

    ui_line(2, 25, 36);
    char foot[] = "EXPLORED   0/100     C: RESUME";
    put_explored(&foot[9]);
    ui_color(UI_CYAN);
    ui_center(26, foot);
    frame_resync();
}

static void update_chart(void)
{
    /* Blink current sector tile */
    if ((frame_cnt & 15u) == 0u)
        ui_tile((uint8_t)(CHART_COL + g_son.sx * 2u), (uint8_t)(CHART_ROW + g_son.sy * 2u),
                (frame_cnt & 16u) ? UI_CH_CUR : UI_CH_BASE + 15);

    if (in_pressed & (IN_CHART | IN_DECOY | IN_PING)) {
        sfx_player(SFX_MENU_TICK, 3u);
        show_game();
    } else if (in_pressed & IN_RESET) {
        enter_quit_confirm(ST_CHART);
    }
}

/* ------------------------------------------------------------------ */
/* Quit box                                                           */
/* ------------------------------------------------------------------ */

static void enter_quit_confirm(game_state_t from)
{
    sfx_player(SFX_MENU_TICK, 5u);
    quit_return_state = from;
    if (from == ST_CHART)
        show_game();
    game_state = ST_QUIT_CONFIRM;

    /* The cave goes to the plane now: the box is written over it. */
    video_commit();
    SYS_doVBlankProcess();
    hud_bg_init_quit();
    /* The user's choice, not RPS's: a pause first, with B, the main button, to go on */
    uint8_t row = g_son.held ? QUIT_ROW + 4 : QUIT_ROW + 5;
    ui_color(UI_CYAN);
    ui_center(QUIT_ROW + 2, "PAUSED");
    ui_color(UI_GREEN);
    ui_center(row, "B: RESUME DIVE  ");
    ui_color(UI_WHITE);
    ui_center((uint8_t)(row + 2u), "C: QUIT TO TITLE");
    if (g_son.held) {
        ui_color(UI_GOLD);
        ui_center(QUIT_ROW + 8, "QUITTING LOSES PRIZES ABOARD");
    }
    frame_resync();
}

static void update_quit_confirm(void)
{
    if (in_pressed & IN_CHART) {
        sfx_player(SFX_MENU_TICK, 5u);
        enter_title();
    } else if (in_pressed & (IN_PING | IN_DECOY | IN_RESET)) {
        sfx_player(SFX_MENU_TICK, 4u);
        if (quit_return_state == ST_CHART)
            enter_chart();
        else
            show_game();
    }
}

/* ------------------------------------------------------------------ */
/* Finale                                                             */
/* ------------------------------------------------------------------ */

static void enter_finale(void)
{
    game_state = ST_FINALE;
    sfx_stop_all();
    if (end_reason == END_WIN)
        music_play(MUS_TITLE, 0u);
    if (g_son.back > g_save.best_dive) {
        g_save.best_dive = g_son.back;
        new_record = true;
    }
    if (end_reason == END_WIN && g_save.caves_cleared < 255u)
        g_save.caves_cleared++;
    save_store();

    spr_hide_all();
    ui_clear();
    video_forget_depth();
    video_set_cave_depth(0);
    scope_bg_fill();

    if (end_reason == END_WIN) {
        ui_color(UI_GREEN);
        ui_center(4, "ALL 40 PRIZES ARE HOME!");
        ui_color(UI_WHITE);
        ui_center(7, "THE CAVES ARE QUIET AGAIN");
    } else {
        ui_color(UI_RED);
        ui_center(4, "THE DIVE IS OVER");
        ui_color(UI_WHITE);
        ui_center(7, end_reason == END_CAUGHT ? "SOMETHING IN THE DARK FOUND YOU" : "YOUR AIR RAN OUT");
    }

    char pbuf[] = "PRIZES HOME:  0 OF 40";
    put_2(&pbuf[13], g_son.back);
    ui_color(UI_GOLD);
    ui_center(11, pbuf);
    char bbuf[] = "BEST DIVE:  0 OF 40";
    put_2(&bbuf[11], g_save.best_dive);
    ui_center(13, new_record ? "NEW RECORD!" : bbuf);

    char cbuf[] = "CAVE NUMBER: 0000";
    put_seed(&cbuf[13]);
    ui_color(UI_CYAN);
    ui_center(16, cbuf);
    char ebuf[] = "SECTORS EXPLORED:   0/100";
    put_explored(&ebuf[18]);
    ui_center(18, ebuf);

    spr_place(SPR_SUB, SPR(SUB, 0, FALSE), 160, 172);
    if (end_reason == END_WIN) {
        spr_place(SPR_GEM_BASE, SPR(GEM, 0, FALSE), 124, 172);
        spr_place(SPR_GEM_BASE + 1, SPR(GEM, 0, FALSE), 196, 172);
    } else if (end_reason == END_CAUGHT) {
        spr_place(SPR_HUNTER, SPR(HUNTER, 0, TRUE), 194, 172);
    }
    frame_resync();
}

static void update_finale(void)
{
    if ((frame_cnt & 31u) == 0u) {
        ui_color(UI_GREEN);
        ui_center(24, (frame_cnt & 32u) ? "PRESS B TO CONTINUE" : "");
    }
    if (in_pressed & (IN_PING | IN_RESET))
        enter_title();
}

/* ------------------------------------------------------------------ */
/* Main loop                                                          */
/* ------------------------------------------------------------------ */

/* One step of the game. */
static void tick(void)
{
    tick_count++;
    frame_cnt++;
    sfx_update();

    switch (game_state) {
    case ST_TITLE:
        update_title();
        if (game_state == ST_TITLE)
            video_animate_title(frame_cnt);
        break;

    case ST_PLAY:
        update_play();
        video_animate(frame_cnt);
        break;

    case ST_CHART:
        update_chart();
        break;

    case ST_QUIT_CONFIRM:
        update_quit_confirm();
        break;

    case ST_OVER_DELAY:
        if (hud_dirty)
            draw_game_hud();
        render_game_sprites(TRUE);
        video_animate(frame_cnt);
        if ((in_pressed & IN_RESET) || --over_timer == 0u)
            enter_finale();
        break;

    case ST_FINALE:
        update_finale();
        break;
    }
}

int main(bool hard)
{
    (void)hard;
    SYS_setVIntCallback(on_vint);
    input_init();
    video_init();
    world_init();
    save_load();
    music_init();
    sfx_init();
    g_world.random_seed = true;
    memcpy(g_world.seed, g_save.last_seed, 4);
    enter_title();
    uint8_t pal_owed = 0;

    for (;;) {
        video_commit();
        PROF(PF_COMMIT);
        prof_end();
        u16 l = video_line();
        if (game_state == ST_PLAY && !screen_changed && vint_count == last_vint && l > frame_end_max)
            frame_end_max = l;
        /* On a console a DMA can stall a Z80 that is reading the cartridge, and
         * its notes hang (GenesisGammaForce's; MAME doesn't show it). SGDK can
         * let it off first, for a few lines: only for the big ones. */
        Z80_setForceDelayDMA(DMA_getQueueTransferSize() > 1024);
        SYS_doVBlankProcess();
        u16 now = vint_count;
        if (!screen_changed)
            lag_frames += (u16)(now - last_vint - 1u);
        screen_changed = FALSE;
        last_vint = now;
        frame_count++;
#ifdef PROFILE
        prof_vint = now;
#endif
        PROF(PF_START);

        input_update();
        music_update();
        if (test_dive) {
            start_dive();
            test_dive = 0;
        }
        if (test_goto) {
            world_load_screen((u8)(test_goto - 1u));
            if (test_lit)
                light_all();
            g_son.event = EV_HUD;
            test_goto = 0;
        }

        hunter_limit = (u16)(HUNTER_LINE + PAL_SLACK);
        tick();

        if (IS_PAL_SYSTEM && ++pal_owed >= 5u) {
            u16 at = video_line();
            if (screen_changed) {
                pal_owed = 0;
            } else if (at < PAL_EXTRA_LINE) {
                pal_owed = (uint8_t)(pal_owed - 5u);
                in_pressed = 0; /* seen already */
                hunter_limit = (u16)(at + HUNTER_LINE);
                tick();
            }
        }
    }
    return 0;
}
