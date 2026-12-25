# lens.sh SCENE FRAMES STAGE: lens and shutter by the four ways of lens.slang
n=$1 f=$2 s=${3:-stage/$1}; for m in 0 1 2 3; do rm -rf out/$n/b$m; done
$CARD $CS $s 960x540 out/$n lens:b0,$f,mode=0 lens:b1,$f,mode=1 lens:b2,$f,mode=2 lens:b3,$f,mode=3 2>&1 | grep -v "shapes\|NVIDIA" | awk 'NR<3||/rror|vk|fail/' | cut -c1-200
$PY src/score.py out/$n 960x540 blur b0 b1 b2 b3; bash src/seen.sh $n blur b0 b1 b2 b3 2>/dev/null
