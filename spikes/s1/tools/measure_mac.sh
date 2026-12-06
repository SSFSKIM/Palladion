#!/bin/bash
# S1 Mac measurements with s1metal / s1cpu (mirror of the L4 measure_l4.sh). Timed runs hold the measure lock.
# usage: tools/measure_mac.sh <results dir> [workloads...]; run from spikes/s1. Raw frames go to $TMPDIR and are deleted.
set -u
R=$1; shift; mkdir -p $R
WL=${@:-"W-math W-illus"}
LK=~/.local/share/palladion-spikes/measure
B="./proto/build/s1metal --shaders proto/build/sh-metal"
MODES=("mask64:--mode mask --samples 64 --kf 6" "mask256:--mode mask --samples 256 --kf 4" "hybrid64:--mode hybrid --samples 64 --kf 6" "analytic:--mode analytic")
for w in $WL; do
  p=data/$w.pdl; n=$(python3 -c "import json;print(json.load(open('$p.json'))['frames']['count'])")
  rep=$(( (240 + n - 1) / n ))
  for s in 1 2; do
    for m in "${MODES[@]}"; do tag=${m%%:*}; args=${m#*:}
      $LK $B $p --frames 0:$n --stride 2 --scale $s $args --repeat 3 > $R/seq_${w}_s${s}_${tag}.jsonl 2>$R/seq_${w}_s${s}_${tag}.err
      $LK $B $p --frames 0:$n --scale $s $args --pipeline --repeat $rep > $R/pipe_${w}_s${s}_${tag}.jsonl 2>&1
      $LK $B $p --frames 0:$n --scale $s $args --pipeline --repeat $rep --encode $TMPDIR/s1_${w}_s$s.mp4 > $R/e2e_${w}_s${s}_${tag}_hevc_vt.jsonl 2>&1
    done
    # encode-only: mask64 NV12 frames dumped once, then ffmpeg hevc_videotoolbox alone (same settings as --encode)
    $B $p --frames 0:$n --scale $s --mode mask --samples 64 --pipeline --encode $TMPDIR/s1_${w}_s$s.nv12 > /dev/null
    W=$((1920 * s)); H=$((1080 * s))
    $LK python3 -c "
import subprocess, time, json
t = time.time()
subprocess.run(['ffmpeg', '-loglevel', 'error', '-y', '-f', 'rawvideo', '-pix_fmt', 'nv12', '-s', '${W}x$H', '-r', '60', '-i', '$TMPDIR/s1_${w}_s$s.nv12',
                '-c:v', 'hevc_videotoolbox', '-q:v', '65', '-tag:v', 'hvc1', '$TMPDIR/s1_${w}_s${s}_enc.mp4'], check=True)
dt = time.time() - t
print(json.dumps(dict(workload='$w', scale=$s, encoder='hevc_videotoolbox', frames=$n, seconds=round(dt, 3), fps=round($n / dt, 2))))
" > $R/enconly_${w}_s${s}_hevc_vt.jsonl 2>&1
    rm -f $TMPDIR/s1_${w}_s$s.nv12 $TMPDIR/s1_${w}_s${s}_enc.mp4 $TMPDIR/s1_${w}_s$s.mp4
  done
done
echo DONE
