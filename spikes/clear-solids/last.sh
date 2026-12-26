export BOUNCES=1024
[ -e stage/frost/meta.txt ] || nice $PY src/solids.py frost stage/frost
[ $(ls out/frost/exact/*.share 2>/dev/null | wc -l) = 8 ] || $CARD $CS stage/frost 960x540 out/frost view:view,2-9,2048 exact:exact,2-9,512,4096 | tail -1
C="u4:there=24,shared=0 v2:there=12,two=1,variant=-DDULL=1 w2:there=24,two=1,variant=-DDULL=1 x2:faces=12,there=12,two=1,variant=-DDULL=1"
for n in tumbler gems specimen optics whisky frost; do echo "== $n"; bash src/forms.sh $n 2-9 exact $C; bash src/seen.sh $n exact u4 v2 w2 x2 2>&1 | grep " 8 "; done
echo "== clock"; STAGE=~/film-light/stage/clock bash src/forms.sh clock 8-15 exact $C; bash src/seen.sh clock exact u4 v2 w2 x2 2>&1 | grep " 8 "
