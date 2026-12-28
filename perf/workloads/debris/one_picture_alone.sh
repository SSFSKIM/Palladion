P=$PWD/build/n3pack; O=$PWD/build/n3out; mkdir -p $O; T=$PWD/build/release/bin/pld-frame-stages
[ -d $P ] || bash perf/workloads/debris/films_pack.sh
pk() { find $P/$1.out -name '*.pldn' | sort | head -1; }
nproc; uptime
for r in 1 2 3; do for s in 1 8 film; do for f in gearbox classroom buildings; do $T alone vulkan_core 1920 1080 $s $(pk $f) 60 40; done; done; uptime; done
