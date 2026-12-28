# What the crowd's film costs to describe, ms a frame on one thread: 43 acting men (men43), and those with the two before them and a
# photograph on the wall that is two views of the scene (one43), sharp and with an open shutter, in three rounds.
#
#     PALLADION_FIGURES=<absolute path: the people of tools/people> bash perf/workloads/men/film/times.sh [another pld-frame-stages to hold it against]
#
# The numbers in the study's page are of people without their cloths: the [cloth.…] tables taken out of a copy of their cards.
# From a checkout whose build/release is built. The film is C5-cinematic-3d's, its men all of flesh. Building it measures the light that
# surfaces send on, which takes a quarter of a minute.
eval "$(tools/env --print)"; R=$PWD/build/release/bin; O=$PWD/crowd-packages
export PATH=$R:$PATH PALLADION_DAEMON=$R/palladiond PALLADION_RUNTIME_DIR=/tmp/crowd-$$ PALLADION_CACHE_DIR=$PWD/crowd-cache PALLADION_BLOB_ROOT=$PWD/crowd-blobs PALLADION_DAEMON_IDLE_EXIT=5
mkdir -p -m700 $PALLADION_RUNTIME_DIR; export PYTHONPATH=$PWD/perf/workloads/men${PYTHONPATH:+:$PYTHONPATH}
[ -d $O/men43 ] || N=43 python3 perf/workloads/men/men.py --build --out $O/men43 || exit 1
[ -d $O/one43 ] || ( cd perf/workloads/men/film && python3 scene-43-figures.py --build --out $O/one43 ) || exit 1  # its lens lies beside it
export VK_DRIVER_FILES=$PALLADION_LAVAPIPE_ICD PALLADION_GPU_ADAPTER=llvmpipe PALLADION_REQUIRE_GPU=1 PALLADION_GPU_NO_VALIDATION=1
for k in 1 2 3; do for n in men43 one43; do for f in 1 film; do for v in ${1:+$1} $R/pld-frame-stages; do
  echo "$v $n $f: $($v described $(ls $O/$n/*.pldn | head -1) 100 16 1920 1080 $f 2>&1 | tail -1 | grep -oE '"(open_ms|nodes|first_ms|each_ms)":[0-9.e+]*' | tr '\n' ' ')"
done; done; done; done
