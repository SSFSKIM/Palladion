C="v4:there=12,variant=-DDULL=1 v2:there=12,two=1,variant=-DDULL=1 w2:there=24,two=1,variant=-DDULL=1 x2:faces=12,there=12,two=1,variant=-DDULL=1"
for n in tumbler gems specimen whisky; do echo "== $n"; bash src/forms.sh $n 2-9 exact $C; bash src/seen.sh $n exact v4 v2 w2 x2 2>&1 | tail -4; done
