/* Shared game state, constants, and module APIs (RP6502_Sonar's game.h) */

#ifndef GAME_H
#define GAME_H

#include <genesis.h>
#include "gen/world_data.h"
#include "video.h"

/* Tile shapes in cave_map (code = shape * 4 + level) */
#define SH_WATER     0u
#define SH_PRIZE     20u
#define SH_SURF      21u
#define SH_ROCK      22u
#define SH_AIR       23u

/* Gameplay constants (faithful to Sonar 7800) */
#define NRAYS        64u
#define PING_STEPS   90u
#define PRIZE_SLOTS  4u
#define POCKET_SLOTS 4u
#define PRIZE_T      100u
#define AIR_MAX      250u
#define AIR_STEP     72u  /* 250 * 72 / 60 = 300s = 5:00 minutes of air */
#define FADE_OUT     3u
#define DECOY_MAX    3u
#define DECOY_PINGS  15u
#define DECOY_FIRST  45u
#define DECOY_GAP    100u

/* Hunter constants */
#define HPING_T      300u
#define HUNT_PING    120u
#define BEAR_T       90u
#define N_PATROL     10u
#define N_HUNT       8u
#define N_CHASE      9u
#define WALK_MAX     40u
#define VIS_MOVE     12u
#define VIS_STILL    6u
#define ENGINE_T     8u
#define BLIP_T       60u
#define HUNTER_FAR   5u
#define NEAR_X       3u
#define NEAR_Y       2u
#define SEE_X        6u
#define SEE_Y        4u
#define BC_MAX       96u

/* Ping visual kinds */
#define PING_SUB     0u
#define PING_HUNTER  1u
#define PING_DECOY   2u

/* Hunter states */
#define HS_PATROL    0u
#define HS_CHASE     1u
#define HS_DECOY     2u
#define HS_HUNT      3u
#define HS_SEARCH    4u

/* Game events (set by simulation, dispatched by main loop) */
#define EV_NONE        0u
#define EV_PRIZE_GET   1u
#define EV_PRIZE_HOME  2u
#define EV_WIN         3u
#define EV_HUD         4u
#define EV_CAUGHT      5u
#define EV_HUN_ENTER   6u
#define EV_FIRST_SEEN  7u
#define EV_PRIZE_GLINT 8u
#define EV_DECOY_PING  9u
#define EV_HUN_FOUND   10u
#define EV_DECOY_DROP  11u
#define EV_NO_AIR      13u
#define EV_BOOM        14u
#define EV_BUMP        15u

/* Game over reasons */
#define END_NONE   0u
#define END_CAUGHT 1u
#define END_AIR    2u
#define END_WIN    3u

/* Bubble particle */
#define MAX_BUBBLES 6u
typedef struct {
    int16_t x;
    int16_t y;
    uint8_t life;
    uint8_t big;
} bubble_t;

/* Decoy slot */
typedef struct {
    uint8_t on;
    uint8_t scr;
    uint16_t x;
    uint16_t y;
    uint16_t wx;
    uint8_t wy;
    uint8_t timer;
    uint8_t pings;
    uint8_t flash;
} decoy_t;

/* World & Cave state */
typedef struct {
    uint8_t seed[4];
    bool random_seed;
    uint8_t rmap[ROOM_COLS * ROOM_ROWS];
    uint8_t rmask[ROOM_COLS * ROOM_ROWS];
    uint8_t start_scr;
    uint16_t start_x;
    uint16_t start_y;
    uint8_t prz_scr[NPRIZES];
    uint8_t prz_cx[NPRIZES];
    uint8_t prz_cy[NPRIZES];
    uint8_t pk_scr[NPOCKETS];
    uint8_t pk_cx[NPOCKETS];
    uint8_t pk_cy[NPOCKETS];

    /* Sector Chart discovery bits (100 screens) */
    uint8_t scr_visited[NSCREENS];
    uint8_t scr_has_air[NSCREENS];
    uint8_t scr_has_prize[NSCREENS];
    uint8_t visited_count;
} world_state_t;

