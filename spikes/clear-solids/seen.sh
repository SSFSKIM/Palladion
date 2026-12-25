# seen.sh SCENE EXACT NAME...: ColorVideoVDP in motion against OUT/EXACT, whole and worst place (film-light's seen.py; l40s)
n=$1 e=$2; shift 2; SKIP=1 AGAINST=$e $CARD ~/.local/bin/uv run -q ~/film-light/src/seen.py 960 540 out/$n "$@"
