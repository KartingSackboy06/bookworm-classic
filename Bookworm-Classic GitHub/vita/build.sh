#!/bin/sh
# Build the VPK (translated game + runtime + shim) inside the VitaSDK Docker image.
#   sh vita/build.sh [out_all]       run from the project root (the folder that holds out_all, platform, runtime, vita)
#   BOOKWORM_DEBUG=ON sh vita/build.sh   debug build: verbose log.txt ([mem]/[live] heap profiler, [watch], [stats], [hitch], ...). Default OFF = release.
# Output: vita/build/BookwormVita.vpk.   The compile takes a while (about 340 files); the link log is saved to vita/build/link.log.
set -e
OUT=${1:-out_all}
ROOT=$(pwd)
[ -d "$ROOT/$OUT" ] || { echo "run 'dotnet run --project Cs2Cpp -- $OUT ...' first"; exit 1; }
mkdir -p "$ROOT/vita/build" "$ROOT/vita/third_party"
# minimp3 (CC0, single header) decodes the music. Fetched once; without it the game still builds and runs, but the music is silent.
if [ ! -s "$ROOT/vita/third_party/minimp3.h" ]; then
  curl -fsSL -o "$ROOT/vita/third_party/minimp3.h" https://raw.githubusercontent.com/lieff/minimp3/master/minimp3.h \
    || { rm -f "$ROOT/vita/third_party/minimp3.h"; echo "WARNING: could not download minimp3.h - save it into vita/third_party/ yourself, or the music will be silent"; }
fi
# stb_image (public domain, single header) decodes the PNG / JPG / GIF art. Without it no image loads.
if [ ! -s "$ROOT/vita/third_party/stb_image.h" ]; then
  curl -fsSL -o "$ROOT/vita/third_party/stb_image.h" https://raw.githubusercontent.com/nothings/stb/master/stb_image.h \
    || { rm -f "$ROOT/vita/third_party/stb_image.h"; echo "WARNING: could not download stb_image.h - save it into vita/third_party/ yourself"; }
fi
# stb_vorbis (public domain, single .c file) decodes the music (.ogg). Without it the music is silent.
if [ ! -s "$ROOT/vita/third_party/stb_vorbis.c" ]; then
  curl -fsSL -o "$ROOT/vita/third_party/stb_vorbis.c" https://raw.githubusercontent.com/nothings/stb/master/stb_vorbis.c \
    || { rm -f "$ROOT/vita/third_party/stb_vorbis.c"; echo "WARNING: could not download stb_vorbis.c - save it into vita/third_party/ yourself, or the music will be silent"; }
fi
docker run --rm -v "$ROOT:/w" -w /w vitasdk/vitasdk:latest sh -c "
  vdpm vitaGL kubridge &&
  (test -d /tmp/vitaGL || git clone https://github.com/Rinnegatamante/vitaGL.git /tmp/vitaGL) &&
  git -C /tmp/vitaGL checkout cd3791e &&
  make -C /tmp/vitaGL -j4 NO_SPLASHSCREEN=1 install &&
  cd vita/build && rm -rf CMakeCache.txt CMakeFiles &&
  cmake .. -DCMAKE_TOOLCHAIN_FILE=\$VITASDK/share/vita.toolchain.cmake -DOUT_DIR=$OUT -DBOOKWORM_DEBUG=${BOOKWORM_DEBUG:-${ZUMA_DEBUG:-OFF}} &&
  make -j4 -k > link.log 2>&1;
  for pad in 1536 3072 512 2048 1024 2560 3584; do
    grep -q 'Cannot allocate' link.log || break
    echo \"vita-elf-create: no room after segment 0 -> retrying with ZUMA_TEXT_PAD=\$pad\";
    cmake .. -DZUMA_TEXT_PAD=\$pad > /dev/null && make -j4 -k > link.log 2>&1;
  done;
  tail -40 link.log; grep -c 'undefined reference' link.log || true"
echo
echo "see vita/build/link.log (grep 'undefined reference' | sort -u for the list of missing symbols)"
