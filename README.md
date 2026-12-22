# Genesis Sonar

A ping in the dark, for the Sega Genesis / Mega Drive, written in C with
[SGDK](https://github.com/Stephane-D/SGDK). It is a port of
[RP6502_Sonar](https://github.com/jasonfrowe/RP6502_Sonar) (Picocomputer 6502), which is itself a port of
[Sonar 7800](https://github.com/jasonfrowe/Sonar_7800) (Atari 7800).

You steer a small submarine through a cave you can't see. A sonar ping lights the walls for a moment, and
then they fade back into the dark. Find 40 gold prizes across 100 screens and bring them to the surface
before your air runs out. Something else is down there, and it hears every ping.

**Status:** the dive plays, in cave 0427: pings, prizes, air, the hunter and decoys, to a win or a loss. The
title, the sector chart, the quit box and all sound are still to come. A cave's number makes the same cave as on the Atari 7800 and the Picocomputer. The plan is in
[docs/PLAN.md](docs/PLAN.md).

## Controls

D-pad steers. B: sonar ping, and start a dive. A: drop a decoy. C: sector chart. Start: quit box.
(The chart and the quit box aren't in yet.)

## Building

macOS: `tools/setup_macos.sh` once (Homebrew; installs SGDK v2.11, builds m68k-elf-gcc 13.2.0,
MAME), then `tools/build.sh` → `out/rom.bin`. Run it in any Genesis emulator, or headless with
`tools/play.sh tests/smoke.txt` (screenshots and counters; see `tests/`).

Linux: `tools/setup_linux.sh` once (apt; builds binutils and m68k-elf-gcc 13.2.0, SGDK v2.11), then
`tools/build.sh`.

Use GCC 13: GCC 16 miscompiles SGDK's Z80 driver upload, and the game has no sound.

The rooms and art come from RP6502_Sonar, beside this repo's parent folder in `rp6502/`:
`python3 gtools/import_rps.py` writes `src/gen/` and `res/*.bin`. They are committed, so a build doesn't need it.

## License

GPL-3.0. See [LICENSE](LICENSE).
