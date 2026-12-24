# films.sh STAGE OUT SIZE NAME,FROM-TO,... ...: films of one stage, then judge.py on them
s=$1 o=$2 z=$3; shift 3; export REFS=$HOME/film-light/refs
$FL stage/$s $z out/$o "${@/#/film:}" 2>&1 | grep -v "shapes built"
~/.local/bin/uv run -q --with numpy python src/judge.py ${z%x*} ${z#*x} out/$o $(for f in "$@"; do echo ${f%%,*}; done | grep -v '^ref$')
