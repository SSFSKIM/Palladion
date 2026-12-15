#!/usr/bin/env bash
# gpu_quiet.sh's script test (the n4-expr timed modes' GPU-quiet guard), with stubs for ioreg, ps and mark.sh: refused
# before on a foreign palladiond, another Palladion binary and utilization over 5%; refused after on a foreign
# palladiond or another binary, with the artifacts marked refused; quiet with the job's own daemon excluded, a high
# after-read utilization and a changed client set (logged, not refused).
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
guard=$here/gpu_quiet.sh
t=$(mktemp -d "${TMPDIR:-/tmp}/pld-gpu-quiet-test.XXXXXX")
trap 'rm -rf "$t"' EXIT
fail() { echo "gpu_quiet_test: FAIL: $*" >&2; exit 1; }
# The stubs read $t/procs ("pid comm" lines), $t/util and $t/clients ("pid name" lines).
cat > "$t/ps" <<'S'
#!/usr/bin/env bash
cat "$GQ_T/procs"
S
cat > "$t/ioreg" <<'S'
#!/usr/bin/env bash
if [[ " $* " == *" -l "* ]]; then
  while read -r pid name; do echo "    | \"IOUserClientCreator\" = \"pid $pid, $name\""; done < "$GQ_T/clients"
else
  echo "  | \"PerformanceStatistics\" = {\"Device Utilization %\"=$(cat "$GQ_T/util"),\"In use system memory\"=1}"
fi
S
printf '#!/usr/bin/env bash\necho "mark stub"\n' > "$t/mark"
chmod +x "$t/ps" "$t/ioreg" "$t/mark"
export GQ_T=$t GQ_PS=$t/ps GQ_IOREG=$t/ioreg GQ_MARK=$t/mark
quiet_world() {
  printf '1 /sbin/launchd\n200 /usr/bin/bash\n300 /opt/palladion/bin/palladiond\n' > "$t/procs"
  echo 2 > "$t/util"
  printf '100 WindowServer\n101 replayd\n' > "$t/clients"
}
# run <phase> <expect rc> <expect text> [args...]
run() {
  local phase=$1 want=$2 text=$3
  shift 3
  local out rc=0
  out=$("$guard" "$phase" "$t/state" "$@" 2>&1) || rc=$?
  [[ $rc == "$want" ]] || fail "$phase: exit $rc, wanted $want: $out"
  [[ -z $text || $out == *"$text"* ]] || fail "$phase: no \"$text\" in: $out"
  [[ $out == *"mark mark stub"* ]] || fail "$phase: mark.sh's line not logged: $out"
}

# Quiet: the job's own daemon (pid 300) excluded; then after, a high utilization and a changed client set pass, logged.
quiet_world
run before 0 "gpu_quiet before: quiet" 300
echo 90 > "$t/util"
printf '100 WindowServer\n102 Safari\n' > "$t/clients"
run after 0 "started during the run: 102 Safari; ended: 101 replayd" --artifacts "$t/art" 300
[[ ! -e $t/art/REFUSED ]] || fail "a quiet after read marked the artifacts refused"

# Refused before: a foreign palladiond, another Palladion binary, utilization over 5%.
quiet_world
run before 75 "refused: a palladiond is alive (pid 300)"
quiet_world
echo "400 /x/build/release/bin/pld-exprnodes-check" >> "$t/procs"
run before 75 "refused: a Palladion binary is alive: pld-exprnodes-check (pid 400)" 300
quiet_world
echo "401 /x/bin/graph-check" >> "$t/procs"
run before 75 "refused: a Palladion binary is alive: graph-check (pid 401)" 300
quiet_world
echo 6 > "$t/util"
run before 75 "refused: the GPU is 6% utilized" 300
quiet_world
echo 5 > "$t/util"
run before 0 "quiet" 300

# Refused after (the artifacts marked refused): a foreign palladiond, another binary.
for extra in "500 /usr/local/bin/palladiond" "501 /x/pld_overlay2d_test"; do
  quiet_world
  run before 0 "quiet" 300
  rm -rf "$t/art"
  echo "$extra" >> "$t/procs"
  run after 75 "refused: a" --artifacts "$t/art" 300
  [[ -f $t/art/REFUSED ]] || fail "after: the artifacts were not marked refused for $extra"
  grep -q "the sitting is refused" "$t/art/REFUSED" || fail "after: REFUSED does not say why"
  grep -q "pid ${extra%% *}" "$t/art/REFUSED" || fail "after: REFUSED does not name pid ${extra%% *}"
done

# No ioreg: refused by name (the guard cannot read the GPU).
GQ_IOREG=$t/no-ioreg run before 75 "refused: no $t/no-ioreg" 300
echo "gpu_quiet_test: all cases passed"
