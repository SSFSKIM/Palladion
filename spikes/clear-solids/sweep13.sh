for n in "$@"; do echo "== $n"; T="warm=0,times=60,there=8,least_there=.05"; a=(time:6,warm=12,times=40,there=8,least_there=.05); for v in "-DPACKED=0" "-DGLOSS=0" "-DVIEW=0" "-DGLOSS=0 -DTWICE=1" "-DVIEW=0 -DTWICE=1"; do a+=("time:6,$T,form=$v"); done
$CARD $CS stage/$n 1920x1080 out/$n "${a[@]}" 2>&1 | grep '^."time\|vk\|fail' | cut -c 9-; done
