for n in "$@"; do f=2-9; echo "== $n"
L=; for v in f12:lean=2,faces=12 f12c8:lean=2,faces=12,contrast=8 f24c8:lean=2,faces=24,contrast=8 f24s4:lean=2,faces=24,stop=.04,contrast=8 f24s8:lean=2,faces=24,stop=.08,contrast=8 f12c16:lean=2,faces=12,contrast=16; do rm -rf out/$n/l${v%%:*}; L="$L l${v%%:*},${v#*:}"; done
bash src/sweep.sh $n $f exact $L
bash src/seen.sh $n exact lf12 lf12c8 lf24c8 lf24s4 lf24s8 lf12c16 2>/dev/null
for v in faces=24/12,contrast=8 faces=24,stop=.04,contrast=8 faces=24,stop=.08,contrast=8; do $CARD $CS stage/$n 1920x1080 out/$n time:6,warm=3,times=40,least=.02,$v 2>&1 | grep ^.\"time | cut -c 10-; done; done
