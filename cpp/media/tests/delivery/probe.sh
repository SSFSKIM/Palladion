#!/usr/bin/env bash
# Run only on an assigned Linux CPU lane, through tools/on, under nice 18.
set -euo pipefail
test "$PWD" = "$HOME/c1/pq-render-delivery" && test "$(uname)" = Linux || exit 2
test "$(ps -o ni= -p $$)" -ge 18
cat /proc/loadavg
df -Pk .
df -Pk . | awk 'NR==2 {exit !($4 > 1048576)}'
awk '{exit !($1 < 12)}' /proc/loadavg || exit 75
export PALLADION_RUNTIME_DIR
PALLADION_RUNTIME_DIR="$(mktemp -d "$PWD/runtime.XXXXXXXX")"
trap 'rm -rf -- "$PALLADION_RUNTIME_DIR"' EXIT
export TMPDIR="$PALLADION_RUNTIME_DIR"
p=cpp/media/tests/delivery
prefix="$(dirname "$(dirname "$(readlink -f "$PALLADION_INSTALL/bin/ffmpeg")")")"
test -f "$prefix/include/libavformat/avformat.h"
cc -std=c11 -O1 -Wall -Wextra -Werror -shared -fPIC -I"$prefix/include" "$p/bridge.c" \
   cpp/media/tests/sparse/live.c \
   -L"$prefix/lib" -Wl,-rpath,"$prefix/lib" -lavformat -lavcodec -lavutil -o "$PALLADION_RUNTIME_DIR/bridge.so"
python3 -IB "$p/exercise.py" "$@"
