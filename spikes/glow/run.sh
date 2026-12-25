#!/bin/bash
# Copies the study to palladion-eng6 and runs one of its scripts there (setup.sh once before): run.sh [-b] <script.py> <args>
set -e
cd "$(dirname "$0")"
HOST=${GLOW_HOST:-palladion-eng4}
rsync -q -a --exclude "*.so" -e "ssh -o ConnectTimeout=180" ./*.py ./*.cpp $HOST:3d-glow/code/
ssh -o ConnectTimeout=180 $HOST "cd 3d-glow/code && mkdir -p ../out && nice -n 5 ../venv/bin/python -u $*"
