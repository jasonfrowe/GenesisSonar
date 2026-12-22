#include "game.h"
#include "math_fixed.h"
#include "video.h"
#include "world.h"

hunter_state_t g_hun;

u16 hunter_limit; /* video_line() from which its longer work waits: main.c sets it */

static const int8_t ddx[4] = {0, 1, 0, -1};
static const int8_t ddy[4] = {-1, 0, 1, 0};
static const int8_t room_d[4] = {-(int8_t)ROOM_COLS, 1, (int8_t)ROOM_COLS, -1};
static const uint8_t bitmask4[4] = {1u, 2u, 4u, 8u};
static const uint8_t bear_r[4] = {15u, 22u, 29u, 36u};

static void hu_put(uint8_t room)
{
    g_hun.room = room;
    nav_hub(room, &g_hun.wx, &g_hun.wy);
    g_hun.from = 4u;
    g_hun.np = 0u;
    g_hun.pi = 0u;
    g_hun.bcn = 0u;
    g_hun.lost = 0u;
    g_hun.prog = 0u;
    g_hun.dir = 0xFFu;
}

void hunter_init(void)
{
    memset(&g_hun, 0, sizeof(g_hun));
    uint8_t scr;
    do {
        scr = rng_mod(NSCREENS);
    } while (world_screens_apart(scr, g_son.scr) < HUNTER_FAR);

    uint8_t room = (uint8_t)((scr << 1) | (rng_byte() & 1u));
    hu_put(room);

    g_hun.state = HS_PATROL;
    g_hun.ptimer = HPING_T;
    g_hun.pstep = 0xFFu;
    g_hun.troom = 0xFFu;
    g_hun.speed_n = N_PATROL;
    nav_reset_bfs();

    uint8_t lx, ly;
    g_hun.scr = world_cell_to_scr(g_hun.wx, g_hun.wy, &lx, &ly);
    g_hun.lx = lx;
    g_hun.ly = ly;
    g_hun.last_scr = g_hun.scr;
}

void hunter_spot(void)
{
    g_hun.blip_x = g_hun.x;
    g_hun.blip_y = g_hun.y;
    g_hun.blip_f = g_hun.face;
    g_hun.blip_t = BLIP_T;
    if (!g_hun.seen_ever) {
        g_hun.seen_ever = 1u;
        g_son.event = EV_FIRST_SEEN;
    }
}

uint8_t hunter_dist_to_sub(uint16_t *sub_wx, uint8_t *sub_wy)
{
    uint16_t swx = (uint16_t)g_son.sx * MAP_COLS + (uint16_t)(g_son.sub_x >> 11);
    uint8_t swy = (uint8_t)(g_son.sy * CAVE_ROWS + (uint8_t)(g_son.sub_y >> 11));
    if (sub_wx) *sub_wx = swx;
    if (sub_wy) *sub_wy = swy;

    uint16_t d = hypot_u16((int16_t)swx - (int16_t)g_hun.wx,
                           (int16_t)swy - (int16_t)g_hun.wy);
    g_hun.hlen = (d > 255u) ? 255u : (uint8_t)d;
    return g_hun.hlen;
}

/* Single greedy step from (px, py) toward (tx, ty): longer axis first,
 * blocked -> other axis. Returns 0..3 dir, 0xFE arrived, 0xFF stuck. */
static uint8_t hu_step(uint16_t px, uint8_t py, uint16_t tx, uint8_t ty)
{
    int16_t dx = (int16_t)tx - (int16_t)px;
    int16_t dy = (int16_t)ty - (int16_t)py;
    if (dx == 0 && dy == 0)
        return 0xFEu;

    uint16_t adx = (dx < 0) ? (uint16_t)(-dx) : (uint16_t)dx;
    uint16_t ady = (dy < 0) ? (uint16_t)(-dy) : (uint16_t)dy;
    uint8_t wx = (dx > 0) ? 1u : ((dx < 0) ? 3u : 0xFFu);
    uint8_t wy = (dy > 0) ? 2u : ((dy < 0) ? 0u : 0xFFu);

    uint8_t first, second;
    if (adx >= ady) {
        first = wx;
        second = wy;
    } else {
        first = wy;
        second = wx;
    }

    if (first != 0xFFu) {
        int16_t nx = (int16_t)px + ddx[first];
        int16_t ny = (int16_t)py + ddy[first];
        if (nx >= 0 && ny >= 0 && world_cell_open((uint16_t)nx, (uint8_t)ny))
            return first;
    }
    if (second != 0xFFu) {
        int16_t nx = (int16_t)px + ddx[second];
        int16_t ny = (int16_t)py + ddy[second];
        if (nx >= 0 && ny >= 0 && world_cell_open((uint16_t)nx, (uint8_t)ny))
            return second;
    }
    return 0xFFu;
}

