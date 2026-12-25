for n in "$@"; do echo "== $n"
$CARD $CS stage/$n 1920x1080 out/$n time:6,warm=12,times=40,there=8,least_there=.05 time:6,warm=0,times=40,form=-DTWICE=1,there=8,least_there=.05 2>&1 | grep ^.\"time | cut -c 10-
L=; for v in t16a:lean=2,faces=16,there=8,least_there=.05 t16b:lean=2,faces=16,there=6,least_there=.08 t12a:lean=2,faces=12,there=8,least_there=.05 t16c:lean=2,faces=16,there=24,least_there=.02; do rm -rf out/$n/l${v%%:*}; L="$L l${v%%:*},${v#*:}"; done
bash src/sweep.sh $n 2-9 exact $L
bash src/seen.sh $n exact lt16a lt16b lt12a lt16c 2>/dev/null; done
