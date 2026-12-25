# forms.sh SCENE FRAMES EXACT NAME:key=value,...  ...: lean forms of one scene, scored in codes and as seen
n=$1 f=$2 e=$3; shift 3; L=; m=(); for v in "$@"; do k=${v%%:*}; rm -rf out/$n/$k; L="$L $k,lean=2,${v#*:}"; m+=($k); done
STAGE=${STAGE:-} bash src/sweep.sh $n $f $e $L; [ -n "$SEEN" ] && bash src/seen.sh $n $e "${m[@]}" 2>&1 | tail -n ${#m[@]}
