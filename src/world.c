#include <genesis.h>
#include "math_fixed.h"
#include "video.h"
#include "world.h"
#include "resources.h"

/* RPS read rooms.bin from a file and kept room_solid.bin in XRAM. Here both
 * are in ROM (res/resources.res), and read as bytes. */

world_state_t g_world;

static uint8_t bfs_dist[ROOM_COLS * ROOM_ROWS];
static uint8_t bfs_q[ROOM_COLS * ROOM_ROWS];
static uint8_t bfs_target = 0xFFu;

static const uint8_t g_bit[4]  = {1u, 2u, 4u, 8u};
static const uint8_t g_back[4] = {4u, 8u, 1u, 2u};
static const int8_t  g_dcol[4] = {0, 1, 0, -1};

/* Mouth & step-across coordinates for openings N, E, S, W */
static const int8_t nr_mx[4] = {9, (int8_t)(ROOM_W - 1), 9, 0};
static const int8_t nr_my[4] = {0, 11, (int8_t)(ROOM_H - 1), 11};
static const int8_t nr_cx[4] = {9, (int8_t)ROOM_W, 9, -1};
static const int8_t nr_cy[4] = {-1, 11, (int8_t)ROOM_H, 11};

void world_init(void)
{
    bfs_target = 0xFFu;
}

static uint8_t block_room(uint8_t bc, uint8_t br, uint8_t k)
{
    uint8_t rr = (uint8_t)(br * 2u + (k >> 2));
    uint8_t rc = (uint8_t)(bc * 4u + (k & 3u));
    return (uint8_t)(rr * ROOM_COLS + rc);
}

