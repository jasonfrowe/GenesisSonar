# Genesis Sonar: port plan

## What comes from where

RP6502_Sonar (RPS) is written in C, so its game code ports to SGDK almost
line for line. It is the base for everything the player sees and hears.
Sonar_7800 (S78) is the original: its `docs/DESIGN.md` explains the rules,
and its `tools/seedlib.py` says which cave a seed makes.

| RPS module | Here |
|---|---|
| `math_fixed.c` (RNG, sine, atan2, hypot) | As it is. The RNG must stay bit-exact: it makes the caves |
| `world.c` (cave generator, screens, hunter navigation) | As it is, but the room files become `const` arrays in ROM |
| `sonar.c` (sub, ping rays, fade, prizes, air) | As it is |
| `hunter.c`, `decoy.c` | As they are |
| `main.c` (states, HUD, title, chart, quit box, finale) | Structure kept; screen rows and button names change |
| `video.c`, `xram.h` | Rewritten for the VDP behind the same functions (`cave_set_cell`, `ui_str`, `spr_place`...) |
| `input.c` | Rewritten: SGDK joypad, same `IN_*` bits |
| `music.c`, `sfx.c`, `opl.c`, `vgm.c` | Rewritten: XGM2, PCM effects, and the PSG for the live sounds |
| `save.c` | Rewritten: battery RAM |

## Principles

- **The same cave for the same number.** Cave 0427 here is cave 0427 on the
  Atari 7800 and the Picocomputer. A test proves it against S78's `seedlib.py`.
- **The same game.** Physics, air (5 minutes), hunter, decoys and fade keep
  RPS's numbers. Both run at 60 frames a second, so no retiming on NTSC.
- Extras that change the game come after the port, as separate decisions.

## Screen: 320x224 instead of 320x240

RPS uses 24 lines of HUD, 184 of cave (23 rows) and 32 of HUD. The cave can't
shrink: its rooms are 23 rows tall and the seeds depend on them. So the HUD
gives up all 16 lines, one row at the top and one at the bottom:

| Rows | Lines | Content |
|---|---|---|
| 0 | 0-7 | Steel rim |
| 1 | 8-15 | SONAR, CAVE 0427, zone, threat LED |
| 2-24 | 16-199 | The cave, 40x23 (`PLAY_Y0` 16, was 24) |
| 25 | 200-207 | Instruments: held, home, decoys, sector, air gauge |
| 26 | 208-215 | Ticker |
| 27 | 216-223 | Steel rim |

The text stays off the outermost rows, which a CRT may hide. The title, chart
(10 sectors, 2 rows each), quit box and finale are laid out again for 28 rows.

## Hardware mapping

| | RPS (RP6502 VGA) | Genesis |
|---|---|---|
| Cave | Plane 0, 40x23 tiles, tile = shape x 4 + brightness | Plane B, the same tiles and codes |
| Console backdrop | Plane 0, other scanlines | Plane B's HUD rows, **high priority** |
| Text, icons, gauge | Plane 2 | Plane A, high priority |
| Sprites | 48, clipped to the cave by scanline | At most 44, low priority: the opaque console tiles cover any that stray over the HUD |
| Palettes | 17 of 16 colours, changed per band of lines | 4 of 15 colours |
| CPU | 65C02, 8 MHz | 68000, 7.67 MHz |
| Rooms | `rooms.bin` read from a file, 1-bit solid map in XRAM | Both in ROM (93 KB and 12 KB) |

**Cave updates.** RPS copies each changed row to video memory. Here
`cave_set_cell()` and the fade also write a 16-bit shadow of the row, so only
cells that change cost anything, and `video_commit()` queues DMA for the dirty
rows. All 23 rows are 1840 bytes: well inside one vblank.

**Sprites.** No budget problem: 44 of 80 at worst. The ring's sparks all start
at one point, so a ping's first frames can pass 20 sprites on a line; the ring
goes last in the list, and a spark or two missing there won't show. Odd sizes
are padded to whole tiles: 20x12 to 24x16, 12x12 to 16x16.

**VRAM.** About 100 cave tiles, 184 UI tiles, four more font colours (256) and
the sprites: near 700 of the roughly 1400 free. Everything can stay resident.

## Palettes

