# set.sh WxH THREADS SCENE... : the first set's frames, each scene its own process chain, side by side
size=$1; th=$2; shift 2
one() { s=$1; d=~/.local/share/c9-standard/first/$s
  python3 -c "import json;[print(f['at'],f['package'],f['frame']) for f in json.load(open('$d/frames.json'))['frames']]" | while read at p n; do
    o=~/.local/share/palladion-exact/$s/$at-$size; mkdir -p $o
    timeout 100 build/release/bin/pld-exact-flat $d/$p --frame $n --size $size --threads $th --scene $s --out $o >$o/log 2>&1; r=$?
    if [ $r = 0 ]; then python3 -c "import json;r=json.load(open('$o/record.json'));print('$s $at', 'max %.4f p999 %.4f over %d seconds %.1f'%(r['error_max'],r['error_p999'],r['values_over_tolerance'],r['seconds']))"; else echo "$s $at exit $r: $(tail -1 $o/log | cut -c1-200)"; fi
  done; }
pids=(); for s in "$@"; do one $s & pids+=($!); done; wait "${pids[@]}"
