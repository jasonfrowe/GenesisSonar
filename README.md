# Genesis Sonar

A ping in the dark, for the Sega Genesis / Mega Drive, written in C with
[SGDK](https://github.com/Stephane-D/SGDK). It is a port of
[RP6502_Sonar](https://github.com/jasonfrowe/RP6502_Sonar) (Picocomputer 6502), which is itself a port of
[Sonar 7800](https://github.com/jasonfrowe/Sonar_7800) (Atari 7800).

You steer a small submarine through a cave you can't see. A sonar ping lights the walls for a moment, and
then they fade back into the dark. Find 40 gold prizes across 100 screens and bring them to the surface
before your air runs out. Something else is down there, and it hears every ping.

**Play it in the browser:** https://jasonfrowe.github.io/GenesisSonar/ (built from `main` on every push)

**Download:** [Sonar 1.0](https://github.com/jasonfrowe/GenesisSonar/releases/tag/V1.0), the ROM (`GenesisSonar.bin`) and the
manual, for an emulator or a flash cartridge.

**[The manual](docs/manual/Sonar_Genesis_Manual_5x7.pdf)** (a 5 x 7 inch booklet, 16 pages)

**Status:** 1.0 is released. The whole game plays, with music and sound, at the same speed on NTSC and PAL. Played on a real console, and tested in MAME.

## Controls

D-pad steers. B: sonar ping, and start a dive. A: drop a decoy. C: sector chart. Start: pause (B resumes, C quits to the title).
On the title: the D-pad picks a cave's number, A goes back to a random one, B or Start dives.

## Building

macOS: `tools/setup_macos.sh` once (Homebrew; installs SGDK v2.11, builds m68k-elf-gcc 13.2.0,
MAME), then `tools/build.sh` → `out/rom.bin`. Run it in any Genesis emulator, or headless with
`tools/play.sh tests/smoke.txt` (screenshots and counters; see `tests/`).

Linux: `tools/setup_linux.sh` once (apt; builds binutils and m68k-elf-gcc 13.2.0, SGDK v2.11), then
`tools/build.sh`. CI does the same (`.github/workflows/web.yml`), caching the toolchain, and publishes
`web/index.html` with the ROM to GitHub Pages.

Use GCC 13: GCC 16 miscompiles SGDK's Z80 driver upload, and the game has no sound.

The rooms and art come from RP6502_Sonar, beside this repo's parent folder in `rp6502/`:
`python3 gtools/import_rps.py` writes `src/gen/` and `res/*.bin`. They are committed, so a build doesn't need it.

The manual is `docs/manual/manual.html`. `python3 gtools/make_manual.py` prints it to PDF with Google Chrome (macOS);
`--shots` first takes its pictures again from `out/rom.bin`.

## License

GPL-3.0. See [LICENSE](LICENSE).
