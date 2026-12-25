export BOUNCES=1024
for f in 2-3 4-5 6-7 8-9; do $CARD $CS stage/frost 960x540 out/frost view:view,$f,1024 exact:exact,$f,512,4096 | tail -1; done
bash src/forms.sh frost 2-9 exact d0:there=24 d1:there=24,variant=-DDULL=1
