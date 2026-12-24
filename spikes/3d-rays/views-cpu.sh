# views-cpu.sh FRAME...: is a second view needed when edges are right? Every tile looked up, on the software driver
cd ~/c1/scratch-3d-rays-git; eval "$(tools/env --print)"; export VK_DRIVER_FILES=$PALLADION_LAVAPIPE_ICD PALLADION_GPU_ADAPTER=llvmpipe
P="env -u PYTHONPATH $HOME/3d-rays/venv/bin/python"
for f in "$@"; do
  O=~/3d-rays/out/$f.1920
  $P -c "import numpy as np; y,x=np.mgrid[0:68,0:120]; (x.ravel()|y.ravel()<<16).astype(np.uint32).tofile('$O.all')"
  rm -f $O.w*.f32
  STRUCTURES=8 TILES=$O.all nice -n 5 bash ~/3d-rays/run.sh ~/3d-rays/moments/$f 1920 1080 $O ${ARMS:-look:wa64,2,64,64,0,line look:wb64,1,64,64,0,line look:wc64,1,64,64,4,line look:wd64,1,64,0,4,line look:wa4,2,4,4,0,line look:wc4,1,4,4,4,line look:wc64t,1,64,64,4,three look:wc64e,1,64,64,4,exact look:wc4e,1,4,4,4,exact look:wa64e,2,64,64,0,exact} > ~/3d-rays/out/$f.views.log 2>&1 || tail -3 ~/3d-rays/out/$f.views.log
  (cd spikes/3d-rays; $P look.py --only ${ONLY:-8v,1v,wa64,wb64,wc64,wd64,wa4,wc4,wc64t,wc64e,wc4e,wa64e} $f)
done
