# Handoff — 2026-12-22 (milestone 3 done: the whole game, without sound)

## State
- Title, dive, sector chart, quit box, finale, and the best dive and last cave in battery RAM (`save.c`).
  Not yet: all sound.
- The HUD is this port's own (docs/PLAN.md, "The HUD"). **The user has yet to choose** its backdrop: black
  (`hud_style` 0) or navy (1); C on the title switches. Then remove the other, the switch in `update_title()`,
  and the tiles in `import_rps.py` that go unused.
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
- Tests, all passing with 0 lag frames: `tests/mechanics.py` (14 checks), `tests/cave_parity.py` (28 caves),
  `crossing.txt`, `deep.txt`, `smoke.txt`, `screens.txt`. A normal frame ends by line 130 of 262; `heavy` (a ping
  every 13 frames and a new screen every 40) reaches 216. A change of screen may run over: not counted as lag.
  - Hooks: `test_lit` (1: every wall lit, no fade), `test_dive` (1: a new dive in `g_world.seed`'s cave),
    `test_goto` (a screen's number + 1).

## Next
1. The user picks the HUD's backdrop, and plays it, best on the real console: do the faint greens show, and does
   the battery RAM keep the best dive?
2. Milestone 4 (docs/PLAN.md): sound.

## Backlog
- Web player: GenesisGammaForce's `.github/workflows/web.yml` and `web/index.html`, once there is a game to
  play (milestone 5, or sooner if wanted). GitHub Pages must be switched on for the repo.

## Notes
- Dive and Hunt, as RP6502_Sonar ships them, are not what its `tools/gen_music.py` makes now. Their notes are
  in its history: `git show 8fe5ad6:tools/gen_music.py` (`build_dive`, `build_hunt`).
- Battery RAM: odd bytes from 0x200001, declared in `rom_head.c`.
- SGDK's `SYS_getCPULoad()` is a mean over 8 frames and hides peaks: use `frame_end_max` or `prof_slow`.
- Pokes in play scripts are hex. A peek's size must match the variable. Offsets of `g_son` and `g_hun` fields
  are at the top of `tests/mechanics.py`.
- Toolchain: SGDK v2.11 in `../SGDK`, m68k-elf-gcc 13.2.0, MAME; env in `../sgdk-env.sh`.
