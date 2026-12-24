# glass.sh: the see-through layer from one view against two, 64 plain steps as the exact picture; the engine alone, unlit
cd ~/c1/scratch-3d-rays-git; eval "$(tools/env --print)"; E=~/3d-rays; mkdir -p $E/glass
export VK_DRIVER_FILES=$PALLADION_LAVAPIPE_ICD PALLADION_GPU_ADAPTER=llvmpipe PLD_SOLIDS=glass
for f in "hub_gear 1700" "gearbox 300" "kirchhoff 3200" "flight 44" "hub_gear 2300" "diorama 200"; do set -- $f
  S="nice -n 5 build/release/bin/pld-frame-stages dump $E/pkg/$1/scene.pldn $2 1 1920 1080"; O=$E/glass/$1.$2
  PLD_DUMP=$O.8v $S 8v > $O.log 2>&1 || tail -1 $O.log | cut -c1-300
  PLD_ONE_VIEW=1 PLD_DUMP=$O.1v $S 8v > $O.log 2>&1 || tail -1 $O.log | cut -c1-300
  PLD_SHOW_KINDS=1 PLD_DUMP=$O.kinds $S 8v > $O.log 2>&1 || tail -1 $O.log | cut -c1-300
  PLD_DUMP=$O.64 $S 64 > $O.log 2>&1 || tail -1 $O.log | cut -c1-300
  PLD_DUMP=$O.8 $S 8 > $O.log 2>&1 || tail -1 $O.log | cut -c1-300
  echo "done $f $(date -u +%H:%M:%S)"
done
