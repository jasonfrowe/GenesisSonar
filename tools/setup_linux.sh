#!/bin/sh
# One-time toolchain setup on Linux (Ubuntu/Debian; the web build in CI uses it). Re-running is safe.
# Puts everything beside this repo, in its parent folder, as tools/setup_macos.sh does:
#   SGDK/                 SGDK v2.11, with host tools built into SGDK/bin-linux and libmd rebuilt
#   toolchain/m68k-gcc13  m68k-elf-gcc 13.2.0 and binutils 2.42 (no m68k-elf package in Ubuntu)
#   sgdk-env.sh           source this before building (tools/build.sh does it for you)
# GCC 13.2, not newer: see tools/setup_macos.sh (GCC 16 miscompiles SGDK's Z80 driver upload).
set -e
TOP=$(cd "$(dirname "$0")/../.." && pwd)
SGDK_TAG=v2.11
GCC_VER=13.2.0
GCC_SHA256=e275e76442a6067341a27f04c5c6b83d8613144004c0413528863dc6b5c743da
BU_VER=2.42
BU_SHA256=f6e4d41fd5fc778b06b7891457b3620da5ecea1006c6a4a41ae998109f85a800
TC=$TOP/toolchain/m68k-gcc13
J=$(nproc)

if command -v apt-get >/dev/null && ! { command -v java && command -v g++ && [ -f /usr/include/mpc.h ]; } >/dev/null; then
  sudo apt-get update -qq
  sudo apt-get install -y -qq build-essential texinfo libgmp-dev libmpfr-dev libmpc-dev openjdk-17-jre-headless curl
fi

fetch() { # name version sha256 -> unpacked in $B
  [ -f $1-$2.tar.xz ] || curl -sSfL -o $1-$2.tar.xz https://ftpmirror.gnu.org/$1/$1-$2/$1-$2.tar.xz \
    || curl -sSfL -o $1-$2.tar.xz https://ftpmirror.gnu.org/$1/$1-$2.tar.xz
  echo "$3  $1-$2.tar.xz" | sha256sum -c -
  [ -d $1-$2 ] || tar xf $1-$2.tar.xz
}

# --- binutils and m68k-elf-gcc 13.2.0 (C only, 68000)
if [ ! -x "$TC/bin/m68k-elf-gcc" ]; then
  B=$TOP/toolchain/build; mkdir -p "$B"; cd "$B"
  fetch binutils $BU_VER $BU_SHA256
  rm -rf obj-bu && mkdir obj-bu && cd obj-bu
  ../binutils-$BU_VER/configure --target=m68k-elf --prefix="$TC" --disable-nls --disable-werror \
    --disable-gdb --disable-gprofng --disable-sim
  make -j"$J" && make install
  cd "$B"
  fetch gcc $GCC_VER $GCC_SHA256
  rm -rf obj && mkdir obj && cd obj
  PATH="$TC/bin:$PATH" ../gcc-$GCC_VER/configure --target=m68k-elf --prefix="$TC" \
    --enable-languages=c --with-cpu=m68000 --disable-multilib --disable-nls --disable-shared --disable-threads \
    --disable-libssp --disable-libquadmath --disable-libgomp --disable-libatomic --without-headers --with-newlib \
    --enable-lto
  PATH="$TC/bin:$PATH" make -j"$J" all-gcc all-target-libgcc
  PATH="$TC/bin:$PATH" make install-gcc install-target-libgcc
  cd "$TOP" && rm -rf "$B"
fi

# --- SGDK, its host tools, and its library rebuilt with this gcc
G=$TOP/SGDK
[ -d "$G" ] || git clone -q --depth 1 --branch $SGDK_TAG https://github.com/Stephane-D/SGDK.git "$G"
cat > "$TOP/sgdk-env.sh" <<EOF
# Source this to build with SGDK:  . $TOP/sgdk-env.sh   (written by tools/setup_linux.sh)
export GDK="$G"
export PATH="$TC/bin:$G/bin-linux:\$PATH"
EOF
. "$TOP/sgdk-env.sh"
if [ ! -f "$G/bin-linux/.done" ]; then
  mkdir -p "$G/bin-linux"
  cc -O2 -w -o "$G/bin-linux/bintos" "$G"/tools/bintos/src/*.c
  (cd "$G/tools/sjasm/src" && c++ -O2 -w -fsigned-char -include sys/param.h -DMAX_PATH=MAXPATHLEN -o "$G/bin-linux/sjasm" *.cpp)
  (cd "$G/tools/convsym" && make -s >/dev/null && cp build/convsym "$G/bin-linux/")
  # The prebuilt libmd.a is LTO bytecode for the Windows gcc. Both variants share src/*.o: clean between them.
  cd "$G"
  make -f makelib.gen cleandebug >/dev/null 2>&1 || true
  make -f makelib.gen debug >/dev/null
  make -f makelib.gen cleanrelease >/dev/null 2>&1 || true
  make -f makelib.gen release >/dev/null
  touch "$G/bin-linux/.done"
fi
echo "OK: $(m68k-elf-gcc --version | head -1); SGDK $SGDK_TAG at $G; env in $TOP/sgdk-env.sh"
