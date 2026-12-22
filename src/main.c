#include <genesis.h>

/*
 * A placeholder that proves the toolchain, the ROM header and the headless
 * tests. Milestone 1 (docs/PLAN.md) replaces it with RP6502_Sonar's main.c.
 */

/* Read by the play scripts in tests/: volatile, or LTO drops it. */
volatile u16 frame_count;

int main(bool hard)
{
    (void)hard;
    VDP_setScreenWidth320();
    VDP_drawText("GENESIS SONAR", 13, 12);
    VDP_drawText("A PING IN THE DARK", 11, 14);
    for (;;) {
        SYS_doVBlankProcess();
        frame_count++;
    }
    return 0;
}
