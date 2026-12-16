#!/usr/bin/env bash
# gpu_quiet.sh's script test (the n4-expr timed modes' GPU-quiet guard, N3's settled rule text), with stubs for ioreg,
# ps, lsof, mark.sh and (Linux) nvidia-smi and /proc: one case each for R1 before (75), R1 after (1, REFUSED written),
# R2 before, R2 after and R3 before; a pass, quiet with the job's own daemon present (never R2 on its palladion
# prefix), a high AFTER utilization and a changed client set (logged only); R2 by basename and by a build tree whose
# CMakeCache names Palladion, never argv, another project's tree not counted; the executable from lsof where comm is
# relative or parenthesized; a process table without the script's pid refused as R1; R3 the median of five samples,
# each the largest over every accelerator, a stale first sample passing, no utilization refused, R1 and R2 read after
# the sampling; Linux's R3 from nvidia-smi's app list; an executable scan that failed refused as R1 (one that omits a
# process is no failure); a REFUSED that will not write removing the artifacts.
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
guard=$here/gpu_quiet.sh
t=$(mktemp -d "${TMPDIR:-/tmp}/pld-gpu-quiet-test.XXXXXX")
trap 'rm -rf "$t"' EXIT
fail() { echo "gpu_quiet_test: FAIL: $*" >&2; exit 1; }
# The stubs read $t/procs ("pid ppid comm" lines; the script's own line added unless $t/noself), $t/exes (lsof's "pid
# executable" lines), $t/util (a line a sample, one value an accelerator; each read takes the first line while more
# than one is left, "none" reporting no utilization), $t/clients ("pid name" lines), $t/apps (nvidia-smi's lines, or
# "fail").
cat > "$t/ps" <<'S'
#!/usr/bin/env bash
# The CPU-share read (`-axo %cpu=,comm=`): $GQ_T/media's "cpu comm" lines, none where it is absent.
[[ " $* " == *"%cpu"* ]] && { cat "$GQ_T/media" 2> /dev/null; exit 0; }
[[ -e $GQ_T/noself ]] || echo "$PPID 200 /bin/bash"
# With $GQ_T/order set, read before the fifth sample: a foreign daemon appears, which R1 refuses.
[[ -e $GQ_T/order ]] && { (( $(cat "$GQ_T/reads" 2> /dev/null | wc -l) >= 5 )) || echo "999 1 /early/palladiond"; }
true
cat "$GQ_T/procs"
S
cat > "$t/lsof" <<'S'
#!/usr/bin/env bash
# $GQ_T/lsof_empty: a scan that gives no records (exit 1). Else the script's own record, then $GQ_T/exes's.
[[ -e $GQ_T/lsof_empty ]] && exit 1
printf 'p%s\nftxt\nn/bin/bash\n' "$PPID"
while read -r pid exe; do printf 'p%s\nftxt\nn%s\nftxt\nn/usr/lib/dyld\n' "$pid" "$exe"; done < "$GQ_T/exes"
S
cat > "$t/ioreg" <<'S'
#!/usr/bin/env bash
if [[ " $* " == *" -l "* ]]; then
  while read -r pid name; do echo "    | \"IOUserClientCreator\" = \"pid $pid, $name\""; done < "$GQ_T/clients"
else
  echo read >> "$GQ_T/reads"
  v=$(head -1 "$GQ_T/util")
  if (( $(wc -l < "$GQ_T/util") > 1 )); then tail -n +2 "$GQ_T/util" > "$GQ_T/util.rest" && mv "$GQ_T/util.rest" "$GQ_T/util"; fi
  [[ $v == none ]] && { echo '  | "PerformanceStatistics" = {"In use system memory"=1}'; exit 0; }
  for x in $v; do echo "  | \"PerformanceStatistics\" = {\"Device Utilization %\"=$x,\"In use system memory\"=1}"; done
