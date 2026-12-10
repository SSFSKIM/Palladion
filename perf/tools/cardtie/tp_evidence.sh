#!/usr/bin/env bash
# Local: the tile-plane PR's hashes against trunk on this host. From the PR checkout, inside tools/env.
#   tp_evidence.sh OUT TRUNK_CHECKOUT "VARIANTS"
set -euo pipefail
out="$1"; trunk="$2"; variants="$3"
rm -rf "$out" && mkdir -p "$out/pkgs"
rt=$(mktemp -d /tmp/k6g-tp-rt-XXXXXX)
export PALLADION_RUNTIME_DIR="$rt"
trap 'build/release/bin/palladion daemon stop >/dev/null 2>&1 || true; rm -rf "$rt"' EXIT
tools/gate blobs run ci/blobs/k9.json "python3 examples/foundation_seams/scene.py --build --size 640x360 --out $out/pkgs/fs"
for s in expr_surface vertex_form circle_area; do
  tools/gate blobs run ci/blobs/k9.json "python3 examples/$s/scene.py --build --size 640x360 --out $out/pkgs/$s"
done
python3 perf/tools/cardtie/turning_card.py --build --size 640x360 --out "$out/pkgs/turn"
build/release/bin/palladion daemon stop >/dev/null 2>&1 || true
pk() { ls "$out/pkgs/$1"/*.pldn | head -1; }
for side in trunk pr; do
  d=.; [ "$side" = trunk ] && d="$trunk"
  python3 perf/tools/cardtie/renders.py "$d" "$out/$side" "$(pk fs)" "$(pk turn)" "$(pk expr_surface)" "$(pk vertex_form)" "$(pk circle_area)"
  for v in $variants; do
    "$d/build/release/bin/pld-w3d" --frames 91 --steps 1 --transparency "$v" --no-profile --hash "$out/$side-w3d-s1-$v.jsonl" --png-frames "$(seq -s, 0 90)" > /dev/null
    "$d/build/release/bin/pld-w3d" --frames 14 --steps 8 --transparency "$v" --no-profile --hash "$out/$side-w3d-s8-$v.jsonl" --png-frames "$(seq -s, 0 13)" > /dev/null
    for f in layers:8 cards:8; do
      "$d/build/release/bin/pld-w3d" --flat "$f" --frames 2 --steps 1 --transparency "$v" --no-profile --hash "$out/$side-flat-${f/:/}-$v.jsonl" --png-frames 0 > /dev/null
    done
  done
done
python3 - "$out" <<'PY'
import json,glob,os,sys
os.chdir(sys.argv[1])
for f in sorted(glob.glob("trunk/*.hashes.json")):
    b=json.load(open(f))["frames"]; x=json.load(open(f.replace("trunk/","pr/")))["frames"]
    print(os.path.basename(f), len(b), "frames, differ", sum(b[k]!=x[k] for k in b))
for f in sorted(glob.glob("trunk-*.jsonl")):
    a=open(f).read().splitlines(); b=open(f.replace("trunk-","pr-")).read().splitlines()
    print(f[6:], len(a), "frames, differ", sum(x!=y for x,y in zip(a,b)))
PY
