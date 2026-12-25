n=$1; a=(); for k in none straight cells truth; do rm -rf out/$n/t$k; a+=("thrown:t$k,2-9,kind=$k"); done; $CARD $CS stage/$n 960x540 out/$n "${a[@]}" 2>&1 | grep rror
$PY -c "import numpy as np,glob; [np.ones(960*540,np.float32).tofile(x[:-3]+'share') for x in glob.glob('out/$n/ttruth/*.f32')]"
$PY src/score.py out/$n 960x540 ttruth tnone tstraight tcells; bash src/seen.sh $n ttruth tnone tstraight tcells 2>&1 | tail -4
