#!/usr/bin/env bash
# spike B's timed matrix on one host (notes/harness.md): one JSON line per row into $OUT/rows.jsonl.
#
#   tools/measure spikes/gpulayer/frame/timed.sh <W-math.pdl> <out dir> [--dry] [--rows A,B,C,D] [--scales 1,2]
#
# Run under tools/measure (it holds the lock across the matrix and runs the binaries directly), from the checkout's
# root, with build/release/bin/{pgl-frames,pld-tier0-gpu} built. --dry runs every row on two frames, once (untimed:
# it proves the rows run, nothing more). PGL_UPTIME_TOKEN (the L4's `tools/l4 token`) is recorded by every row.
set -euo pipefail
pdl="${1:?usage: timed.sh <W-math.pdl> <out dir> [--dry] [--rows A,B,C,D] [--scales 1,2]}"
out="${2:?usage: timed.sh <W-math.pdl> <out dir> [--dry] [--rows A,B,C,D] [--scales 1,2]}"
shift 2
dry=0 rows=A,B,C scales=1,2
while [ $# -gt 0 ]; do
  case "$1" in
    --dry) dry=1 ;;
    --rows) rows="$2"; shift ;;
    --scales) scales="$2"; shift ;;
    *) echo "timed.sh: unknown option $1" >&2; exit 2 ;;
  esac
  shift
done
bin=build/release/bin/pgl-frames
ref=build/release/bin/pld-tier0-gpu
mkdir -p "$out"
log="$out/rows.jsonl"
frames=(--repeat 5)
[ "$dry" = 1 ] && frames=(--frames 0-1 --repeat 1)
has() { [[ ",$rows," == *",$1,"* ]]; }
# Frame memory a row may take: a third of the machine's memory on macOS (unified: the GPU's is the system's; the
# mini failed a submission at ~12.7 GB of slots at 4K, notes/harness.md), 14 GB on Linux (the L4's 24 GB card).
if [ "$(uname)" = Darwin ]; then memgb=$(( $(sysctl -n hw.memsize) / 3 / 1073741824 )); else memgb=14; fi
memgb="${PGL_MEM_GB:-$memgb}"

row() {  # row <label> <args...>
  local label="$1"; shift
  "$bin" --label "$label" "$@" "${frames[@]}" --mem-gb "$memgb" >> "$log" || echo "{\"label\": \"$label\", \"failed\": $?}" >> "$log"
}

for s in ${scales//,/ }; do
  C=(--pdl "$pdl" --scale "$s" --delivery copy)
  # Packs that fit: at 4K a slot holds Y5 (133 MB) and the frame, so the multi-worker rows pack fewer frames.
  if [ "$s" = 1 ]; then P=8; else P=2; fi
  today=(--path layer --threads 1 --pack 1 --serialize --wait frame --upload copy --binding groups --target texture)
  allon=(--path layer --threads 0 --pool 1 --pack "$P" --depth 1 --wait none --upload direct --binding root --target buffer-readback)
  if has A; then
    row "s$s.1.prod" "${C[@]}" --path prod --depth 3 --pool 0
    if [ "$dry" = 0 ]; then
      "$ref" replay "$pdl" --scales "$s" --tolerances 0.05 --modes hybrid64 --widths 64 \
        | sed "s/^{/{\"label\": \"s$s.1r.pld-tier0-gpu-replay\", /" >> "$log" || true
    fi
    row "s$s.2.today" "${C[@]}" "${today[@]}"
    row "s$s.3.root" "${C[@]}" "${today[@]}" --binding root
    row "s$s.4.direct" "${C[@]}" "${today[@]}" --upload direct
    row "s$s.5.overlap" "${C[@]}" --path layer --threads 1 --pack 1 --wait frame --upload copy --binding groups --target texture
    row "s$s.6.nowait" "${C[@]}" "${today[@]}" --wait none
    row "s$s.7.pack" "${C[@]}" "${today[@]}" --pack 8
    row "s$s.8.threads" "${C[@]}" "${today[@]}" --threads 0 --pool 1
    row "s$s.9.bufrb" "${C[@]}" "${today[@]}" --binding root --target buffer-readback
    row "s$s.10.allon" "${C[@]}" "${allon[@]}"
    row "s$s.11.allon-fused" "${C[@]}" "${allon[@]}" --fused
    row "s$s.12.nv12-unfused" "${C[@]}" "${allon[@]}" --output nv12 --target texture
    row "s$s.13.nv12-fused" "${C[@]}" "${allon[@]}" --output nv12 --target texture --fused
  fi
  if has B; then
    for f in 1 2; do
      for k in 1 16; do
        row "s$s.B.form$f.every$k" "${C[@]}" "${allon[@]}" --package-paint form=$f every=$k
        row "s$s.B.form$f.every$k.fused" "${C[@]}" "${allon[@]}" --package-paint form=$f every=$k --fused
      done
    done
  fi
  if has C; then
    row "s$s.C.allon-nc" "${C[@]}" "${allon[@]}" --no-contract
    row "s$s.C.allon-fused-nc" "${C[@]}" "${allon[@]}" --fused --no-contract
  fi
  if has D; then
    for t in 1 2 4 8; do
      row "s$s.D.threads$t" "${C[@]}" "${allon[@]}" --threads "$t"
    done
    if [ "$(uname)" = Linux ]; then
      PGL_VK_STREAM=host row "s$s.D.direct-hoststream" "${C[@]}" "${today[@]}" --upload direct
      PGL_VK_STREAM=host row "s$s.D.allon-hoststream" "${C[@]}" "${allon[@]}"
    fi
  fi
done
if has P; then
  # NVIDIA's own shader disk cache would serve "first" from an earlier run: off for this row (Linux).
  __GL_SHADER_DISK_CACHE=0 "$bin" --pipeline-times >> "$log" || echo '{"label": "pipeline-times", "failed": 1}' >> "$log"
fi
echo "timed.sh: $(grep -c . "$log") lines in $log"
