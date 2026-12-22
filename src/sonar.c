#include "game.h"
#include "math_fixed.h"
#include "video.h"
#include "world.h"

sonar_state_t g_son;

#define SUB_ACC   10
#define SUB_STILL 48

bool sonar_prize_got(uint8_t id)
{
    return (g_son.got[id >> 3] & (uint8_t)(1u << (id & 7u))) != 0u;
}

static void sonar_mark_prize_got(uint8_t id)
{
    g_son.got[id >> 3] |= (uint8_t)(1u << (id & 7u));
}

void sonar_spawn_bubble(int16_t x, int16_t y, uint8_t big)
{
    for (uint8_t i = 0; i < MAX_BUBBLES; i++) {
        if (g_son.bubbles[i].life == 0u) {
            g_son.bubbles[i].x = x;
            g_son.bubbles[i].y = y;
            g_son.bubbles[i].life = (uint8_t)(24u + (rng_byte() & 15u));
            g_son.bubbles[i].big = big;
            return;
        }
    }
}

static int16_t ray_sin[256]; /* sin256() * 8 */

void sonar_init_dive(void)
{
    for (uint16_t a = 0; a < 256u; a++)
        ray_sin[a] = (int16_t)(sin256((uint8_t)a) * 8);
    memset(&g_son, 0, sizeof(g_son));
    g_son.air = AIR_MAX;
    g_son.airc = AIR_STEP;

    world_generate(g_world.seed);
    g_son.sub_x = (int32_t)g_world.start_x << 8;
    g_son.sub_y = (int32_t)g_world.start_y << 8;

    world_load_screen(g_world.start_scr);
    hunter_init();
    decoy_init();
}

void sonar_light_pocket(uint8_t cx, uint8_t cy)
{
    if (cy >= CAVE_ROWS)
        return;
    for (int8_t dx = -1; dx <= 1; dx++) {
        int16_t x = (int16_t)cx + dx;
        if (x >= 0 && x < MAP_COLS) {
            uint8_t c = cave_map[cy][x];
            if ((c >> 2) == SH_AIR)
                cave_set_cell((uint8_t)x, cy, (uint8_t)(c | 3u));
        }
    }
    g_world.scr_has_air[g_son.scr] = 1u;
}

static bool point_is_solid(int16_t px, int16_t py)
{
    if (px >= 0 && px < SCREEN_W && py >= 0 && py < PLAY_H) {
        uint8_t c = cave_map[py >> 3][px >> 3];
        if (c == 0u)
            return false;
        uint8_t sh = c >> 2;
        if (sh == SH_PRIZE || sh == SH_SURF || sh == SH_AIR)
            return false;
        return true;
    }
    /* Just outside screen edge: test neighboring screen cell in the solidity table */
    int16_t cx = (px < 0) ? -1 : (px >> 3);
    int16_t cy = (py < 0) ? -1 : (py >> 3);
    int16_t wx = (int16_t)g_son.sx * MAP_COLS + cx;
    int16_t wy = (int16_t)g_son.sy * CAVE_ROWS + cy;
    if (wx < 0 || wx >= (int16_t)WORLD_W || wy < 0 || wy >= (int16_t)WORLD_H)
        return true;
    return world_cell_solid_rom((uint16_t)wx, (uint8_t)wy);
}

static int16_t apply_drag(int16_t v)
{
    /* v -= v / 32, rounded toward zero (exact match to sonar.asm sm_drag) */
    int16_t d = v >> 5;
    if (v < 0 && (v & 31) != 0)
        d++;
    return (int16_t)(v - d);
}

