#!/bin/bash
# In a pool job of the measuring branch: its build, the packages of every film, and the shaders' texts of the base.
set -uo pipefail
bash relaxed-pool.sh 32 none || exit 1
JOBS=10 python3 relaxed-packages.py relaxed.out/packages > relaxed.out/packages.log 2>&1; rc=$?; tail -30 relaxed.out/packages.log
rm -rf relaxed.out/packages/cache relaxed.out/packages/*.d; (cd relaxed.out/packages && sha256sum *.pldn > ../packages.sha256); du -sh relaxed.out/packages
exit $rc
