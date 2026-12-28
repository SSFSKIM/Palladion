#!/bin/bash
# times.sh < lines "<package> <steps>": milliseconds of its frames 20 to 31 by node, the strands' passes too; for a card alone
cd "$(dirname "$0")"; H=$HOME/fine-things; D=$H/engine; eval "$($D/tools/env --print)"; R=$D/build/release; export PALLADION_GPU_SHARE_MEMORY=0
L=$(ls -d ~/.local/share/palladion-deps/linux-x86_64/pkgs/slang-*/lib 2>/dev/null | paste -sd:); export LD_LIBRARY_PATH=$L${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}
while read -r o s; do [ -n "$o" ] || continue; f=$(mktemp /tmp/fine-times-XXXX)
  PLD_WARM=${WARM:-2} timeout ${LIMIT:-280} $R/bin/pld-sky-times $H/packages/$o/*.pldn ${FRAMES:-20-32} ${WH:-1920 1080} ${s:-8} < /dev/null > $f 2>&1
  python3 - "$o" "${s:-8}" $f <<'P'
import json, sys
n, s, f = sys.argv[1:]
try:
    d = json.loads([x for x in open(f, errors="replace") if x.startswith("{\"frames")][-1])
    of = d["nodes"] or d["with_a_key_view"]
    print(f"== {n} {s} steps: {d['ms']:.2f} ms, mean of all {d['mean_of_all']:.2f}, span {d['span']:.2f}, slowest {d['slowest']}, strands {sum(v[0] for k, v in of.items() if 'strands' in k):.2f}, asked again {d['again']}")
    print("  ", {k.replace("engine.", ""): round(v[0], 2) for k, v in sorted(of.items(), key=lambda kv: -kv[1][0])[:14]})
    print("  ", {k.replace("engine.", ""): round(v[0], 2) for k, v in sorted(d["passes"].items(), key=lambda kv: -kv[1][0]) if "strands" in k and v[0] > .03})
    print("   with a key view", {k.replace("engine.", ""): round(v[0], 2) for k, v in sorted(d["with_a_key_view"].items(), key=lambda kv: -kv[1][0])[:5]})
except Exception as e:
    print(n, s, "FAILED", e, open(f, errors="replace").read()[-1500:])
P
  rm -f $f
done
