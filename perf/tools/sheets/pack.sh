rm -rf b w; mkdir -p b w
for x in curtain curtain:0 curtain:near curtain:far curtain:nearm curtain:farm card card:near card:far mirror mirror:near petals petals:0 petals:near petals:far petals:nearm shade shade:0 shade:near shade:far tree tree:0 tree:near tree:far front fade linen linen:0; do n=${x%%:*}; v=; [ "$x" = "$n" ] || v=${x#*:}
 d=1 s=1 t=1; case $v in near) d=.4;; far) d=2.6;; nearm) d=.4 s=40;; farm) d=2.6 s=40;; 0) t=0;; esac
 o=$n${v:+-$v}; mkdir -p w/$o; (DIST=$d SPIN=$s THROUGH=$t tools/env python3 perf/tools/sheets/scenes.py $n w/$o > /dev/null && tools/env $1 build w/$o/$n.pldn -o b/$o.pldn > w/$o.log 2>&1 || { echo "$o failed"; tail -c 500 w/$o.log; }) & while [ $(jobs -r | wc -l) -ge 8 ]; do sleep .2; done
done; wait; ls -la b
for n in plain desk poly gap; do mkdir -p w/$n; tools/env python3 perf/tools/sheets/plain.py $n w/$n && tools/env $1 build w/$n/$n.pldn -o b/$n.pldn > w/$n.log 2>&1 || { echo "$n failed"; tail -c 600 w/$n.log; }; done
for n in gearbox classroom street_lamps; do mkdir -p w/$n; tools/env python3 -c "
import sys, runpy; sys.path[:0]=['python']; import palladion
palladion.run=lambda s,*a,**k: s.write_wire('w/$n/$n.pldn')
runpy.run_path('examples/$n/scene.py', run_name='__main__')" > w/$n.log 2>&1 && tools/env $1 build w/$n/$n.pldn -o b/$n.pldn >> w/$n.log 2>&1 || { echo "$n failed"; tail -c 600 w/$n.log; }; done