void world_generate(const uint8_t seed_digits[4])
{
    uint32_t saved_rng = rng_get_state();

    for (uint8_t i = 0; i < 4; i++)
        g_world.seed[i] = seed_digits[i];

    /* Exact AstroCart RNG seeding: shift $FF then 4 digits, then 32 warmup draws */
    rng_shift_byte(0xFFu);
    for (uint8_t i = 0; i < 4; i++)
        rng_shift_byte(seed_digits[i]);
    for (uint8_t i = 0; i < GEN_WARMUP; i++)
        (void)rng_byte();

    uint8_t *m = g_world.rmask;
    memset(m, 0, ROOM_COLS * ROOM_ROWS);

    /* 1. Aldous-Broder random walk maze over 20x10 rooms */
    uint8_t cur = rng_mod(ROOM_COLS * ROOM_ROWS);
    uint8_t col = (uint8_t)(cur % ROOM_COLS);
    m[cur] = 0x80u;
    uint8_t left = (uint8_t)(ROOM_COLS * ROOM_ROWS - 1u);

    while (left) {
        uint8_t d = (uint8_t)(rng_byte() & 3u);
        uint8_t nb;
        if (d == 0u) {
            if (cur < ROOM_COLS) continue;
            nb = (uint8_t)(cur - ROOM_COLS);
        } else if (d == 1u) {
            if (col == ROOM_COLS - 1u) continue;
            nb = (uint8_t)(cur + 1u);
        } else if (d == 2u) {
            if (cur >= ROOM_COLS * (ROOM_ROWS - 1u)) continue;
            nb = (uint8_t)(cur + ROOM_COLS);
        } else {
            if (col == 0u) continue;
            nb = (uint8_t)(cur - 1u);
        }
        if (!(m[nb] & 0x80u)) {
            m[cur] |= g_bit[d];
            m[nb] |= (uint8_t)(g_back[d] | 0x80u);
            left--;
        }
        cur = nb;
        col = (uint8_t)((int8_t)col + g_dcol[d]);
    }

    /* 2. Extra loops east and south (LOOP_P / 256 each) */
    col = 0;
    for (uint8_t r = 0; r < ROOM_COLS * ROOM_ROWS; r++) {
        if (rng_byte() < LOOP_P && col != ROOM_COLS - 1u) {
            m[r] |= 2u;
            m[r + 1u] |= 8u;
        }
        if (rng_byte() < LOOP_P && r < ROOM_COLS * (ROOM_ROWS - 1u)) {
            m[r] |= 4u;
            m[r + ROOM_COLS] |= 1u;
        }
        if (++col == ROOM_COLS)
            col = 0;
    }

    /* 3. Open most dead ends (DEAD_P / 256) */
    col = 0;
    for (uint8_t r = 0; r < ROOM_COLS * ROOM_ROWS; r++) {
        uint8_t mk = (uint8_t)(m[r] & 15u);
        if ((mk & (uint8_t)(mk - 1u)) == 0u && rng_byte() < DEAD_P) {
            uint8_t d0 = rng_byte();
            for (uint8_t k = 0; k < 4u; k++) {
                uint8_t d = (uint8_t)((d0 + k) & 3u);
                if (mk & g_bit[d])
                    continue;
                uint8_t nb = 0xFFu;
                if (d == 0u && r >= ROOM_COLS) nb = (uint8_t)(r - ROOM_COLS);
                else if (d == 1u && col != ROOM_COLS - 1u) nb = (uint8_t)(r + 1u);
                else if (d == 2u && r < ROOM_COLS * (ROOM_ROWS - 1u)) nb = (uint8_t)(r + ROOM_COLS);
                else if (d == 3u && col != 0u) nb = (uint8_t)(r - 1u);
                if (nb != 0xFFu) {
                    m[r] |= g_bit[d];
                    m[nb] |= g_back[d];
                    break;
                }
            }
        }
        if (++col == ROOM_COLS)
            col = 0;
    }

    /* 4. Entrance in top row, then assign library rooms */
    uint8_t c0 = rng_mod(ROOM_COLS);
    for (uint8_t r = 0; r < ROOM_COLS * ROOM_ROWS; r++) {
        uint8_t mk = (uint8_t)(m[r] & 15u);
        m[r] = mk;
        if (r == c0) {
            g_world.rmap[r] = re_room[mk >> 1];
        } else {
            g_world.rmap[r] = (uint8_t)(rf_first[mk] + rng_mod(rf_count[mk]));
        }
    }

    /* 5. Air pockets: 1 per 4x2 room block (25 total) */
    uint8_t b = 0;
    for (uint8_t br = 0; br < ROOM_ROWS / 2u; br++) {
        for (uint8_t bc = 0; bc < ROOM_COLS / 4u; bc++) {
            uint8_t r = block_room(bc, br, (uint8_t)(rng_byte() & 7u));
            uint8_t lib_id = g_world.rmap[r];
            g_world.pk_scr[b] = (uint8_t)(r >> 1);
            g_world.pk_cx[b]  = (uint8_t)(rm_air_x[lib_id] + ((r & 1u) ? ROOM_W : 0u));
            g_world.pk_cy[b]  = rm_air_y[lib_id];
            b++;
        }
    }

    /* 6. Prizes: 1 in each non-entrance block + 2nd in NPRIZES - 24 of them (40 total) */
    uint8_t need = (uint8_t)(NPRIZES - NPOCKETS + 1u);
    uint8_t bleft = (uint8_t)(NPOCKETS - 1u);
    uint8_t sb = (uint8_t)(c0 >> 2);
    uint8_t pn = 0;
    b = 0;
    for (uint8_t br = 0; br < ROOM_ROWS / 2u; br++) {
        for (uint8_t bc = 0; bc < ROOM_COLS / 4u; bc++) {
            if (b != sb) {
                uint8_t kp = (uint8_t)(rng_byte() & 7u);
                uint8_t r = block_room(bc, br, kp);
                uint8_t lib_id = g_world.rmap[r];
                g_world.prz_scr[pn] = (uint8_t)(r >> 1);
                g_world.prz_cx[pn]  = (uint8_t)(rm_prize_x[lib_id] + ((r & 1u) ? ROOM_W : 0u));
                g_world.prz_cy[pn]  = rm_prize_y[lib_id];
                pn++;

                if (rng_mod(bleft) < need) {
                    uint8_t kp2 = (uint8_t)(kp ^ (uint8_t)(1u + rng_mod(7u)));
                    uint8_t r2 = block_room(bc, br, kp2);
                    uint8_t lib2 = g_world.rmap[r2];
                    g_world.prz_scr[pn] = (uint8_t)(r2 >> 1);
                    g_world.prz_cx[pn]  = (uint8_t)(rm_prize_x[lib2] + ((r2 & 1u) ? ROOM_W : 0u));
                    g_world.prz_cy[pn]  = rm_prize_y[lib2];
                    pn++;
                    need--;
                }
                bleft--;
            }
            b++;
        }
    }

    /* Start position in 320x184 pixel coordinates (cell center: x*8+4, y*8+4) */
    g_world.start_scr = (uint8_t)(c0 >> 1);
    uint8_t start_cx = (uint8_t)(ENT_X + ((c0 & 1u) ? ROOM_W : 0u));
    g_world.start_x = (uint16_t)(start_cx * 8u + 4u);
    g_world.start_y = (uint16_t)(ENT_Y * 8u + 4u);

    /* Clear Sector Chart discovery state */
    memset(g_world.scr_visited, 0, sizeof(g_world.scr_visited));
    memset(g_world.scr_has_air, 0, sizeof(g_world.scr_has_air));
    memset(g_world.scr_has_prize, 0, sizeof(g_world.scr_has_prize));
    g_world.visited_count = 0;

    bfs_target = 0xFFu;
    rng_set_state(saved_rng);
}

