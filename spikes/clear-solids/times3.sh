# times3.sh SCENE...: the form as it stands, 1080p, an L4 whose core clock is held at 1200 MHz; palladion-l4 under the lock, one turn
for n in "$@"; do [ -e stage/$n/meta.txt ] || nice $PY src/solids.py $n stage/$n; done
cat > log/times3.in <<E
trap 'sudo -n nvidia-smi -i 0 -rgc > /dev/null; kill \$w' EXIT INT TERM HUP
sudo -n nvidia-smi -i 0 -lgc 1200,1200
nvidia-smi --query-gpu=clocks.sm,power.draw,utilization.gpu --format=csv,noheader,nounits -lms 200 > log/clocks & w=\$!
W=12
for n in $@; do echo "== \$n"; mkdir -p out/time/\$n
\$CS stage/\$n 1920x1080 out/time/\$n time:6,warm=\$W,times=60,there=12 time:6,warm=0,times=60,there=12,form=-DDULL=1 time:6,warm=0,times=60,there=24,form=-DDULL=1 time:6,warm=0,times=60,faces=12,there=12,form=-DDULL=1 thrown:t,6-6,kind=cells,paths=8,times=60 thrown:t64,6-6,kind=cells,cells=64,paths=8,times=60 2>&1 | grep '^."time\|^."thrown\|vk\|fail\|rror' | cut -c 3-; W=4; done
rm -rf out/time
awk -F', ' '\$3 > 50 { n++; c += \$1; p += \$2; if (\$1 < 1190) low++ } END { print "busy samples", n, "clock, mean", c / n, "MHz, below", low + 0, "power, mean", p / n, "W" }' log/clocks
E
$CARD bash log/times3.in
