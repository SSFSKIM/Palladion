for n in "$@"; do f=2-9; echo "== $n"
rm -rf out/$n/l*
bash src/sweep.sh $n $f exact lean1,lean=1,faces=24 lean2,lean=2,faces=24 lean2f12,lean=2,faces=12 lean2e5,lean=2,faces=24,least=.05
bash src/seen.sh $n exact lean1 lean2 lean2f12 lean2e5 2>/dev/null
$CARD $CS stage/$n 1920x1080 out/$n time:6,warm=4,times=60,faces=24/12/8,least=.02; done
