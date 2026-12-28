# One value edited in gearbox, preview, at 1080p and 4K: driver allocations of every kind between the pictures, and their time.
eval "$(tools/env --print 2>/dev/null)"; O=$PWD/n2o; mkdir -p $O; P=$PWD/n2p/edits; export PALLADION_GPU_NO_VALIDATION=1 PALLADION_SHADERC=$PWD/n2b-pool/pld-shaderc; chmod +x n2b*/*
nvidia-smi --query-gpu=name,driver_version --format=csv,noheader
for a in ${ARMS:-pool: off:0 pool: off:0}; do v=${a#*:}; unset PALLADION_GPU_POOL_PRODUCTS; [ -n "$v" ] && export PALLADION_GPU_POOL_PRODUCTS=$v
 B=$PWD/n2b-pool; X=$(mktemp -d); chmod 700 $X; export PALLADION_DAEMON=$B/palladiond PALLADION_RUNTIME_DIR=$X PALLADION_PRODUCT_FIGURES=$X/figs
 $B/palladion daemon start --wait 60 > /dev/null 2>&1
 for z in 1920x1080 3840x2160; do for i in p p p 0 1 2 3 4 5 6 7 0 3 6; do [ $i = p ] && f=gearbox.plain.0 || f=gearbox.value.$i
  t=$(date +%s%N); $B/palladion frame $P/$f.pldn --preset preview --size $z --frame 240 --png $X/p.png --no-cache > $X/said 2>&1 || { echo FAILED; tail -2 $X/said; }; e=$((($(date +%s%N)-t)/1000)); sleep .3
  echo "${a%:*} $z $f us $e $(tail -1 $X/figs | awk -F, '{print "buffers",$2,"textures",$3,"kinds-all",$17,"held",int($6/1048576),"kept",int($7/1048576)}')"; done; done
 $B/palladion daemon stop > /dev/null 2>&1; rm -rf $X; done | tee $O/edits.txt
