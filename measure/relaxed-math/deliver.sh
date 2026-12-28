#!/bin/bash
# Waits for the pool's jobs of the head and brings their results to the mini: deliver.sh branch|packages
S=~/.local/share/c12-n2-relaxed; J=$(cat $S/job-$1)
while :; do s=$(devcloud logs $J 2>&1 | tail -1); case "$s" in *"goes on at"*|*waits*|*"runs on"*|*"does not answer"*|*starts*) sleep 40;; *) break;; esac; done
D=$S/b/$1-55; rm -rf $D; mkdir -p $D; cd $D; for i in 1 2 3; do devcloud get $J --to . 2>&1 | tail -1; [ -d relaxed.out ] && break; sleep 20; done; devcloud logs $J > log.txt 2>&1; grep -vE "^\./|unused" log.txt | tail -12 | cut -c1-200
if [[ $1 == branch ]]; then
  tar xJf relaxed.out/small/final.txz && ls final | wc -l && rsync -a --delete final/ mini:c1/n2-relaxed.d/final-new/ && echo "texts sent"
else
  python3 - <<'P'
import json, os
S=os.path.expanduser("~/.local/share/c12-n2-relaxed/"); r=json.load(open("relaxed.out/packages/list.json")); have={x["name"] for x in r}
lost=[x for x in json.load(open(S+"list-new.json")) if x["name"] not in have]; json.dump(r+lost, open("list.json","w")); print(len(r), "packages; from the earlier base:", [x["name"] for x in lost])
P
  for i in 1 2 3 4 5 6; do rsync -a --partial -e "ssh -o ServerAliveInterval=15 -o ServerAliveCountMax=8" relaxed.out/packages/*.pldn mini:c1/n2-relaxed.d/packages-new/ && scp -q list.json mini:c1/n2-relaxed.d/packages-new/list.json && { echo "packages sent"; break; }; sleep 20; done
fi
