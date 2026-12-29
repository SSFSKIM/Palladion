P=$PWD/build/n3pack; O=$PWD/build/n3out; A=$PWD/build/arms; mkdir -p $O
pk() { find $P/$1.out -name '*.pldn' | sort | head -1; }
nproc; uptime; nvidia-smi --query-gpu=name,utilization.gpu,clocks.sm,driver_version --format=csv
export LAYERS=1 PALLADION_STAGES_PIPELINES=$(mktemp -d)
for r in 1 2 3; do for z in "1920 1080" "3840 2160"; do for f in $([ "$z" = "1920 1080" ] && echo classroom:240:200 buildings:0:200) gearbox:240:200 orbits:240:600; do IFS=: read n a c <<< $f
 [ "$z" = "3840 2160" ] && [ $n != orbits ] && c=90
 for arm in $([ $((r%2)) = 1 ] && echo base kept joined once || echo once joined kept base); do
  j=$($A/$arm/pld-frame-stages rate $(pk $n) $a $c $z film 2>&1 | tail -1 | cut -c1-600); echo "RATE $r $arm $n ${z#* } $j"
 done; done; done; uptime; done | tee $O/rates.txt | cut -c1-420
nvidia-smi --query-gpu=utilization.gpu,clocks.sm --format=csv
