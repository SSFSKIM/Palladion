#!/bin/bash
# times.sh CASES FORMS: on palladion-l4, the timed rows under the measuring lock; everything else is made ready before the lock is taken
cd "$(dirname "$0")"; mkdir -p cases truth out; ./build.sh >/dev/null; [ count -nt truth.cpp ] || g++ -std=c++20 -O3 -march=native -ffast-math -pthread truth.cpp -o count; V=$(ls -d ~/.local/share/palladion-deps/linux-x86_64/pkgs/venv-*/ | head -1)
for n in ${1//,/ }; do [ cases/$n.case -nt cases.py ] || $V/bin/python3 cases.py cases $n; [ truth/$n.n4 -nt cases/$n.case ] || ./count cases/$n.case truth/$n.n4 4 1 strict none; done
[ "$3" = untimed ] && ~/bin/l4-run --name "C12-lines-3d: times, untimed" --limit 2 --cores 2 --gb 3 --gpu -- $V/bin/python3 run.py times $1 $2 || flock -w 20000 ~/locks/measure $V/bin/python3 run.py times $1 $2; echo finished
