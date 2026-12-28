set -u
export PALLADION_RUNTIME_DIR=/tmp/n2-try-$$ PALLADION_GPU_SHARE_MEMORY=1; mkdir -p -m 700 $PALLADION_RUNTIME_DIR
O=build/try; rm -rf $O; mkdir -p $O; nvidia-smi --query-gpu=name,memory.used,memory.total --format=csv,noheader
for f in hub_gear:2300:320:3840:2160 kirchhoff:1000:400:3840:2160; do IFS=: read s first n w h <<< "$f"
for r in 1 2 3; do [ $((r%2)) = 1 ] && o="share both roots class rclass" || o="rclass class roots both share"; for a in $o; do
  unset PLD_TRY_ROOTS PLD_TRY_CLASS; export PALLADION_GPU_QUEUE_MEMORY=1
  case $a in share) export PALLADION_GPU_QUEUE_MEMORY=0;; roots) export PLD_TRY_ROOTS=1;; class) export PLD_TRY_CLASS=1;; rclass) export PLD_TRY_ROOTS=1 PLD_TRY_CLASS=1;; esac
  D=$O/$s-$a-$r; DRIVER_LOG=$D.log PLD_MEMLOG=$D.mem PLD_LOOPLOG=$D.loop timeout 300 build/one/pld-frame-stages rate build/pk/$s.pldn $first $n $w $h film > $D.json 2> $D.err || { echo "$s $a FAILED"; tail -3 $D.err; }
done; done; done; rm -rf $PALLADION_RUNTIME_DIR; ls $O | wc -l
