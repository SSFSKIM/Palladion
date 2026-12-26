C="r2:there=12,two=1,variant=-DDULL=1 r3:there=12,two=1,variant=-DDULL=1+-DCONE=1.0"
STAGE=~/film-light/stage/clock bash src/forms.sh clock 8-15 exact $C; bash src/seen.sh clock exact u4 v2 r2 r3 2>&1 | grep " 8 "; ls out/clock/exact/*.f32 | head -2; $PY src/strip.py out/clock 960x540 @0,0,4,4,1 exact u4 v2 r2 r3 2>&1 > /dev/null | paste - -
f=$(ls out/clock/exact/*.f32 | sed 's/.*\///;s/.f32//' | sort -n | sed -n 5p); echo frame $f; mkdir -p log/pic; $PY src/look.py out/clock $f 960x540 exact u4 r2 > log/pic/clock.png
for n in tumbler gems specimen optics whisky frost; do $PY src/look.py out/$n 5 960x540 exact r2 > log/pic/$n.png; done
