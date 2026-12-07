#!/bin/bash
# Correctness battery of the Apple tile-memory techniques (workstream apple-tile), run from the directory that holds
# w3d.bin, with the Metal debug layer on:
#   tile_battery.sh <s3 binary> <shader dir> <run dir>
# 1. fixtures with tile, tiler, tilec at their default K (2, 1, 1), then with other K, with the nearest-K eviction
#    policy, with overflow blocks of 1, 2 and 8 fragments, with 1 and 256 allocation stripes, and with a pool so
#    small that the band retry runs (K=1 runs the 32x16 tile in the one-pass modes, K >= 2 the 16x16 tile); the
#    per-pixel A-buffer with its writes guarded to run once per fragment (S3_EXP_ABUF_ONCE, an experiment);
# 2. W-3d frame 60 (one shutter step, 1080p): peel, abuf, and every tile configuration, each compared with peel
#    (the gate: no pixel off by more than one code) and with abuf (expected: identical frames);
# 3. the same frame five times per technique: one hash;
# 4. frame 60 with 8 shutter steps and frame 0 (the deepest frames) for tile/tiler/tilec against abuf.
BIN=$1; SHADERS=$2; RUN=$3
export MTL_DEBUG_LAYER=1
mkdir -p "$RUN"
fix() { # label, env..., technique list
  local label=$1 techs=$2; shift 2
  env "$@" $BIN fixtures --backend metal --shader-dir $SHADERS --technique $techs 2>&1 | grep -E 'FIXTURE|errors=|rror|FIXTURES' \
    | sed -E -e 's/^FIXTURE (f12 +technique=[a-z]+ +[A-Z]+)  (pixels[^|]*\|[^|]*)\| entity mismatches: ([0-9]+).*depth complexity GPU ([0-9]+), reference ([0-9]+).*bands ([0-9]+) nodes ([0-9]+) retries ([0-9]+).*/\1 \2| entity mismatches \3 | depth complexity \4\/\5 | bands \6 overflow nodes \7 retries \8/' \
             -e 's/^FIXTURE ([a-z0-9-]+ +technique=[a-z]+ +[A-Z]+)  x=.*x=(960|1800): expected ([0-9.]+) \(code ([0-9]+)\), got code ([0-9.]+).*unresolved pixels ([0-9]+).*/\1 expected \3 (code \4) got code \5, unresolved \6/' \
    | sed -e "s/^/[$label] /" | cut -c1-260
}
echo "== fixtures"
fix default tile,tiler,tilec A=1
fix K=2 tile,tiler,tilec S3_FIX_TILE_K=2
fix K=3 tile,tiler,tilec S3_FIX_TILE_K=3
fix K=3,nearest tile,tiler,tilec S3_FIX_TILE_K=3 S3_FIX_TILE_NEAREST=1
fix nearest tile,tiler,tilec S3_FIX_TILE_NEAREST=1
fix K=1,pool=64MiB tile,tiler,tilec S3_FIX_TILE_K=1 S3_FIX_ABUF_MIB=64
fix block=1 tile,tiler,tilec S3_FIX_TILE_BLOCK=1
fix block=2,K=1 tile,tiler,tilec S3_FIX_TILE_BLOCK=2 S3_FIX_TILE_K=1
fix block=8 tile,tiler,tilec S3_FIX_TILE_BLOCK=8
fix stripes=1 tile,tiler,tilec S3_FIX_TILE_STRIPES=1
fix stripes=256 tile,tiler,tilec S3_FIX_TILE_STRIPES=256
fix abufpix,once abufpix S3_EXP_ABUF_ONCE=1
fix tilec,stored tilec S3_FIX_TILE_STORED=1
fix round-nearest tiler,tilec S3_TILE_ROUND_NEAREST=1

SUMMARY='import sys, json
for line in sys.stdin:
    if line.startswith("{"):
        j = json.loads(line)
        print("[%s] %s frame %d steps %d: depthComplexity=%d unresolvedPixels=%d nodes=%d bands=%d retries=%d errors=%d image=%s entity=%s" % (
            j["tag"], j["technique"], j["frame"], j["steps"], j["maxDepthComplexity"], j["edgePixels"], j["abufNodes"], j["abufBands"], j["abufRetries"], j["errors"], j["imageHash"], j["entityHash"]))
    elif "FAILED" in line or "rror" in line:
        print(line.rstrip())'
render() { # tag technique extra...
  local tag=$1 t=$2; shift 2
  $BIN render --backend metal --shader-dir $SHADERS --list w3d.bin --technique $t --out $RUN --dump-raw --keep-float --tag $tag "$@" 2>&1 | python3 -c "$SUMMARY"
}
cmp() { # a b
  $BIN diff --a $RUN/$1 --b $RUN/$2 --size 1920x1080 | awk 'NR<=4 || /float/' | tr '\n' ' ' | sed -E 's/ +/ /g' | cut -c1-420; echo
}
echo "== W-3d frame 60, one step"
render ref peel --steps 1 --frames 60:1:1
render ref abuf --steps 1 --frames 60:1:1
for cfg in "d" "k1 --tile-k 1" "k3 --tile-k 3" "k5 --tile-k 5" "k2n --tile-k 2 --tile-nearest" "k1p --tile-k 1 --abuf-mib 48" "b1 --tile-block 1" "b8k1 --tile-block 8 --tile-k 1" "s1 --tile-stripes 1" "s256 --tile-stripes 256"; do
  set -- $cfg; tag=$1; shift
  for t in tile tiler tilec; do
    render $tag $t --steps 1 --frames 60:1:1 "$@"
    cmp ref_metal4_peel_f060 ${tag}_metal4_${t}_f060
    cmp ref_metal4_abuf_f060 ${tag}_metal4_${t}_f060
    rm -f $RUN/${tag}_metal4_${t}_f060.*
  done
done
render st tilec --steps 1 --frames 60:1:1 --tile-stored
cmp ref_metal4_abuf_f060 st_metal4_tilec_f060
S3_EXP_ABUF_ONCE=1 render once abufpix --steps 1 --frames 60:1:1
cmp ref_metal4_abuf_f060 once_metal4_abufpix_f060
echo "== same frame five times"
for t in tile tiler tilec; do
  for i in 1 2 3 4 5; do
    $BIN render --backend metal --shader-dir $SHADERS --list w3d.bin --technique $t --steps 1 --frames 60:1:1 2>&1 | grep -o '"imageHash":"[0-9a-f]*","entityHash":"[0-9a-f]*"'
  done | sort | uniq -c | sed -e "s/^/[$t] /"
done
echo "== frame 60 with 8 shutter steps, frame 0 with 1"
for extra in "--steps 8 --frames 60:1:1" "--steps 1 --frames 0:1:1"; do
  render deep abuf $extra
  for t in tile tiler tilec; do render deep $t $extra; done
done
rm -f $RUN/*.rgba8 $RUN/*.entity $RUN/*.ow $RUN/*.s $RUN/*.edge $RUN/*.entity.png
