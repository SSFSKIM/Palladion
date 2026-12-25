for n in "$@"; do f=2-9; echo "== $n"
bash src/sweep.sh $n $f exact full4,faces=64,splits=99,least=0.0001,cut=2,ends=0,paths=512 full16,faces=64,splits=99,least=0.0001,cut=2,ends=0,paths=128,places=16 v16,faces=16,splits=99,least=0.02,weaker=4,cut=2,ends=2,paths=256 v24,faces=24,splits=99,least=0.02,weaker=4,cut=2,ends=2,paths=256
bash src/seen.sh $n exact full4 full16 v16 v24; done
