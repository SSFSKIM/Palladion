D=$HOME/c1/things-52b; eval "$($D/tools/env --print)"; cd ~/mc/script; export PYTHONDONTWRITEBYTECODE=1 PALLADION_CACHE_DIR=$HOME/mc/script/cache OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1
python3 try.py $1 2>&1 | tail -45