void sonar_move(void)
{
    /* Stick acceleration */
    if (g_son.joy & 4u) {
        g_son.vx = (int16_t)(g_son.vx - SUB_ACC);
        g_son.face = 1u;
    }
    if (g_son.joy & 8u) {
        g_son.vx = (int16_t)(g_son.vx + SUB_ACC);
        g_son.face = 0u;
    }
    if (g_son.joy & 1u)
        g_son.vy = (int16_t)(g_son.vy - SUB_ACC);
    if (g_son.joy & 2u)
        g_son.vy = (int16_t)(g_son.vy + SUB_ACC);

    /* Water drag + stop deadzone when stick released */
    g_son.vx = apply_drag(g_son.vx);
    g_son.vy = apply_drag(g_son.vy);

    if ((g_son.joy & 12u) == 0u) {
        if (g_son.vx > -SUB_STILL && g_son.vx < SUB_STILL)
            g_son.vx = 0;
    }
    if ((g_son.joy & 3u) == 0u) {
        if (g_son.vy > -SUB_STILL && g_son.vy < SUB_STILL)
            g_son.vy = 0;
    }

    /* Engine wake bubbles */
    if (g_son.bub_cd)
        g_son.bub_cd--;
    if (g_son.joy && g_son.bub_cd == 0u) {
        int16_t bx = (int16_t)(g_son.sub_x >> 8) + (g_son.face ? 9 : -9);
        int16_t by = (int16_t)(g_son.sub_y >> 8) + (int16_t)((rng_byte() & 3u) - 1);
        sonar_spawn_bubble(bx, by, 0u);
        g_son.bub_cd = 10u;
    }

    /* Move X with leading-edge test */
    int32_t nx = g_son.sub_x + g_son.vx;
    int16_t nxp = (int16_t)(nx >> 8);
    int16_t syp = (int16_t)(g_son.sub_y >> 8);
    int16_t edge_x = (g_son.vx >= 0) ? (int16_t)(nxp + 6) : (int16_t)(nxp - 6);
    if (point_is_solid(edge_x, syp)) {
        if (g_son.vx > 80 || g_son.vx < -80) {
            if (g_son.event == EV_NONE)
                g_son.event = EV_BUMP;
        }
        g_son.vx = (int16_t)(-(g_son.vx >> 1));
    } else {
        g_son.sub_x = nx;
    }

    /* Move Y with leading-edge test */
    int32_t ny = g_son.sub_y + g_son.vy;
    int16_t nyp = (int16_t)(ny >> 8);
    int16_t sxp = (int16_t)(g_son.sub_x >> 8);
    int16_t edge_y = (g_son.vy >= 0) ? (int16_t)(nyp + 3) : (int16_t)(nyp - 3);
    if (point_is_solid(sxp, edge_y)) {
        if (g_son.vy > 80 || g_son.vy < -80) {
            if (g_son.event == EV_NONE)
                g_son.event = EV_BUMP;
        }
        g_son.vy = (int16_t)(-(g_son.vy >> 1));
    } else {
        g_son.sub_y = ny;
    }

    /* Screen edge crossings (flip-screen across 10x10 world) */
    sxp = (int16_t)(g_son.sub_x >> 8);
    syp = (int16_t)(g_son.sub_y >> 8);
    uint8_t next_scr = g_son.scr;
    if (sxp >= SCREEN_W) {
        g_son.sub_x -= ((int32_t)SCREEN_W << 8);
        next_scr = (uint8_t)(g_son.scr + 1u);
    } else if (sxp < 0) {
        g_son.sub_x += ((int32_t)SCREEN_W << 8);
        next_scr = (uint8_t)(g_son.scr - 1u);
    } else if (syp >= PLAY_H) {
        g_son.sub_y -= ((int32_t)PLAY_H << 8);
        next_scr = (uint8_t)(g_son.scr + WORLD_COLS);
    } else if (syp < 0) {
        g_son.sub_y += ((int32_t)PLAY_H << 8);
        next_scr = (uint8_t)(g_son.scr - WORLD_COLS);
    }
    if (next_scr != g_son.scr) {
        world_load_screen(next_scr);
        g_son.event = EV_HUD;
    }

    /* Check cell under sub: prize, surface, or air pocket */
    g_son.at_surface = 0u;
    g_son.filling = 0u;
    sxp = (int16_t)(g_son.sub_x >> 8);
    syp = (int16_t)(g_son.sub_y >> 8);
    if (sxp < 0) sxp = 0;
    if (sxp >= SCREEN_W) sxp = SCREEN_W - 1;
    if (syp < 0) syp = 0;
    if (syp >= PLAY_H) syp = PLAY_H - 1;

    uint8_t cx = (uint8_t)(sxp >> 3);
    uint8_t cy = (uint8_t)(syp >> 3);
    uint8_t sh = cave_map[cy][cx] >> 2;

    if (sh == SH_PRIZE) {
        cave_set_cell(cx, cy, 0u);
        for (uint8_t i = 0; i < NPRIZES; i++) {
            if (g_world.prz_scr[i] == g_son.scr &&
                g_world.prz_cx[i] == cx && g_world.prz_cy[i] == cy) {
                sonar_mark_prize_got(i);
                for (uint8_t s = 0; s < PRIZE_SLOTS; s++) {
                    if (g_son.p_id[s] == i) {
                        g_son.p_id[s] = 0xFFu;
                        g_son.p_t[s] = 0u;
                    }
                }
                /* Clear sector prize marker if no uncollected prizes remain on this screen */
                uint8_t rem = 0;
                for (uint8_t s = 0; s < PRIZE_SLOTS; s++) {
                    if (g_son.p_id[s] != 0xFFu)
                        rem = 1;
                }
                if (!rem)
                    g_world.scr_has_prize[g_son.scr] = 0u;

                g_son.held++;
                g_son.event = EV_PRIZE_GET;
                break;
            }
        }
    } else if (sh == SH_SURF) {
        g_son.at_surface = 1u;
        if (g_son.air < AIR_MAX) {
            g_son.air = AIR_MAX;
            g_son.event = EV_HUD;
        }
        if (g_son.held > 0u) {
            g_son.back = (uint8_t)(g_son.back + g_son.held);
            g_son.held = 0u;
            g_son.event = (g_son.back >= NPRIZES) ? EV_WIN : EV_PRIZE_HOME;
        }
    } else if (sh == SH_AIR) {
        sonar_light_pocket(cx, cy);
        g_son.at_surface = 1u;
        if (g_son.air < AIR_MAX) {
            g_son.air++;
            g_son.filling = 1u;
            if ((g_son.air & 7u) == 0u || g_son.air == AIR_MAX) {
                if (g_son.event == EV_NONE)
                    g_son.event = EV_HUD;
            }
            if ((g_son.air & 3u) == 0u) {
                int16_t bx = sxp + (int16_t)((rng_byte() & 7u) - 3);
                sonar_spawn_bubble(bx, syp - 4, 1u);
            }
        }
    }
}

