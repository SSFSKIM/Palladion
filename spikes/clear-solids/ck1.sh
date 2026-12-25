STAGE=~/film-light/stage/clock bash src/forms.sh clock 8-15 exact l0:there=24 l1:there=24,variant=-DDULL=1; bash src/seen.sh clock exact l0 l1 2>&1 | tail -2
for n in gems tumbler specimen; do echo "== $n"; bash src/forms.sh $n 2-9 exact l0:there=24 l1:there=24,variant=-DDULL=1; bash src/seen.sh $n exact l0 l1 2>&1 | tail -2; done
