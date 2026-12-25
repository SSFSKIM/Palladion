for n in "$@"; do echo "== $n"; T="warm=0,times=60,there=8,least_there=.05"
$CARD $CS stage/$n 1920x1080 out/$n time:6,warm=12,times=40,there=8,least_there=.05 time:6,$T,apart=3 time:6,$T,apart=6 time:6,$T,apart=12 time:6,$T,apart=6,shared=.2 2>&1 | grep '^."time\|vk\|fail' | cut -c 9-
L=; for v in a0:there=24 a3:there=24,apart=3 a6:there=24,apart=6 a12:there=24,apart=12; do rm -rf out/$n/l${v%%:*}; L="$L l${v%%:*},lean=2,faces=24,${v#*:}"; done
bash src/sweep.sh $n 2-9 exact $L
bash src/seen.sh $n exact la0 la3 la6 la12 2>/dev/null; done
