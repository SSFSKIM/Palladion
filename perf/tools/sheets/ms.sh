#!/bin/bash
# ms.sh: what each frame costs, base and head on one card, nothing beside it
t(){ T=$1 n=$2 w=$3 h=$4 s=$5; [ -f $T/b/$n.pldn ] || return; PLD_SHADERC=$PWD/$T/pld-shaderc PLD_WARM=12 timeout 400 tools/env $T/pld-sky-times $T/b/$n.pldn ${FR:-0-23} $w $h $s 2> ms/err | grep '^{' > ms/$T-$n-$h-$s.json; python3 - $T $n $h $s <<'P'
import json,sys
T,n,h,s=sys.argv[1:]
try: d=json.load(open(f"ms/{T}-{n}-{h}-{s}.json"))
except Exception as e: print(T,n,h,s,"nothing:",open("ms/err").read()[-300:]); sys.exit()
print(T,n,h,s,"ms",d["ms"],"mean",d["mean_of_all"],"slowest",d["slowest"]); print("   ",{k:v[0] for k,v in sorted(d["nodes"].items(),key=lambda x:-x[1][0])[:9] if v[0]>.05})
P
}
mkdir -p ms; nvidia-smi --query-gpu=name --format=csv,noheader
for n in plain desk classroom; do for T in base run base run; do t $T $n 1920 1080 8; done; done
for n in curtain curtain-0 petals petals-0 tree tree-0 shade shade-0 linen linen-0; do t run $n 1920 1080 8; done
for n in curtain tree linen; do t run $n 3840 2160 8; done; t base desk 3840 2160 8; t run desk 3840 2160 8
