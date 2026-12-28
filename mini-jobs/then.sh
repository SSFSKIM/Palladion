cd /tmp; D=~/c1/n2-queue-arms.d; Q=~/.local/bin/mini-run
until grep -q "^build [0-9]" $D/b-build.out; do sleep 10; done
grep -q "^build 0" $D/b-build.out || exit 1
$Q --name "C12 N2: what a daemon holds, the other levers" --limit 25 --cores 4 --gb 9 --gpu -- bash $D/books.sh levers > $D/b-levers.out 2>&1 < /dev/null &
$Q --ahead 14 --name "C12 N2: what a daemon holds, the mend before and after" --limit 20 --cores 4 --gb 9 --gpu -- bash $D/books.sh mend > $D/b-mend.out 2>&1 < /dev/null
wait
