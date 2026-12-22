# Handoff — 2026-12-22 (milestone 2 done: the dive plays, without sound)

## State
- The ROM starts a dive in cave 0427: pings, fading walls, engine glow, prizes, air and pockets, the hunter,
  decoys, the console and its ticker, and the three endings. After one, B dives again in the same cave.
  Not yet: title, sector chart, quit box, finale, saves (C and Start do nothing), all sound.
- `sonar.c`, `hunter.c`, `decoy.c`, `world.c`, `math_fixed.c` and most of `main.c` are RP6502_Sonar's. What is
  different, and why, is in comments. Mostly speed, with the same results:
  - the ping's ray loop by pointers and a table of directions; `world_cell_open()` reads the room itself;
  - `nav_bfs()` stops at the hunter's room, and runs ahead of time between its steps;
  - when a frame is late the hunter's step, or the HUD's redraw, waits for the next (`HUNTER_LINE`, `HUD_LINE`).
  - Two fixes: the HUNT! light blinks (RPS's never lit on the periodic redraw), and the threat tag follows the hunter's state.
- `video.c`: planes, sprites, text. Text is drawn in RAM and goes up in the vblank, as cave rows do. Writing
  `cave_map` directly needs `cave_mark_row()`; `cave_set_cell()` needs nothing.
- `sfx.h` has RP6502_Sonar's sound calls as empty functions, called in the right places already.
- Controls (the user's choice): **B** pings, dives and confirms; **A** is decoy, random cave, back; C chart; Start.
- Tests, all passing with 0 lag frames: `tests/mechanics.py` (ten checks), `tests/cave_parity.py` (28 caves),
  `crossing.txt`, `deep.txt`, `smoke.txt`. A normal frame ends by line 135 of 262; a new screen's by about 200
  (`heavy`, a ping every 13 frames and a new screen every 40, reaches 247).
  - Hooks: `test_lit` (1: every wall lit, no fade), `test_dive` (1: a new dive in `g_world.seed`'s cave),
    `test_goto` (a screen's number + 1).

## Next
1. The user plays the dive, best on the real console: do the faint greens show, and does it feel like the
   Picocomputer's?
2. Milestone 3 (docs/PLAN.md): title, sector chart, quit box, finale, battery RAM, and with them the HUD, which
   the user wants cleaner for this screen (docs/PLAN.md, "The HUD").
   - The title must stir the RNG each frame, as RP6502_Sonar's does: until then the hunter starts in the same
     place in the first dive after every power-on.

## Backlog
- Web player: GenesisGammaForce's `.github/workflows/web.yml` and `web/index.html`, once there is a game to
  play (milestone 5, or sooner if wanted). GitHub Pages must be switched on for the repo.

## Notes
- Dive and Hunt, as RP6502_Sonar ships them, are not what its `tools/gen_music.py` makes now. Their notes are
  in its history: `git show 8fe5ad6:tools/gen_music.py` (`build_dive`, `build_hunt`).
- `rom_head.c` already declares battery RAM (odd bytes at 0x200001), for the best dive and last cave.
- SGDK's `SYS_getCPULoad()` is a mean over 8 frames and hides peaks: use `frame_end_max` or `prof_slow`.
- Pokes in play scripts are hex. A peek's size must match the variable. Offsets of `g_son` and `g_hun` fields
  are at the top of `tests/mechanics.py`.
- Toolchain: SGDK v2.11 in `../SGDK`, m68k-elf-gcc 13.2.0, MAME; env in `../sgdk-env.sh`.
