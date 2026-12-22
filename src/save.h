#ifndef SAVE_H
#define SAVE_H
#include <genesis.h>

/* RPS's save file, in the cartridge's battery RAM. */
typedef struct {
    uint8_t best_dive;     /* prizes brought home, at most */
    uint8_t caves_cleared;
    uint8_t last_seed[4];
} sonar_save_t;

extern sonar_save_t g_save;

void save_load(void);
void save_store(void);

#endif
