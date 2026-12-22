#include "game.h"

decoy_state_t g_dec;

void decoy_init(void)
{
    memset(&g_dec, 0, sizeof(g_dec));
    g_dec.left = DECOY_MAX;
}

void decoy_drop(void)
{
    if (g_dec.left == 0u)
        return;
    for (uint8_t i = 0; i < DECOY_MAX; i++) {
        if (!g_dec.slot[i].on) {
            uint16_t swx;
            uint8_t swy;
            (void)hunter_dist_to_sub(&swx, &swy);

            g_dec.left--;
            decoy_t *d = &g_dec.slot[i];
            d->on = 1u;
            d->scr = g_son.scr;
            d->x = (uint16_t)(g_son.sub_x >> 8);
            d->y = (uint16_t)(g_son.sub_y >> 8);
            d->wx = swx;
            d->wy = swy;
            d->timer = DECOY_FIRST;
            d->pings = DECOY_PINGS;
            d->flash = 0u;
            g_son.event = EV_DECOY_DROP;
            return;
        }
    }
}

void decoy_tick(void)
{
    for (uint8_t i = 0; i < DECOY_MAX; i++) {
        decoy_t *d = &g_dec.slot[i];
        if (d->flash)
            d->flash--;
        if (!d->on)
            continue;

        /* Check if hunter reached this decoy (within 1 cell in X and Y) */
        int16_t dx = (int16_t)g_hun.wx - (int16_t)d->wx;
        int16_t dy = (int16_t)g_hun.wy - (int16_t)d->wy;
        if (dx >= -1 && dx <= 1 && dy >= -1 && dy <= 1) {
            if (d->scr == g_son.scr) {
                g_hun.boom_t = 24u;
                g_hun.boom_x = (int16_t)d->x;
                g_hun.boom_y = (int16_t)d->y;
            }
            d->on = 0u;
            hunter_respawn();
            continue;
        }

        if (--d->timer > 0u)
            continue;

        /* Decoy emits a sonar ping */
        d->flash = 20u;
        if (d->scr == g_son.scr) {
            g_son.event = EV_DECOY_PING;
            sonar_ping(d->x, d->y, PING_DECOY);
        }
        hunter_hear_decoy(d->wx, d->wy);
        d->timer = DECOY_GAP;
        if (--d->pings == 0u)
            d->on = 0u;
    }
}
