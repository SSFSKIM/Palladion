#!/usr/bin/env bash
# Builds nvceil into spikes/encodeceiling/nvenc/build/ (run inside tools/env, e.g. tools/on palladion-cpu 'spikes/encodeceiling/nvenc/build.sh').
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cmake -S "$here" -B "$here/build" -G Ninja -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build "$here/build" -- ${PALLADION_BUILD_LOAD:+-l $PALLADION_BUILD_LOAD}
echo "$here/build/nvceil"