/* Can hunter's greedy walk reach (tx, ty) within WALK_MAX steps? */
static bool hu_sees(uint16_t tx, uint8_t ty, uint8_t *first_dir)
{
    uint16_t px = g_hun.wx;
    uint8_t py = g_hun.wy;
    uint8_t fdir = 0xFFu;
    for (uint8_t k = 0; k < WALK_MAX; k++) {
        uint8_t s = hu_step(px, py, tx, ty);
        if (s == 0xFEu) {
            *first_dir = fdir;
            return true;
        }
        if (s == 0xFFu)
            return false;
        if (fdir == 0xFFu)
            fdir = s;
        px = (uint16_t)((int16_t)px + ddx[s]);
        py = (uint8_t)((int16_t)py + ddy[s]);
    }
    return false;
}

static void hu_pick(void)
{
    g_hun.look = 0u;
    g_hun.troom = rng_mod(ROOM_COLS * ROOM_ROWS);
}

static void hu_go(uint8_t state, uint16_t tx, uint8_t ty)
{
    g_hun.state = state;
    g_hun.speed_n = N_HUNT;
    g_hun.tx = tx;
    g_hun.ty = ty;
    uint8_t lx, ly;
    uint8_t scr = world_cell_to_scr(tx, ty, &lx, &ly);
    uint8_t rm = (uint8_t)((scr << 1) | ((lx >= ROOM_W) ? 1u : 0u));
    g_hun.sr = rm;
    g_hun.troom = rm;
    g_hun.look = 0u;
}

static void hu_search(uint8_t room)
{
    g_hun.troom = room;
    g_hun.state = HS_SEARCH;
    g_hun.speed_n = N_HUNT;
    g_hun.look = 0u;
}

static void hu_plan(void)
{
    if (g_hun.troom == 0xFFu)
        hu_pick();

    if (g_hun.room == g_hun.troom) {
        if (g_hun.from != 4u) {
            g_hun.to = 4u;
            nav_route(g_hun.room, g_hun.from, 4u);
            return;
        }
        if (g_hun.state != HS_PATROL) {
            uint8_t nlook = nav_room_lookouts(g_hun.room);
            while (g_hun.look < 4u) {
                uint8_t d = g_hun.look++;
                if (g_world.rmask[g_hun.room] & bitmask4[d]) {
                    g_hun.to = (uint8_t)(8u + d);
                    nav_route(g_hun.room, 4u, g_hun.to);
                    return;
                }
            }
            uint8_t lk = (uint8_t)(g_hun.look - 4u);
            if (lk < nlook) {
                g_hun.look++;
                g_hun.to = (uint8_t)(5u + lk);
                nav_route(g_hun.room, 4u, g_hun.to);
                return;
            }
        }
        /* Done touring/searching -> resume patrol */
        g_hun.state = HS_PATROL;
        g_hun.speed_n = N_PATROL;
        hu_pick();
        if (g_hun.troom == g_hun.room)
            return;
    }

    /* Next room toward g_hun.troom via BFS over room graph */
    if (nav_bfs_target() != g_hun.troom || nav_room_dist(g_hun.room) == 255u)
        nav_bfs(g_hun.troom, g_hun.room);

    uint8_t cur_d = nav_room_dist(g_hun.room);
    uint8_t mask = g_world.rmask[g_hun.room];
    uint8_t w0 = rng_byte();
    for (uint8_t k = 0; k < 4u; k++) {
        uint8_t d = (uint8_t)((w0 + k) & 3u);
        if (!(mask & bitmask4[d]))
            continue;
        uint8_t nb = (uint8_t)((int16_t)g_hun.room + room_d[d]);
        if (nav_room_dist(nb) < cur_d) {
            g_hun.to = d;
            nav_route(g_hun.room, g_hun.from, d);
            return;
        }
    }
    g_hun.troom = 0xFFu;
}

