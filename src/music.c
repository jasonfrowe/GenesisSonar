#include "music.h"
#include "resources.h"

extern const u8 drv_xgm2[0x2000]; /* SGDK's driver, as it is loaded; the header isn't installed */

/*
 * RPS muted OPL2 channels to layer its music. XGM2 can't mute one, so each mix
 * is a track of its own, cut four times over: once to start at each bar. A
 * change waits for the bar line and picks the cut that goes on from there.
 */
#define BARS 4
#define MUSIC_VOLUME 70 /* of 100: under the pings, as in RPS */
#define TRACK_TITLE 0
#define TRACK_LOOPS 1 /* res/resources.res: Dive's 3 mixes x 4 bars, then Hunt's */
static const u16 bar_len[] = {0, 150, 96}; /* frames, as make_mixes.py prints them */

static uint8_t cur_song;
static uint8_t cur_mix, want_mix;
static uint8_t start_bar;
volatile u16 music_track; /* for tests */

static void start(uint8_t bar)
{
    cur_mix = want_mix;
    start_bar = bar;
    music_track = cur_song == MUS_TITLE ? TRACK_TITLE
                                        : (u16)(TRACK_LOOPS + (cur_song - MUS_DIVE) * 3 * BARS + cur_mix * BARS + bar);
    XGM2_playTrack(music_track);
}

/*
 * XGM2 silences the YM2612 when a track starts, stops or pauses (its FM_mute),
 * but a held note could ring on into the next track, or the next mix: it
 * writes the key offs 56 Z80 cycles apart, and the chip takes a key change only
 * as its scan reaches that channel, once in 67. A key off that the next one
 * overtakes is lost, one time in 6 on the real chip (MAME takes each at once).
 * So its waits are made longer in the driver's copy in the Z80's RAM: they call
 * the driver's own 73-cycle wait, not its 46.
 */
volatile u8 music_mute_fixed; /* waits lengthened: 4; for test scripts */

static void fix_mute(void)
{
    const u8 *d = drv_xgm2;
    u16 mute = 0, wait73 = 0;
    /* ld (hl),0 / call wait46 / ld (hl),1 / call wait46 / ld (hl),2 */
    for (u16 i = 0; i < sizeof(drv_xgm2) - 48; i++) {
        if (d[i] == 0x36 && d[i + 1] == 0 && d[i + 2] == 0xCD && d[i + 5] == 0x36 && d[i + 6] == 1 &&
            d[i + 7] == 0xCD && d[i + 10] == 0x36 && d[i + 11] == 2) {
            mute = i;
            break;
        }
    }
    if (!mute)
        return;
    u8 lo = d[mute + 3], hi = d[mute + 4];
    /* wait73: call wait46 / ret */
    for (u16 i = 0; i < sizeof(drv_xgm2) - 4; i++) {
        if (d[i] == 0xCD && d[i + 1] == lo && d[i + 2] == hi && d[i + 3] == 0xC9) {
            wait73 = i;
            break;
        }
    }
    if (!wait73)
        return;
    vu8 *z = (vu8 *)Z80_RAM;
    bool taken = Z80_getAndRequestBus(TRUE);
    for (u16 i = mute; i < mute + 40; i++) {
        if (d[i] == 0xCD && d[i + 1] == lo && d[i + 2] == hi && z[i] == 0xCD && z[i + 1] == lo && z[i + 2] == hi) {
            z[i + 1] = (u8)wait73;
            z[i + 2] = (u8)(wait73 >> 8);
            music_mute_fixed++;
        }
    }
    if (!taken)
        Z80_releaseBus();
}

void music_init(void)
{
    cur_song = MUS_NONE;
    Z80_loadDriver(Z80_DRIVER_XGM2, TRUE);
    fix_mute();
    XGM2_load(music);
    XGM2_setLoopNumber(-1);
    XGM2_setFMVolume(MUSIC_VOLUME);
    XGM2_setPSGVolume(MUSIC_VOLUME);
}

void music_play(uint8_t song, uint8_t mix)
{
    want_mix = mix;
    if (song == cur_song)
        return;
    cur_song = song;
    start(0);
}

void music_stop(void)
{
    if (cur_song != MUS_NONE)
        XGM2_stop();
    music_track = 0xFFFF;
    cur_song = MUS_NONE;
}

void music_update(void)
{
    if (cur_song == MUS_NONE || cur_mix == want_mix)
        return;
    /* The Z80's own count, so that a slow frame here doesn't move the beat.
     * Asked for only while a change waits: it stops the Z80 for a moment. */
    u16 len = bar_len[cur_song];
    u32 t = XGM2_getElapsed();
    uint8_t bar = start_bar;
    u32 four = (u32)len * BARS;
    while (t >= four * 16)
        t -= four * 16;
    while (t >= four)
        t -= four;
    while (t >= len) {
        t -= len;
        bar++;
    }
    /* Two before the bar line: a track takes a frame to start, and a PAL frame is
     * 1.2 of the music's, so the one before it may be skipped. */
    if (t + 2 >= len)
        start((uint8_t)((bar + 1u) & (BARS - 1)));
}
