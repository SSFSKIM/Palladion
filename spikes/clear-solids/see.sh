# see.sh ALIAS NAME.png ARGUMENTS OF look.py...: fetches it to ~/.local/share/palladion-clear-solids/look
h=$1 n=$2; shift 2; d=~/.local/share/palladion-clear-solids/look; mkdir -p $d
timeout 100 ssh $h "cd clear-solids && venv/bin/python src/look.py $*" > $d/$n && ls -la $d/$n | awk '{print $5, $9}'