static void hu_route(void)
{
    uint8_t guard = 4u;
    while (guard) {
        if (g_hun.np == 0u) {
            guard--;
            if (!guard) {
                g_hun.dir = 0xFFu;
                return;
            }
            hu_plan();
            continue;
        }
        uint8_t s = hu_step(g_hun.wx, g_hun.wy, g_hun.px[g_hun.pi], g_hun.py[g_hun.pi]);
        if (s == 0xFEu) {
            g_hun.pi++;
            if (g_hun.pi < g_hun.np)
                continue;
            g_hun.np = 0u;
            g_hun.from = g_hun.to;
            if (g_hun.to < 4u) {
                g_hun.room = (uint8_t)((int16_t)g_hun.room + room_d[g_hun.to]);
                g_hun.from = (uint8_t)(g_hun.to ^ 2u);
            }
            guard--;
            if (!guard) {
                g_hun.dir = 0xFFu;
                return;
            }
            hu_plan();
            continue;
        }
        if (s == 0xFFu) {
            hu_put(g_hun.room);
            guard--;
            if (!guard) {
                g_hun.dir = 0xFFu;
                return;
            }
            hu_plan();
            continue;
        }
        g_hun.dir = s;
        return;
    }
    g_hun.dir = 0xFFu;
}

static void hu_direct(uint8_t fdir)
{
    g_hun.dir = fdir;
    if (fdir == 0xFFu)
        return;
    if (g_hun.bcn < BC_MAX) {
        g_hun.bc[g_hun.bcn++] = fdir;
    } else {
        g_hun.lost = 1u;
    }
}

static void hu_choose(void)
{
    uint8_t fdir;

    /* Decoy overrides everything */
    if (g_hun.state != HS_DECOY) {
        uint16_t swx;
        uint8_t swy;
        uint8_t len = hunter_dist_to_sub(&swx, &swy);
        uint8_t vis = g_son.joy ? VIS_MOVE : VIS_STILL;
        if (len <= vis && hu_sees(swx, swy, &fdir)) {
            g_hun.tx = swx;
            g_hun.ty = swy;
            g_hun.state = HS_CHASE;
            g_hun.speed_n = N_CHASE;
            hu_direct(fdir);
            return;
        }
        /* Just lost sight while chasing -> hunt last seen spot */
        if (g_hun.state == HS_CHASE)
            hu_go(HS_HUNT, g_hun.tx, g_hun.ty);
    }

    /* Making for a specific target cell (last seen sub or decoy) */
    if (g_hun.state == HS_DECOY || g_hun.state == HS_HUNT) {
        if (hu_sees(g_hun.tx, g_hun.ty, &fdir)) {
            if (fdir != 0xFFu) {
                hu_direct(fdir);
                return;
            }
            /* Reached last known spot & nothing there -> search room, ping soon */
            g_hun.ptimer = 10u;
            hu_search(g_hun.sr);
        }
    }

    /* Off path? Backtrack via breadcrumb trail */
    if (g_hun.bcn > 0u) {
        g_hun.dir = (uint8_t)(g_hun.bc[--g_hun.bcn] ^ 2u);
        return;
    }
    if (g_hun.lost) {
        uint8_t lx, ly;
        uint8_t scr = world_cell_to_scr(g_hun.wx, g_hun.wy, &lx, &ly);
        uint8_t rm = (uint8_t)((scr << 1) | ((lx >= ROOM_W) ? 1u : 0u));
        hu_put(rm);
    }
    hu_route();
}

