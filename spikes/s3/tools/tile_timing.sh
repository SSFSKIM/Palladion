#!/bin/bash
# Timed matrix of workstream apple-tile, run from the directory that holds w3d.bin. Every run holds the machine's
# measurement lock ($LOCK: "~/.local/share/palladion-spikes/measure" on the M1 Max, "~/locks/measure" on the M2 Pro),
# is one short process, discards its first repeat, and appends its per-frame records to the stats file.
#   LOCK=... tile_timing.sh <s3 binary> <shader dir> <stats file> [blocks] [configurations]
# Blocks: w1080s1 w1080s8 w2160s1 w2160s8 f12. A configuration is "label:technique[:extra render args, commas for
# spaces]"; a statistic prints as "mean ~median [min-max]" in milliseconds of GPU time. The default
# set is the two first-round references (peel, abuf), the per-pixel A-buffer with its writes guarded to run once
# per fragment (abufpix1, an experiment of this workstream), and the three tile techniques at their defaults.
# The fixture runs with a pool large enough for one band (S3_FIX_ABUF_MIB=2048), as the first round timed it.
BIN=$1; SHADERS=$2; STATS=$3
BLOCKS=${4:-w1080s1,w1080s8,w2160s1,w2160s8,f12}
CONFIGS=${5:-peel:peel abuf:abuf abufpix1:abufpix tile:tile tiler:tiler tilec:tilec}
FMT='import sys, json, re
label = sys.argv[1]
recs, mem, tile, bad = [], "", "", ""
for line in sys.stdin:
    if line.startswith("{"): recs.append(json.loads(line))
    elif line.startswith("MEMORY"): mem = re.sub(r"MEMORY peakTextures=([0-9.]+) MiB peakBuffers=([0-9.]+) MiB driver=([0-9.]+) MiB.*", r"textures \1 buffers \2 device \3 MiB", line.strip())
    elif line.startswith("TILE"): tile = re.sub(r"TILE mode=\S+ k=(\d+) policy=(\S+) bytesPerSample=(\d+) tile=(\S+) block=(\d+).*", r"K=\1 \2 \3B/sample tile \4 block \5", line.strip())
    elif "FAILED" in line or "rror" in line or "OVERFLOW" in line: bad += " !! " + line.strip()[:120]
reps = max(r["rep"] for r in recs) if recs else 0
timed = [r for r in recs if r["rep"] > 0 or reps == 0]
if not timed: print("[%s] no frames%s" % (label, bad)); sys.exit()
def stat(v): return "%.2f ~%.2f [%.2f-%.2f]" % (sum(v) / len(v), sorted(v)[len(v) // 2], min(v), max(v))
phases = sorted({k for r in timed for k in r["phases"]})
steps = timed[0]["steps"]
out = "[%s] %dx%d steps %d frames %d | gpu ms/frame %s" % (label, timed[0]["w"], timed[0]["h"], steps, len(timed), stat([r["gpuMs"] for r in timed]))
out += " | " + ", ".join("%s %s" % (p, stat([r["phases"].get(p, 0.0) for r in timed])) for p in phases if p not in ("final", "readback"))
out += " | nodes max %d bands %d retries %d | %s" % (max(r["abufNodes"] for r in timed), max(r["abufBands"] for r in timed), sum(r["abufRetries"] for r in timed), mem)
if tile: out += " | " + tile
print(out + bad)'
run() { # tag size steps frames repeat
  local tag=$1 size=$2 steps=$3 frames=$4 repeat=$5
  for cfg in $CONFIGS; do
    IFS=: read label t extra <<< "$cfg"; extra=${extra//,/ }
    local env=""; [ "$label" = abufpix1 ] && env="S3_EXP_ABUF_ONCE=1"
    env $env $LOCK $BIN render --backend metal --shader-dir $SHADERS --no-validation --list w3d.bin --technique $t --size $size --steps $steps --frames $frames --repeat $repeat --stats $STATS --tag $tag-$label $extra 2>&1 \
      | python3 -c "$FMT" "$tag $label"
  done
}
for b in ${BLOCKS//,/ }; do
  case $b in
    w1080s1) run w1080s1 1920x1080 1 0:12:10 4 ;;
    w1080s8) run w1080s8 1920x1080 8 5:6:20 3 ;;
    w2160s1) run w2160s1 3840x2160 1 0:6:20 3 ;;
    w2160s8) run w2160s8 3840x2160 8 5:3:40 2 ;;
    f12) for cfg in $CONFIGS; do
           IFS=: read label t extra <<< "$cfg"; extra=${extra//,/ }
           env=""; [ "$label" = abufpix1 ] && env="S3_EXP_ABUF_ONCE=1"
           k=$(echo "$extra" | sed -nE 's/.*--tile-k ([0-9]+).*/\1/p'); blk=$(echo "$extra" | sed -nE 's/.*--tile-block ([0-9]+).*/\1/p')
           str=$(echo "$extra" | sed -nE 's/.*--tile-stripes ([0-9]+).*/\1/p')
           [ -n "$k" ] && env="$env S3_FIX_TILE_K=$k"; [ -n "$blk" ] && env="$env S3_FIX_TILE_BLOCK=$blk"; [ -n "$str" ] && env="$env S3_FIX_TILE_STRIPES=$str"
           case "$extra" in *--tile-nearest*) env="$env S3_FIX_TILE_NEAREST=1" ;; esac
           case "$extra" in *--tile-stored*) env="$env S3_FIX_TILE_STORED=1" ;; esac
           env $env S3_FIX_REPEAT=${S3_FIX_REPEAT:-12} S3_FIX_ABUF_MIB=2048 $LOCK $BIN fixtures --backend metal --shader-dir $SHADERS --no-validation --technique $t --only f12 2>&1 \
             | grep FIXTURE | sed -E "s/^FIXTURE f12 +technique=[a-z]+ +([A-Z]+).*bands ([0-9]+) nodes ([0-9]+) retries ([0-9]+) \| gpu best ([0-9.]+) mean ([0-9.]+) ms \(transparency phase, last run: ([0-9.]+)\)/[f12 $label] \1 | gpu ms\/frame best \5 mean \6 (transparency phase, last run: \7) | nodes \3 bands \2/"
         done ;;
  esac
done
