# times.sh SCENE...: the form's passes at 1080p, one turn of the card: warm for 12 s each, then 100 times each row; at the clocks' maximum held, then as the card sets them
for n in "$@"; do [ -e stage/$n/meta.txt ] || nice $PY src/solids.py $n stage/$n; done
cat > log/times.in <<E
nvidia-smi --query-gpu=clocks.sm,power.draw,utilization.gpu --format=csv,noheader,nounits -lms 200 > log/clocks & w=\$!
for n in $@; do echo "== \$n"; bash src/hold_clocks.sh \$CS stage/\$n 1920x1080 out/\$n time:6,faces=24/12/8,least=.02,times=60 2>&1 | grep -v shapes; done
echo "== as the card sets them"; for n in $1; do \$CS stage/\$n 1920x1080 out/\$n time:6,faces=24/12,least=.02,times=60 2>&1 | grep -v shapes; done
kill \$w; awk -F', ' '\$3 > 50 { n++; a[n] = \$1; p += \$2 } END { asort(a); print "busy samples", n, "clock, middle", a[int(n / 2)], "MHz, power, mean", p / n, "W" }' log/clocks 2>/dev/null || awk -F', ' '\$3 > 50 { n++; c += \$1; p += \$2 } END { print "busy samples", n, "clock, mean", c / n, "MHz, power, mean", p / n, "W" }' log/clocks
E
$CARD bash log/times.in
