# gloss.sh SCENE FRAME FRAMES: a stretch of frames as one shutter; the exact picture, two views and one, with the light whole, matte and none
s=$1 f=$2 n=$3; cd ~/c1/scratch-3d-rays-git; eval "$(tools/env --print)"; E=~/3d-rays; P="env -u PYTHONPATH $E/venv/bin/python"; name=$s-x$((2*n)).$f; T=/dev/shm/pld-rays-$s-$n
export VK_DRIVER_FILES=$PALLADION_LAVAPIPE_ICD PALLADION_GPU_ADAPTER=llvmpipe SLANGC=slangc SHADERS=$E/b/spikes STRUCTURES=8
[ -e $E/moments/$name ] || { for k in $(seq 0 $((n-1))); do PLD_SOLIDS=1 ANGLE=360 build/release/bin/pld-moments $E/pkg/$s/scene.pldn $((f+k)) $((256/n)) 1920 1080 $T.$k > $T.log || cat $T.log; done
$P spikes/3d-rays/faster.py $E/moments/$name $(for k in $(seq 0 $((n-1))); do echo $T.$k; done); rm -f $T.*; }; $P $E/turns.py $E/moments/$name
for l in "" MATTE FLAT; do
  x=${l:+-$l}; O=$E/out/$s-x$((2*n))$x.$f.1920; g=$s-x$((2*n))$x.$f
  $P -c "import numpy as np; y,x=np.mgrid[0:68,0:120]; (x.ravel()|y.ravel()<<16).astype(np.uint32).tofile('$O.all'); k=np.zeros((1080,1920,4),np.uint8); k[...,0]=255; k.tofile('$E/engine/$g.1920.kinds')"
  [ -e $O.truth.f32 ] || LIGHT=$l nice -n 5 $E/b/pld-rays $E/moments/$name 1920 1080 $O truth:128,16 > $O.log 2>&1
  R="env LIGHT=$l MARGIN=128 TILES=$O.all nice -n 5 $E/b/pld-rays $E/moments/$name 1920 1080 $O"
  $R look:wE64,2,64,64,0,exact+ look:wN64,1,64,0,4,three+ >> $O.log 2>&1
  [ "$l" = FLAT ] || for t in 1 5; do RELIGHT=$t.0 $R look:wL$t,1,64,0,4,three+ 2>&1 | grep -o "\"relit[^,]*\|pld-rays: .*"; done
  (cd spikes/3d-rays; $P look.py $g)
done
(cd spikes/3d-rays; MPLCONFIGDIR=/tmp/pld-rays-mpl $P seen.py $s-x$((2*n)).$f $s-x$((2*n))-MATTE.$f --only wE64,wN64,wL1,wL5)
