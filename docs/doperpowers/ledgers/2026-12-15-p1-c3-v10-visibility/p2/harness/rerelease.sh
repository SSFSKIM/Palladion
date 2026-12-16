#!/usr/bin/env bash
# Re-records the oracle picks' and the control's release boxes with no watched updater (the SDK spelling has none),
# then reruns the control and every admit shard.
W="$HOME/c1/c3-v10-admit"; C="$HOME/c1/v10-admit"; H="$W/harness"
rec() {  # picks cases.jsonl release.jsonl outdir
  cd "$C" && ADMIT_NO_WATCH=1 ADMIT_ROOT="$C" python3 "$H/oracle_cases.py" "$1" "$2"
  cd "$(dirname "$3")" && env -i HOME="$HOME" PATH=/usr/bin:/bin PYTHONHASHSEED=0 ORACLE_DIR="$C/tests/parity/oracle" \
    "$HOME/c1/c3-v10-suspension/env/bin/python" -I "$H/release_geo.py" --cases "$2" --out "$3" --workers 4
  rm -rf "$4"; python3 "$H/split_release.py" "$3" "$4"
}
rec "$W/control/picks.txt" "$W/control/cases.jsonl" "$W/control/release.jsonl" "$W/control/release"
rec "$W/pick/oracle_picks.txt" "$W/pick/oracle_cases.jsonl" "$W/pick/oracle_release.jsonl" "$W/oracle_release"
cd "$C"; rm -f "$W/control/out.jsonl"*; python3 "$H/admit.py" "$W/control/jobs.jsonl" "$W/control/out.jsonl"
date -u +%FT%TZ > "$W/control/rerelease.done"
