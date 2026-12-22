#include "music.h"
#include "resources.h"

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

void music_init(void)
{
    cur_song = MUS_NONE;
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
