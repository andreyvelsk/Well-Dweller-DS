#!/bin/sh
# Build and run host-side unit tests for the portable backend modules.
set -e
cd "$(dirname "$0")/../.."
CC="${CC:-cc}"
OUT="tests/backend/.build"
mkdir -p "$OUT"
"$CC" -std=c99 -O0 -g -Wall -Wextra -Wno-unused-parameter \
  -Itests/backend/shim -Itests/backend -Inative -Inative/src \
  -o "$OUT/test_backend" \
  tests/backend/test_backend.c \
  tests/backend/support/stubs.c \
  native/src/platform/linebuf.c \
  native/src/protocol/commands.c \
  native/src/protocol/json.c \
  native/src/protocol/messages.c \
  native/src/game/fast_travel.c \
  native/src/game/rvalue.c \
  native/src/game/player.c \
  native/src/game/globals.c \
  native/src/game/map.c \
  native/src/game/markers.c \
  native/src/app/backend.c \
  -lm
"$OUT/test_backend"
