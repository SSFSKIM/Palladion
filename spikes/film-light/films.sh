# films.sh STAGE OUT SIZE COMMAND...: films (film:, or without) and references (truth:) of one stage, then judge.py on the films
s=$1 o=$2 z=$3; shift 3; export REFS=$HOME/film-light/refs
a=(); n=(); for c in "$@"; do case $c in truth:*) a+=("$c");; *) c=${c#film:}; a+=("film:$c"); n+=(${c%%,*});; esac; done
$FL stage/$s $z out/$o "${a[@]}" 2>&1 | grep -v "shapes built"
~/.local/bin/uv run -q --with numpy python src/judge.py ${z%x*} ${z#*x} out/$o $(printf '%s\n' "${n[@]}" | grep -v '^ref$')
