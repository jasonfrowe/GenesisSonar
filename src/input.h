#ifndef INPUT_H
#define INPUT_H
#include <genesis.h>

/* RPS's input.h. The first four are the bits g_son.joy uses. */
#define IN_UP     0x0001u
#define IN_DOWN   0x0002u
#define IN_LEFT   0x0004u
#define IN_RIGHT  0x0008u
#define IN_PING   0x0010u /* B: ping, dive, confirm (the middle button) */
#define IN_DECOY  0x0020u /* A: decoy, random cave, back */
#define IN_CHART  0x0040u /* C, or X, Y, Z: the sector chart */
#define IN_RESET  0x0080u /* Start: the quit box */

extern uint16_t in_held;
extern uint16_t in_pressed;

void input_init(void);
void input_update(void);

#endif