/* Bresenham line-of-sight over current screen cells (exact port of hun_los) */
static bool hun_los(void)
{
    int8_t x0 = (int8_t)g_hun.dcx;
    int8_t y0 = (int8_t)g_hun.dcy;
    int8_t x1 = (int8_t)(g_son.sub_x >> 11);
    int8_t y1 = (int8_t)(g_son.sub_y >> 11);

    int8_t dx = (x1 >= x0) ? (int8_t)(x1 - x0) : (int8_t)(x0 - x1);
    int8_t sx = (x1 >= x0) ? 1 : -1;
    int8_t dy = (y1 >= y0) ? (int8_t)(y1 - y0) : (int8_t)(y0 - y1);
    int8_t sy = (y1 >= y0) ? 1 : -1;
    int8_t err = (int8_t)(dx - dy);

    while (x0 != x1 || y0 != y1) {
        int16_t e2 = (int16_t)err * 2;
        if (e2 > -dy) {
            err = (int8_t)(err - dy);
            x0 = (int8_t)(x0 + sx);
        }
        if (e2 < dx) {
            err = (int8_t)(err + dx);
            y0 = (int8_t)(y0 + sy);
        }
        if (x0 == x1 && y0 == y1)
            return true;
        if (x0 < 0 || x0 >= MAP_COLS || y0 < 0 || y0 >= CAVE_ROWS)
            return false;
        uint8_t code = cave_map[y0][x0];
        if (code == 0u)
            continue;
        uint8_t sh = code >> 2;
        if (sh != SH_PRIZE && sh != SH_SURF && sh != SH_AIR)
            return false;
    }
    return true;
}

static void hun_engine_glow(void)
{
    if (g_hun.eng_t > 0u) {
        g_hun.eng_t--;
        return;
    }
    g_hun.eng_t = ENGINE_T;
    if (!g_son.joy)
        return;

    int8_t scx = (int8_t)(g_son.sub_x >> 11);
    int8_t scy = (int8_t)(g_son.sub_y >> 11);

    /* Light 3x3 to level 2, 5x5 to level 1 */
    for (int8_t dy = -2; dy <= 2; dy++) {
        int8_t ry = (int8_t)(scy + dy);
        if (ry < 0 || ry >= CAVE_ROWS)
            continue;
        for (int8_t dx = -2; dx <= 2; dx++) {
            int8_t rx = (int8_t)(scx + dx);
            if (rx < 0 || rx >= MAP_COLS)
                continue;
            uint8_t code = cave_map[ry][rx];
            if (code == 0u)
                continue;
            uint8_t sh = code >> 2;
            if (sh >= SH_PRIZE && sh != SH_AIR)
                continue;
            uint8_t lv = (dx >= -1 && dx <= 1 && dy >= -1 && dy <= 1) ? 2u : 1u;
            if ((code & 3u) < lv) {
                cave_set_cell((uint8_t)rx, (uint8_t)ry, (uint8_t)((code & 0xFCu) | lv));
                if (sh == SH_AIR)
                    g_world.scr_has_air[g_son.scr] = 1u;
            }
        }
    }

    /* Nearby prizes glint in engine glow */
    for (uint8_t i = 0; i < PRIZE_SLOTS; i++) {
        if (g_son.p_id[i] == 0xFFu)
            continue;
        int8_t pdx = (int8_t)((g_son.p_x[i] >> 3) - scx);
        int8_t pdy = (int8_t)((g_son.p_y[i] >> 3) - scy);
        if (pdx < 0) pdx = (int8_t)(-pdx);
        if (pdy < 0) pdy = (int8_t)(-pdy);
        if ((uint8_t)pdx <= NEAR_X && (uint8_t)pdy <= NEAR_Y && g_son.p_t[i] < 30u) {
            g_son.p_t[i] = 30u;
            g_world.scr_has_prize[g_son.scr] = 1u;
        }
    }

    /* Hunter shows in engine glow */
    if (g_hun.onscr) {
        int8_t hdx = (int8_t)g_hun.dcx - scx;
        int8_t hdy = (int8_t)g_hun.dcy - scy;
        if (hdx < 0) hdx = (int8_t)(-hdx);
        if (hdy < 0) hdy = (int8_t)(-hdy);
        if (hdx < 4 && hdy < 3)
            hunter_spot();
    }
}

