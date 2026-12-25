for n in "$@"; do f=2-9; [ $n = clock ] && f=8-15; [ $n = clock ] && export STAGE=~/film-light/stage/clock || unset STAGE; echo "== $n"
[ $n = clock ] || { rm -rf out/$n/view; $CARD $CS stage/$n 960x540 out/$n view:view,$f,4096 | tail -1; }
B=splits=99,least=0.02,weaker=4
bash src/sweep.sh $n $f exact all,faces=64,splits=99,least=0.0001,cut=2,ends=0 v4,faces=4,$B,cut=2,ends=2 v6,faces=6,$B,cut=2,ends=2 v8,faces=8,$B,cut=2,ends=2 v12,faces=12,$B,cut=2,ends=2 s3,faces=3,$B,cut=3,ends=2 s5,faces=5,$B,cut=3,ends=2 s7,faces=7,$B,cut=3,ends=2 s11,faces=11,$B,cut=3,ends=2
bash src/seen.sh $n exact all v4 v8 s3 s5 s7 s11; done