static void read_room_cells(uint8_t lib_id, uint8_t x_off)
{
    const uint8_t *p = rooms_bin + (uint32_t)lib_id * ROOM_CELLS;
    for (uint8_t y = 0; y < ROOM_H; y++, p += ROOM_W)
        memcpy(&cave_map[y][x_off], p, ROOM_W);
}

void world_load_screen(uint8_t scr)
{
    g_son.scr = scr;
    g_son.sx = (uint8_t)(scr % WORLD_COLS);
    g_son.sy = (uint8_t)(scr / WORLD_COLS);

    if (!g_world.scr_visited[scr]) {
        g_world.scr_visited[scr] = 1u;
        g_world.visited_count++;
    }

    /* Copy the left and right rooms from ROM */
    uint8_t r_left = g_world.rmap[(uint8_t)(scr * 2u)];
    uint8_t r_right = g_world.rmap[(uint8_t)(scr * 2u + 1u)];
    read_room_cells(r_left, 0u);
    read_room_cells(r_right, ROOM_W);

    /* Overlay uncollected prizes */
    for (uint8_t i = 0; i < PRIZE_SLOTS; i++) {
        g_son.p_id[i] = 0xFFu;
        g_son.p_t[i] = 0;
        g_son.p_step[i] = 0xFFu;
    }
    uint8_t ps = 0;
    for (uint8_t i = 0; i < NPRIZES; i++) {
        if (g_world.prz_scr[i] == scr && !sonar_prize_got(i)) {
            uint8_t cx = g_world.prz_cx[i];
            uint8_t cy = g_world.prz_cy[i];
            cave_map[cy][cx] = (uint8_t)(SH_PRIZE * 4u);
            if (ps < PRIZE_SLOTS) {
                g_son.p_id[ps] = i;
                g_son.p_x[ps] = (uint16_t)(cx * 8u + 4u);
                g_son.p_y[ps] = (uint16_t)(cy * 8u + 4u);
                g_son.p_t[ps] = 0;
                g_son.p_step[ps] = 0xFFu;
                ps++;
            }
        }
    }

    /* Overlay air pockets (3 cells wide each) */
    for (uint8_t i = 0; i < POCKET_SLOTS; i++) {
        g_son.a_cx[i] = 0xFFu;
        g_son.a_cy[i] = 0;
        g_son.a_step[i] = 0xFFu;
    }
    uint8_t as = 0;
    for (uint8_t i = 0; i < NPOCKETS; i++) {
        if (g_world.pk_scr[i] == scr) {
            uint8_t cx = g_world.pk_cx[i];
            uint8_t cy = g_world.pk_cy[i];
            if (cx > 0) cave_map[cy][cx - 1u] = (uint8_t)(SH_AIR * 4u);
            cave_map[cy][cx] = (uint8_t)(SH_AIR * 4u);
            if (cx + 1u < MAP_COLS) cave_map[cy][cx + 1u] = (uint8_t)(SH_AIR * 4u);
            if (as < POCKET_SLOTS) {
                g_son.a_cx[as] = cx;
                g_son.a_cy[as] = cy;
                g_son.a_step[as] = 0xFFu;
                as++;
            }
        }
    }

    g_son.ping_steps = 0;
    g_son.fade_row = 0;
    g_hun.blip_t = 0;

    video_set_cave_depth(g_son.sy);
    cave_mark_all();
}

__attribute__((noinline))
uint8_t world_cell_to_scr(uint16_t wx, uint8_t wy, uint8_t *lx, uint8_t *ly)
{
    uint8_t sc = 0;
    while (wx >= MAP_COLS) {
        wx -= MAP_COLS;
        sc++;
    }
    uint8_t sr = 0;
    while (wy >= CAVE_ROWS) {
        wy = (uint8_t)(wy - CAVE_ROWS);
        sr++;
    }
    *lx = (uint8_t)wx;
    *ly = wy;
    return (uint8_t)(sr * WORLD_COLS + sc);
}

