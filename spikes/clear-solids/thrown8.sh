n=$1; for k in none straight cells truth; do rm -rf out/$n/t$k; done
for f in 2-3 4-5 6-7 8-9; do $CARD $CS stage/$n 960x540 out/$n thrown:tnone,$f,kind=none thrown:tstraight,$f,kind=straight thrown:tcells,$f,kind=cells thrown:ttruth,$f,kind=truth 2>&1 | grep rror; done
$PY -c "import numpy as np,glob; [np.ones(960*540,np.float32).tofile(x[:-3]+'share') for x in glob.glob('out/$n/ttruth/*.f32')]"
$PY src/score.py out/$n 960x540 ttruth tnone tstraight tcells; bash src/seen.sh $n ttruth tnone tstraight tcells 2>&1 | grep " 8 "
