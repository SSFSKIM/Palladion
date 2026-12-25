for n in "$@"; do f=2-9; echo "== $n"
[ $n = tumbler ] || rm -rf out/$n/view
[ -d out/$n/view ] || $CARD $CS stage/$n 960x540 out/$n view:view,$f,2048 | tail -1
B=splits=99,weaker=4,cut=2,paths=64; rm -rf out/$n/{v*,b*,c*,s*,d*}[0-9]*
bash src/sweep.sh $n $f exact v24,faces=24,least=.02,ends=3,$B v24e5,faces=24,least=.05,ends=3,$B v24e10,faces=24,least=.1,ends=3,$B v12,faces=12,least=.05,ends=3,$B v8,faces=8,least=.05,ends=3,$B v5,faces=5,least=.05,ends=3,$B
bash src/seen.sh $n exact v24 v24e5 v24e10 v12 v8 v5 2>/dev/null; done
