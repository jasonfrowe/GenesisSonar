#ifndef SFX_H
#define SFX_H
#include <genesis.h>

/*
 * RPS's sound effects and live sounds, by its names. Silent until milestone
 * 4 (docs/PLAN.md): the game calls them where RPS does, so that only this
 * module and music.h's have to be written then.
 */
enum
{
    SFX_PING, SFX_DECOY_DROP, SFX_DECOY_PING, SFX_PRIZE_GLINT, SFX_PRIZE_GET, SFX_PRIZE_HOME, SFX_VICTORY,
    SFX_MENU_TICK, SFX_HPING_FAR, SFX_HPING_NEAR, SFX_STING, SFX_DREAD, SFX_BOOM, SFX_CAUGHT, SFX_BUMP,
    SFX_COUNT
};

static inline void sfx_player(uint8_t id, uint8_t priority) { (void)id; (void)priority; }
static inline void sfx_enemy(uint8_t id, uint8_t priority) { (void)id; (void)priority; }
static inline void sfx_echo(uint8_t dist, uint8_t hits) { (void)dist; (void)hits; }
static inline void sfx_click(void) {}
static inline void sfx_bubble(uint8_t rnd) { (void)rnd; }
static inline void sfx_air_pip(void) {}

#endif
