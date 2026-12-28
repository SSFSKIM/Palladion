bash perf/workloads/debris/build.sh || exit 1; T=$PWD/build/release/bin/pld-frame-stages
[ -d build/n3pack ] || bash perf/workloads/debris/films_pack.sh > /dev/null
pk() { find build/n3pack/$1.out -name '*.pldn' | sort | head -1; }
nproc; uptime
for r in 1 2 3; do for f in $(pk gearbox) $(pk classroom) $(pk buildings) a7walk/keep/unseen-1-saddle.pldn a7walk/keep/unseen-1-reading_room.pldn a7walk/keep/unseen-1-forces.pldn a7walk/keep/unseen-1-kirchhoff.pldn a7walk/keep/unseen-1-container_port.pldn a7walk/keep/caught_star.pldn; do n=$(echo $f | sed 's/.*n3pack.//; s/.out.*//; s/.*keep.//')
 a() { echo "$1 $n $(env $2 $T alone vulkan_core 1920 1080 1 $f 40 12 2>&1 | grep -o "one after.*\|refused.*" | cut -c1-200)"; }
 a fresh X=1; a scrub_let_go SCRUB=1; a scrub_kept "SCRUB=1 PLD_KEEP_DESCRIBERS=1"; done; uptime; done
