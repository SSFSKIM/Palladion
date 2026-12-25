# seen.sh SCENE EXACT NAME...: ColorVideoVDP in motion against OUT/EXACT, whole and worst place (film-light's seen.py)
n=$1 e=$2; shift 2; U=~/.local/bin/uv; [ -x $U ] && R="$U run -q" || R=$PY
SKIP=1 AGAINST=$e $CARD $R ~/film-light/src/seen.py 960 540 out/$n "$@"
