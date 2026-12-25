export BOUNCES=1024
for f in 6 7 8 9; do [ -e out/gems/view/$f.view ] || $CARD $CS stage/gems 960x540 out/gems view:view,$f-$f,2048 | tail -1; done
rm -rf out/gems/calm out/gems/g?; $CARD $CS stage/gems 960x540 out/gems form:gu,5-6,there=24,lean=2 form:g0,5-6,there=24,lean=2,variant=-DDULL=1 thrown:g1,5-6,kind=cells,cells=64 thrown:g2,5-6,kind=cells,cells=64,variant=-DDULL=1 thrown:g3,5-6,kind=none,variant=-DDULL=1 | grep "thrown\|longest\|fail"
$PY src/score.py out/gems 960x540 exact gu g0 g1 g2 g3
$PY src/chk2.py
