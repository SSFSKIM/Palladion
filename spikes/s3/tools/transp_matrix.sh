#!/bin/bash
# Workstream gen-transp: correctness gate and timed matrix of every Vulkan transparency technique, on one Linux host.
#
#   S3_L4_HOST=palladion-l4 S3_L4_DIR=s3-vk-transp spikes/s3/tools/transp_matrix.sh [tag] [blocks]
#
# Copies w3d.bin to ~/$S3_W3D_DIR on the host if it is not there (default s3, from this Mac's $S3_HOME), syncs and builds
# with l4.sh, then on the host, from that directory:
#   gate    fixtures for every technique with validation + synchronization validation; W-3d frame 60 (1080p, one step)
#           dumped and diffed against plain peeling; the frame hash over five runs of each technique (same-host identity)
#   timing  timing.sh blocks (default w1080s1,w1080s8,w2160s1,f12) under flock ~/locks/measure, validation off
# Output on the host: ~/$S3_L4_DIR/runs/<tag>/gate.log, timing.log, stats.jsonl (one JSON line per timed frame).
# Run time on the L4: about 25 minutes. Techniques: TRANSP_TECHS overrides the list below.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
TAG=${1:-$(date +%Y%m%d-%H%M)}
BLOCKS=${2:-w1080s1,w1080s8,w2160s1,f12}
D=${S3_L4_DIR:-s3}
H=${S3_L4_HOST:-palladion-l4}
W3D=${S3_W3D_DIR:-s3}
TECHS=${TRANSP_TECHS:-peel,abuf,abufpix,abufpix+ef,abufpix+rz,abuf+ef,abuf+rz,abufpix+rs,abufpix+fr,abufpix+fr+so,abufpix+cs,abufpix+cs+nc,abufpix+cs+nc+sg,abuf+cs+nc,abufpix+ef+cs+nc,abufpix+ps,abufpix+ps+il,abufpix+ps+ilu}
REMOTE=$(cat <<EOS
set -e
mkdir -p ~/locks ~/$D/runs/$TAG
cd ~/$W3D
B=~/$D/build/s3; O=~/$D/out; R=~/$D/runs/$TAG
{
  echo "== gate on \$(hostname), techniques $TECHS"
  ~/$D/src/tools/battery.sh \$B vulkan \$O spirv \$R/w3d $TECHS
  echo "== same-host identity: W-3d frame 60 image hash over five runs (validation off)"
  for t in \$(echo $TECHS | tr , ' '); do
    h=\$(for k in 1 2 3 4 5; do \$B render --backend vulkan --shader-dir \$O --no-validation --list w3d.bin --technique \$t --steps 1 --frames 60:1:1 | grep -o '"imageHash":"[0-9a-f]*"'; done | sort | uniq -c | tr '\n' ' ')
    echo "\$t: \$h"
  done
  rm -f \$R/w3d/*.rgba8 \$R/w3d/*.ow \$R/w3d/*.s \$R/w3d/*.edge \$R/w3d/*.entity
} 2>&1 | tee \$R/gate.log
LOCK="flock \$HOME/locks/measure" ~/$D/src/tools/timing.sh \$B vulkan \$O spirv \$R/stats.jsonl $TECHS $BLOCKS 2>&1 | tee \$R/timing.log
EOS
)
ssh $H "mkdir -p ~/$W3D && test -f ~/$W3D/w3d.bin" || rsync -a "${S3_HOME:-$HOME/.local/share/palladion-s3}/w3d.bin" $H:$W3D/
"$HERE/l4.sh" "$REMOTE"
