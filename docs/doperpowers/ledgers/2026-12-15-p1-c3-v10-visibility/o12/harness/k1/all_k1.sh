#!/usr/bin/env bash
# all_k1.sh: K1's runs in order, each started through fg.sh (load < 48, 40 GB, before 16:28Z).
K="$HOME/c1/c3-v10-k1"; S="$K/step.sh"; A="python3 $K/k1.py admit"
CR="$HOME/c1/c3-v10-admit/control/release"
{ date -u +%FT%TZ; echo "load $(cut -d' ' -f1 /proc/loadavg) pid $$"; } > "$K/run/all.start"
# release records: made by rel_all.sh at 15:15Z
EX="$K/hand/cases.jsonl $K/shrink/hD/cases.jsonl $K/shrink/hG/cases.jsonl $K/shrink/hO/cases.jsonl $K/shrink/v55r3/cases.jsonl $K/shrink/v55r2/cases.jsonl $K/shrink/v55r1/cases.jsonl"
$S control-manim -- $A manim $K/jobs/control.jsonl $K/out/control-manim.jsonl || exit 9
$S control-exact -- $A exact $K/jobs/control.jsonl $K/out/control-exact.jsonl || exit 9
$S handshrink-manim -- $A auto $K/jobs/handshrink.jsonl $K/out/handshrink-auto.jsonl $EX || exit 9
$S handshrink-exact -- $A exact $K/jobs/handshrink.jsonl $K/out/handshrink-exact.jsonl $EX || exit 9
$S sample-oracle-auto -- $A auto $K/jobs/sample_oracle.jsonl $K/out/sample-oracle-auto.jsonl || exit 9
$S sample-oracle-stack-auto -- env ADMIT_STACK=1 $A auto $K/jobs/sample_oracle.jsonl $K/out/sample-oracle-stack-auto.jsonl || exit 9
$S grid-manim -- $A manim $K/jobs/grid.jsonl $K/out/grid-manim.jsonl || exit 9
$S grid-stack-manim -- env ADMIT_STACK=1 $A manim $K/jobs/grid.jsonl $K/out/grid-stack-manim.jsonl || exit 9
$S grid-exact -- $A exact $K/jobs/grid.jsonl $K/out/grid-exact.jsonl || exit 9
$S control-auto -- $A auto $K/jobs/control.jsonl $K/out/control-auto.jsonl || exit 9
mkdir -p $K/detail-manim
$S detail-manim -- bash -c "for c in 6 8 13 15 19 25 30 35 55 57 59 60 12 40 41; do python3 $K/k1.py detail auto v1-\$c $CR/v1-\$c.json > $K/detail-manim/v1-\$c.txt 2>&1; done; for c in \$(python3 -c \"import json;[print(json.loads(l)['id']) for l in open('$K/hand/cases.jsonl') if l.strip()]\"); do python3 $K/k1.py detail auto \$c $K/hand/release/\$c.json $K/hand/cases.jsonl > $K/detail-manim/\$c.txt 2>&1; done; python3 $K/k1.py rawpair auto hT-shift $K/hand/release/hT-shift.json $K/hand/cases.jsonl a > $K/detail-manim/rawpair-hT-shift.txt 2>&1; python3 $K/k1.py rawpair auto hT-write $K/hand/release/hT-write.json $K/hand/cases.jsonl c > $K/detail-manim/rawpair-hT-write.txt 2>&1" || exit 9
$S census-oracle-auto -- python3 $K/k1.py census auto oracle 0 1 $K/out/census-oracle-auto.jsonl || exit 9
$S fold -- bash $K/final.sh || exit 9
{ date -u +%FT%TZ; echo "load $(cut -d' ' -f1 /proc/loadavg)"; } > "$K/run/all.done"
