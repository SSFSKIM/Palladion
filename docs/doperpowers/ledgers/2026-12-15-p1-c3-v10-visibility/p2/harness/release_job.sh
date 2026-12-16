#!/usr/bin/env bash
W="$HOME/c1/c3-v10-admit"; C="$HOME/c1/v10-admit"
cd "$W/pick"
env -i HOME="$HOME" PATH=/usr/bin:/bin PYTHONHASHSEED=0 ORACLE_DIR="$C/tests/parity/oracle" \
  "$HOME/c1/c3-v10-suspension/env/bin/python" -I "$W/harness/release_geo.py" --cases "$W/pick/oracle_cases.jsonl" \
  --out "$W/pick/oracle_release.jsonl" --workers 4
python3 "$W/harness/split_release.py" "$W/pick/oracle_release.jsonl" "$W/oracle_release"
date -u +%FT%TZ > "$W/pick/release.done"
