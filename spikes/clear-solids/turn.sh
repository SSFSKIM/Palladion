export BOUNCES=1024
[ -e stage/turning/meta.txt ] || nice $PY src/solids.py turning stage/turning
for f in 2 3 4 5 6 7 8 9; do [ -e out/turning/exact/$f.share ] || $CARD $CS stage/turning 960x540 out/turning view:view,$f-$f,1024 exact:exact,$f-$f,512,4096 | tail -1; done
F="faces=24,splits=99,weaker=4,paths=64,ends=4,places=1,least=0.02"; rm -rf out/turning/{c1,c2,c4,le}
for c in 1 2 4; do $CARD $CS stage/turning 960x540 out/turning form:c$c,2-9,$F,cut=$c 2>&1 | grep 'fail\|rror\|command\|longest'; done
$CARD $CS stage/turning 960x540 out/turning form:le,2-9,lean=2,there=24,variant=-DDULL=1 2>&1 | grep 'fail\|rror\|command\|longest'
$PY src/score.py out/turning 960x540 exact c1 c2 c4 le; bash src/seen.sh turning exact c1 c2 c4 le 2>&1 | tail -5
$PY src/means.py out/turning exact c1 c2 c4 le
