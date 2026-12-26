export BOUNCES=1024; for f in 7 8 9; do [ -e out/gems/view/$f.view ] || $CARD $CS stage/gems 960x540 out/gems view:view,$f-$f,2048 | tail -1; done
C="u4:there=24,shared=0 l1:there=24,variant=-DDULL=1 v2:there=12,two=1,variant=-DDULL=1 w2:there=24,two=1,variant=-DDULL=1 x2:faces=12,there=12,two=1,variant=-DDULL=1"
bash src/forms.sh gems 2-9 exact $C; bash src/seen.sh gems exact u4 l1 v2 w2 x2 2>&1 | grep " 8 "
STAGE=~/film-light/stage/clock bash src/forms.sh clock 8-15 exact v2:there=12,two=1,variant=-DDULL=1; bash src/seen.sh clock exact l0 l1 v2 2>&1 | grep " 8 "
bash src/seen.sh tumbler exact v4 v2 w2 x2 2>&1 | grep " 8 "; bash src/forms.sh optics 2-9 exact u4:there=24,shared=0 v2:there=12,two=1,variant=-DDULL=1; bash src/seen.sh optics exact u4 v2 2>&1 | grep " 8 "
bash src/forms.sh frost 2-9 exact v2:there=12,two=1,variant=-DDULL=1; bash src/seen.sh frost exact d0 v2 2>&1 | grep " 8 "
