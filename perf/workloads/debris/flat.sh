# what holds a flat film below the card's rate: 900 frames of orbits; the loop alone (rate, held, other windows), each frame's stations, and the daemon to a file
P=$PWD/build/n3pack; O=$PWD/build/n3out; mkdir -p $O; T=$PWD/build/release/bin/pld-frame-stages; B=$PWD/build/release/bin; export LAYERS=1; X=$(mktemp -d)
[ -d $P ] || bash perf/workloads/debris/films_pack.sh
K=$(find $P/orbits.out -name '*.pldn' | sort | head -1); N=${N:-900}
nproc; uptime; nvidia-smi --query-gpu=name,utilization.gpu,clocks.sm,driver_version --format=csv
export PALLADION_STAGES_PIPELINES=$(mktemp -d)
$T rate $K 240 60 1920 1080 film > /dev/null 2>&1
for z in "1920 1080" "3840 2160"; do h=${z#* }
 for r in 1 2; do
  TIMELINE=$O/flat.$h.$r.timeline $T rate $K 240 $N $z film > $O/flat.rate.$h.$r.json 2>&1
  $T held $K 240 $N $z film > $O/flat.held.$h.$r.json 2>&1
  for w in "0 64" "0 128" "0 16" "8 32" "15 32"; do $T rate $K 240 $N $z film $w > "$O/flat.rate.$h.${w/ /x}.$r.json" 2>&1; done
 done
 $T plan gpu $z film 0 0 film:2 $O/flat.stations.$h.tsv $K:240:$N > $O/flat.stations.$h.log 2>&1 || tail -3 $O/flat.stations.$h.log
 uptime
done
export PALLADION_RUNTIME_DIR=$X/run; mkdir -p $X/run; chmod 700 $X/run
$B/palladion daemon start --wait 60
for z in 1920x1080 3840x2160; do for r in 1 2 3; do
  a=$(date +%s%N); $B/palladion master $K --preset master-1080p --size $z --no-cache --json --out $X/o.$z.$r.mp4 > $O/flat.file.$z.$r.log 2>&1; e=$?; b=$(date +%s%N)
  echo "FILE $z $r exit $e $(( (b-a)/1000000 )) ms, $(stat -c %s $X/o.$z.$r.mp4 2>/dev/null) bytes, $(ffprobe -v error -count_packets -select_streams v -show_entries stream=nb_read_packets -of csv=p=0 $X/o.$z.$r.mp4 2>/dev/null) frames"; tail -3 $O/flat.file.$z.$r.log
done; done
$B/palladion master $K --preset master-1080p --size 1920x1080 --sink readback --no-cache --json --out $X/rb.mp4 | tail -3
$B/palladion daemon stop > /dev/null 2>&1
uptime; nvidia-smi --query-gpu=utilization.gpu --format=csv
cut -c1-420 $O/flat.*.json
