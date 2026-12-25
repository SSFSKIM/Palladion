export BOUNCES=1024
for k in 1 2 3; do $CARD $CS stage/gems 960x540 out/gems exact:exact,2-9,512,8192 | tail -1; [ $(ls out/gems/exact/*.share | wc -l) = 8 ] && break; done
C="p8:there=8,least_there=.05 p8s:there=8 p12:there=12 p24:there=24 q12:faces=12,there=12 q16:faces=16,there=16 u24:there=24,shared=0"
for n in tumbler gems specimen optics; do echo "== $n"; SEEN=1 bash src/forms.sh $n 2-9 exact $C; done
