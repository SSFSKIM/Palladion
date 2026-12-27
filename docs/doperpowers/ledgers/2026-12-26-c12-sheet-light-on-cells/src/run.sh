#!/bin/bash
# The trial's runs, from the directory that holds src/: builds `cells` and writes still.jsonl, motion.jsonl, shutter.jsonl and out/.
#   run.sh still|motion|shutter|all [SCENES]
set -e
cd "$(dirname "$0")/.."
mkdir -p out png
g++ -std=c++20 -O3 -march=native -fno-math-errno -fno-trapping-math -o cells src/cells.cpp -lpthread
what=${1:-all} scenes=${2:-all}
exact=c2.even,c4.even,c8.even,c2.bends,c4.bends,c8.bends,c4.even.ring,c4.bends.ring,c4.even.whole,c4.bends.whole,c4.even.whole.met,c4.bends.whole.met,c4.bends.whole.met2,c4.bends.whole.met4
exact=$exact,c2.bends.whole.met,c8.bends.whole.met,c4.bends.whole.met.straight,c8.bends.whole.met.straight,c4.bends.whole.met.sheet,c4.even.light,c4.bends.light,c4.even4,c4.bends4,c4.spread25.whole.met,c4.spread25.whole.met2,c4.spread25.whole.met4,c8.spread25.whole.met2,c8.spread10.whole.met4,c8.even.whole.met
grain=c4.even.r16,c4.bends.r16,c4.spread6.r16,c4.spread25.r16,c4.spread25.r32,c4.spread25.whole.r2,c4.spread25.whole.r8,c4.spread25.whole.r32
grain=$grain,c4.spread25.whole.met.r2,c4.spread25.whole.met.r4,c4.spread25.whole.met.r8,c4.spread25.whole.met.r16,c4.spread25.whole.met.r32,c2.spread25.whole.met.r8,c8.spread25.whole.met.r8,c8.spread25.whole.met.r32
if [ $what = still ] || [ $what = all ]; then nice ./cells src/scenes.txt still out $scenes $exact,$grain > still.jsonl; fi
if [ $what = shutter ] || [ $what = all ]; then nice ./cells src/scenes.txt shutter out > shutter.jsonl; fi
if [ $what = motion ] || [ $what = all ]; then
  : > motion.jsonl
  vs=c4.bends,c4.bends.whole.met,c8.bends.whole.met,c4.bends.whole.met.sheet
  nice ./cells src/scenes.txt motion out column_large_lamp,hand_large_lamp,sky_wall,leaves_large_lamp back 10 $vs >> motion.jsonl
  for by in camera light; do nice ./cells src/scenes.txt motion out column_large_lamp,column_small_lamp,near_lamp,glancing_80_turned,hand_sun,sky_wall,threads,star $by 10 $vs >> motion.jsonl; done
  for by in back light; do nice ./cells src/scenes.txt motion out column_large_lamp,hand_sun $by 6 c4.spread25.whole.met.r16,c4.spread25.whole.met.r32,c8.spread25.whole.met.r32 >> motion.jsonl; done
fi
