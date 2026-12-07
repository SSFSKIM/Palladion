#!/bin/bash
# Timed matrix of the encode paths on the L4: one short run per configuration under the machine's measurement lock,
# validation off, the first repeat discarded. Run from ~/<S3_L4_DIR>/runs:  timing.sh [blocks] [paths] [codecs]
#   blocks: cheap1080, cheap2160 (pre-rendered frames: the hand-off is the bottleneck), w3d1080, w3d2160 (the renderer
#   on W-3d, abufpix, one shutter step, end to end), render1080, render2160 (the renderer alone, first-round readback),
#   sessions1080, sessions2160 (N = 1, 2, 4 concurrent encoder sessions, each its own chunk, cheap source),
#   split1080, split2160 (one NVENC session with split-frame encoding off / driver's choice / forced two strips)
# Env: STATS (JSON-lines file every s3enc run appends to), EXTRA (more s3enc arguments), SESSION_PATHS.
D="$(cd "$(dirname "$0")/../../.." && pwd)"
BIN=$D/build/encode/linux/s3enc; S3=$D/build/s3
BLOCKS=${1:-cheap1080,cheap2160,w3d1080,w3d2160,render1080,render2160}; PATHS=${2:-rb-rgba,rb-nv12,zc-rgba,zc-nv12,vv}; CODECS=${3:-hevc,av1}
COMMON="--shader-dir $D/out --list $HOME/s3/w3d.bin --no-validation ${STATS:+--stats $STATS} ${EXTRA}"
runs() { # block size frames-per-session repeat: N concurrent sessions
  for c in ${CODECS//,/ }; do
    Q=22; [ $c = av1 ] && Q=96
    SP=${SESSION_PATHS:-zc-nv12,rb-nv12,vv}
    for p in ${SP//,/ }; do
      for n in 1 2 4; do
        flock ~/locks/measure timeout 300 $BIN --path $p --codec $c --qp $Q --source cheap --size $2 --frames $3 --repeat $4 --distinct 24 --sessions $n $COMMON 2>&1 \
          | grep -E '^RESULT|FAILED|failed|refused' | sed -e "s/^RESULT /[$1] /" | cut -c1-600
      done
    done
  done
}
runsplit() { # block size frames repeat
  for c in ${CODECS//,/ }; do
    Q=22; [ $c = av1 ] && Q=96
    for sp in off auto 2; do
      flock ~/locks/measure timeout 300 $BIN --path zc-nv12 --codec $c --qp $Q --source cheap --size $2 --frames $3 --repeat $4 --distinct 24 --split $sp $COMMON 2>&1 \
        | grep -E '^RESULT|FAILED|failed' | sed -e "s/^RESULT /[$1] /" | cut -c1-600
    done
  done
}
run() { # block size source frames repeat
  for c in ${CODECS//,/ }; do
    Q=22; [ $c = av1 ] && Q=96
    for p in ${PATHS//,/ }; do
      flock ~/locks/measure timeout 300 $BIN --path $p --codec $c --qp $Q --source $3 --size $2 --frames $4 --repeat $5 --distinct 24 $COMMON 2>&1 \
        | grep -E '^RESULT|FAILED|failed' | sed -e "s/^RESULT /[$1] /" | cut -c1-600
    done
  done
}
for b in ${BLOCKS//,/ }; do
  case $b in
    cheap1080) run $b 1920x1080 cheap 300 4 ;;
    cheap2160) run $b 3840x2160 cheap 120 4 ;;
    w3d1080)   CODECS=hevc PATHS=none run $b 1920x1080 w3d 120 3; run $b 1920x1080 w3d 120 3 ;;
    w3d2160)   CODECS=hevc PATHS=none run $b 3840x2160 w3d 48 3; run $b 3840x2160 w3d 48 3 ;;
    sessions1080) runs $b 1920x1080 200 4 ;;
    sessions2160) runs $b 3840x2160 60 4 ;;
    split1080) runsplit $b 1920x1080 300 4 ;;
    split2160) runsplit $b 3840x2160 120 4 ;;
    render1080) flock ~/locks/measure $S3 render --backend vulkan --shader-dir $D/out --list ~/s3/w3d.bin --no-validation --technique abufpix --steps 1 --size 1920x1080 --frames 0:120:1 --repeat 3 2>&1 | grep -E 'SUMMARY|phase (final|readback)' | sed -e "s/^/[$b] /" ;;
    render2160) flock ~/locks/measure $S3 render --backend vulkan --shader-dir $D/out --list ~/s3/w3d.bin --no-validation --technique abufpix --steps 1 --size 3840x2160 --frames 0:48:1 --repeat 3 2>&1 | grep -E 'SUMMARY|phase (final|readback)' | sed -e "s/^/[$b] /" ;;
  esac
done
