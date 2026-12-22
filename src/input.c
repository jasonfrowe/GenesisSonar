#include "input.h"

uint16_t in_held;
uint16_t in_pressed;

void input_init(void)
{
    JOY_setSupport(PORT_1, JOY_SUPPORT_6BTN);
    in_held = in_pressed = 0;
}

void input_update(void)
{
    u16 pad = JOY_readJoypad(JOY_1);
    u16 held = 0;
    if (pad & BUTTON_UP)
        held |= IN_UP;
    if (pad & BUTTON_DOWN)
        held |= IN_DOWN;
    if (pad & BUTTON_LEFT)
        held |= IN_LEFT;
    if (pad & BUTTON_RIGHT)
        held |= IN_RIGHT;
    if (pad & BUTTON_B)
        held |= IN_PING;
    if (pad & BUTTON_A)
        held |= IN_DECOY;
    if (pad & (BUTTON_C | BUTTON_X | BUTTON_Y | BUTTON_Z))
        held |= IN_CHART;
    if (pad & BUTTON_START)
        held |= IN_RESET;
    in_pressed = (u16)(held & ~in_held);
    in_held = held;
}
