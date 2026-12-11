#!/usr/bin/env bash
# Untimed (off the measurement lock): why only about 20 of the L4's 28 CPUs are busy with a worker per core on
# W-illus-flat at 1080p, while each worker's strip build spends 27% of its wall time off a CPU (notes/harness.md,
# "Per-core rows"). From the checkout's root, with build/release/bin/pgl-frames built:
#   tools/on l4 --no-sync 'spikes/gpulayer/frame/percore_profile.sh ~/.local/share/tier0n/data'
# What it separates: the hypervisor taking CPUs away (steal time in /proc/stat), SMT siblings (lscpu), the kernel's
# address-space lock under 28 threads mapping and unmapping large buffers (glibc gives an allocation above its mmap
# threshold its own mapping: the run is repeated with the threshold and the trim threshold raised so the strip
# buffers stay in the heap), and blocking in the harness (voluntary context switches against involuntary ones).
set -uo pipefail
data="${1:?usage: percore_profile.sh <data dir>}"
bin=build/release/bin/pgl-frames
args=(--pdl "$data/W-illus-flat.pdl" --scale 1 --path layer --builder prod --fused --target buffer --upload direct
      --binding root --wait none --deliverers 1 --pack 1 --depth 2 --ring-mb 112 --mem-gb 14 --pool 1 --delivery none)
echo "== lscpu"; lscpu | grep -E "^(CPU\(s\)|Thread|Core|Socket|NUMA node\(s\)|Model name|Hypervisor)"
cpuline() { awk '/^cpu /{print $2+$3+$4+$5+$6+$7+$8+$9, $9}' /proc/stat; }  # total jiffies, steal jiffies
others() {  # the load and what else is busy on the machine (another lane's build changes how many CPUs look idle)
  echo "== $1: load $(cut -d' ' -f1-3 /proc/loadavg); busiest processes:"
  ps -eo pid,user,pcpu,etime,comm --sort=-pcpu | head -8
  echo "   compiler processes: $(pgrep -c -f 'cc1plus|clang|c\+\+|ninja|rustc' || true)"
}
run() {  # run <label> <env...> -- <pgl-frames args>
  local label="$1"; shift
  others "before $label"
  local envs=(); while [[ "$1" != -- ]]; do envs+=("$1"); shift; done; shift
  read -r t0 s0 < <(cpuline)
  env "${envs[@]}" /usr/bin/time -v "$bin" --label "$label" "$@" > /tmp/pgl-profile.$$.json 2> /tmp/pgl-profile.$$.time
  read -r t1 s1 < <(cpuline)
  python3 - "$label" /tmp/pgl-profile.$$.json /tmp/pgl-profile.$$.time "$((t1 - t0))" "$((s1 - s0))" <<'PY'
import json, re, sys
label, jf, tf, dt, ds = sys.argv[1:6]
j = json.loads(next(l for l in open(jf) if l.startswith("{")))
t = open(tf).read()
g = lambda k: (re.search(rf"{re.escape(k)}: (\S+)", t) or [None, "?"])[1]
print(json.dumps({"label": label, "threads": j["threads"], "fps": j["fps"], "fps_steady": j.get("fps_steady"),
  "strips_cpu_ms": j["cpu_ms_per_frame"]["strips"], "strips_wall_ms": j.get("strips_wall_ms_per_frame"),
  "process_cpu_cores": j.get("process_cpu_cores"), "voluntary_switches": g("Voluntary context switches"),
  "involuntary_switches": g("Involuntary context switches"), "minor_faults": g("Minor (reclaiming a frame) page faults"),
  "major_faults": g("Major (requiring I/O) page faults"), "max_rss_kb": g("Maximum resident set size (kbytes)"),
  "steal_share": round(int(ds) / max(1, int(dt)), 4), "errors": j.get("errors")}), flush=True)
PY
  rm -f /tmp/pgl-profile.$$.json /tmp/pgl-profile.$$.time
  echo "== after $label: load $(cut -d' ' -f1-3 /proc/loadavg)"
}
# mmap_max=0: no allocation gets its own mapping (mmap_threshold is capped at 32 MiB, below a 65 MB strip buffer).
big=glibc.malloc.mmap_max=0:glibc.malloc.trim_threshold=4294967295
run w28 -- "${args[@]}" --threads 28 --count 224
run w28-heap "GLIBC_TUNABLES=$big" -- "${args[@]}" --threads 28 --count 224
run w14 -- "${args[@]}" --threads 14 --count 112
run w14-heap "GLIBC_TUNABLES=$big" -- "${args[@]}" --threads 14 --count 112
run w28-long -- "${args[@]}" --threads 28 --count 672
