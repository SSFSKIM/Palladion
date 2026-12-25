for n in "$@"; do f=2-9; echo "== $n"
[ $n = clock ] && f=8-15 && export STAGE=~/film-light/stage/clock
[ $(stat -c %s out/$n/view/$( [ $n = clock ] && echo 100 || echo 6 ).view 2>/dev/null || echo 0) = 39398400 ] || { rm -rf out/$n/view; $CARD $CS ${STAGE:-stage/$n} 960x540 out/$n view:view,$f,1024 | tail -1; }
rm -rf out/$n/l*
bash src/sweep.sh $n $f exact lean1,lean=1,faces=24 lean2,lean=2,faces=24
bash src/seen.sh $n exact lean1 lean2 2>/dev/null; done