__attribute__((noinline))
bool world_cell_solid_rom(uint16_t wx, uint8_t wy)
{
    if (wx >= WORLD_W || wy >= WORLD_H)
        return true;
    uint8_t lx, ly;
    uint8_t scr = world_cell_to_scr(wx, wy, &lx, &ly);
    uint8_t room = (uint8_t)(scr << 1);
    if (lx >= ROOM_W) {
        room++;
        lx = (uint8_t)(lx - ROOM_W);
    }
    uint8_t lib_id = g_world.rmap[room];
    uint16_t bit_idx = (uint16_t)ly * ROOM_W + (uint16_t)lx;
    uint8_t b = room_solid_bin[(uint16_t)(lib_id * ROOM_SOLID_BYTES + (bit_idx >> 3))];
    uint8_t mask = (uint8_t)(1u << (uint8_t)(bit_idx & 7u));
    return (b & mask) ? true : false;
}

__attribute__((noinline))
bool world_cell_open(uint16_t wx, uint8_t wy)
{
    if (wx >= WORLD_W || wy >= WORLD_H)
        return false;
    uint8_t lx, ly;
    uint8_t scr = world_cell_to_scr(wx, wy, &lx, &ly);
    if (scr == g_son.scr) {
        uint8_t code = cave_map[ly][lx];
        if (code == 0u)
            return true;
        if (code < (uint8_t)(SH_PRIZE * 4u))
            return false;
        if (code >= (uint8_t)(SH_ROCK * 4u) && code < (uint8_t)(SH_AIR * 4u))
            return false;
        return true;
    }
    return world_cell_solid_rom(wx, wy) ? false : true;
}

uint8_t world_screens_apart(uint8_t s1, uint8_t s2)
{
    int8_t c1 = (int8_t)(s1 % WORLD_COLS);
    int8_t r1 = (int8_t)(s1 / WORLD_COLS);
    int8_t c2 = (int8_t)(s2 % WORLD_COLS);
    int8_t r2 = (int8_t)(s2 / WORLD_COLS);
    int8_t dc = (c1 > c2) ? (int8_t)(c1 - c2) : (int8_t)(c2 - c1);
    int8_t dr = (r1 > r2) ? (int8_t)(r1 - r2) : (int8_t)(r2 - r1);
    return (uint8_t)(dc + dr);
}

/* ------------------------------------------------------------------ */
/* Hunter Room-Graph & Waypoint Navigation (exact port of nav.asm)    */
/* ------------------------------------------------------------------ */

static void room_origin(uint8_t room, uint16_t *rx, uint8_t *ry)
{
    uint8_t rr = (uint8_t)(room / ROOM_COLS);
    uint8_t rc = (uint8_t)(room - (uint8_t)(rr * ROOM_COLS));
    *rx = (uint16_t)rc * ROOM_W;
    *ry = (uint8_t)(rr * ROOM_H);
}

typedef struct {
    const uint8_t *base;
    uint16_t rx;
    uint8_t ry;
    uint8_t off[4];
    uint8_t loff[3];
    uint8_t nlook;
} nav_info_t;

static void nav_open(uint8_t room, nav_info_t *ni)
{
    room_origin(room, &ni->rx, &ni->ry);
    uint8_t mask = g_world.rmask[room];
    uint8_t lib_id = g_world.rmap[room];
    const uint8_t *p = &rm_nav_blob[rm_nav_off[lib_id]];
    ni->base = p;

    uint8_t pos = 2u; /* skip hub (x, y) */
    for (uint8_t d = 0; d < 4u; d++) {
        if (mask & g_bit[d]) {
            ni->off[d] = pos;
            pos = (uint8_t)(pos + 1u + p[pos] * 2u);
        } else {
            ni->off[d] = 0;
        }
    }
    ni->nlook = p[pos++];
    for (uint8_t l = 0; l < ni->nlook && l < 3u; l++) {
        ni->loff[l] = pos;
        pos = (uint8_t)(pos + 1u + p[pos] * 2u);
    }
}

void nav_hub(uint8_t room, uint16_t *wx, uint8_t *wy)
{
    nav_info_t ni;
    nav_open(room, &ni);
    *wx = (uint16_t)(ni.rx + ni.base[0]);
    *wy = (uint8_t)(ni.ry + ni.base[1]);
    g_hun.nlook = ni.nlook;
}

uint8_t nav_room_lookouts(uint8_t room)
{
    nav_info_t ni;
    nav_open(room, &ni);
    return ni.nlook;
}

