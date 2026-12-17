#!/usr/bin/env bash
# Run only on an assigned Linux CPU lane, through tools/on, under nice 18.
set -euo pipefail
test "$PWD" = "$HOME/c1/pq-render-delivery" && test "$(uname)" = Linux || exit 2
test "$(ps -o ni= -p $$)" -ge 18
cat /proc/loadavg
df -Pk .
df -Pk . | awk 'NR==2 {exit !($4 > 1048576)}'
ulimit -v 1048576
guard() {
    awk '/MemAvailable:/ {print; ok=($2 >= 8388608)} END {exit !ok}' /proc/meminfo || exit 75
    awk '{print; exit !($1 < 28)}' /proc/loadavg || exit 75
}
guard
export PALLADION_RUNTIME_DIR
PALLADION_RUNTIME_DIR="$(mktemp -d "$PWD/runtime.XXXXXXXX")"
trap 'rm -rf -- "$PALLADION_RUNTIME_DIR"' EXIT
export TMPDIR="$PALLADION_RUNTIME_DIR"
p=cpp/media/tests/delivery
if [[ ${1-} == --frame-file || ${1-} == --stable-file ]]; then
    # Standalone codec oracles only. No generated schema, writer pool or engine.
    IFS=: read -ra roots <<< "$CMAKE_PREFIX_PATH"
    flags=()
    for lib in blake3 zstd; do
        found=no
        for root in "${roots[@]}"; do
            [[ -f "$root/include/$lib.h" ]] || continue
            for d in lib lib64; do
                [[ -f "$root/$d/lib$lib.a" ]] || continue
                flags+=("-I$root/include" "$root/$d/lib$lib.a")
                found=yes
                break 2
            done
        done
        [[ "$found" == yes ]] || { echo "missing pinned $lib"; exit 1; }
    done
    {
        sed '/schema.h/d; /^Hash blake3(.*;$/q' cpp/ir/include/palladion/ir/hash.h
        sed -n '/^std::string Hash::hex()/,/^}/p; /^Hash blake3(/,/^}/p' cpp/ir/src/hash.cpp
        echo '}'
        sed '/ir\/hash.h/d; /^class EntryWriter/,$d' cpp/render/delegate/include/palladion/render/delegate/frame_cache.h
        echo '}'
        sed '/delegate\/frame_cache.h/d; /^EntryWriter::EntryWriter/,$d' cpp/render/delegate/src/frame_cache.cpp
        echo '}'
    } > "$PALLADION_RUNTIME_DIR/codec.h"
    guard
    c++ -std=c++20 -O1 -Wall -Wextra -Werror -I"$PALLADION_RUNTIME_DIR" \
        "$p/frame_file.cpp" "${flags[@]}" -lz -o "$PALLADION_RUNTIME_DIR/frame-file"
    guard
    "$PALLADION_RUNTIME_DIR/frame-file" "$1"
    exit
fi
if [[ ${1-} == --pick ]]; then
    guard
    c++ -std=c++20 -O1 -Wall -Wextra -Werror "$p/pick.cpp" -o "$PALLADION_RUNTIME_DIR/pick"
    guard
    "$PALLADION_RUNTIME_DIR/pick"
    exit
fi
prefix="$(dirname "$(dirname "$(readlink -f "$PALLADION_INSTALL/bin/ffmpeg")")")"
test -f "$prefix/include/libavformat/avformat.h"
if [[ ${1-} == --seam || ${1-} == --dual ]]; then
    # Keep the stock matrix builder and the actual shader arithmetic;
    # substitute CPU arrays/structs for binding, swizzles and semantics.
    sed -n '/^struct Rows {/,/^}/p; /^Rows rows(/,/^}/p' cpp/media/src/convert.cpp > "$PALLADION_RUNTIME_DIR/rows.inc"
    sed -n '/^uint code(/,/^}/p; /^void csBuffer(/,/^}/p' shaders/media/convert.slang |
        sed -E 's/ : SV_DispatchThreadID//; s/\.([a-z]+)Row\.xyz/.\1/g; s/\.([a-z]+)Row\.w/.\1[3]/g; s/\.size\.x/.size[0]/g; s/\.size\.y/.size[1]/g; s/\.size\.z/.size[2]/g' > "$PALLADION_RUNTIME_DIR/buffer.inc"
    driver=${1#--}
    guard
    c++ -std=c++20 -O1 -ffp-contract=off -fno-fast-math -Wall -Wextra -Werror \
        -I"$PALLADION_RUNTIME_DIR" -Icpp/media/include -I"$prefix/include" "$p/$driver.cpp" \
        -L"$prefix/lib" -Wl,-rpath,"$prefix/lib" -lavformat -lavcodec -lavutil -o "$PALLADION_RUNTIME_DIR/$driver"
    guard
    "$PALLADION_RUNTIME_DIR/$driver"
    exit
fi
if [[ ${1-} == --sheet ]]; then
    guard
    c++ -std=c++20 -O1 -Wall -Wextra -Werror -I"$prefix/include" "$p/sheet.cpp" \
        -L"$prefix/lib" -Wl,-rpath,"$prefix/lib" -lavutil -lz -o "$PALLADION_RUNTIME_DIR/sheet"
    guard
    "$PALLADION_RUNTIME_DIR/sheet"
    exit
fi
if [[ ${1-} == --retention ]]; then
    test -f "$p/schedule.csv"
    guard
    python3 -IB "$p/retention.py" "$p/schedule.csv"
    exit
fi
source=(-include "$p/borrow.c" "$p/bridge.c")
driver=exercise
if [[ ${1-} == --grid ]]; then
    source=("$p/grid.c")
    driver=grid
elif [[ ${1-} == --profiles ]]; then
    source=("$p/mini.c")
    driver=profiles
elif [[ ${1-} == --groups ]]; then
    source=("$p/mini.c")
    driver=groups
elif [[ ${1-} == --native ]]; then
    source=("$p/native.c")
    driver=native
elif [[ ${1-} == --lag ]]; then
    source=("$p/lag_test.c")
    driver=lag_test
elif [[ ${1-} == --phase ]]; then
    source=("$p/lag_test.c")
    driver=phase
elif [[ ${1-} == --retire ]]; then
    source=("$p/lag_test.c")
    driver=retire
elif [[ ${1-} == --rates ]]; then
    source=("$p/rates.c")
    driver=rates
elif [[ ${1-} == --seek ]]; then
    source=("$p/seek.c")
    driver=seek
elif [[ ${1-} == --lazy ]]; then
    source=("$p/lazy.c")
    driver=lazy
elif [[ ${1-} == --admit || ${1-} == --tight ]]; then
    source=("$p/admit.c")
    driver=admit
elif [[ ${1-} == --bytecap || ${1-} == --defer ]]; then
    source=("$p/bytecap.c")
    driver=bytecap
elif [[ ${1-} == --verify ]]; then
    source=("$p/verify.c")
    driver=verify
elif [[ ${1-} == --front ]]; then
    source=("$p/front.c")
    driver=front
elif [[ ${1-} == --beats ]]; then
    source=("$p/grid.c")
    driver=beats
fi
cc -std=c11 -O2 -Wall -Wextra -Werror -shared -fPIC -I"$prefix/include" "${source[@]}" \
   -L"$prefix/lib" -Wl,-rpath,"$prefix/lib" -lavformat -lavcodec -lavutil -o "$PALLADION_RUNTIME_DIR/bridge.so"
guard
python3 -IB "$p/$driver.py" "$@"