fi
S
cat > "$t/nvsmi" <<'S'
#!/usr/bin/env bash
[[ $(cat "$GQ_T/apps") == fail ]] && exit 9
cat "$GQ_T/apps"
S
# Linux's /proc/<pid>/exe: the comm of the table, or lsof's line where one names the pid.
cat > "$t/exe" <<'S'
#!/usr/bin/env bash
awk -v q="$1" '$1 == q { print $2; exit }' "$GQ_T/exes"
S
printf '#!/usr/bin/env bash\necho "mark stub"\n' > "$t/mark"
chmod +x "$t/ps" "$t/lsof" "$t/ioreg" "$t/nvsmi" "$t/exe" "$t/mark"
# A Palladion build tree, and another project's.
mkdir -p "$t/pal/build/sanitize/cpp/render/expr" "$t/dep/build/release/bin"
echo "CMAKE_PROJECT_NAME:STATIC=Palladion" > "$t/pal/build/sanitize/CMakeCache.txt"
echo "CMAKE_PROJECT_NAME:STATIC=blake3" > "$t/dep/build/release/CMakeCache.txt"
# The job is pid 200 (its child 210 a Palladion binary of its own); the job's own daemon is 300.
export GQ_T=$t GQ_PS=$t/ps GQ_LSOF=$t/lsof GQ_IOREG=$t/ioreg GQ_NVSMI=$t/nvsmi GQ_EXE=$t/exe GQ_MARK=$t/mark GQ_JOB=200 \
  GQ_SAMPLE_GAP=0 GQ_OS=Darwin GQ_NVDEV=$t/nvidia0
quiet_world() {
  printf '%s\n' "1 0 /sbin/launchd" "200 1 /bin/bash" "210 200 /x/build/release/bin/pld-exprnodes-check" \
    "300 1 /x/build/release/bin/palladiond" "400 1 /usr/bin/python3" > "$t/procs"
  : > "$t/exes"
  rm -f "$t/reads" "$t/noself" "$t/nvidia0" "$t/order" "$t/lsof_empty" "$t/media"
  echo 2 > "$t/util"
  printf '100 WindowServer\n101 replayd\n' > "$t/clients"
  : > "$t/apps"
}
# run <phase> <expect rc> <expect text> [args...]
run() {
  local phase=$1 want=$2 text=$3
  shift 3
  local rc=0
  rm -f "$t/reads"
  out=$("$guard" "$phase" "$t/state" "$@" 2>&1) || rc=$?
  [[ $rc == "$want" ]] || fail "$phase: exit $rc, wanted $want: $out"
  [[ -z $text || $out == *"$text"* ]] || fail "$phase: no \"$text\" in: $out"
  [[ $out == *"gpu-quiet $phase: mark mark stub"* ]] || fail "$phase: mark.sh's line not logged: $out"
}

# Pass: the own daemon present and never R2 on its palladion prefix, the job's descendant 210 not counted (ps is
# asked for comm, the executable, never argv: 400, a python running a build tree's script, is its interpreter); AFTER,
# a high utilization and a changed client set are logged and never refuse.
quiet_world
run before 0 "gpu-quiet before: quiet" --own-daemon 300
[[ $out == *"palladiond pid 300 (/x/build/release/bin/palladiond): the job's own"* ]] || fail "own daemon not logged: $out"
[[ $out != *"Palladion binary pid 300"* ]] || fail "the own daemon was judged by R2: $out"
[[ $out == *"Palladion binary pid 210 (/x/build/release/bin/pld-exprnodes-check): the job's own"* ]] || fail "descendant: $out"
[[ $out != *"pid 400"* ]] || fail "a non-Palladion executable was counted: $out"
echo 90 > "$t/util"
printf '100 WindowServer\n102 Safari\n' > "$t/clients"
run after 0 "gpu-quiet after: quiet" --own-daemon 300 --artifacts "$t/art"
[[ $out == *"gpu-quiet after: GPU client added since before: pid 102 Safari"* ]] || fail "added client not logged: $out"
[[ $out == *"gpu-quiet after: GPU client removed since before: pid 101 replayd"* ]] || fail "removed client not logged: $out"
[[ $out == *"gpu-quiet after: Device Utilization % sample 1 of 1: 90"* ]] || fail "after utilization not logged: $out"
[[ ! -e $t/art/REFUSED ]] || fail "a quiet AFTER read marked the artifacts refused"

