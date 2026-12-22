/* Fixed-point trig & exact 32-bit xorshift RNG (no AstroCart MathUnit needed) */

#ifndef MATH_FIXED_H
#define MATH_FIXED_H

#include <genesis.h>

/* Exact AstroCart MathUnit $043E 32-bit xorshift RNG */
void rng_shift_byte(uint8_t b);
uint32_t rng_get_state(void);
void rng_set_state(uint32_t state);
uint8_t rng_byte(void);
uint8_t rng_mod(uint8_t n);

/* Binary angles: 0..255 = full turn, 0 = right (+X), 64 = down (+Y),
 * 128 = left (-X), 192 = up (-Y). */
int16_t cos256(uint8_t ang);
int16_t sin256(uint8_t ang);

/* Direction of (dx, dy) in 0..255 binary angle */
uint8_t atan2_u8(int16_t dy, int16_t dx);

/* Fast Euclidean length sqrt(dx^2 + dy^2) */
uint16_t hypot_u16(int16_t dx, int16_t dy);

#endif /* MATH_FIXED_H */
