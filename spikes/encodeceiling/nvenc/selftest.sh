#!/usr/bin/env bash
# nvceil's functional battery on an NVIDIA host, untimed (take no figures from it). Run from the repository root
# (e.g. tools/on l4 'spikes/encodeceiling/nvenc/selftest.sh basic'); the binary is $NVCEIL or the one matrix.sh uses.
#   selftest.sh [groups...]  groups: src caps probe basic codecs sessions split knobs ring repeat inputs depth matrix
# Rows labelled *MUSTFAIL must report ok=False (the induced order failure); hevc-bf4-tf4-mid is a known hang (the
# watchdog ends it after --timeout); h264-lossless-main is refused (with Main the driver crashes).
# Writes sources to ~/.local/share/palladion-encodeceiling/src and results to .../nvceil-test.
set -uo pipefail
NV=$PWD/spikes/encodeceiling/nvenc
B=${NVCEIL:-$HOME/.local/share/palladion-encodeceiling/bin/nvceil}; [ -x "$B" ] || B=$NV/build/nvceil
S=~/.local/share/palladion-encodeceiling/src
O=~/.local/share/palladion-encodeceiling/nvceil-test
R=$O/results.jsonl
mkdir -p $O $S
FF=~/.local/share/palladion-encodeceiling/linux-tools/bin/ffmpeg; [ -x $FF ] || FF=ffmpeg
P1=$S/testsrc2_1080p_120.yuv P4=$S/testsrc2_2160p_120.yuv
groups=${*:-src caps probe basic codecs sessions split knobs ring repeat inputs depth matrix}
sum() { python3 -c '
import json,sys
for l in sys.stdin:
    l=l.strip()
    if not l.startswith("{"): continue
    j=json.loads(l); v=j.get("verify",{}); c=v.get("chunks",{}); jn=v.get("joined",{}); e=j.get("effective",{}); f=j.get("files",{})
    print("%-28s ok=%-5s verify=%-5s Ymin=%-6s order_fail=%s/%s idr=%s/%s split=%s bf=%s la=%s err=%s" % (j.get("label","?"), j.get("ok"), v.get("pass"), c.get("psnr_y_min"), c.get("order_failures"), jn.get("decode",{}).get("order_failures"), f.get("idr_pictures"), j.get("config",{}).get("chunks_per_loop"), e.get("split_encode_mode"), e.get("bframes"), e.get("lookahead_depth"), (j.get("error") or "")[:200]))
'; }
run() { label=$1; shift; "$B" --label "$label" --timeout 120 "$@" 2>>$O/stderr.log | tee -a $R | sum; }
for g in $groups; do case $g in
src)
  [ -f $P1 ] || $FF -v error -f lavfi -i testsrc2=size=1920x1080:rate=60 -frames:v 120 -pix_fmt yuv420p -f rawvideo $P1
  [ -f $P4 ] || $FF -v error -f lavfi -i testsrc2=size=3840x2160:rate=60 -frames:v 120 -pix_fmt yuv420p -f rawvideo $P4
  [ -f $S/testsrc2_1080p_120.mkv ] || $FF -v error -f rawvideo -pix_fmt yuv420p -s 1920x1080 -r 60 -i $P1 -c:v ffv1 $S/testsrc2_1080p_120.mkv
  ls -la $S ;;
caps) $B --caps | tee $O/caps.jsonl ;;
probe) for sz in 1920x1080 3840x2160; do $B --probe --size $sz > $O/probe_$sz.jsonl 2>>$O/stderr.log; python3 -c '
import json,sys,collections
ok=collections.defaultdict(list); bad=collections.defaultdict(list)
for l in open(sys.argv[1]):
    j=json.loads(l)
    if "probe" not in j: continue
    k=(j["probe"],j["codec"],j["tuning"],j["split"]); (ok if j["ok"] else bad)[k].append(j["preset"])
    if not j["ok"]: last=j["error"]
