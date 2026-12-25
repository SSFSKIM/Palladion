# sweep.sh SCENE FRAMES EXACT FORM...: forms (NAME,key=value...) of one scene, then score.py. STAGE: another folder than stage/SCENE
n=$1 f=$2 e=$3; shift 3; a=(); m=(); for c in "$@"; do a+=("form:${c%%,*},$f,exact=$e,${c#*,}"); m+=(${c%%,*}); done
$CARD $CS ${STAGE:-stage/$n} 960x540 out/$n "${a[@]}" 2>&1 | grep -v "shapes\|^NVIDIA" | cut -c1-260
$PY src/score.py out/$n 960x540 $e "${m[@]}"
