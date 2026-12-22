#!/usr/bin/env bash
# All of a file's seeks in the system WebKit, eight per page load (a hidden page's readbacks slow down after about ten)
R=~/.local/share/c7-repeats; cd $R; tag=$1; shift; : > results/$tag.jsonl
for f in "$@"; do n=$(curl -s localhost:8917/meta/$f | python3 -c 'import sys,json; print(len(json.load(sys.stdin)["seeks"]))')
  for ((i=0;i<n;i+=8)); do for try in 1 2 3; do : > results/$tag-b.jsonl; tool/wk "http://localhost:8917/test.html?tag=$tag-b&files=$f&tests=seek&from=$i&max=8&settle=350" 60 order > /dev/null
    grep -q '"r"' results/$tag-b.jsonl && ! grep -q "Error: timeout" results/$tag-b.jsonl && break; echo "retry $f from $i (try $try)"; done; grep '"r"' results/$tag-b.jsonl >> results/$tag.jsonl; done; done
python3 - "$tag" <<'P'
import sys, json   # merge the batches of one file into one line
t = sys.argv[1]; out = {}
for l in open(f"results/{t}.jsonl"):
    j = json.loads(l); k = j["file"]
    if k in out and "seeks" in j["r"]: out[k]["r"]["seeks"] += j["r"]["seeks"]
    else: out.setdefault(k, j)
open(f"results/{t}.jsonl", "w").write("".join(json.dumps(j) + "\n" for j in out.values()))
P
python3 tool/judge.py results/$tag.jsonl
