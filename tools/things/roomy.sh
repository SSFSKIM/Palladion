for k in $(seq 60); do [ $(nvidia-smi --query-gpu=memory.free --format=csv,noheader,nounits | head -1) -gt 18432 ] && break; [ $k = 60 ] && { echo "no room on the card for three minutes"; exit 75; }; sleep 3; done
cd ~/pbw && . venv/bin/activate && export PYTHONPATH=~/things/site PYTHONDONTWRITEBYTECODE=1 NUMBA_CACHE_DIR=~/things/numba && exec "$@"
