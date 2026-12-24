# spin.sh DEGREES...: the polished wheel turning so far while the shutter is open: one view by three poses, by 17 and by one for each
# instant, with 64 and with 256 instants a pixel, beside today's engine and eight plain steps; every tile that moves
cd ~/c1/scratch-3d-rays-git; eval "$(tools/env --print)"; E=~/3d-rays
export VK_DRIVER_FILES=$PALLADION_LAVAPIPE_ICD PALLADION_GPU_ADAPTER=llvmpipe SLANGC=slangc SHADERS=$E/b/spikes STRUCTURES=${STRUCTURES:-8} MOVING=1
P="env -u PYTHONPATH $E/venv/bin/python"; R=$E/b/pld-rays
for d in "$@"; do
  f=spin$d.12; O=$E/out/$f.1920; ln -sf spin.pldn $E/pkg/spin$d/scene.pldn
  [ -e $E/moments/$f ] || nice -n 5 build/release/bin/pld-moments $E/pkg/spin$d/scene.pldn 12 512 1920 1080 $E/moments/$f | cut -c1-300
  [ -e $E/engine/$f.1920.kinds ] || nice -n 5 bash $E/engine.sh spin$d 12 1920 1080
  $P -c "import numpy as np; y,x=np.mgrid[0:68,0:120]; (x.ravel()|y.ravel()<<16).astype(np.uint32).tofile('$O.all')"
  [ -e $O.truth.f32 ] || TILES=$O.all nice -n 5 $R $E/moments/$f 1920 1080 $O truth:512,4 > $E/out/$f.truth.log 2>&1 || tail -2 $E/out/$f.truth.log
  export TILES=$O.all
  for m in 64 256; do for a in ${PATHS:-three poses17 poses65 exact}; do MOST=$m nice -n 5 $R $E/moments/$f 1920 1080 $O look:o$a-$m,1,64,0,4,$a+ | cut -c1-900 >> $E/out/$f.spin.log 2>&1; done; done
  (cd spikes/3d-rays; $P look.py --only 8,8v,$(for a in ${PATHS:-three poses17 poses65 exact}; do printf "o$a-64,o$a-256,"; done | sed 's/,$//') $f)
done