| | Holds |
|---|---|
| PAL0 | HUD, font, icons, gauge (RPS's `PAL_HUD`) |
| PAL1 | The cave, switched by depth (shallow, mid, abyss); also green and cyan sparks and bubbles, whose colours it already has |
| PAL2 | Friendly things: sub, gems, decoys |
| PAL3 | Hostile things: hunter, red sparks and bearing pips; the detonation goes here or in PAL2, whichever keeps its colours |

- RPS colours text by changing palette per band of lines. Here the font is
  stored once per colour (white, cyan, gold, red, green), built from the
  accents PAL0 already has. The logo's pulse needs three entries of its own on
  the title.
- Measured by rounding RPS's palettes to 9 bits: each cave palette keeps 10 or
  11 distinct colours of its 11, so the phosphor's brightness steps survive.
- Sub, gems and decoys together need 27 colours, and the hunter with the red
  sparks 18. Each must fit 15. The golds, steels and cyans are near each other,
  so this is a merge by hand in the generator, checked in a side-by-side sheet.

## Controls

| | 3-button pad | 6-button pad |
|---|---|---|
| Steer | D-pad | D-pad |
| Ping, dive, confirm | B | B |
| Drop a decoy, random cave, back | A | A |
| Sector chart | C | C, X, Y or Z |
| Quit box | Start | Start |

The main action is on the middle button, as is usual on the Genesis (the user's
choice). Every action fits the 3-button pad. The on-screen hints change to match.

## Sound

**Music.** Three tracks, for the YM2612 and PSG noise, made as Furnace modules
and played by XGM2, with FM6 left free for PCM effects.
- Title: RPS's composed track (style 9, seed 4270; 86 seconds), through
  GenesisGammaForce's `gtools/musicgen` arranger.
- Dive (10 seconds) and Hunt (6.4 seconds) are hand-written four-bar loops, not
  composed ones. Their notes are in RPS's git history: `git show
  8fe5ad6:tools/gen_music.py`. The `gen_music.py` there now makes a different
  Dive and Hunt, which were tried and reverted: don't use it for these two.

**Layers.** RPS adds instruments as the sub goes deeper or the hunter closes in,
by muting OPL2 channels. XGM2 has no call to mute one channel. So each layer mix
is its own short track: Dive x3, Hunt x3, Title: 7 tracks.
- Dive changes mix on the next bar line, so the join stays on the beat.
- Hunt starts at once, as a warning should.
- `XGM2_play` restarts a track, so a mix change goes back to bar 1. On four-bar
  loops that should pass; milestone 4 tests it first. If it sounds wrong, the
  fallback is one track per state without layers.

**Effects.** RPS has 15 streamed effects and four live ones.
- Streamed: rendered from their OPL2 registers to PCM by GenesisGammaForce's
  `opl2render`, on XGM2's PCM channels 2 (sub) and 3 (hunter), same priorities.
- Live (cave echo pitched by distance, chase clicks, bubbles, low-air pip): on
  the PSG's three tone channels, written from the 68000. The music leaves those
  free. The echo keeps its pitch by distance and its loudness by walls hit.

## Traps in the port

- `int` is 16 bits on the 6502 and 32 here. Results that relied on wrapping, and
  divides that become slow 32-bit calls, need a look: cast to `u16` before `/`
  and `%` in per-frame code.
- The 68000 is big-endian. RPS's code works on values, not bytes, but any table
  of 16-bit numbers read from a binary file must be written big-endian or as C.
- The 68000 faults on 16-bit reads at odd addresses. Byte tables (`rooms`,
  `rm_nav_blob`) must be read as bytes.
- Never SGDK's `random()` for the game: `rng_byte()` only.
- S78 and RPS restore the RNG after making a cave, so the hunter differs between
  dives of one cave. That is intended.

## Milestones

Each ends with a ROM that runs in `tools/play.sh`, screenshots looked at, and
HANDOFF.md updated.

1. **The cave** (done). `gtools/import_rps.py` (rooms, tables, tiles, sprites and
   palettes from RPS to `src/gen/`), `math_fixed.c`, `world.c`, `video.c`, input,
   and the sub moving through the caves with the whole map lit.
   - Tests: cave parity with `seedlib.py` for 0427 and a spread of other seeds;
     the sub crosses screens and comes back; 0 lag frames.
2. **The dive** (done). Pings, fade, engine glow, prizes, air, surface, the hunter,
   decoys, the console HUD and ticker. Game over by capture, by air, and by 40
   prizes home.
   - Tests: RPS's `tools/test_mechanics.py` as play scripts: the hunter never
     enters rock or jumps over 600 frames, decoys draw it, air drains one unit
     in 72 frames, 40 prizes home wins.
   - Measure `cpu_load` in the worst frame: a ping's rays, a hunter's search and
     a screen change together.
3. **Around the dive** (done). Title with the scope, logo and cave number, sector chart,
   quit box, finale, best dive and last cave in battery RAM.
4. **Sound.** The layer test first, then the tracks, the PCM effects and the PSG's
   live sounds. Checked by recording. The user masters the `.fur` files.
5. **Release.** Web player on GitHub Pages (GenesisGammaForce's workflow), real
   hardware, a second emulator, PAL, README pictures, the manual.

## The HUD

RPS's steel console was too much in 40 lines instead of its 56 (the user, 2026-12-22). Now: one line of
instruments below, as on the 7800, and a line above that is empty unless there is something to say. Its colour
says how bad it is, in place of RPS's LED and threat tag. The depth's name and cave number are left to the
chart. Two backdrops to choose from, black or navy: `hud_style`, C on the title. The other goes once chosen.

## After the port (to decide then)

- The screen slides to the next sector instead of flipping. The planes scroll in
  hardware, so it is cheap here and was not on the 7800.
- More hunters or creatures, from S78's DESIGN.md plan. The CPU and ROM have room.

## Risks

- **Dim greens on real hardware.** The faint phosphor is one step above black.
  Emulators and TVs differ there, and too dark would hide the fading walls. Try
  the fade on a real console as soon as milestone 2 plays, not at release.
- **Merged sprite palettes** may flatten the sub or gems: compare side by side.
- **Music layers** by separate tracks are the one part of the sound design not yet
  proven.
