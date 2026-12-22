#ifndef MUSIC_H
#define MUSIC_H
#include <genesis.h>

enum { MUS_TITLE, MUS_DIVE, MUS_HUNT, MUS_NONE };

void music_init(void);
/* Keeps a song playing in one of its mixes, 0 to 2 (gtools/make_mixes.py; the
 * title has one). Another song starts at once, another mix at the next bar. */
void music_play(uint8_t song, uint8_t mix);
void music_stop(void);
void music_update(void);

#endif
