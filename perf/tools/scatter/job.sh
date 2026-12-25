#!/bin/bash
# job.sh NAME MINUTES < LINES: on this machine: sends the study and a list of its programs' lines (with VAR=value before them) to the shared L4 as one longer job; every step keeps its result, and what is left when the time is up starts a next job with the same list
cd "$(dirname "$0")"; H=palladion-l4-spot; n=$1; m=$2; for f in *.py; do python3 -c "import ast; ast.parse(open('$f').read())" || exit 4; done
D=3d-scatter/src-$n; for i in 1 2 3; do rsync -a --exclude 'gen_*' --exclude __pycache__ *.py *.slang *.sh $H:$D/ 2>/dev/null && break; sleep 3; done
cat | ssh $H "cat > ~/$D/list; cat > ~/$D/go.sh <<'X'
export LD_LIBRARY_PATH=\$HOME/sdk/1.4.363.1/x86_64/lib/VulkanLoader/lib OPENBLAS_NUM_THREADS=2; cd ~/$D; end=\$((SECONDS + $m * 60 - 45))
while read -r line; do [ -z \"\$line\" ] && continue; for i in 1 2 3 4 5 6 7 8; do left=\$((end - SECONDS)); [ \$left -lt 25 ] && { echo \"LEFT: \$line\"; break; }; [ \$left -gt 300 ] && p=240 || p=\$((left - 25)); echo \"== \$line\"; env PATIENCE=\$p EXACT_S=\$((p / 3 + 10)) \$(echo \"\$line\" | grep -o '^\\([A-Z_]*=[^ ]* \\)*') timeout \$((left)) ../venv/bin/python \$(echo \"\$line\" | sed 's/^\\([A-Z_]*=[^ ]* \\)*//') 2>&1 | tee .o; grep -q 'more next time' .o || break; done; done < list
X
exec ~/bin/l4-run --name '3d-light: light inside things, walks $n' --limit $m --cores 2 --gb 16 --gpu --ahead 6 -- bash ~/$D/go.sh" 2>&1 | grep -v 'mux_client\|ControlSocket\|up after\|waiting'
