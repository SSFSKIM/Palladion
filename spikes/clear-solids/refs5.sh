# What is missing of the exact pictures and the views, one piece after another; frames that are there are skipped
export BOUNCES=1024
piece() { for k in 1 2 3 4 5 6 7 8; do $CARD $CS "$@"; r=$?; [ $r = 75 ] || [ $r = 124 ] || break; done; }
for n in tumbler optics gems specimen whisky clock; do s=stage/$n g=2-9; [ $n = clock ] && s=~/film-light/stage/clock g=8-15
  b=exact:blur,$g,1024,8192,blur; [ $n = specimen ] && b=; piece $s 960x540 out/$n view:view,$g,4096 exact:exact,$g,512,8192 $b; done
