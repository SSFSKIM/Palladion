#!/bin/bash
# N1's M4 (C12): seeded layouts of pld-scene on macOS, where ld has no section shuffle (C12's writer, 2026-12-16).
# Each seed's link is the release link of bin/pld-scene with -Wl,-order_file over the binary's own text symbols
# (nm) in an order shuffled by the seed. From the checkout root inside tools/env, untimed, on the mini.
#   orderfile.sh check [seed...]  (default 1-6) the check, before the mini settles on its links per head: the seeds'
#        links made (link, below); the hot functions' addresses printed per link, and the check fails unless every
#        seed puts them at a layout of its own, none the release link's; ld's warnings counted (an order-file symbol
#        ld did not find); and every link run: `pld-scene keys` on two packages at 1 and 8 steps, byte for byte the
#        release link's output. Marker .m4/orderfile/done: "links N layouts D warnings W keys same|DIFFER rc R".
#   orderfile.sh link             the links cpp/scene/tools/m4/mini_links names (nothing for `release`)
#   orderfile.sh selftest         the mechanism on a program of two file-local functions in a temporary directory: two seeds,
#        two orders, the functions' addresses swapped (no build of the project; runs on any Mac)
# Links go to build/orderfile/seeds/s<seed>/pld-scene with order.txt and PROVENANCE beside each.
set -u
cd "$(dirname "$0")/../../../.." || exit 1
ROOT=$PWD; B=build/release; O=$ROOT/.m4/orderfile
log() { echo "[$(date -u +%H:%M:%SZ)] $*"; }
# shuffled <seed> <in> <out>: the lines of <in> in an order the seed fixes (the same on any host).
shuffled() { python3 -I -c 'import random, sys; l = open(sys.argv[2]).read().split(); random.Random(int(sys.argv[1])).shuffle(l); open(sys.argv[3], "w").write("\n".join(l) + "\n")' "$@"; }
HOT="__ZNK9palladion4eval14SceneEvaluator8snapshotE snapshot
__ZNK9palladion4eval12_GLOBAL__N_18Realizer3runE Realizer::run
__ZN9palladion5curve6strokeERKNS0_4PathERKNS0_11StrokeStyleEf curve::stroke
__ZN9palladion5scene6Worker8describeE Worker::describe"
hot() { nm --defined-only "$1" > "$1.nm"; echo "$HOT" | while read -r p n; do awk -v p="$p" -v n="$n" 'index($3,p)==1 {printf " %s=%s", n, $1; exit}' "$1.nm"; done; echo; }

link_seeds() {  # link_seeds <seed>...: the seeds' links; 1 when one fails
  [ -x $B/bin/pld-scene ] || { log "no $B/bin/pld-scene: prep.sh build first"; return 1; }
  local link cmd seed d w
  link=$(ninja -C $B -t commands bin/pld-scene | tail -1)
  case "$link" in *"-o bin/pld-scene "*) ;; *) log "CHECK FAILED: no '-o bin/pld-scene' in the release link"; return 1 ;; esac
  mkdir -p build/orderfile
  # The symbols: every text symbol the release link defines (external and not).
  nm --defined-only $B/bin/pld-scene | awk '$2 == "t" || $2 == "T" {print $3}' | sort -u > build/orderfile/symbols.txt
  log "order files over $(wc -l < build/orderfile/symbols.txt | tr -d ' ') text symbols of $B/bin/pld-scene"
  [ -s build/orderfile/symbols.txt ] || { log "no text symbols read from $B/bin/pld-scene: every order file would be empty"; return 1; }
  for seed in "$@"; do
    d=$ROOT/build/orderfile/seeds/s$seed; mkdir -p "$d"
    shuffled "$seed" build/orderfile/symbols.txt "$d/order.txt"
    cmd=${link/-o bin\/pld-scene /-o $d/pld-scene -Wl,-order_file,$d/order.txt }
    ( cd $B && eval "$cmd" ) > "$d/link.log" 2>&1 || { log "link s$seed failed"; tail -5 "$d/link.log"; return 1; }
    w=$(grep -c "warning" "$d/link.log")
    { echo "measurement-only link: not a preset, not committed"; echo "checkout synced at $(cat .pld-sync-commit 2>/dev/null || git rev-parse HEAD)"
      echo "link: the release link of bin/pld-scene plus -Wl,-order_file,order.txt (the text symbols shuffled by seed $seed)"
      echo "ld warnings $w; built $(date -u -r "$(stat -f %m "$d/pld-scene")" +%FT%TZ) sha256 $(shasum -a 256 "$d/pld-scene" | cut -c1-16)"; } > "$d/PROVENANCE"
    log "s$seed linked, ld warnings $w, sha256 $(shasum -a 256 "$d/pld-scene" | cut -c1-12)"
  done
}