static void hun_sonar(void)
{
    if (g_hun.scr != g_hun.last_scr) {
        g_hun.last_scr = g_hun.scr;
        g_hun.ptimer = 20u;
    }
    if (g_hun.state == HS_CHASE) {
        g_hun.ptimer = HUNT_PING;
        return;
    }
    if (g_hun.ptimer > 0u) {
        if (--g_hun.ptimer > 0u)
            return;
    }

    /* Hunter emits sonar ping */
    g_hun.ptimer = (g_hun.state >= HS_HUNT) ? HUNT_PING : HPING_T;
    g_hun.pings++;
    g_hun.psnd = (g_hun.scr == g_son.scr) ? 2u : 1u;

    if (g_hun.scr != g_son.scr) {
        /* Off-screen ping: compute bearing dots around sub */
        uint16_t swx;
        uint8_t swy;
        uint8_t d = hunter_dist_to_sub(&swx, &swy);
        int16_t dx = (int16_t)g_hun.wx - (int16_t)swx;
        int16_t dy = (int16_t)g_hun.wy - (int16_t)swy;
        g_hun.b_ang = atan2_u8(dy, dx);
        g_hun.b_t = BEAR_T;
        g_hun.b_n = (d < 40u) ? 4u : ((d < 80u) ? 3u : ((d < 120u) ? 2u : 1u));
        return;
    }

    /* Same screen: casts real crimson 64-ray sonar ping & checks LOS to sub */
    sonar_ping(g_hun.x, g_hun.y, PING_HUNTER);
    hunter_spot();
    if (g_hun.state == HS_DECOY)
        return;
    if (hun_los()) {
        if (g_hun.state != HS_HUNT)
            g_son.event = EV_HUN_FOUND;
        uint16_t swx;
        uint8_t swy;
        (void)hunter_dist_to_sub(&swx, &swy);
        hu_go(HS_HUNT, swx, swy);
    }
}

static void hun_bearing_update(void)
{
    if (g_hun.b_t == 0u)
        return;
    g_hun.b_t--;
    int16_t sx = (int16_t)(g_son.sub_x >> 8);
    int16_t sy = (int16_t)(g_son.sub_y >> 8);
    int16_t cs = cos256(g_hun.b_ang);
    int16_t sn = sin256(g_hun.b_ang);
    for (uint8_t i = 0; i < g_hun.b_n; i++) {
        int16_t r = bear_r[i];
        g_hun.b_x[i] = sx + (int16_t)((cs * r) >> 8);
        g_hun.b_y[i] = sy + (int16_t)((sn * r) >> 8);
    }
}