static uint8_t ring_step_to(int16_t tx, int16_t ty)
{
    uint16_t d = hypot_u16((int16_t)(tx - (int16_t)g_son.ox),
                           (int16_t)(ty - (int16_t)g_son.oy));
    uint16_t st = (d >> 2) + 1u;
    return (st > 250u) ? 0xFFu : (uint8_t)st;
}

void sonar_ping(uint16_t ox, uint16_t oy, uint8_t kind)
{
    g_son.ox = ox;
    g_son.oy = oy;
    g_son.ping_kind = kind;
    g_son.ping_steps = PING_STEPS;
    g_son.ping_dist = 0;

    uint8_t base_ang = rng_byte();
    int32_t sx0 = ((int32_t)ox << 8) + 128;
    int32_t sy0 = ((int32_t)oy << 8) + 128;

    /* Step = 8.0 px (2048 in 8.8) every 2nd frame => 4 px/frame ring. The 64
     * directions are 4 apart from base_ang, from a table
     * that sonar_init_dive() makes: every ray starts in this one frame. */
    int32_t *rx = g_son.rx, *ry = g_son.ry;
    int16_t *rdx = g_son.rdx, *rdy = g_son.rdy;
    uint8_t ang = base_ang;
    for (uint8_t i = 0; i < NRAYS; i++, ang = (uint8_t)(ang + 4u)) {
        *rdx++ = ray_sin[(uint8_t)(ang + 64u)];
        *rdy++ = ray_sin[ang];
        *rx++ = sx0;
        *ry++ = sy0;
    }
    memset(g_son.ralive, 1, NRAYS);

    /* Arrival step for prizes on this screen (glints through rock or not) */
    for (uint8_t i = 0; i < PRIZE_SLOTS; i++) {
        if (g_son.p_id[i] != 0xFFu)
            g_son.p_step[i] = ring_step_to((int16_t)g_son.p_x[i], (int16_t)g_son.p_y[i]);
    }

    /* Arrival step for air pockets on this screen */
    for (uint8_t i = 0; i < POCKET_SLOTS; i++) {
        if (g_son.a_cx[i] != 0xFFu) {
            int16_t ax = (int16_t)(g_son.a_cx[i] * 8u + 4u);
            int16_t ay = (int16_t)(g_son.a_cy[i] * 8u + 4u);
            g_son.a_step[i] = ring_step_to(ax, ay);
        }
    }

    /* Arrival step for hunter if in sub's screen */
    g_hun.pstep = 0xFFu;
    if (g_hun.onscr)
        g_hun.pstep = ring_step_to((int16_t)g_hun.x, (int16_t)g_hun.y);
}

