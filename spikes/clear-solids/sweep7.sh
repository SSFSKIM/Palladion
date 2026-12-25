rm -rf out/*/view
for n in "$@"; do f=2-9; echo "== $n"
[ -d out/$n/view ] || $CARD $CS stage/$n 960x540 out/$n view:view,$f,2048 | tail -1
B=splits=99,weaker=4,paths=64,least=.02; rm -rf out/$n/{v*,b*,c*,s*,d*,o*,p*,m*}[0-9]*
bash src/sweep.sh $n $f exact v24,faces=24,ends=3,$B,cut=4 mean24,faces=24,ends=4,$B,cut=2 w24,faces=24,ends=4,$B,cut=4 one24,faces=24,places=1,ends=4,$B,cut=4 one12,faces=12,places=1,ends=4,$B,cut=4 mean8,faces=8,places=1,ends=4,$B,cut=2 one8,faces=8,places=1,ends=4,$B,cut=4
bash src/seen.sh $n exact v24 mean24 w24 one24 one12 mean8 one8 2>/dev/null; done
