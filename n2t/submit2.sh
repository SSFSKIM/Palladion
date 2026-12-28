# The runs the pool still owes, from a checkout with this directory and n2all.sh in its root (devcloud run sends it):
#  1. the pool's programs, with figures: in the pool's tree (c12/n2-product-pool)
#       python3 n2t/figures.py   # a patch for this build alone: git checkout cpp afterwards
#       P=$(devcloud run --cores 5 --gb 8 --detach --out n2b-pool -- 'O=n2b-pool T="palladion palladiond pld-ir pld-shaderc" bash n2all.sh')
#  2. the base's: the same in the tree the pool is merged into, --out n2b-base (B)
#  3. the packages, by the pool's programs (they must be made anew when the schema or the package's shaders change):
#       K=$(devcloud run --cores 4 --gb 14 --limit 30m --detach --after $P:n2b-pool --out n2p -- 'bash n2t/pack.sh')
#  4. this script: bash n2t/submit2.sh $P $B $K
# Arms: "name:directory:value of PALLADION_GPU_POOL_PRODUCTS"; "r" puts apart only what the driver requires apart, 0 is no pool.
P=$1; B=$2; K=$3
run() { n=$1; shift; echo "$n $(devcloud run --gpu --detach --once --name "n2t-$n" --out n2o "$@" 2>/dev/null | tail -1)"; }
C="--after $K:n2p --after $P:n2b-pool"; Q="$C --after $B:n2b-base"
run figs-before_play --cores 4 --gb 4 --gpu-gb 12 --limit 20m $C -- "FIGS=1 HASH=1 T=600 FILMS=before_play ARMS='pool:n2b-pool: off:n2b-pool:0' ORDER='pool off' LAPS=2 bash n2t/time.sh"
run figs-wide2 --cores 4 --gb 4 --gpu-gb 15 --limit 25m $C -- "FIGS=1 HASH=1 T=600 FILMS=wide2 ARMS='pool:n2b-pool: required:n2b-pool:r off:n2b-pool:0' ORDER='pool required off' LAPS=2 bash n2t/time.sh"
run wide2 --alone --limit 45m $Q -- "FILMS=wide2 T=600 SKIP=1 ARMS='pool:n2b-pool: required:n2b-pool:r base:n2b-base:' ORDER='base pool required required pool base' LAPS=2 bash n2t/time.sh"
run before_play --alone --limit 40m $Q -- "FILMS=before_play T=600 SKIP=1 ARMS='pool:n2b-pool: base:n2b-base:' ORDER='base pool pool base' LAPS=2 bash n2t/time.sh"
run small --alone --limit 25m $Q -- "FILMS='saddle kirchhoff' T=600 ARMS='pool:n2b-pool: base:n2b-base:' ORDER='base pool pool base' LAPS=5 bash n2t/time.sh; cp n2o/films.txt n2o/films1.txt; FILMS=kirchhoff SIZE=3840x2160 PRESET=master-4k T=600 ARMS='pool:n2b-pool: base:n2b-base:' ORDER='base pool pool base' LAPS=4 bash n2t/time.sh"
