#!/usr/bin/env bash
# Private Linux CPU test in tools/env. Include the two delivery bridge
# sources specified in SCREEN.md in the sync for the optional --join.
set -euo pipefail
p=$(dirname "$0")
root=${1:?root with nv12/lavapipe and rgba/lavapipe}
[[ $(uname) == Linux && $(ps -o ni= -p $$) -ge 18 ]]
df -Pk . | awk 'NR==2{exit !($4>52428800)}'
awk '{exit !($1<12)}' /proc/loadavg || exit 75
export PALLADION_RUNTIME_DIR
PALLADION_RUNTIME_DIR=$(mktemp -d "$PWD/build/advisor-live.XXXXXX")
trap 'rm -rf -- "$PALLADION_RUNTIME_DIR"' EXIT
export TMPDIR="$PALLADION_RUNTIME_DIR"
compile() {
    cc -std=c11 -O2 -Wall -Wextra -Werror -fPIC -shared "$1" -o "$PALLADION_RUNTIME_DIR/$2.so" \
        $(pkg-config --cflags --libs libavformat libavcodec libavutil)
}
compile "$p/live.c" live
for fmt in nv12 rgba; do
    python3 -IB "$p/live.py" "$root/$fmt/lavapipe"
    python3 -IB "$p/live.py" "$root/$fmt/lavapipe" --repeats 16
done
if [[ ${2:-} == --join ]]; then
    compile "$p/../delivery/bridge.c" bridge
    cp "$p/../delivery/delivery.py" "$PALLADION_RUNTIME_DIR/"
    python3 -IB "$p/check_live.py" "$root"
fi
