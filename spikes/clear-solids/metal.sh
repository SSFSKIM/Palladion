C="s2:there=12,two=1,variant=-DDULL=1 s3:there=12,two=1,variant=-DDULL=1+-DCONE=1.0"
export BOUNCES=1024
for n in clock gems frost whisky specimen tumbler optics; do echo "== $n"; f=2-9; unset STAGE; [ $n = clock ] && f=8-15 && export STAGE=~/film-light/stage/clock; bash src/forms.sh $n $f exact $C; bash src/seen.sh $n exact r2 s2 s3 2>&1 | grep " 8 ";  $PY src/strip.py out/$n 960x540 @0,0,4,4,1 exact r2 s2 s3 2>&1 > /dev/null | paste - - ; done
$PY src/strip.py out/clock 960x540 @480,320,190,190,2 exact s2 s3 2> /dev/null > log/clk.png
