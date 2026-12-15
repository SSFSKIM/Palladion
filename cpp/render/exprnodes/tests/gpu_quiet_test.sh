#!/usr/bin/env bash
# gpu_quiet.sh's script test (the n4-expr timed modes' GPU-quiet guard, N3's settled rule text), with stubs for ioreg,
# ps and mark.sh: one case each for R1 before (75), R1 after (1, REFUSED written), R2 before, R2 after and R3 before;
# R3 the median of five samples (a stale first sample passes; a median over 5 refuses), R1 and R2 read after them;
# a pass, quiet with the job's own daemon present, a high AFTER utilization and a changed client set (logged only); R2
# by build tree and by basename, never argv; the job's own ancestors and descendants excluded.
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
guard=$here/gpu_quiet.sh
t=$(mktemp -d "${TMPDIR:-/tmp}/pld-gpu-quiet-test.XXXXXX")
trap 'rm -rf "$t"' EXIT
fail() { echo "gpu_quiet_test: FAIL: $*" >&2; exit 1; }
# The stubs read $t/procs ("pid ppid comm" lines), $t/util and $t/clients ("pid name" lines).
cat > "$t/ps" <<'S'
#!/usr/bin/env bash
cat "$GQ_T/procs"
S
cat > "$t/ioreg" <<'S'
#!/usr/bin/env bash
if [[ " $* " == *" -l "* ]]; then
  while read -r pid name; do echo "    | \"IOUserClientCreator\" = \"pid $pid, $name\""; done < "$GQ_T/clients"
else
  # $GQ_T/util: one value a line, each read taking the first while more than one is left (a sequence of samples).
  echo read >> "$GQ_T/reads"
  v=$(head -1 "$GQ_T/util")
  if (( $(wc -l < "$GQ_T/util") > 1 )); then tail -n +2 "$GQ_T/util" > "$GQ_T/util.rest" && mv "$GQ_T/util.rest" "$GQ_T/util"; fi
  echo "  | \"PerformanceStatistics\" = {\"Device Utilization %\"=$v,\"In use system memory\"=1}"
fi
S
printf '#!/usr/bin/env bash\necho "mark stub"\n' > "$t/mark"
chmod +x "$t/ps" "$t/ioreg" "$t/mark"
# The job is pid 200 (its child 210 a Palladion binary of its own); the job's own daemon is 300.
export GQ_T=$t GQ_PS=$t/ps GQ_IOREG=$t/ioreg GQ_MARK=$t/mark GQ_JOB=200 GQ_SAMPLE_GAP=0
quiet_world() {
  printf '%s\n' "1 0 /sbin/launchd" "200 1 /bin/bash" "210 200 /x/build/release/bin/pld-exprnodes-check" \
    "300 1 /x/build/release/bin/palladiond" "400 1 /usr/bin/python3" > "$t/procs"
  echo 2 > "$t/util"
  printf '100 WindowServer\n101 replayd\n' > "$t/clients"
}
# run <phase> <expect rc> <expect text> [args...]
run() {
  local phase=$1 want=$2 text=$3
  shift 3
  local rc=0
  out=$("$guard" "$phase" "$t/state" "$@" 2>&1) || rc=$?
  [[ $rc == "$want" ]] || fail "$phase: exit $rc, wanted $want: $out"
  [[ -z $text || $out == *"$text"* ]] || fail "$phase: no \"$text\" in: $out"
  [[ $out == *"gpu-quiet $phase: mark mark stub"* ]] || fail "$phase: mark.sh's line not logged: $out"
}