case "${1:-}" in
  check)
    shift; seeds=${*:-1 2 3 4 5 6}; mkdir -p "$O"; rm -f "$O/done"
    PK=${M4_PK:-$ROOT/.m4/pk}
    export PALLADION_RUNTIME_DIR=$O/runtime; mkdir -p "$PALLADION_RUNTIME_DIR"; chmod 700 "$PALLADION_RUNTIME_DIR"
    rc=0
    # shellcheck disable=SC2086
    link_seeds $seeds || { echo "links - layouts - warnings - keys - rc 1" > "$O/done"; exit 1; }
    base=$(hot $B/bin/pld-scene); echo "release:$base"
    : > "$O/layouts.txt"
    for seed in $seeds; do l=$(hot build/orderfile/seeds/s$seed/pld-scene); echo "s$seed:$l"; echo "$l" >> "$O/layouts.txt"; done
    n=$(echo "$seeds" | wc -w | tr -d ' '); d=$( (sort -u "$O/layouts.txt"; echo "$base") | sort -u | wc -l | tr -d ' ')
    [ "$d" = $((n + 1)) ] || { log "CHECK FAILED: $n seeds and the release link give $d distinct layouts of the hot functions, not $((n + 1))"; rc=1; }
    w=$(cat build/orderfile/seeds/s*/link.log | grep -c warning)
    keys=same
    for p in vertex_form w_math; do
      [ -f "$PK/$p.pldn" ] || { log "missing $PK/$p.pldn"; keys=DIFFER; continue; }
      for st in 1 8; do
        $B/bin/pld-scene keys "$PK/$p.pldn" --steps $st > "$O/keys-$p-s$st-release.txt" 2>&1 || keys=DIFFER
        for seed in $seeds; do
          build/orderfile/seeds/s$seed/pld-scene keys "$PK/$p.pldn" --steps $st > "$O/keys-$p-s$st-s$seed.txt" 2>&1 || keys=DIFFER
          cmp -s "$O/keys-$p-s$st-release.txt" "$O/keys-$p-s$st-s$seed.txt" || { keys=DIFFER; log "s$seed: keys of $p at $st steps differ"; }
        done
      done
    done
    [ $keys = same ] || rc=1
    echo "links $n layouts $((d - 1)) warnings $w keys $keys rc $rc" > "$O/done"; log "check: $(cat "$O/done")"; exit $rc ;;
  link)
    set -- $(grep -v '^#' cpp/scene/tools/m4/mini_links)
    case "${1:-}" in
      release) log "mini_links: the release link"; exit 0 ;;
      orderfile) shift; link_seeds "$@" ;;
      *) log "mini_links names neither release nor orderfile"; exit 2 ;;
    esac ;;
  selftest)
    T=$(mktemp -d); trap 'rm -rf "${T:?}"' EXIT
    # Two functions local to their file, as N1's and production's hot ones in an anonymous namespace are.
    printf 'static __attribute__((noinline)) int a(int x) { return x + 1; }\nstatic __attribute__((noinline)) int b(int x) { return x * 3; }\nint main(int c, char** v) { return a(c) + b(c) > 100; }\n' > "$T/p.c"
    cc -O1 -c "$T/p.c" -o "$T/p.o" || exit 1
    printf '_b\n_a\n' > "$T/o1"; printf '_a\n_b\n' > "$T/o2"
    cc "$T/p.o" -o "$T/p1" -Wl,-order_file,"$T/o1" && cc "$T/p.o" -o "$T/p2" -Wl,-order_file,"$T/o2" || exit 1
    a1=$(nm "$T/p1" | awk '$3 == "_a" {print $1}'); b1=$(nm "$T/p1" | awk '$3 == "_b" {print $1}')
    a2=$(nm "$T/p2" | awk '$3 == "_a" {print $1}'); b2=$(nm "$T/p2" | awk '$3 == "_b" {print $1}')
    "$T/p1" && "$T/p2"; r=$?
    echo "order b,a: a=$a1 b=$b1; order a,b: a=$a2 b=$b2; both ran (rc $r)"
    [[ "$b1" < "$a1" && "$a2" < "$b2" && $r = 0 ]] && echo "selftest ok" || { echo "selftest FAILED"; exit 1; } ;;
  *) sed -n '2,15p' "$0"; exit 2 ;;
esac
