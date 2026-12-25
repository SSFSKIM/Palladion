export BOUNCES=1024
rm -rf stage/presets; nice $PY src/solids.py presets stage/presets
$CARD $CS stage/presets 960x540 out/presets view:view,5-5,2048 exact:exact,5-5,1024,4096 form:l1,5-5,lean=2,there=24,variant=-DDULL=1 thrown:c1,5-5,kind=cells,cells=64,variant=-DDULL=1 | grep "longest\|fail\|thrown"
$PY src/score.py out/presets 960x540 exact l1
