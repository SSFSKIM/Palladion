# films' frames on a card as a master draws them: each step's processor time, one frame at a time and many; and the rate beside the card's own time
P=$PWD/build/n3pack; O=$PWD/build/n3out; mkdir -p $O; T=$PWD/build/release/bin/pld-frame-stages; export LAYERS=1
[ -d $P ] || bash perf/workloads/debris/films_pack.sh
pk() { find $P/$1.out -name '*.pldn' | sort | head -1; }
uptime; nvidia-smi --query-gpu=name,utilization.gpu,driver_version --format=csv
export PALLADION_STAGES_PIPELINES=$(mktemp -d)
for z in "1920 1080" "3840 2160"; do h=${z#* }
 for f in gearbox classroom orbits; do
  $T rate $(pk $f) 240 90 $z film > $O/rate.$f.$h.json 2> $O/rate.$f.$h.log || tail -3 $O/rate.$f.$h.log
  NO=1 $T rate $(pk $f) 240 90 $z film >> $O/rate.$f.$h.json 2>> $O/rate.$f.$h.log
  for m in "one 1 1" "many 0 0"; do set -- $m
   $T plan gpu $z film $2 $3 film:3 $O/gpu.$f.$h.$1.tsv $(pk $f):240:60 > $O/gpu.$f.$h.$1.log 2>&1 || { echo FAILED $f $h $1; tail -3 $O/gpu.$f.$h.$1.log; }
  done; done; done
uptime; nvidia-smi --query-gpu=utilization.gpu --format=csv
cut -c1-900 $O/rate.*.json
