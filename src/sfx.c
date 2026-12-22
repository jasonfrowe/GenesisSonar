#include "sfx.h"
#include "samples.h"

/*
 * RPS's two effect channels, the sub's and the hunter's, on XGM2's PCM channels
 * 2 and 3. Its OPL2 effects are samples here (gtools/generate_sfx.py), the live
 * ones too: one for each pitch and loudness. The rules are RPS's: a sound holds
 * its channel until its note is let go, and less important ones wait; what
 * rings after that may be cut.
 */
typedef struct {
    const u8 *data;
    u32 len;
    uint8_t frames; /* it holds the channel */
    uint8_t half;   /* at 6650 Hz, not 13300 */
} sample_t;
#include "gen/sfx_table.h"

typedef struct {
    SoundPCMChannel ch;
    uint8_t priority;   /* of the effect that holds it, 0 for none */
    uint8_t timer;
    uint8_t live_timer;
    uint8_t live_pri;
    bool triggered;     /* this frame */
} channel_t;

static channel_t ch_player = {.ch = SOUND_PCM_CH2};
static channel_t ch_enemy = {.ch = SOUND_PCM_CH3};
volatile u16 sfx_count[2]; /* for tests: effects and live sounds started */

void sfx_init(void)
{
    ch_player.priority = ch_enemy.priority = 0;
    ch_player.live_timer = ch_enemy.live_timer = 0;
    ch_player.live_pri = ch_enemy.live_pri = 0;
}

void sfx_stop_all(void)
{
    sfx_init();
    XGM2_stopPCM(SOUND_PCM_CH2);
    XGM2_stopPCM(SOUND_PCM_CH3);
}

static void play(const channel_t *c, const sample_t *s)
{
    XGM2_playPCMEx(s->data, s->len, c->ch, 15, s->half, FALSE);
}

static void play_effect(channel_t *c, uint8_t id, uint8_t priority)
{
    if (c->priority && priority < c->priority)
        return;
    if (c->triggered && priority <= c->priority)
        return;
    c->triggered = TRUE;
    c->live_timer = 0;
    c->live_pri = 0;
    c->priority = priority;
    c->timer = samples[id].frames;
    play(c, &samples[id]);
    sfx_count[0]++;
}

void sfx_player(uint8_t id, uint8_t priority)
{
    play_effect(&ch_player, id, priority);
}

void sfx_enemy(uint8_t id, uint8_t priority)
{
    play_effect(&ch_enemy, id, priority);
}

static void live_tone(channel_t *c, uint8_t pri, uint8_t id)
{
    if (c->priority && pri < c->priority)
        return;
    if (c->live_timer && pri < c->live_pri)
        return;
    c->priority = 0;
    c->live_timer = samples[id].frames;
    c->live_pri = pri;
    play(c, &samples[id]);
    sfx_count[1]++;
}

void sfx_echo(uint8_t dist, uint8_t hits)
{
    /* Lower pitch & softer the farther the sonar ring has travelled */
    uint8_t d = dist >> 3; /* 0..11 */
    if (d > 11)
        d = 11;
    if (hits > 5)
        hits = 5;
    live_tone(&ch_player, 1, (uint8_t)(SFX_ECHO + d * 5u + hits - 1u));
}

void sfx_click(void)
{
    /* Sharp hunter sonar-lock click (yields to hunter pings/stings) */
    live_tone(&ch_enemy, 3, SFX_CLICK);
}

void sfx_bubble(uint8_t rnd)
{
    live_tone(&ch_player, 1, (uint8_t)(SFX_BUBBLE + (rnd & 7u)));
}

void sfx_air_pip(void)
{
    live_tone(&ch_player, 2, SFX_AIR_PIP);
}

static void advance(channel_t *c)
{
    c->triggered = FALSE;
    if (c->live_timer && --c->live_timer == 0)
        c->live_pri = 0;
    if (c->priority && --c->timer == 0)
        c->priority = 0;
}

void sfx_update(void)
{
    advance(&ch_player);
    advance(&ch_enemy);
}
