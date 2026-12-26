#!/bin/bash
# Same sandbox as try.sh, separate files, cache and output.
set -e
cd "$(dirname "$0")"
ssh palladion-eng3 'mkdir -p ~/p3/maps/out; test -f ~/p3/maps/vk.so || cp ~/p3/smoke/vk.so ~/p3/maps/'
rsync -a maps.py maps.slang ring.py look.slang smoke.py card.py view.py palladion-eng3:p3/maps/
ssh palladion-eng3 "cd ~/p3/maps; . ~/p3/env.sh; export P3_CACHE=~/p3/maps/cache LP_NUM_THREADS=6 OPENBLAS_NUM_THREADS=1; timeout $1 python -u ${*:2} 2>&1 | grep -v 'warning\|^ *|\|^ *-->\|^---\|^[0-9 ]*|' | tail -40"
