rm -rf out/gems/calm out/gems/g?; $CARD $CS stage/gems 960x540 out/gems form:g0,5-6,there=24,lean=2,variant=-DDULL=1 thrown:g1,5-6,kind=cells,cells=64 thrown:g2,5-6,kind=cells,cells=64,variant=-DDULL=1 thrown:g3,5-6,kind=truth,variant=-DDULL=1 | grep thrown
$PY src/score.py out/gems 960x540 exact u24 g0 g1 g2 g3
