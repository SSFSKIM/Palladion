#!/bin/bash
# cpuenv.sh <command...>: with the study's Python, on the processor
cd ~/mc; . ~/pbw/venv/bin/activate; export PBW=$HOME/mc PYTHONPATH=$HOME/mc/site:$HOME/things/site PYTHONDONTWRITEBYTECODE=1 NUMBA_CACHE_DIR=$HOME/mc/numba OPENBLAS_NUM_THREADS=2 NUMBA_NUM_THREADS=2
exec nice -n 5 "$@"
