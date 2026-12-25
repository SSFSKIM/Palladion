# times2.sh SCENE...: variants of the lean form at 1080p on an L4 whose core clock is held at 1200 MHz (its power limit lets it hold that); palladion-l4 under the lock, one turn
cat > log/times2.in <<E
trap 'sudo -n nvidia-smi -i 0 -rgc > /dev/null; kill \$w' EXIT INT TERM HUP
sudo -n nvidia-smi -i 0 -lgc 1200,1200
nvidia-smi --query-gpu=clocks.sm,power.draw,utilization.gpu --format=csv,noheader,nounits -lms 200 > log/clocks & w=\$!
W=12
for n in $@; do echo "== \$n"; a=(); for v in $V; do a+=("time:6,warm=\$W,times=50,\$v"); W=0; done
\$CS stage/\$n 1920x1080 out/\$n "\${a[@]}" 2>&1 | grep '^."time\|vk\|fail\|rror' | cut -c 9-; W=5; done
awk -F', ' '\$3 > 50 { n++; c += \$1; p += \$2; if (\$1 < 1190) low++ } END { print "busy samples", n, "clock, mean", c / n, "MHz, below", low + 0, "power, mean", p / n, "W" }' log/clocks
E
$CARD bash log/times2.in
