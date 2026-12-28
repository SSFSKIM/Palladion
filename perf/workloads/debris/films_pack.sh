# the packages of the row, into build/n3pack
set -e
O=$PWD/build/n3pack; mkdir -p $O
W=perf/c11/unseen/1/orbits
build() { python3 $1 --build --rehearse --out $O/$2.out > $O/$2.log 2>&1 || python3 $1 --build --out $O/$2.out > $O/$2.log 2>&1 || { tail -15 $O/$2.log; return 0; }; find $O/$2.out -name '*.pldn' | while read p; do echo $2 $(basename $p) $(stat -c %s $p); done; }
sed 's/"#ffd666", "#8df0b5"/"#ffe066", "#8df0b5"/' $W/scene.py > $W/n3_edit.py; cmp -s $W/scene.py $W/n3_edit.py && exit 1
sed 's/"key": ((-4.8, -3.0, 4.8), (3.2, 3.2), 1050/"key": ((-4.8, -3.0, 4.8), (3.2, 3.2), 900/' examples/gearbox/scene.py > examples/gearbox/n3_edit.py
build $W/scene.py orbits & build $W/n3_edit.py orbits_edit & build $W/changed.py orbits_changed & build examples/gearbox/scene.py gearbox & build examples/gearbox/n3_edit.py gearbox_edit & build examples/classroom/scene.py classroom & build films/unit_circle/film.py unit_circle & build perf/c11/wide/1/buildings_and_cities/scene.py buildings &
wait
rm $W/n3_edit.py examples/gearbox/n3_edit.py
find $O -name '*.film.json' | head
