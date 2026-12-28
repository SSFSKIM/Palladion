#!/bin/bash
# cs-packex.sh TREE OUT: packages of the examples without a clear solid, by the tree's own Python and pld-ir
T=$1 O=$2; mkdir -p $O; cd $T
one() {
  n=$1
  (cd examples/$n && PYTHONPATH=$T/python PALLADION_PLD_IR=$T/build/release/cpp/ir/pld-ir timeout 300 $T/tools/env python3 -B -c "
import sys, runpy
sys.path.insert(0, '.')
import palladion
def run(scene, *a, **k):
    open('$O/$n.wire','wb').write(scene.to_wire(for_build=True)); raise SystemExit(0)
palladion.run = run
sys.argv = ['scene.py']
runpy.run_path('scene.py', run_name='__main__')" > $O/$n.log 2>&1); build/release/cpp/ir/pld-ir build $O/$n.wire -o $O/$n.pldn >> $O/$n.log 2>&1
  [ -s $O/$n.pldn ] && echo "$n $(stat -c %s $O/$n.pldn)" || echo "$n: $(tail -1 $O/$n.log | cut -c1-160)"
}
export -f one; export T O
printf '%s\n' ${SCENES:-gearbox classroom diorama street_lamps noon church_window found growth relief expr_surface disc_method plate open_sea caught_star ripple walking_skeleton print circle_area camera_pixels shear} | xargs -P ${P:-6} -I{} bash -c 'one {}'
