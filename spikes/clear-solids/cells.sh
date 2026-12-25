n=$1; a=(); m=(); for c in 32,parts=2 64,parts=1 64,parts=3 128,parts=1 128,parts=2 64,parts=2,spread=.45 64,parts=2,spread=.8 64,parts=2,most=8; do k=c${c//[,=.]/}; rm -rf out/$n/$k; a+=("thrown:$k,5-6,kind=cells,times=5,cells=$c"); m+=($k); done
$CARD $CS stage/$n 960x540 out/$n "${a[@]}" 2>&1 | grep '"frame":5\|rror' | cut -c1-200; $PY src/score.py out/$n 960x540 ttruth "${m[@]}"
