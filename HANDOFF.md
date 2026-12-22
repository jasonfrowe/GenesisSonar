# Handoff — 2026-12-22 (milestone 1 done: the sub moves through the caves)

## State
- The ROM starts a dive in cave 0427, every wall lit, and the sub swims from screen to screen. Not yet: pings,
  fade, prizes' and air's effects on screen, the hunter, the ticker, sound, the title.
- `math_fixed.c`, `world.c`, `sonar.c`, `hunter.c`, `decoy.c` and `game.h` are RP6502_Sonar's, all in and compiling.
  Their changes: files and XRAM became ROM arrays, includes, two divides cast to 16 bits. main.c so far calls
  only `sonar_move()`: not `sonar_tick()`, `hunter_tick()` or `decoy_tick()`.
- `video.c` is new (planes, dirty cave rows, sprites, text, the console's steel). Writing `cave_map` directly
  needs `cave_mark_row()`, as in RP6502_Sonar; `cave_set_cell()` needs nothing.
- `gtools/import_rps.py` merges its 17 palettes into four. `--preview` shows the sprites before and after.
  The console's well colour is pinned to dark navy: it rounded to black, the cave's colour.
- Controls (the user's choice): **B** pings, dives and confirms; **A** is decoy, random cave, back; C chart; Start.
- Tests, all passing: `tests/cave_parity.py` (28 caves against Sonar_7800's `seedlib.py`), `crossing.txt` (four
  crossings, 0 lag frames), `deep.txt`, `smoke.txt`.
  - Hooks: `test_lit` (1 lights every wall: the only light until pings work, then make it 0 by default; its pass
    over the cave costs a lag frame a screen), `test_dive` (1: a new dive in `g_world.seed`'s cave),
    `test_goto` (a screen's number + 1).

## Next
Milestone 2, the dive (docs/PLAN.md): `update_play()`, `dispatch_events()`, `render_game_sprites()` and
`draw_game_hud()` from RP6502_Sonar's main.c, the shimmer of the surface, game over, then its
`tools/test_mechanics.py` as tests here. Measure the worst frame by the VDP's line counter: SGDK's
`SYS_getCPULoad()` is a mean over 8 frames and hides peaks.

## To look at on hardware
- The faint greens (a wall's last step before dark), once pings fade.

## Backlog
- Web player: GenesisGammaForce's `.github/workflows/web.yml` and `web/index.html`, once there is a game to
  play (milestone 5, or sooner if wanted). GitHub Pages must be switched on for the repo.

## Notes
- Dive and Hunt, as RP6502_Sonar ships them, are not what its `tools/gen_music.py` makes now. Their notes are
  in its history: `git show 8fe5ad6:tools/gen_music.py` (`build_dive`, `build_hunt`).
- `rom_head.c` already declares battery RAM (odd bytes at 0x200001), for the best dive and last cave.
- Pokes in play scripts are hex. A peek's size must match the variable. `g_son`'s offsets: sub_x 0, sub_y 4
  (4 bytes each, 8.8 pixels), scr 14, sx 15, sy 16.
- Toolchain: SGDK v2.11 in `../SGDK`, m68k-elf-gcc 13.2.0, MAME; env in `../sgdk-env.sh`.
