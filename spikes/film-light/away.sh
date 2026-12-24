# away.sh ALIAS NAME COMMAND: runs COMMAND on ALIAS apart from the connection, which may break, and prints its log when it ends (~/film-light/log/NAME)
h=$1 n=$2; shift 2; S="timeout 100 ssh -o ConnectTimeout=60 $h"; c=$(printf '%s' "$*" | base64 | tr -d '\n')
until $S "mkdir -p film-light/log && cd film-light && rm -f log/$n.done && echo $c | base64 -d > log/$n.sh && (setsid nohup bash -c 'bash log/$n.sh > log/$n 2>&1; echo \$? > log/$n.done' > /dev/null 2>&1 < /dev/null &)" < /dev/null; do sleep 5; done
until $S "test -e film-light/log/$n.done" 2>/dev/null; do sleep 6; done
until $S "cat film-light/log/$n; echo exit \$(cat film-light/log/$n.done)"; do sleep 5; done
