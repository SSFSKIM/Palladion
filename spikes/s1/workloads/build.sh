#!/usr/bin/env bash
# Rebuilds every S1 workload and fixture in ../data, then checks them with both reference readers.
set -euo pipefail
cd "$(dirname "$0")"
command -v typst >/dev/null || { echo "typst CLI 0.15.1 required (brew install typst)" >&2; exit 1; }
./sources/fetch.sh
cargo run --release -- all
python3 -I tools/check_pdl.py
c++ -std=c++17 -O2 -o target/check_pdl tools/check_pdl.cpp
./target/check_pdl ../data/*.pdl
