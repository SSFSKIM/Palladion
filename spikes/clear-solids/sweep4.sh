for n in "$@"; do f=2-9; echo "== $n"
rm -rf out/$n/exact; bash src/refs.sh 2-9 512 8192 4096 $n | tail -1
B=splits=99,weaker=4,cut=2,ends=2,paths=128; rm -rf out/$n/{v12,v24,v8}
bash src/sweep.sh $n $f exact full4,faces=64,splits=99,least=0.0001,cut=2,ends=0,paths=256 v8,faces=8,least=.02,$B v12,faces=12,least=.02,$B v24,faces=24,least=.02,$B v24e5,faces=24,least=.05,$B v24e10,faces=24,least=.1,$B v32e5,faces=32,least=.05,$B
bash src/seen.sh $n exact full4 v8 v12 v24 v24e5 v24e10; done
