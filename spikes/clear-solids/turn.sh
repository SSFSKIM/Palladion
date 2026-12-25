export BOUNCES=1024
[ -e stage/turning/meta.txt ] || nice $PY src/solids.py turning stage/turning
for f in 2-3 4-5 6-7 8-9; do $CARD $CS stage/turning 960x540 out/turning view:view,$f,1024 exact:exact,$f,512,4096 | tail -1; done
F="faces=24,splits=99,weaker=4,paths=64,ends=4,places=1,least=0.02"; rm -rf out/turning/{c1,c2,c4,le}
$CARD $CS stage/turning 960x540 out/turning form:c1,2-9,$F,cut=1 form:c2,2-9,$F,cut=2 form:c4,2-9,$F,cut=4 form:le,2-9,lean=2,there=24 2>&1 | grep 'fail\|rror\|command\|longest'
$PY src/score.py out/turning 960x540 exact c1 c2 c4 le; bash src/seen.sh turning exact c1 c2 c4 le 2>&1 | tail -5
$PY src/means.py out/turning exact c1 c2 c4 le