/* A wall beside one that a ray hit: up to brightness 2, if it isn't yet. */
static inline void brighten(uint16_t at, uint8_t cy)
{
    uint8_t c = ((uint8_t *)cave_map)[at];
    if (c != 0u && c < SH_PRIZE * 4u && (c & 3u) < 2u)
        cave_put(at, cy, (uint8_t)((c & 0xFCu) | 2u));
}

void sonar_tick(void)
{
    g_son.ping_hits = 0u;

    /* Update rising bubbles */
    for (uint8_t i = 0; i < MAX_BUBBLES; i++) {
        if (g_son.bubbles[i].life) {
            g_son.bubbles[i].life--;
            if ((g_son.bubbles[i].life & 1u) == 0u)
                g_son.bubbles[i].y--;
            if ((g_son.bubbles[i].life & 3u) == 0u)
                g_son.bubbles[i].x += (int16_t)((g_son.bubbles[i].life & 4u) ? 1 : -1);
            if (g_son.bubbles[i].y < 0)
                g_son.bubbles[i].life = 0u;
        }
    }

    /* Air consumption (none at surface or inside air pocket) */
    if (!g_son.at_surface) {
        if (--g_son.airc == 0u) {
            g_son.airc = AIR_STEP;
            if (g_son.air > 0u) {
                g_son.air--;
                if (g_son.air == 0u) {
                    g_son.event = EV_NO_AIR;
                } else if ((g_son.air & 7u) == 0u) {
                    if (g_son.event == EV_NONE)
                        g_son.event = EV_HUD;
                }
            }
        }
    }

    /* Prize glint timers decay */
    for (uint8_t i = 0; i < PRIZE_SLOTS; i++) {
        if (g_son.p_t[i])
            g_son.p_t[i]--;
    }

    /* Active sonar ring advancement */
    if (g_son.ping_steps > 0u) {
        g_son.ping_steps--;
        g_son.ping_dist++;

        /* Ring reaches prizes */
        for (uint8_t i = 0; i < PRIZE_SLOTS; i++) {
            if (g_son.p_id[i] != 0xFFu && g_son.p_step[i] == g_son.ping_dist) {
                g_son.p_t[i] = PRIZE_T;
                g_world.scr_has_prize[g_son.scr] = 1u;
                g_son.event = EV_PRIZE_GLINT;
            }
        }

        /* Ring reaches air pockets */
        for (uint8_t i = 0; i < POCKET_SLOTS; i++) {
            if (g_son.a_cx[i] != 0xFFu && g_son.a_step[i] == g_son.ping_dist)
                sonar_light_pocket(g_son.a_cx[i], g_son.a_cy[i]);
        }

        /* Ring reaches hunter */
        if (g_hun.onscr && g_hun.pstep == g_son.ping_dist)
            hunter_spot();

        /* Advance half the rays (32 per frame). RPS's loop, but by pointers
         * and with a cell's place in the map worked out once: with a wall
         * around the sub, most rays land in the same few frames. */
        uint8_t first = (uint8_t)(g_son.ping_dist & 1u);
        int32_t *rx = &g_son.rx[first], *ry = &g_son.ry[first];
        const int16_t *rdx = &g_son.rdx[first], *rdy = &g_son.rdy[first];
        uint8_t *alive = &g_son.ralive[first];
        for (uint8_t n = NRAYS / 2; n; n--, rx += 2, ry += 2, rdx += 2, rdy += 2, alive += 2) {
            if (!*alive)
                continue;
            int16_t px = (int16_t)((*rx += *rdx) >> 8);
            int16_t py = (int16_t)((*ry += *rdy) >> 8);
            if ((uint16_t)px >= SCREEN_W || (uint16_t)py >= PLAY_H) {
                *alive = 0u;
                continue;
            }
            uint8_t cx = (uint8_t)(px >> 3);
            uint8_t cy = (uint8_t)(py >> 3);
            if (g_hun.onscr && cx == g_hun.dcx && cy == g_hun.dcy)
                hunter_spot();

            uint16_t at = (uint16_t)(cy * MAP_COLS + cx);
            uint8_t code = ((uint8_t *)cave_map)[at];
            if (code == 0u)
                continue;
            uint8_t sh = code >> 2;
            if (sh == SH_PRIZE) {
                cave_set_cell(cx, cy, (uint8_t)(code | 3u));
                continue;
            }
            if (sh == SH_SURF)
                continue;
            if (sh == SH_ROCK) {
                *alive = 0u;
                continue;
            }
            if (sh == SH_AIR) {
                sonar_light_pocket(cx, cy);
                continue;
            }
            /* Wall hit: light cell to level 3 + brighten orthogonal walls to level 2 */
            if ((code & 3u) != 3u)
                cave_put(at, cy, (uint8_t)(code | 3u));
            g_son.ping_hits++;
            if (cx > 0u)
                brighten((uint16_t)(at - 1u), cy);
            if (cx < MAP_COLS - 1u)
                brighten((uint16_t)(at + 1u), cy);
            if (cy > 0u)
                brighten((uint16_t)(at - MAP_COLS), (uint8_t)(cy - 1u));
            if (cy < CAVE_ROWS - 1u)
                brighten((uint16_t)(at + MAP_COLS), (uint8_t)(cy + 1u));
            *alive = 0u;
        }
    }

    /* Phosphor fade: 1 row every other frame (46 frames/pass) */
    g_son.fade_tick++;
    if ((g_son.fade_tick & 1u) == 0u) {
        uint8_t min_lv = ((g_son.fade_pass & FADE_OUT) == 0u) ? 1u : 2u;
        uint8_t r = g_son.fade_row;
        bool changed = false;
        for (uint8_t c = 0; c < MAP_COLS; c++) {
            uint8_t code = cave_map[r][c];
            if (code == 0u)
                continue;
            uint8_t sh = code >> 2;
            if (sh == SH_SURF || sh == SH_ROCK)
                continue;
            if ((code & 3u) >= min_lv) {
                cave_map[r][c] = (uint8_t)(code - 1u);
                changed = true;
            }
        }
        if (changed)
            cave_mark_row(r);
        if (++g_son.fade_row >= CAVE_ROWS) {
            g_son.fade_row = 0u;
            g_son.fade_pass++;
        }
    }
}