# Pass: the own daemon present, the job's descendant 210 not counted (ps is asked for comm, the executable, never argv:
# 400, a python running a build tree's script, is its interpreter); AFTER, a
# high utilization and a changed client set are logged and never refuse.
quiet_world
run before 0 "gpu-quiet before: quiet" --own-daemon 300
[[ $out == *"palladiond pid 300 (/x/build/release/bin/palladiond): the job's own"* ]] || fail "own daemon not logged: $out"
[[ $out == *"Palladion binary pid 210 (/x/build/release/bin/pld-exprnodes-check): the job's own"* ]] || fail "descendant: $out"
[[ $out != *"pid 400"* ]] || fail "a non-Palladion executable was counted: $out"
echo 90 > "$t/util"
printf '100 WindowServer\n102 Safari\n' > "$t/clients"
run after 0 "gpu-quiet after: quiet" --own-daemon 300 --artifacts "$t/art"
[[ $out == *"gpu-quiet after: GPU client added since before: pid 102 Safari"* ]] || fail "added client not logged: $out"
[[ $out == *"gpu-quiet after: GPU client removed since before: pid 101 replayd"* ]] || fail "removed client not logged: $out"
[[ $out == *"gpu-quiet after: Device Utilization % sample 1 of 1: 90"* ]] || fail "after utilization not logged: $out"
[[ ! -e $t/art/REFUSED ]] || fail "a quiet AFTER read marked the artifacts refused"

# R1 before: a palladiond not the job's own (checked before R2).
quiet_world
echo "500 1 /y/palladiond" >> "$t/procs"
echo "501 1 /y/graph-check" >> "$t/procs"
run before 75 "refused: gpu-quiet before: R1: a palladiond that is not the job's own, pid 500 (/y/palladiond)" --own-daemon 300
r1=${out%%R2:*}
[[ $r1 == *"R1:"* ]] || fail "R1 is not reported before R2: $out"
# R2 before: by basename, and by build tree.
quiet_world
echo "501 1 /y/graph-check" >> "$t/procs"
run before 75 "refused: gpu-quiet before: R2: a Palladion binary is alive, pid 501 (/y/graph-check)" --own-daemon 300
quiet_world
echo "502 1 /z/build/sanitize/cpp/render/expr/expr_tests" >> "$t/procs"
run before 75 "refused: gpu-quiet before: R2: a Palladion binary is alive, pid 502" --own-daemon 300
# R3 before: utilization above 5 (5 passes).
quiet_world
echo 6 > "$t/util"
run before 75 "refused: gpu-quiet before: R3: the GPU is 6% utilized (the median of 5 samples), above 5" --own-daemon 300
quiet_world
echo 5 > "$t/util"
run before 0 "quiet" --own-daemon 300
# R3 is the median of five samples: a stale first sample (C11's idle mini: 71, then 0) passes, every sample logged;
# a median over 5 refuses though two samples are idle.
quiet_world
printf '71\n0\n0\n0\n0\n' > "$t/util"
run before 0 "gpu-quiet before: quiet" --own-daemon 300
[[ $out == *"sample 1 of 5: 71"*"sample 5 of 5: 0"*"median of 5 reported samples: 0"* ]] || fail "samples not logged: $out"
quiet_world
printf '0\n9\n0\n7\n40\n' > "$t/util"
run before 75 "refused: gpu-quiet before: R3: the GPU is 7% utilized (the median of 5 samples), above 5" --own-daemon 300
# R1 and R2 are read at the end of the sampling: the process table is read after the last sample.
quiet_world
rm -f "$t/reads"
cat > "$t/ps" <<'S'
#!/usr/bin/env bash
# Read before the fifth sample: a foreign daemon appears, which R1 refuses.
(( $(cat "$GQ_T/reads" 2> /dev/null | wc -l) >= 5 )) || echo "999 1 /early/palladiond"
cat "$GQ_T/procs"
S
run before 0 "gpu-quiet before: quiet" --own-daemon 300
printf '#!/usr/bin/env bash\ncat "$GQ_T/procs"\n' > "$t/ps"

# R1 after and R2 after: exit 1, the refusal line written to REFUSED.
for extra in "R1|600 1 /usr/local/bin/palladiond" "R2|601 1 /w/pld_overlay2d_test"; do
  rule=${extra%%|*} line=${extra#*|}
  quiet_world
  run before 0 "quiet" --own-daemon 300
  rm -rf "$t/art"
  echo "$line" >> "$t/procs"
  run after 1 "refused: gpu-quiet after: $rule:" --own-daemon 300 --artifacts "$t/art"
  [[ -f $t/art/REFUSED ]] || fail "$rule after: the artifacts were not marked refused"
  grep -q "^refused: gpu-quiet after: $rule: .*pid ${line%% *} " "$t/art/REFUSED" || fail "$rule after: REFUSED: $(cat "$t/art/REFUSED")"
done
echo "gpu_quiet_test: all cases passed"
