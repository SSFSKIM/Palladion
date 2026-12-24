# new.sh "SCENE FRAME"...: a new frame's moments, engine pictures (two views, one, eight steps, kinds), tiles and truth, on the software driver
cd ~/c1/scratch-3d-rays-git; eval "$(tools/env --print)"; E=~/3d-rays
export VK_DRIVER_FILES=$PALLADION_LAVAPIPE_ICD PALLADION_GPU_ADAPTER=llvmpipe
P="env -u PYTHONPATH $HOME/3d-rays/venv/bin/python"
for f in "$@"; do
  set -- $f; O=$E/out/$1.$2.1920
  [ -e $E/moments/$1.$2 ] || nice -n 5 build/release/bin/pld-moments $E/pkg/$1/scene.pldn $2 256 1920 1080 $E/moments/$1.$2 | cut -c1-300
  [ -e $E/engine/$1.$2.1920.kinds ] || nice -n 5 bash $E/engine.sh $1 $2 1920 1080
  [ -e $E/engine/$1.$2.1920.1v ] || PLD_SOLIDS=1 PLD_ONE_VIEW=1 PLD_DUMP=$E/engine/$1.$2.1920.1v nice -n 5 build/release/bin/pld-frame-stages dump $E/pkg/$1/scene.pldn $2 1 1920 1080 8v > $E/engine/$1.$2.1v.log 2>&1
  (cd spikes/3d-rays; $P tiles.py $1.$2 1920 1080)
  [ -e $O.truth.f32 ] || TILES=$O.tiles nice -n 5 bash $E/run.sh $E/moments/$1.$2 1920 1080 $O truth:128,16 > $E/out/$1.$2.truth.log 2>&1 || tail -2 $E/out/$1.$2.truth.log
done