static void nr_add(const nav_info_t *ni, int8_t ax, int8_t ay)
{
    if (g_hun.np >= 24u)
        return;
    g_hun.px[g_hun.np] = (uint16_t)((int16_t)ni->rx + (int16_t)ax);
    g_hun.py[g_hun.np] = (uint8_t)((int16_t)ni->ry + (int16_t)ay);
    g_hun.np++;
}

static void nr_fwd(const nav_info_t *ni, uint8_t off, uint8_t start_k)
{
    uint8_t n = ni->base[off];
    for (uint8_t k = start_k; k < n; k++) {
        uint8_t idx = (uint8_t)(off + 1u + k * 2u);
        nr_add(ni, (int8_t)ni->base[idx], (int8_t)ni->base[idx + 1u]);
    }
}

static void nr_back(const nav_info_t *ni, uint8_t off)
{
    uint8_t n = ni->base[off];
    if (n < 2u)
        return;
    for (int8_t k = (int8_t)(n - 2u); k >= 0; k--) {
        uint8_t idx = (uint8_t)(off + 1u + (uint8_t)k * 2u);
        nr_add(ni, (int8_t)ni->base[idx], (int8_t)ni->base[idx + 1u]);
    }
}

void nav_route(uint8_t room, uint8_t from, uint8_t to)
{
    nav_info_t ni;
    nav_open(room, &ni);
    g_hun.nlook = ni.nlook;
    g_hun.np = 0;
    g_hun.pi = 0;

    /* Leg 1: from -> hub */
    if (from < 4u) {
        nr_fwd(&ni, ni.off[from], 0u);
    } else if (from >= 8u) {
        nr_fwd(&ni, ni.off[from - 8u], 0u);
    } else if (from >= 5u) {
        nr_fwd(&ni, ni.loff[from - 5u], 1u);
    }

    /* Leg 2: hub -> to */
    if (to == 4u) {
        if (g_hun.np == 0u)
            nr_add(&ni, (int8_t)ni.base[0], (int8_t)ni.base[1]);
    } else if (to < 4u) {
        nr_back(&ni, ni.off[to]);
        nr_add(&ni, nr_mx[to], nr_my[to]);
        nr_add(&ni, nr_cx[to], nr_cy[to]);
    } else if (to >= 8u) {
        uint8_t d = (uint8_t)(to - 8u);
        nr_back(&ni, ni.off[d]);
        nr_add(&ni, nr_mx[d], nr_my[d]);
    } else {
        nr_back(&ni, ni.loff[to - 5u]);
    }
}

void nav_reset_bfs(void)
{
    bfs_target = 0xFFu;
}

uint8_t nav_bfs_target(void)
{
    return bfs_target;
}

uint8_t nav_room_dist(uint8_t room)
{
    return bfs_dist[room];
}

void nav_bfs(uint8_t target_room)
{
    bfs_target = target_room;
    memset(bfs_dist, 255u, sizeof(bfs_dist));
    bfs_dist[target_room] = 0u;
    bfs_q[0] = target_room;
    uint8_t qh = 0, qt = 1;

    while (qh != qt) {
        uint8_t cur = bfs_q[qh++];
        uint8_t mk = g_world.rmask[cur];
        uint8_t nd = (uint8_t)(bfs_dist[cur] + 1u);

        if ((mk & 1u) && cur >= ROOM_COLS) {
            uint8_t nb = (uint8_t)(cur - ROOM_COLS);
            if (bfs_dist[nb] == 255u) { bfs_dist[nb] = nd; bfs_q[qt++] = nb; }
        }
        if ((mk & 2u) && (uint8_t)(cur + 1u) < ROOM_COLS * ROOM_ROWS) {
            uint8_t nb = (uint8_t)(cur + 1u);
            if (bfs_dist[nb] == 255u) { bfs_dist[nb] = nd; bfs_q[qt++] = nb; }
        }
        if ((mk & 4u) && cur < ROOM_COLS * (ROOM_ROWS - 1u)) {
            uint8_t nb = (uint8_t)(cur + ROOM_COLS);
            if (bfs_dist[nb] == 255u) { bfs_dist[nb] = nd; bfs_q[qt++] = nb; }
        }
        if ((mk & 8u) && cur > 0u) {
            uint8_t nb = (uint8_t)(cur - 1u);
            if (bfs_dist[nb] == 255u) { bfs_dist[nb] = nd; bfs_q[qt++] = nb; }
        }
    }
}
