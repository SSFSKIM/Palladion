# draw_set.sh SET WxH THREADS SCENE... : the frames of scenes of the standard's set (SET: first, paint), each scene its
# own chain of processes, side by side. LIMIT: the seconds a frame may take.
set=$1; size=$2; th=$3; shift 3
one() { s=$1; d=~/.local/share/c9-standard/$set/$s
  python3 -c "import json;[print(f['at'],f['package'],f['frame']) for f in json.load(open('$d/frames.json'))['frames']]" | while read at p n; do
    o=~/.local/share/palladion-exact/$s/$at-$size; mkdir -p $o
    timeout ${LIMIT:-100} ${BIN:-build/release/bin}/pld-exact-flat $d/$p --frame $n --size $size --threads $th --scene $s --out $o >$o/log 2>&1; r=$?
    if [ $r = 0 ]; then python3 -c "import json;r=json.load(open('$o/record.json'));print('$s $at', 'max %.4f p999 %.4f over %d seconds %.1f'%(r['error_max'],r['error_p999'],r['values_over_tolerance'],r['seconds']))"; else echo "$s $at exit $r: $(tail -1 $o/log | cut -c1-200)"; fi
  done; }
pids=(); for s in "$@"; do one $s & pids+=($!); done; wait "${pids[@]}"