void hunter_tick(void)
{
    if (g_hun.boom_t)
        g_hun.boom_t--;

    hun_engine_glow();
    hun_sonar();
    hun_bearing_update();

    if (g_hun.blip_t)
        g_hun.blip_t--;

    /* A step can mean a new way through the whole cave (100 lines). When the
     * frame has a new screen to make, or is late already with a ping's rays
     * all landing, it waits for the next: a 60th of a second, against a frame
     * lost. */
    static uint8_t last_scr;
    bool new_scr = g_son.scr != last_scr;
    last_scr = g_son.scr;
    if (g_hun.prog + 1u < g_hun.speed_n || (!new_scr && video_line() < hunter_limit))
        g_hun.prog++;
    if (!new_scr && g_hun.prog + 1u < g_hun.speed_n && video_line() < hunter_limit && g_hun.troom != 0xFFu
        && (nav_bfs_target() != g_hun.troom || nav_room_dist(g_hun.room) == 255u)) {
        /* Between steps: the distances hu_plan() will ask for, ahead of time,
         * so that they don't fall in one frame with a long look (hu_sees). */
        nav_bfs(g_hun.troom, g_hun.room);
    }
    if (g_hun.prog >= g_hun.speed_n) {
        g_hun.prog = 0u;
        if (g_hun.dir < 4u) {
            g_hun.wx = (uint16_t)((int16_t)g_hun.wx + ddx[g_hun.dir]);
            g_hun.wy = (uint8_t)((int16_t)g_hun.wy + ddy[g_hun.dir]);
        }
        hu_choose();
        if (g_hun.dir == 1u)
            g_hun.face = 0u;
        else if (g_hun.dir == 3u)
            g_hun.face = 1u;
    }

    /* Compute screen, cell, and interpolated pixel coordinates */
    uint8_t lx, ly;
    g_hun.scr = world_cell_to_scr(g_hun.wx, g_hun.wy, &lx, &ly);
    g_hun.lx = lx;
    g_hun.ly = ly;

    int16_t hx = (int16_t)(lx * 8u + 4u);
    int16_t hy = (int16_t)(ly * 8u + 4u);
    if (g_hun.dir < 4u && g_hun.speed_n > 0u) {
        int16_t step_px = (int16_t)((uint16_t)g_hun.prog * 8u / g_hun.speed_n);
        if (g_hun.dir == 0u) hy -= step_px;
        else if (g_hun.dir == 1u) hx += step_px;
        else if (g_hun.dir == 2u) hy += step_px;
        else if (g_hun.dir == 3u) hx -= step_px;
    }
    if (hx < 0) hx = 0;
    if (hx >= SCREEN_W) hx = SCREEN_W - 1;
    if (hy < 0) hy = 0;
    if (hy >= PLAY_H) hy = PLAY_H - 1;
    g_hun.x = (uint16_t)hx;
    g_hun.y = (uint16_t)hy;
    g_hun.dcx = (uint8_t)(hx >> 3);
    g_hun.dcy = (uint8_t)(hy >> 3);

    if (g_hun.scr == g_son.scr) {
        if (!g_hun.onscr) {
            g_hun.onscr = 1u;
            g_son.event = EV_HUN_ENTER;
        }
        /* Always spotted within SEE_X x SEE_Y cells */
        int8_t scx = (int8_t)(g_son.sub_x >> 11);
        int8_t scy = (int8_t)(g_son.sub_y >> 11);
        int8_t cdx = (int8_t)g_hun.dcx - scx;
        int8_t cdy = (int8_t)g_hun.dcy - scy;
        if (cdx < 0) cdx = (int8_t)(-cdx);
        if (cdy < 0) cdy = (int8_t)(-cdy);
        if ((uint8_t)cdx <= SEE_X && (uint8_t)cdy <= SEE_Y)
            hunter_spot();

        /* Touching sub ends the dive */
        int16_t tdx = hx - (int16_t)(g_son.sub_x >> 8);
        int16_t tdy = hy - (int16_t)(g_son.sub_y >> 8);
        if (tdx < 0) tdx = -tdx;
        if (tdy < 0) tdy = -tdy;
        if (tdx < 10 && tdy < 6)
            g_son.event = EV_CAUGHT;
    } else {
        g_hun.onscr = 0u;
    }
}

void hunter_hear_sub(void)
{
    if (g_hun.state != HS_PATROL && g_hun.state != HS_SEARCH)
        return;
    int8_t sc = (int8_t)g_son.sx + (int8_t)rng_mod(3u) - 1;
    int8_t sr = (int8_t)g_son.sy + (int8_t)rng_mod(3u) - 1;
    if (sc < 0) sc = 0;
    if (sc >= (int8_t)WORLD_COLS) sc = (int8_t)(WORLD_COLS - 1u);
    if (sr < 0) sr = 0;
    if (sr >= (int8_t)WORLD_ROWS) sr = (int8_t)(WORLD_ROWS - 1u);
    uint8_t scr = (uint8_t)(sr * WORLD_COLS + sc);
    uint8_t room = (uint8_t)((scr << 1) | (rng_byte() & 1u));
    hu_search(room);
}

void hunter_hear_decoy(uint16_t wx, uint8_t wy)
{
    hu_go(HS_DECOY, wx, wy);
}

void hunter_respawn(void)
{
    g_son.event = EV_BOOM;
    uint8_t best_d = 0;
    uint8_t best_scr = 0;
    for (uint8_t s = 0; s < NSCREENS; s++) {
        uint8_t d = world_screens_apart(s, g_son.scr);
        if (d >= best_d) {
            best_d = d;
            best_scr = s;
        }
    }
    hu_put((uint8_t)(best_scr << 1));
    g_hun.state = HS_PATROL;
    g_hun.blip_t = 0u;
    g_hun.onscr = 0u;
    g_hun.b_t = 0u;
    g_hun.troom = 0xFFu;
    g_hun.speed_n = N_PATROL;
}
