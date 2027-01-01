#!/bin/sh
# Build the Well Dweller WINMM proxy DLL (x86-64 Windows PE) and copy it
# into the package's game/ folder.
set -e
cd "$(dirname "$0")"
ROOT=..
CC="${MINGW_CC:-x86_64-w64-mingw32-gcc}"
if ! command -v "$CC" >/dev/null 2>&1; then
  echo "missing $CC (on macOS: brew install mingw-w64; on Debian/Ubuntu: apt install gcc-mingw-w64-x86-64)" >&2
  exit 1
fi
if ! command -v python3 >/dev/null 2>&1; then
  echo "missing python3 (needed to generate wd_profiles.h)" >&2
  exit 1
fi
python3 gen_profiles.py
"$CC" -O2 -Wall -Wextra -shared -static-libgcc \
  -Wl,--no-insert-timestamp -I. -Isrc \
  -o WINMM.dll \
  well_dweller_proxy.c \
  src/winmm_proxy.c \
  src/platform/log.c \
  src/platform/linebuf.c \
  src/platform/mem.c \
  src/platform/net.c \
  src/platform/scan.c \
  src/platform/sha256.c \
  src/platform/time_util.c \
  src/game/fast_travel.c \
  src/game/globals.c \
  src/game/map.c \
  src/game/markers.c \
  src/game/player.c \
  src/game/profile.c \
  src/game/rvalue.c \
  src/protocol/commands.c \
  src/protocol/json.c \
  src/protocol/messages.c \
  src/app/backend.c \
  src/app/high_scan.c \
  src/app/worker.c \
  winmm_stubs.c \
  -lws2_32
mkdir -p "$ROOT/game"
cp -f WINMM.dll "$ROOT/game/WINMM.dll"
echo "built native/WINMM.dll ($(wc -c < WINMM.dll) bytes) -> game/WINMM.dll"