for k in sorted(set(ok)|set(bad)): print(sys.argv[2], k, "accepted", ",".join(ok[k]) or "-", "refused", ",".join(bad[k]) or "-")
errs=collections.Counter(json.loads(l).get("error","") for l in open(sys.argv[1]) if "probe" in l and not json.loads(l)["ok"])
for e,n in errs.items(): print("   ", n, e[:220])
' $O/probe_$sz.jsonl $sz; done ;;
basic)
  run hevc-eos         --input $P1 --size 1920x1080 --chunk 40 --out $O/hevc-eos --verify
  run hevc-reset       --input $P1 --size 1920x1080 --chunk 40 --boundary reset --out $O/hevc-reset --verify
  run hevc-mkv         --input $S/testsrc2_1080p_120.mkv --chunk 40 --out $O/hevc-mkv --verify
  run hevc-loops3      --input $P1 --size 1920x1080 --chunk 40 --loops 3 --out $O/hevc-loops3 --verify
  run hevc-swap-MUSTFAIL --input $P1 --size 1920x1080 --chunk 40 --out $O/hevc-swap --verify --test-swap ;;
codecs)
  for c in av1 h264; do
    run $c               --codec $c --input $P1 --size 1920x1080 --chunk 40 --out $O/$c --verify
    run $c-bf3           --codec $c --bframes 3 --input $P1 --size 1920x1080 --chunk 40 --out $O/$c-bf3 --verify
    run $c-swap-MUSTFAIL --codec $c --input $P1 --size 1920x1080 --chunk 40 --out $O/$c-swap --verify --test-swap
  done ;;
sessions)
  for n in 1 2 4; do for c in hevc av1; do run $c-s$n --codec $c --sessions $n --input $P1 --size 1920x1080 --chunk 20 --loops 2 --out $O/$c-s$n --verify; done; done
  run hevc4k-s2 --sessions 2 --input $P4 --size 3840x2160 --chunk 30 --out $O/hevc4k-s2 --verify ;;
split)
  for sp in auto forced off 2 3 4; do run hevc4k-split-$sp --split $sp --input $P4 --size 3840x2160 --chunk 60 --out $O/split-$sp --verify; done
  for sp in auto 2 3; do run av1-4k-split-$sp --codec av1 --split $sp --input $P4 --size 3840x2160 --chunk 60 --out $O/av1split-$sp --verify; done
  run hevc1080-split-2 --split 2 --input $P1 --size 1920x1080 --chunk 60 --out $O/split1080-2 --verify ;;
knobs)
  run hevc-bf3-la16-aq --bframes 3 --lookahead 16 --aq on --taq on --input $P1 --size 1920x1080 --chunk 60 --out $O/k1 --verify
  run hevc-bf4-tf4-mid --bframes 4 --bref middle --tf 4 --preset p5 --input $P1 --size 1920x1080 --chunk 60 --out $O/k2 --verify
  run hevc-mp-qres     --multipass qres --preset p4 --input $P1 --size 1920x1080 --chunk 60 --out $O/k3 --verify
  run hevc-mp-full     --multipass full --preset p7 --input $P1 --size 1920x1080 --chunk 60 --out $O/k3f --verify
  run hevc-vbr-cq24    --rc vbr --cq 24 --maxrate 80000000 --bframes 3 --input $P1 --size 1920x1080 --chunk 60 --out $O/k4 --verify
  run hevc-uhq-p4-preset --tuning uhq --preset p4 --bframes preset --lookahead preset --aq preset --taq preset --multipass preset --input $P1 --size 1920x1080 --chunk 60 --out $O/k5 --verify
  run hevc-uhq-p4-reset --tuning uhq --preset p4 --bframes preset --lookahead preset --boundary reset --input $P1 --size 1920x1080 --chunk 60 --out $O/k5r --verify
  run av1-uhq-p4-preset --codec av1 --tuning uhq --preset p4 --bframes preset --lookahead preset --input $P1 --size 1920x1080 --chunk 60 --out $O/k6 --verify
  run hevc-ll          --tuning ll --input $P1 --size 1920x1080 --chunk 60 --out $O/k7 --verify
  run hevc-ull         --tuning ull --input $P1 --size 1920x1080 --chunk 60 --out $O/k8 --verify
  run hevc-lossless    --tuning lossless --input $P1 --size 1920x1080 --chunk 60 --out $O/k9 --verify
  run h264-lossless-main --codec h264 --tuning lossless --input $P1 --size 1920x1080 --chunk 60 --out $O/k10 --verify
  run h264-lossless-auto --codec h264 --tuning lossless --profile auto --input $P1 --size 1920x1080 --chunk 60 --out $O/k11 --verify
  run h264-high-bf3    --codec h264 --profile high --bframes 3 --input $P1 --size 1920x1080 --chunk 60 --out $O/k12 --verify
  run hevc-gop20       --gop 20 --bframes 2 --input $P1 --size 1920x1080 --chunk 60 --out $O/k13 --verify ;;
