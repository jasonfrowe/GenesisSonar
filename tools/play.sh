#!/bin/sh
# Run a ROM headless in MAME with a scripted input file (see tools/emu/play.lua).
#   tools/play.sh script.txt [out_dir]   -> out_dir/*.png, out_dir/play.txt, out_dir/emu.log
# {symbol} in the script becomes that symbol's address, from the ELF (ELF=path, default out/rom.out).
# SYS=megadriv plays it on a PAL console.
# ROM=path overrides out/rom.bin. MAME_ARGS adds MAME options; HEADLESS=0 MAME_ARGS="-video bgfx" to watch.
ROOT=$(cd "$(dirname "$0")/.." && pwd)
[ -f "$ROOT/../sgdk-env.sh" ] && . "$ROOT/../sgdk-env.sh"
SCRIPT=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
OUT=${2:-$ROOT/out/play}
ROMFILE=${ROM:-$ROOT/out/rom.bin}
rm -rf "$OUT"; mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
if grep -q '{[A-Za-z_][A-Za-z0-9_]*}' "$SCRIPT"; then
  ELFFILE=${ELF:-$ROOT/out/rom.out}
  [ -f "$ELFFILE" ] || { echo "play.sh: no $ELFFILE for the script's {symbols}"; exit 1; }
  m68k-elf-nm "$ELFFILE" | awk '{print "s/{" $3 "}/" $1 "/g"}' > "$OUT/.syms.sed"
  sed -f "$OUT/.syms.sed" "$SCRIPT" > "$OUT/script.txt"; rm "$OUT/.syms.sed"
  if grep -n '{[A-Za-z_][A-Za-z0-9_]*}' "$OUT/script.txt"; then echo "play.sh: unknown symbols above"; exit 1; fi
  SCRIPT="$OUT/script.txt"
fi
# Snapshots go to a temp dir (MAME may add a <driver>/ level), then are flattened into OUT.
SNAP="$OUT/.snap"
# NVRAM=dir keeps the battery RAM there from run to run; otherwise it starts blank.
# Headless must never touch the display: MAME on macOS defaults to full screen, and even with
# -video none it grabs the screen at startup. SDL's dummy drivers open no window or audio device.
# (MAME_ARGS="-video bgfx" to watch: then unset these by running with HEADLESS=0.)
if [ "${HEADLESS:-1}" = 1 ]; then
  export SDL_VIDEODRIVER=dummy SDL_VIDEO_DRIVER=dummy SDL_AUDIODRIVER=dummy SDL_AUDIO_DRIVER=dummy
fi
PLAY_SCRIPT="$SCRIPT" PLAY_DIR="$OUT" mame "${SYS:-genesis}" -ctrl1 md6button -cart "$ROMFILE" \
  -window -nomaximize -video none -sound none -nothrottle -seconds_to_run 600 -skip_gameinfo -nomouse \
  -snapshot_directory "$SNAP" -cfg_directory "$OUT/.cfg" -nvram_directory "${NVRAM:-$OUT/.nvram}" \
  -autoboot_script "$ROOT/tools/emu/play.lua" $MAME_ARGS > "$OUT/emu.log" 2>&1
status=$?
[ -d "$SNAP" ] && find "$SNAP" -name '*.png' -exec mv {} "$OUT"/ \;
rm -rf "$SNAP" "$OUT/.cfg" "$OUT/.nvram"
cat "$OUT/play.txt" 2>/dev/null
ls "$OUT" | grep '\.png$' | tr '\n' ' '; echo
[ $status -eq 0 ] || { echo "mame exited $status; see $OUT/emu.log"; tail -5 "$OUT/emu.log"; }
exit $status
