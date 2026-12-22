# Genesis Sonar — Sega Genesis / Mega Drive cave exploration game (SGDK 2.11, C)

A port of RP6502_Sonar (Picocomputer 6502), itself a port of Sonar 7800 (Atari 7800 + AstroCart).
A sub in a dark cave: pings light the walls, and a hunter hears them. The plan and its decisions are
in `docs/PLAN.md`: read it before writing game code. State and next steps: `HANDOFF.md`.

## Sources to port from
- `../../rp6502/RP6502_Sonar` (C, llvm-mos): **game code, graphics, sound.** `src/` (`sonar.c`, `world.c`,
  `hunter.c`, `decoy.c`, `main.c`, `video.c`...), `src/gen/` tables, `caves/rooms.txt` the rooms,
  `tools/gen_*.py` its generators (standard library only), `tools/test_mechanics.py` its checks.
- `../../Atari7800/Sonar_7800`: **the rules.** `docs/DESIGN.md`; `tools/seedlib.py` is the reference for the
  cave a seed makes.
- `../GenesisGammaForce`: the last SGDK port, and the pattern for this one: sprite list, XGM2 music and PCM
  effects, battery RAM, `gtools/musicgen` + `opl2render`, the web player. Its CLAUDE.md and HANDOFF.md
  "Notes" hold hard-won SGDK facts.

## Build / run
- `tools/build.sh` → `out/rom.bin` (log `out/build.log`). Sources `../sgdk-env.sh` itself.
  Toolchain: `tools/setup_macos.sh` (SGDK v2.11 in `../SGDK`, m68k-elf-gcc **13.2** in `../toolchain`).
  Never use GCC ≥15/16: GCC 16 miscompiles SGDK (Z80 driver loads 1 byte off → no sound).
- Headless: `tools/play.sh tests/smoke.txt [out_dir]` → `out/play/*.png` + `play.txt` (MAME `genesis`,
  6-button pad, ~10× speed). Script format (`<frame> press|release|tap|snap|peek|poke|pc|exit`) is at
  the top of `tools/emu/play.lua`; `{symbol}` becomes its address, `{symbol}+14` adds a decimal offset.
  Pokes are hex. Look at the PNGs.
- Tests, before every commit (run them at once, seconds each): `python3 tests/mechanics.py [name...]` (the rules of
  the dive, and 0 lag frames), `python3 tests/cave_parity.py [seeds]` (the caves match the 7800's),
  `python3 tests/pal.py` (the same pace and no lag on a PAL console);
  `tests/*.txt` for `play.sh`, each saying what to expect at its top.
- A play script starts on the title: `30 poke {test_dive} 01` dives into cave 0427, ready by frame 170.
  `NVRAM=dir tools/play.sh` keeps the battery RAM between runs.
- `SYS=megadriv tools/play.sh ...` plays on a PAL console: 50 frames a second.
- `PROFILE=1 tools/build.sh`, then peek `{prof_slow}`: what the slowest frames spent, part by part (main.c).
- Web: every push to main builds the ROM in CI (`tools/setup_linux.sh`, cached) and publishes `web/index.html`
  (EmulatorJS, keys there) + `rom.bin` to https://jasonfrowe.github.io/GenesisSonar/.
  Check the run with `gh run list --workflow web.yml`.
- Never run MAME headless without `tools/play.sh` (or its SDL dummy-driver env + `-window`):
  it goes full screen over the user's display.
- Interactive (only when asked): `mame genesis -ctrl1 md6button -cart out/rom.bin -window`.
- SGDK docs/headers: `../SGDK/inc`, samples `../SGDK/sample`.

## Layout
- `src/` the game; `src/boot/` ROM header (edit `rom_head.c`). `tools/` build, play, setup; `tests/` play scripts.
- `gtools/import_rps.py [--preview out/preview]` → `src/gen/` and `res/*.bin` (committed; never edit by hand).
- `docs/manual/manual.html` the manual; `gtools/make_manual.py [--shots]` its pictures and PDF. After a change to
  a screen, a control or a rule: edit it, run with `--shots`, look at the pages.
- `src/video.c` is the VDP side: VRAM layout, planes and sprite slots are at the top of `video.h`.
- `src/music.c` (XGM2 tracks and mixes), `src/sfx.c` (samples on PCM channels 2 and 3, RPS's priorities).

## Sound
- Tunes: `music/fur/{Title,Dive,Hunt}.fur`, the user's to master in Furnace. After an edit:
  `python3 gtools/generate_music.py --export dive`, then `tools/build.sh`, which recuts the mixes
  (`gtools/make_mixes.py` → `res/music/mix/`). Without `--export` it makes the .fur anew, and refuses if there
  is one. Dive and Hunt stay four bars of 150 and 96 frames, one part to a channel, FM6 empty.
- Effects: `../GenesisGammaForce/.venv/bin/python gtools/generate_sfx.py` (needs numpy) → `res/sfx/`,
  `res/samples.res`, `src/gen/sfx_table.h`.
- `../GenesisGammaForce/.venv/bin/python tests/music.py` after any change to sound: records the ROM and checks it;
  the recordings are `out/music/*.wav`. `SYS=megadriv` before it does the same on PAL (`out/music_pal`).

## Porting
- Port RP6502_Sonar's C module by module, keeping its names, structure and comments; change only what
  the hardware needs, and say why in a comment.
- **Same seed, same cave.** `math_fixed.c`'s RNG and `world_generate()` stay bit-exact, and the cave stays
  40x23 cells. Never use SGDK's `random()` for the game.
- `int` is 32 bits here and was 16 there: check anything that wrapped, and cast to `u16` before `/` or `%`
  in per-frame code.
- Test-only globals read by play scripts must be `volatile` (LTO drops unread ones).
- Never regenerate a music track once the user has mastered its `.fur`: it overwrites their work.

- One step of the game is `tick()` in main.c, 60 a second. PAL takes a second one in every fifth frame, so count
  time in `tick()`, never in the main loop, and allow for a step that starts late (`PAL_SLACK`, `hunter_limit`).

## Conventions
- Commit style: one-line imperative subject naming the area ("Hunter: ...", "Tools: ..."), prose body on why.
- Keep README and HANDOFF.md in step with behavior; HANDOFF.md holds state + backlog, not history.
