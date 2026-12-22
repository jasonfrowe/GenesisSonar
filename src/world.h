#ifndef SONAR_WORLD_H
#define SONAR_WORLD_H

#include <genesis.h>
#include "game.h"

void world_init(void);
void world_generate(const uint8_t seed_digits[4]);
void world_load_screen(uint8_t scr);
bool world_cell_solid_rom(uint16_t wx, uint8_t wy);
bool world_cell_open(uint16_t wx, uint8_t wy);
uint8_t world_cell_to_scr(uint16_t wx, uint8_t wy, uint8_t *lx, uint8_t *ly);
uint8_t world_screens_apart(uint8_t s1, uint8_t s2);

/* Hunter navigation helpers */
void nav_hub(uint8_t room, uint16_t *wx, uint8_t *wy);
void nav_route(uint8_t room, uint8_t from, uint8_t to);
void nav_bfs(uint8_t target_room, uint8_t from);
uint8_t nav_room_dist(uint8_t room);
uint8_t nav_bfs_target(void);
void nav_reset_bfs(void);
uint8_t nav_room_lookouts(uint8_t room);

#endif /* SONAR_WORLD_H */
