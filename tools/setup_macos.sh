#!/bin/sh
# One-time toolchain setup on macOS (Apple Silicon or Intel). Re-running is safe.
# Puts everything beside this repo, in its parent folder (e.g. ~/Software/Sega):
#   SGDK/                 SGDK v2.11, with host tools built into SGDK/bin-mac and libmd rebuilt
#   toolchain/m68k-gcc13  m68k-elf-gcc 13.2.0 (the version SGDK ships for Windows)
#   sgdk-env.sh           source this before building (tools/build.sh does it for you)
#
# Why not Homebrew's m68k-elf-gcc? GCC 16 (Homebrew, 2026-12) miscompiles SGDK's
# Z80_upload: `move.b (a0)+,(0,a0,d0.l)` writes every byte one address too high, so the
# Z80 sound driver loads shifted and the game is silent. GCC 13.2 is what SGDK is tested with.
set -e
TOP=$(cd "$(dirname "$0")/../.." && pwd)
SGDK_TAG=v2.11
GCC_VER=13.2.0
GCC_SHA256=e275e76442a6067341a27f04c5c6b83d8613144004c0413528863dc6b5c743da
TC=$TOP/toolchain/m68k-gcc13
HB=$(brew --prefix)

brew install m68k-elf-binutils openjdk mame gmp mpfr libmpc isl

# --- SGDK
[ -d "$TOP/SGDK" ] || git clone --depth 1 --branch $SGDK_TAG https://github.com/Stephane-D/SGDK.git "$TOP/SGDK"
G=$TOP/SGDK
mkdir -p "$G/bin-mac"
cc -O2 -w -o "$G/bin-mac/bintos" "$G"/tools/bintos/src/*.c
(cd "$G/tools/sjasm/src" && c++ -O2 -w -fsigned-char -include sys/param.h -DMAX_PATH=MAXPATHLEN -o "$G/bin-mac/sjasm" *.cpp)
(cd "$G/tools/convsym" && make -s >/dev/null && cp build/convsym "$G/bin-mac/")

# --- m68k-elf-gcc 13.2.0 (C only, 68000, ~10 min)
if [ ! -x "$TC/bin/m68k-elf-gcc" ]; then
  B=$TOP/toolchain/build; mkdir -p "$B"; cd "$B"
  [ -f gcc-$GCC_VER.tar.xz ] || curl -sSfL -o gcc-$GCC_VER.tar.xz https://ftpmirror.gnu.org/gcc/gcc-$GCC_VER/gcc-$GCC_VER.tar.xz
  echo "$GCC_SHA256  gcc-$GCC_VER.tar.xz" | shasum -a 256 -c -
  [ -d gcc-$GCC_VER ] || tar xf gcc-$GCC_VER.tar.xz
  rm -rf obj && mkdir obj && cd obj
  ../gcc-$GCC_VER/configure --target=m68k-elf --prefix="$TC" \
    --enable-languages=c --with-cpu=m68000 --disable-multilib --disable-nls --disable-shared --disable-threads \
    --disable-libssp --disable-libquadmath --disable-libgomp --disable-libatomic --without-headers --with-newlib \
    --enable-lto --with-as="$HB/bin/m68k-elf-as" --with-ld="$HB/bin/m68k-elf-ld" \
    --with-gmp="$HB/opt/gmp" --with-mpfr="$HB/opt/mpfr" --with-mpc="$HB/opt/libmpc" --with-isl="$HB/opt/isl"
  make -j"$(sysctl -n hw.ncpu)" all-gcc all-target-libgcc
  make install-gcc install-target-libgcc
  # SGDK calls m68k-elf-{ar,nm,objcopy,ld}: put binutils beside gcc so one PATH entry serves all.
  for t in ar as ld nm objcopy objdump ranlib size strip readelf; do
    ln -sf "$HB/bin/m68k-elf-$t" "$TC/bin/m68k-elf-$t"
  done
fi

cat > "$TOP/sgdk-env.sh" <<EOF
# Source this to build with SGDK:  . $TOP/sgdk-env.sh   (written by tools/setup_macos.sh)
export GDK="$G"
export PATH="$TC/bin:$HB/opt/openjdk/bin:$G/bin-mac:\$PATH"
EOF
. "$TOP/sgdk-env.sh"

# Rebuild SGDK's library with this gcc (the prebuilt libmd.a is LTO bytecode for the Windows gcc).
# Both variants share src/*.o, so clean between them or the second archive reuses the first's objects.
cd "$G"
make -f makelib.gen cleandebug >/dev/null 2>&1 || true
make -f makelib.gen debug >/dev/null
make -f makelib.gen cleanrelease >/dev/null 2>&1 || true
make -f makelib.gen release >/dev/null
echo "OK: $(m68k-elf-gcc --version | head -1); SGDK $SGDK_TAG at $G; env in $TOP/sgdk-env.sh"