# M1: mediaanalysisd's CPU share, summed over its processes, logged in both reads, never refusing; none running is 0.0.
quiet_world
run before 0 "gpu-quiet before: mediaanalysisd cpu 0.0 %" --own-daemon 300
printf '%s\n' "12.5 /System/Library/PrivateFrameworks/MediaAnalysis.framework/Versions/A/mediaanalysisd" \
  "3.0 mediaanalysisd" "40.0 /usr/libexec/photoanalysisd" > "$t/media"
run before 0 "gpu-quiet before: mediaanalysisd cpu 15.5 %" --own-daemon 300
[[ $out == *"gpu-quiet before: quiet"* ]] || fail "a busy mediaanalysisd refused: $out"
run after 0 "gpu-quiet after: mediaanalysisd cpu 15.5 %" --own-daemon 300

# R1 before: a palladiond not the job's own (checked before R2), judged by R1 alone.
quiet_world
echo "500 1 /y/palladiond" >> "$t/procs"
echo "501 1 /y/graph-check" >> "$t/procs"
run before 75 "refused: gpu-quiet before: R1: a palladiond that is not the job's own, pid 500 (/y/palladiond)" --own-daemon 300
r1=${out%%R2:*}
[[ $r1 == *"R1:"* ]] || fail "R1 is not reported before R2: $out"
[[ $out != *"R2: a Palladion binary is alive, pid 500"* ]] || fail "a palladiond was judged by R2: $out"
# A process table that does not hold the script's own pid did not read.
quiet_world
: > "$t/noself"
run before 75 "refused: gpu-quiet before: R1: the process table did not read" --own-daemon 300
# R2 before: by basename; by a build tree whose CMakeCache names Palladion; not another project's tree, nor a tree
# without a CMakeCache.
quiet_world
echo "501 1 /y/graph-check" >> "$t/procs"
run before 75 "refused: gpu-quiet before: R2: a Palladion binary is alive, pid 501 (/y/graph-check)" --own-daemon 300
quiet_world
echo "502 1 $t/pal/build/sanitize/cpp/render/expr/expr_tests" >> "$t/procs"
run before 75 "refused: gpu-quiet before: R2: a Palladion binary is alive, pid 502" --own-daemon 300
quiet_world
echo "503 1 $t/dep/build/release/bin/b3sum" >> "$t/procs"
echo "504 1 /nowhere/build/release/bin/tool" >> "$t/procs"
run before 0 "gpu-quiet before: quiet" --own-daemon 300
[[ $out != *"pid 503"* && $out != *"pid 504"* ]] || fail "a tree not Palladion's was counted: $out"
# The executable from lsof: a relative or parenthesized comm still refuses; "(palladiond)" without lsof's name is
# taken as a basename.
quiet_world
printf '%s\n' "505 1 ./renamed" "506 1 (node)" >> "$t/procs"
printf '%s\n' "505 $t/pal/build/sanitize/cpp/render/expr/expr_tests" "506 /w/pld_overlay2d_test" > "$t/exes"
run before 75 "refused: gpu-quiet before: R2: a Palladion binary is alive, pid 505 ($t/pal/build/sanitize/cpp/render/expr/expr_tests)" --own-daemon 300
[[ $out == *"R2: a Palladion binary is alive, pid 506 (/w/pld_overlay2d_test)"* ]] || fail "lsof's name not taken: $out"
quiet_world
echo "507 1 (palladiond)" >> "$t/procs"
run before 75 "refused: gpu-quiet before: R1: a palladiond that is not the job's own, pid 507 (palladiond)" --own-daemon 300
# An executable scan that failed refuses as R1: lsof not found, or one that gave no p/n records at all; one that omits
# a process (lsof could not read it) leaves it its ps name.
quiet_world
GQ_LSOF=$t/no-such-lsof run before 75 "refused: gpu-quiet before: R1: the process table did not read (lsof: not found)" --own-daemon 300
quiet_world
: > "$t/lsof_empty"
run before 75 "refused: gpu-quiet before: R1: the process table did not read (lsof: exit 1, no p/n records)" --own-daemon 300
quiet_world
echo "508 1 /y/build/release/bin/pld-render" >> "$t/procs"
echo "300 /x/build/release/bin/palladiond" > "$t/exes"
run before 75 "refused: gpu-quiet before: R2: a Palladion binary is alive, pid 508 (/y/build/release/bin/pld-render)" --own-daemon 300
[[ $out != *"process table did not read"* ]] || fail "a scan omitting a process was taken as failed: $out"
# R3 before: the median over 5 (5 passes); each sample the largest over every accelerator; a stale first sample (C11's
# idle mini: 71, then 0) passes, every sample logged; a median over 5 refuses though two samples are idle; no
# utilization read refuses.
quiet_world
echo 6 > "$t/util"
run before 75 "refused: gpu-quiet before: R3: the GPU is 6% utilized (the median of 5 samples), above 5" --own-daemon 300
quiet_world
echo 5 > "$t/util"
run before 0 "quiet" --own-daemon 300
quiet_world
echo "0 9" > "$t/util"
run before 75 "refused: gpu-quiet before: R3: the GPU is 9% utilized (the median of 5 samples), above 5" --own-daemon 300
quiet_world
printf '71\n0\n0\n0\n0\n' > "$t/util"
run before 0 "gpu-quiet before: quiet" --own-daemon 300
[[ $out == *"sample 1 of 5: 71"*"sample 5 of 5: 0"*"median of 5 reported samples: 0"* ]] || fail "samples not logged: $out"
quiet_world
printf '0\n9\n0\n7\n40\n' > "$t/util"
run before 75 "refused: gpu-quiet before: R3: the GPU is 7% utilized (the median of 5 samples), above 5" --own-daemon 300
quiet_world
echo none > "$t/util"
run before 75 "refused: gpu-quiet before: R3: the GPU's utilization did not read" --own-daemon 300
# R1 and R2 are read at the end of the sampling (the ps stub plants a foreign daemon if read before the fifth sample).
quiet_world
: > "$t/order"
run before 0 "gpu-quiet before: quiet" --own-daemon 300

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

