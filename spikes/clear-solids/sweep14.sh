for n in "$@"; do echo "== $n"; T="warm=0,times=60,there=8,least_there=.05"
$CARD $CS stage/$n 1920x1080 out/$n time:6,warm=12,times=40,there=8,least_there=.05 time:6,$T,shared=.1 time:6,$T,shared=.2 time:6,$T,shared=.4 2>&1 | grep '^."time\|vk\|fail' | cut -c 9-
L=; for v in s0:x s1:shared=.1 s2:shared=.2 s4:shared=.4; do o=there=8,least_there=.05; [ ${v#*:} = x ] || o=$o,${v#*:}; rm -rf out/$n/l${v%%:*}; L="$L l${v%%:*},lean=2,faces=24,$o"; done
rm -rf out/$n/ls2b; L="$L ls2b,lean=2,faces=24,there=24,shared=.2"
bash src/sweep.sh $n 2-9 exact $L
bash src/seen.sh $n exact ls0 ls1 ls2 ls4 ls2b 2>/dev/null; done
