# thrown.sh SCENE FRAMES [CELLS...]: the four forms of the thrown light beside each other, against many rays
n=$1 f=$2; for k in tnone tstraight tcells ttruth; do rm -rf out/$n/$k; done
$CARD $CS stage/$n 960x540 out/$n thrown:tnone,$f,kind=none thrown:tstraight,$f,kind=straight thrown:tcells,$f,kind=cells,times=5 thrown:ttruth,$f,kind=truth 2>&1 | grep -v "shapes\|NVIDIA" | cut -c1-260
$PY -c "import numpy as np,glob; [np.ones(960*540,np.float32).tofile(x[:-3]+'share') for x in glob.glob('out/$n/ttruth/*.f32')]"; $PY src/score.py out/$n 960x540 ttruth tnone tstraight tcells
