B="there=12,two=1,variant=-DDULL=1+-DCONE=1.0"
C="q0:$B,shared=0 q1:$B+-DWHY=1 q2:$B+-DWHY=2 q3:$B+-DWHY=3 q4:$B+-DWHY=4 q5:$B+-DGLOSS=0"
for n in whisky tumbler; do echo "== $n"; bash src/forms.sh $n 2-9 exact $C; $PY src/strip.py out/$n 960x540 @300,180,170,240,3 exact o1 q0 q1 q2 q3 q4 q5 2>&1 > log/why_$n.png | paste - - ; $PY src/look.py out/$n 5 960x540 @300,180,170,240,3 exact v2 o1 q0 q1 q2 q3 q4 q5 > log/whys_$n.png; done
