#!/bin/bash
# chain.sh <names per job> <name>...: every name in both engines, one background job after another; what is drawn is left. Start it with setsid nohup.
k=$1; shift; cd ~/mc; all=("$@"); n=0; echo $$ > log/chain.pid
for ((i = 0; i < ${#all[@]}; i += k)); do for w in ours cycles; do n=$((n + 1)); [ $w = ours ] && c=1 g=6 || c=4 g=4
  while :; do
    ~/bin/l4-run --background --name "meshes: $w $n" --limit 5 --cores $c --gb $g --gpu -- ./both.sh $w "${all[@]:i:k}" >> log/chain-$w-$n.log 2>&1 < /dev/null
    left=0; for x in "${all[@]:i:k}"; do [ -f fr/$x-$w/round.jpg ] && [ fr/$x-$w/near.jpg -nt st/$x.aim.json ] || left=1; done; [ $left = 0 ] && break
    t=$((${t:-0} + 1)); [ $t -gt 60 ] && exit 1; sleep 20
  done
done; done
echo done > log/chain.done