ring)
  run ring8-seq          --input-ring 8 --input $P1 --size 1920x1080 --chunk 40 --sessions 2 --out $O/r1 --verify
  run ring8-scrambled    --input-ring 8 --ring-order scrambled --input $P1 --size 1920x1080 --chunk 40 --sessions 2 --out $O/r2 --verify
  run ring8-scr-bf3-la8  --input-ring 16 --ring-order scrambled --bframes 3 --lookahead 8 --input $P1 --size 1920x1080 --chunk 40 --out $O/r3 --verify
  run ring3-scr          --input-ring 3 --ring-order scrambled --input $P1 --size 1920x1080 --chunk 40 --out $O/r4 --verify
  run ring2-early        --input-ring 2 --release early --input $P1 --size 1920x1080 --chunk 40 --out $O/r5 --verify
  run ring2-early-bf3    --input-ring 2 --release early --bframes 3 --lookahead 8 --input $P1 --size 1920x1080 --chunk 40 --out $O/r6 --verify
  run ring1-locked-timeout --input-ring 1 --timeout 20 --input $P1 --size 1920x1080 --chunk 40 --out $O/r7 --verify
  run direct-early       --release early --input $P1 --size 1920x1080 --chunk 40 --out $O/r8 --verify ;;
repeat)
  run same-frame-direct  --frames 1 --clip 120 --input $P1 --size 1920x1080 --chunk 120 --loops 2 --out $O/s1 --verify
  run same-frame-ring4   --frames 1 --clip 120 --input-ring 4 --input $P1 --size 1920x1080 --chunk 120 --out $O/s2 --verify
  run same-frame-bf3     --frames 1 --clip 120 --bframes 3 --lookahead 8 --input $P1 --size 1920x1080 --chunk 120 --out $O/s3 --verify
  run frames7-clip120    --frames 7 --clip 120 --input $P1 --size 1920x1080 --chunk 40 --out $O/s4 --verify ;;
inputs)
  $B --probe-inputs 16,64,256,600 --size 1920x1080 | tee -a $O/inputs.jsonl
  $B --probe-inputs 16,64,256,600 --size 3840x2160 | tee -a $O/inputs.jsonl ;;
depth)
  for cfg in "ippp:" "bf3:--bframes 3" "la16:--lookahead 16" "bf3la16:--bframes 3 --lookahead 16" "uhq:--tuning uhq --preset p4 --bframes preset --lookahead preset" "av1bf3:--codec av1 --bframes 3" "tf4:--bframes 4 --tf 4"; do
    $B --label depth-${cfg%%:*} --probe-depth --input $P1 --size 1920x1080 ${cfg#*:} 2>>$O/stderr.log | tee -a $O/depth.jsonl | python3 -c '
import json,sys
for l in sys.stdin:
    j=json.loads(l); d=j.get("depth",{})
    print(j.get("label"), "ok", j.get("ok"), "accepted without lock", d.get("accepted_without_lock"), "held before first S", d.get("submissions_before_first_success"), d.get("statuses","")[:48], d.get("first_error",""), j.get("error",""))
    print("   output order [_, display idx, type]:", d.get("output_order",[])[:12])
'
  done ;;
matrix)
  printf 'm-hevc --codec hevc --qp 22 --chunk 60\nm-av1 --codec av1 --qp 96 --chunk 60\n' > $O/matrix.txt
  rm -f $O/mq.jsonl $O/mt.jsonl
  $NV/matrix.sh --quality-only $O/mq $O/matrix.txt $O/mq.jsonl -- --input $P1 --size 1920x1080
  sum < $O/mq.jsonl; ls $O/mq/*
  # the timed mode's row handling, without taking the machine's measurement lock (this is an untimed test)
  PALLADION_MEASURE_LOCK_FILE=/dev/null REPEAT=2 NVCEIL=$B $NV/matrix.sh $O/matrix.txt $O/mt.jsonl -- --input $P1 --size 1920x1080 --loops 2 --token "$(cat /proc/sys/kernel/random/boot_id)"
  python3 -c 'import json,sys; [print(j["label"], j["repeat"], j["ok"], j["host"]["token_matches_boot_id"], list(j["nvml"].keys())[:4]) for j in map(json.loads, open(sys.argv[1]))]' $O/mt.jsonl ;;
esac; done
