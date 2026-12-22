#ifndef SFX_H
#define SFX_H
#include <genesis.h>

/* RPS's sound effects, by its names and in its order. */
enum
{
    SFX_PING, SFX_DECOY_DROP, SFX_DECOY_PING, SFX_PRIZE_GLINT, SFX_PRIZE_GET, SFX_PRIZE_HOME, SFX_VICTORY,
    SFX_MENU_TICK, SFX_HPING_FAR, SFX_HPING_NEAR, SFX_STING, SFX_DREAD, SFX_BOOM, SFX_CAUGHT, SFX_BUMP,
    SFX_COUNT
};

void sfx_init(void);
void sfx_stop_all(void);
void sfx_update(void); /* once a frame, before the game's calls */
void sfx_player(uint8_t id, uint8_t priority);
void sfx_enemy(uint8_t id, uint8_t priority);

/* Live sounds: they give way to the ones above. */
void sfx_echo(uint8_t dist, uint8_t hits);
void sfx_click(void);
void sfx_bubble(uint8_t rnd);
void sfx_air_pip(void);

#endif