/* Sub, Ping, Prizes, Air state */
typedef struct {
    int32_t sub_x;   /* 8.8 fixed-point pixels in 0..320<<8 */
    int32_t sub_y;   /* 8.8 fixed-point pixels in 0..184<<8 */
    int16_t vx;      /* 8.8 fixed-point px/frame */
    int16_t vy;
    uint8_t face;    /* 0 = right, 1 = left */
    uint8_t joy;     /* bit0=U, 1=D, 2=L, 3=R */

    uint8_t scr;
    uint8_t sx;
    uint8_t sy;
    uint8_t held;
    uint8_t back;
    uint8_t got[8];  /* 1 bit per prize (up to 64) */

    uint8_t air;
    uint8_t airc;
    uint8_t filling;
    uint8_t at_surface;

    /* Active sonar ping ring */
    uint8_t ping_steps;
    uint8_t ping_dist;
    uint8_t ping_kind;
    uint8_t ping_hits;
    uint16_t ox;
    uint16_t oy;
    int32_t rx[NRAYS];
    int32_t ry[NRAYS];
    int16_t rdx[NRAYS];
    int16_t rdy[NRAYS];
    uint8_t ralive[NRAYS];

    /* Fade state */
    uint8_t fade_row;
    uint8_t fade_tick;
    uint8_t fade_pass;

    /* Current screen prizes (up to 4) */
    uint16_t p_x[PRIZE_SLOTS];
    uint16_t p_y[PRIZE_SLOTS];
    uint8_t p_t[PRIZE_SLOTS];
    uint8_t p_id[PRIZE_SLOTS];
    uint8_t p_step[PRIZE_SLOTS];

    /* Current screen air pockets (up to 4) */
    uint8_t a_cx[POCKET_SLOTS];
    uint8_t a_cy[POCKET_SLOTS];
    uint8_t a_step[POCKET_SLOTS];

    /* Underwater wake / refill bubbles */
    bubble_t bubbles[MAX_BUBBLES];
    uint8_t bub_cd;

    /* Pending event (consumed by main loop) */
    uint8_t event;
} sonar_state_t;

/* Hunter state */
typedef struct {
    uint16_t wx;
    uint8_t wy;
    uint8_t dir;     /* 0=U, 1=R, 2=D, 3=L, 0xFF=still */
    uint8_t prog;
    uint8_t speed_n;
    uint8_t state;   /* HS_* */
    uint8_t face;    /* 0=R, 1=L */

    uint8_t scr;
    uint8_t lx;
    uint8_t ly;
    uint16_t x;
    uint16_t y;
    uint8_t dcx;
    uint8_t dcy;
    uint8_t onscr;

    uint16_t blip_x;
    uint16_t blip_y;
    uint8_t blip_t;
    uint8_t blip_f;
    uint8_t seen_ever;
    uint8_t pstep;

    uint8_t eng_t;
    uint16_t ptimer;
    uint8_t pings;
    uint8_t last_scr;
    uint8_t psnd;    /* 0=none, 1=far, 2=near */

    uint8_t b_ang;
    uint8_t b_t;
    uint8_t b_n;
    int16_t b_x[4];
    int16_t b_y[4];
    uint8_t hlen;

    /* Navigation path state */
    uint8_t room;
    uint8_t from;
    uint8_t to;
    uint8_t np;
    uint8_t pi;
    uint16_t px[24];
    uint8_t py[24];
    uint8_t troom;
    uint8_t sr;
    uint8_t look;
    uint8_t nlook;
    uint8_t bc[BC_MAX];
    uint8_t bcn;
    uint8_t lost;
    uint16_t tx;
    uint8_t ty;

    /* Decoy explosion visual */
    uint8_t boom_t;
    int16_t boom_x;
    int16_t boom_y;
} hunter_state_t;

/* Decoy state */
typedef struct {
    uint8_t left;
    decoy_t slot[DECOY_MAX];
} decoy_state_t;

extern world_state_t g_world;
extern sonar_state_t g_son;
extern hunter_state_t g_hun;
extern decoy_state_t g_dec;

/* Module entry points */
void sonar_init_dive(void);
void sonar_move(void);
void sonar_ping(uint16_t ox, uint16_t oy, uint8_t kind);
void sonar_tick(void);
void sonar_light_pocket(uint8_t cx, uint8_t cy);
void sonar_spawn_bubble(int16_t x, int16_t y, uint8_t big);
bool sonar_prize_got(uint8_t id);

void hunter_init(void);
void hunter_tick(void);
extern u16 hunter_limit;
void hunter_hear_sub(void);
void hunter_hear_decoy(uint16_t wx, uint8_t wy);
void hunter_respawn(void);
void hunter_spot(void);
uint8_t hunter_dist_to_sub(uint16_t *sub_wx, uint8_t *sub_wy);

void decoy_init(void);
void decoy_drop(void);
void decoy_tick(void);

#endif /* GAME_H */
