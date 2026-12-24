# light.sh FRAME: how much of one view's error is light that stays while the thing goes on: the same with matte light, and with none
f=$1; cd ~/c1/scratch-3d-rays-git; eval "$(tools/env --print)"; E=~/3d-rays
export VK_DRIVER_FILES=$PALLADION_LAVAPIPE_ICD PALLADION_GPU_ADAPTER=llvmpipe SLANGC=slangc SHADERS=$PWD/spikes/3d-rays STRUCTURES=8
for l in ${LIGHTS:-FLAT MATTE}; do
  O=$E/out/$f-$l.1920; for x in tiles all; do ln -sf $E/out/$f.1920.$x $O.$x; done; ln -sf $E/engine/$f.1920.kinds $E/engine/$f-$l.1920.kinds
  LIGHT=$l TILES=$O.tiles nice -n 5 $E/bin/pld-rays $E/moments/$f 1920 1080 $O truth:128,16 > $O.log 2>&1
  LIGHT=$l MARGIN=128 TILES=$O.all nice -n 5 $E/bin/pld-rays $E/moments/$f 1920 1080 $O look:wE64,2,64,64,0,exact+ look:wN64,1,64,0,4,three+ look:wA4,2,4,4,0,exact+ look:wN4,1,4,0,4,three+ >> $O.log 2>&1
  (cd spikes/3d-rays; env -u PYTHONPATH $E/venv/bin/python look.py $f-$l)
done
