# wheel.sh DEGREES...: the polished wheel by the form that is proposed: poses 5.6 degrees apart at most, and the light of the instant
cd ~/c1/scratch-3d-rays-git; eval "$(tools/env --print)"; E=~/3d-rays
export VK_DRIVER_FILES=$PALLADION_LAVAPIPE_ICD PALLADION_GPU_ADAPTER=llvmpipe SLANGC=slangc SHADERS=$E/b/spikes STRUCTURES=8 INSTEAD=1 RELIGHT=5 MOVING=1
P="env -u PYTHONPATH $E/venv/bin/python"; R=$E/b/pld-rays
for d in "$@"; do f=spin$d.12; O=$E/out/$f.1920; export TILES=$O.all
  for m in 64 256; do MOST=$m nice -n 5 $R $E/moments/$f 1920 1080 $O look:oW$m,1,64,0,4,poses65+ > $E/out/$f.wheel.log 2>&1 || tail -n 2 $E/out/$f.wheel.log; done
  (cd spikes/3d-rays; $P look.py --only 8v,8,oW64,oW256 $f; $P seen.py --only 8v,oW64,oW256 $f 2>&1 | grep -v "WARN\|atplotlib")
done
