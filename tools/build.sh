#!/bin/sh
# Build out/rom.bin with SGDK. Needs the toolchain from tools/setup_macos.sh (or GDK + m68k-elf-* on PATH).
#   tools/build.sh [target]   targets: release (default), debug, clean
#   PROFILE=1 tools/build.sh  a test build with the profiling counters (-DPROFILE)
# Full log: out/build.log. Warnings and errors are echoed.
ROOT=$(cd "$(dirname "$0")/.." && pwd)
ENV=${SGDK_ENV:-$ROOT/../sgdk-env.sh}
[ -z "$GDK" ] && [ -f "$ENV" ] && . "$ENV"
[ -n "$GDK" ] || { echo "GDK not set: source sgdk-env.sh (see tools/setup_macos.sh)"; exit 1; }
cd "$ROOT" && mkdir -p out
# No vectorizing: GCC packs byte stores into longs, whose shifts cost the 68000 more than the stores.
FLAGS="-fno-tree-vectorize -fno-tree-slp-vectorize -Wno-char-subscripts"
[ "${PROFILE:-0}" = 1 ] && FLAGS="$FLAGS -DPROFILE"
# make does not see flags change: rebuild the objects when they do.
if [ "$(cat out/.flags 2>/dev/null)" != "$FLAGS" ]; then rm -rf out/src out/rom.out; echo "$FLAGS" > out/.flags; fi
# The music's mixes, when a tune is newer than they are.
for t in Dive Hunt; do
  if [ "res/music/$t.vgm" -nt "res/music/mix/${t}23.vgm" ]; then python3 gtools/make_mixes.py > out/mixes.log || exit 1; break; fi
done
# Serial on purpose: with -j, sources can compile before rescomp writes res/resources.h.
make -f "$GDK/makefile.gen" EXTRA_FLAGS="$FLAGS" "${1:-release}" > out/build.log 2>&1
status=$?
grep -E 'warning:|error:|Error ' out/build.log | head -20
if [ $status -ne 0 ]; then echo "build failed ($status); see out/build.log"; tail -5 out/build.log; exit $status; fi
[ -f out/rom.bin ] && ls -l out/rom.bin | awk -v f="$FLAGS" '{print "out/rom.bin", $5, "bytes", f}'
exit 0
