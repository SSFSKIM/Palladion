#!/bin/bash
# Timed runs for one backend, from the directory that holds w3d.bin. Each block is one short run under the
# machine's measurement lock ($LOCK is the lock command prefix: "flock ~/locks/measure" on the Linux hosts,
# "~/.local/share/palladion-spikes/measure" on the Mac).
# Technique names take +modifiers (renderer.h, TranspVariant). A-buffer runs start at one band; the band count a frame needed carries over, and the first repeat is not timed.
#   timing.sh <s3 binary> <backend> <shader dir> <variant> <stats file> [techniques] [blocks]
BIN=$1; BACKEND=$2; SHADERS=$3; VARIANT=$4; STATS=$5; TECHS=${6:-peel,peelkey,abuf,abufpix,dual}; BLOCKS=${7:-w1080s1,w1080s8,w2160s1,w2160s8,cap128,f12}
run() { # tag size steps frames repeat extra...
  local tag=$1 size=$2 steps=$3 frames=$4 repeat=$5; shift 5
  for t in ${TECHS//,/ }; do
    $LOCK $BIN render --backend $BACKEND --shader-dir $SHADERS --shaders $VARIANT --no-validation --list w3d.bin --technique $t --size $size --steps $steps --frames $frames --repeat $repeat --stats $STATS --tag $tag "$@" 2>&1 \
      | grep -E 'SUMMARY|phase peel|phase resolve3d|phase screen|phase opaque|phase count|MEMORY|FAILED|OVERFLOW|rror' | sed -e "s/^/[$tag] /" | cut -c1-260
  done
}
for b in ${BLOCKS//,/ }; do
  case $b in
    w1080s1) run w1080s1 1920x1080 1 0:12:10 4 ;;
    w1080s8) run w1080s8 1920x1080 8 5:6:20 3 ;;
    w2160s1) run w2160s1 3840x2160 1 0:6:20 3 ;;
    w2160s8) run w2160s8 3840x2160 8 5:3:40 2 ;;
    cap128)  TECHS_SAVE=$TECHS; TECHS=$(echo $TECHS | tr ',' '\n' | grep abuf | paste -sd, -)
             [ -n "$TECHS" ] && { run cap128-1080 1920x1080 1 0:12:10 4 --abuf-mib 128; run cap128-2160 3840x2160 1 0:6:20 3 --abuf-mib 128; }
             TECHS=$TECHS_SAVE ;;
    f12)     for t in ${TECHS//,/ }; do
               for cfg in "128 1" "2048 1"; do
                 set -- $cfg
                 case $t in abuf*) ;; *) [ "$1" = 2048 ] && continue ;; esac
                 case $t in *+ps*) [ "$1" = 128 ] && continue ;; esac   # per-pixel slots alone exceed 128 MiB at 1080p
                 S3_FIX_REPEAT=8 S3_FIX_ABUF_MIB=$1 S3_FIX_BANDS=$2 $LOCK $BIN fixtures --backend $BACKEND --shader-dir $SHADERS --shaders $VARIANT --no-validation --technique $t --only f12 2>&1 \
                   | grep FIXTURE | sed -E "s/^FIXTURE (f12 +technique=[a-z+]+ +[A-Z]+).*(layers.passes [0-9]+).*(bands [0-9]+ nodes [0-9]+ retries [0-9]+ \| gpu.*)/[f12 abuf-mib=$1] \1 \2 \3/"
               done
             done ;;
  esac
done
