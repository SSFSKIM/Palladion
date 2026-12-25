# What is still wanted of exact pictures: whisky, clock, optics with all faces followed; and with lens and shutter
export BOUNCES=1024
for n in whisky clock optics; do s=stage/$n g=2-9; [ $n = clock ] && s=~/film-light/stage/clock g=8-15
  [ -d out/$n/exact64 ] || mv out/$n/exact out/$n/exact64
  for k in 1 2 3; do $CARD $CS $s 960x540 out/$n exact:exact,$g,512,8192; r=$?; [ $r = 75 ] || [ $r = 124 ] || break; done; done
for n in tumbler gems optics whisky clock; do s=stage/$n g=2-9; [ $n = clock ] && s=~/film-light/stage/clock g=8-15
  for k in 1 2 3; do $CARD $CS $s 960x540 out/$n exact:blur,$g,1024,8192,blur; r=$?; [ $r = 75 ] || [ $r = 124 ] || break; done; done
