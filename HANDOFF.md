# Handoff — 2026-12-22 (the whole game, NTSC and PAL, with its manual; not released)

## State
- Title, dive, sector chart, quit box, finale, and the best dive and last cave in battery RAM (`save.c`).
- The HUD is this port's own, on black (docs/PLAN.md, "The HUD").
- Sound (docs/PLAN.md, "Sound"): three tunes, 24 mixes cut from two of them, 85 samples. ROM 512 KB. Music
  is at 70 of 100 (`MUSIC_VOLUME`, music.c): a ping stands 13 dB over it; RP6502_Sonar's stood 18.
- `sonar.c`, `hunter.c`, `decoy.c`, `world.c`, `math_fixed.c` and most of `main.c` are RP6502_Sonar's. What is
  different, and why, is in comments. Mostly speed, with the same results:
  - the ping's ray loop by pointers and a table of directions; `world_cell_open()` reads the room itself;
  - `nav_bfs()` stops at the hunter's room, and runs ahead of time between its steps;
  - when a frame is late the hunter's step, or the HUD's redraw, waits for the next (`HUNTER_LINE`, `HUD_LINE`).
  - Two fixes: the HUNT! light blinks (RPS's never lit on the periodic redraw), and the threat tag follows the hunter's state.
- `video.c`: planes, sprites, text. Text is drawn in RAM and goes up in the vblank, as cave rows do. Writing
  `cave_map` directly needs `cave_mark_row()`; `cave_set_cell()` needs nothing.
- Controls (the user's choice): **B** pings, dives and confirms; **A** is decoy, random cave, back; C chart; Start.
- Tests, all passing with 0 lag frames: `tests/mechanics.py` (14 checks), `tests/cave_parity.py` (28 caves), `tests/music.py`,
  `crossing.txt`, `deep.txt`, `smoke.txt`, `screens.txt`. A normal frame ends by line 130 of 262; `heavy` (a ping
  every 13 frames and a new screen every 40) reaches 216. A change of screen may run over: not counted as lag.
  - Hooks: `test_lit` (1: every wall lit, no fade), `test_dive` (1: a new dive in `g_world.seed`'s cave),
    `test_goto` (a screen's number + 1).
- PAL (`tests/pal.py`, MAME's `megadriv`): `tick()` runs six times in five frames, the music at its own speed. 0 lag
  frames; `heavy` reaches 273 of 313. The picture is 224 lines, so a PAL TV shows borders above and below.
- A change of mix starts two music frames before the bar line (music.c), which puts it within a frame or so on both.
- The manual: `docs/manual/`, from RP6502_Sonar's. CI puts it beside the web player as `manual.pdf`.
- Web player: https://jasonfrowe.github.io/GenesisSonar/, built and published by CI on every push to main
  (`.github/workflows/web.yml`, `web/index.html`), as GenesisGammaForce's is.

## Next
1. The user plays it with sound, best on the real console: do the faint greens show, does the battery RAM keep
   the best dive, does any note hang (the risk there is DMA stalling the Z80: see main.c's comment)? Then
   they may master the three `.fur` files.
2. After that, a release (docs/PLAN.md, milestone 5): a second emulator, README pictures, a tag with the ROM and manual.

## Notes
- Dive and Hunt, as RP6502_Sonar ships them, are not what its `tools/gen_music.py` makes now. Their notes are
  in its history: `git show 8fe5ad6:tools/gen_music.py` (`build_dive`, `build_hunt`).
- Battery RAM: odd bytes from 0x200001, declared in `rom_head.c`.
- SGDK's `SYS_getCPULoad()` is a mean over 8 frames and hides peaks: use `frame_end_max` or `prof_slow`.
- Pokes in play scripts are hex. A peek's size must match the variable. Offsets of `g_son` and `g_hun` fields
  are at the top of `tests/mechanics.py`.
- Toolchain: SGDK v2.11 in `../SGDK`, m68k-elf-gcc 13.2.0, MAME; env in `../sgdk-env.sh`.
