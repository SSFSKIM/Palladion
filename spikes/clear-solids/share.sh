B="there=12,two=1,variant=-DDULL=1"
C="r1:$B+-DWIDER=2 r2:$B+-DWIDER=2+-DCALM=4.0 r3:$B+-DCONE=1.0+-DWIDER=2+-DCALM=4.0 r4:$B+-DCONE=1.0+-DCALM=4.0 r5:$B+-DCONE=1.0+-DWIDER=2+-DCALM=20.0"
for n in ${SCENES:-whisky tumbler gems specimen optics frost}; do echo "== $n"; bash src/forms.sh $n 2-9 exact $C; bash src/seen.sh $n exact v2 o1 r1 r2 r3 r4 r5 2>&1 | grep " 8 "; $PY src/strip.py out/$n 960x540 @300,180,170,240,3 exact v2 o1 r1 r2 r3 r4 r5 2>&1 > log/share_$n.png | paste - - ; $PY src/look.py out/$n 5 960x540 @300,180,170,240,4 exact v2 r2 r3 r5 > log/shares_$n.png; done