# A REFUSED that will not write (here a link into no directory) leaves no artifact: the directory's files are removed.
quiet_world
run before 0 "quiet" --own-daemon 300
rm -rf "$t/art" && mkdir -p "$t/art"
: > "$t/art/calibrate-expr-tape.evaluate.txt"
ln -s "$t/no-such-dir/REFUSED" "$t/art/REFUSED"
echo "602 1 /usr/local/bin/palladiond" >> "$t/procs"
run after 1 "gpu-quiet after: REFUSED did not write: the artifacts were removed" --own-daemon 300 --artifacts "$t/art"
[[ -z $(ls -A "$t/art") ]] || fail "artifacts left after REFUSED did not write: $(ls -A "$t/art")"

# Linux: no NVIDIA device is logged and never refuses; an app list that does not read refuses; the job's own daemon's
# app is the job's own; another app refuses.
export GQ_OS=Linux
quiet_world
run before 0 "gpu-quiet before: no NVIDIA device ($t/nvidia0): R3 not read" --own-daemon 300
quiet_world
: > "$t/nvidia0"
echo fail > "$t/apps"
run before 75 "refused: gpu-quiet before: R3: the GPU's app list did not read" --own-daemon 300
quiet_world
: > "$t/nvidia0"
echo "300, palladiond" > "$t/apps"
run before 0 "gpu-quiet before: GPU app pid 300 (palladiond): the job's own" --own-daemon 300
[[ $out == *"gpu-quiet before: quiet"* ]] || fail "Linux own app: $out"
quiet_world
: > "$t/nvidia0"
printf '300, palladiond\n777, blender\n' > "$t/apps"
run before 75 "refused: gpu-quiet before: R3: the GPU runs another app, pid 777 (blender)" --own-daemon 300
echo "gpu_quiet_test: all cases passed"
