# Handoff — 2026-12-22 (repo set up, port planned; no game code yet)

## State
- `src/main.c` is a placeholder: it draws the name and counts frames. `tools/build.sh` builds it and
  `tests/smoke.txt` passes headless, so the toolchain, ROM header and test loop work here.
- `docs/PLAN.md` is the plan: screen layout, palettes, sound, controls, five milestones. The user has not
  reviewed it yet.
- Tools (`tools/`), ROM boot code and `.gitignore` come from GenesisGammaForce. `build.sh` is without its
  jukebox step. `setup_linux.sh` is here for the web build to come and has not been run for this repo.

## Next
1. The user's review of the plan. Its choices most worth a look:
   - the HUD loses 16 lines so that the caves keep their 23 rows;
   - controls: A ping, B decoy, C chart, Start the quit box;
   - music layers as separate tracks, as XGM2 can't mute a channel;
   - the port stays faithful first; sliding between sectors and new creatures wait.
2. Milestone 1, the cave: `gtools/import_rps.py`, then `math_fixed.c`, `world.c`, `video.c`, input and the
   sub, with cave parity against Sonar_7800's `tools/seedlib.py` as its first test.

## Backlog
- Web player: GenesisGammaForce's `.github/workflows/web.yml` and `web/index.html`, once there is a game to
  play (milestone 5, or sooner if wanted). GitHub Pages must be switched on for the repo.

## Notes
- Dive and Hunt, as RP6502_Sonar ships them, are not what its `tools/gen_music.py` makes now. Their notes are
  in its history: `git show 8fe5ad6:tools/gen_music.py` (`build_dive`, `build_hunt`).
- Its `tools/gen_art.py` imports without side effects, so an importer can use its `PALETTES` and tile
  functions directly.
- `rom_head.c` already declares battery RAM (odd bytes at 0x200001), for the best dive and last cave.
- Pokes in play scripts are hex. A peek's size must match the variable.
- Toolchain: SGDK v2.11 in `../SGDK`, m68k-elf-gcc 13.2.0, MAME; env in `../sgdk-env.sh`.
