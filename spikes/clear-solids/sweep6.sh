rm -rf out/*/view
for n in "$@"; do f=2-9; echo "== $n"
[ -d out/$n/view ] || $CARD $CS stage/$n 960x540 out/$n view:view,$f,2048 | tail -1
B=splits=99,weaker=4,cut=2,paths=64,ends=3; rm -rf out/$n/{v*,b*,c*,s*,d*,o*,p*}[0-9]*
bash src/sweep.sh $n $f exact v24,faces=24,least=.05,$B one24,faces=24,least=.05,places=1,$B one24t,faces=24,least=.05,places=1,$B,taps=8 same24,faces=24,least=.05,same=1,$B same24t,faces=24,least=.05,same=1,$B,taps=8 v16,faces=16,least=.05,$B
bash src/seen.sh $n exact v24 one24 one24t same24 same24t v16 2>/dev/null; done
