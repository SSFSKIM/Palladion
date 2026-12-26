#!/bin/bash
# On the host: the whole pictures small, then quarters of 1080p pictures, still and in motion.
P=../venv/bin/python
W=${1:-glow,glow4,places,tree}
for s in stream hollow screen neon fire cracks swarm near; do $P compare.py $s --exact 8192 --out=-s --ways $W; done
$P compare.py stream --big .42,.55 --out=-a --times .25,1.55,4.0 --exact 8192 --ways $W
$P compare.py stream --big .55,.2 --out=-c --times .25,1.55,4.0 --exact 8192 --ways $W
$P compare.py hollow --big .4,.5 --out=-a --times 1.3,2.0,3.6 --exact 8192 --ways $W
$P compare.py screen --big .28,.15 --out=-a --times .8,1.9,2.5 --exact 8192 --ways $W
$P compare.py neon --big .3,.2 --out=-a --times .4,.9,1.4 --exact 8192 --ways $W
$P compare.py fire --big .15,.35 --out=-a --times .7,1.8,3.0 --exact 8192 --ways $W
$P compare.py cracks --big .45,.25 --out=-a --exact 8192 --ways $W
$P compare.py swarm --big .32,.42 --out=-a --exact 8192 --ways $W
$P compare.py near --big .48,.62 --out=-a --exact 8192 --ways $W
$P moves.py stream 4.0 --big .42,.55 --out=-a --frames 12 --ways $W
$P moves.py stream 4.0 --big .55,.2 --out=-c --frames 12 --ways $W
$P moves.py hollow 2.0 --big .4,.5 --out=-a --frames 12 --ways $W
$P moves.py screen 1.6 --big .28,.15 --out=-a --frames 12 --ways $W
$P moves.py neon .6 --big .3,.2 --out=-a --frames 12 --ways $W
$P moves.py fire 1.0 --big .15,.35 --out=-a --frames 12 --ways $W
$P moves.py swarm 3.0 --hold --big .32,.42 --out=-a --frames 12 --ways $W
$P moves.py near .5 --big .48,.62 --out=-a --frames 12 --ways $W
$P moves.py cracks 1.4 --big .45,.25 --out=-a --frames 12 --ways $W
for o in .5 2; do $P shutter.py neon .6 --big .3,.2 --out=-$o --open $o --frames 4; $P shutter.py neon .6 --out=-w$o --open $o; $P shutter.py swarm 3.0 --big .32,.42 --out=-$o --open $o --frames 4; $P shutter.py swarm 3.0 --out=-w$o --open $o; done
