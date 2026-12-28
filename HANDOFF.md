# Handoff — 2026-12-28 (1.0 released: the whole game, NTSC and PAL, with its manual)

## State
- Released: [V1.0](https://github.com/jasonfrowe/GenesisSonar/releases/tag/V1.0), 2026-12-28, at `6135e79`. Its
  `GenesisSonar.bin` is the local build the tests ran on, not CI's; the manual's PDF is with it.
- Title, dive, sector chart, quit box, finale, and the best dive and last cave in battery RAM (`save.c`).
- The HUD is this port's own, on black (docs/PLAN.md, "The HUD").
- Sound (docs/PLAN.md, "Sound"): three tunes, 24 mixes cut from two of them, 85 samples. ROM 512 KB. Music
  is at 70 of 100 (`MUSIC_VOLUME`, music.c): a ping stands 13 dB over it; RP6502_Sonar's stood 18.
- `sonar.c`, `hunter.c`, `decoy.c`, `world.c`, `math_fixed.c` and most of `main.c` are RP6502_Sonar's. What is
  different, and why, is in comments. Mostly speed, with the same results:
  - the ping's ray loop by pointers and a table of directions; `world_cell_open()` reads the room itself;
  - `nav_bfs()` stops at the hunter's room, and runs ahead of time between its steps;
  - when a frame is late the hunter's step, or the HUD's redraw, waits for the next (`HUNTER_LINE`, `HUD_LINE`, main.c).
- `video.c`: planes, sprites, text. Text is drawn in RAM and goes up in the vblank, as cave rows do. Writing
  `cave_map` directly needs `cave_mark_row()`; `cave_set_cell()` needs nothing.
- Controls (the user's choice): **B** pings, dives and confirms; **A** is decoy, random cave, back; C chart; Start
  pauses, and there B resumes and C quits to the title.
- Tests, all passing with 0 lag frames: `tests/mechanics.py` (14 checks), `tests/cave_parity.py` (28 caves), `tests/music.py`,
  `music_mute.txt`,
  `crossing.txt`, `deep.txt`, `smoke.txt`, `screens.txt`. Most checks end their latest frame by line 155 of 262;
  `heavy` (a ping every 13 frames and a new screen every 40) reaches 190. A change of screen may run over: not counted as lag.
  - Hooks: `test_lit` (1: every wall lit, no fade), `test_dive` (1: a new dive in `g_world.seed`'s cave),
    `test_goto` (a screen's number + 1).
- PAL (`tests/pal.py`, MAME's `megadriv`): `tick()` runs six times in five frames, the music at its own speed. 0 lag
  frames; `heavy` reaches 273 of 313. The picture is 224 lines, so a PAL TV shows borders above and below.
- A change of mix starts two music frames before the bar line (music.c), which puts it within a frame or so on both.
- The manual: `docs/manual/`, from RP6502_Sonar's. CI puts it beside the web player as `manual.pdf`.
- Web player: https://jasonfrowe.github.io/GenesisSonar/, built and published by CI on every push to main
  (`.github/workflows/web.yml`, `web/index.html`), as GenesisGammaForce's is.

## Next
1. The user is play testing (from 2026-12-22): take their findings first. On the real console: do the faint greens
   show, does the battery RAM keep the best dive, does any note hang as the music or its mix changes (fixed 2026-12-22, see
   Notes; the other risk is DMA stalling the Z80: main.c's comment)? They are to read the manual too: much of its new wording is not theirs.
   Then they may master the three `.fur` files.
2. Left over from milestone 5 (docs/PLAN.md), not done for 1.0: real hardware, a second emulator, README pictures.
   The release notes and the README say it is untested on a real console: change both once it has been.

## Notes
- Dive and Hunt, as RP6502_Sonar ships them, are not what its `tools/gen_music.py` makes now. Their notes are
  in its history: `git show 8fe5ad6:tools/gen_music.py` (`build_dive`, `build_hunt`).
- XGM2's mute writes its key offs closer together than the YM2612's scan (18.8 us), so 1 in 6 was lost and a held
  note rang on into the next track or mix. MAME doesn't model it; Nuked-OPN2 does, fed MAME's register writes with
  their times. music.c's `fix_mute()`, the same as GenesisGammaForce's, lengthens the waits in the Z80's RAM. SGDK is not changed.
- Battery RAM: odd bytes from 0x200001, declared in `rom_head.c`.
- SGDK's `SYS_getCPULoad()` is a mean over 8 frames and hides peaks: use `frame_end_max` or `prof_slow`.
- Pokes in play scripts are hex. A peek's size must match the variable. Offsets of `g_son` and `g_hun` fields
  are at the top of `tests/mechanics.py`.
- Not tested yet: real hardware, a gamepad and the sound in the web player. CI's ROM differs from a local build in
  many bytes (likely SGDK compiled there; not traced): it plays, but the tests have only run on the local one.
- make goes by time: put a source back within the second of a build and it isn't rebuilt. `touch` it.
- `tests/music.py` reads each change of mix to about a frame. A change made 5 frames early reads 4.
- Ghostscript drops part of the manual's cover footer (RPS's too); macOS shows it whole.
- Toolchain: SGDK v2.11 in `../SGDK`, m68k-elf-gcc 13.2.0, MAME; env in `../sgdk-env.sh`.
