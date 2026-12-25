rm -f x; for n in "$@"; do f=2-9; echo "== $n"
rm -rf out/$n/l* out/$n/w24 out/$n/view; $CARD $CS stage/$n 960x540 out/$n view:view,$f,2048 | tail -1
bash src/sweep.sh $n $f exact w24,faces=24,ends=4,splits=99,weaker=4,paths=64,least=.02,cut=4 lean1,lean=1,faces=24 lean2,lean=2,faces=24 lean2f12,lean=2,faces=12 lean2e5,lean=2,faces=24,least=.05
bash src/seen.sh $n exact w24 lean1 lean2 lean2f12 lean2e5 2>/dev/null
true; done
