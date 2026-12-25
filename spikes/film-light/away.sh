# away.sh ALIAS NAME COMMAND: runs COMMAND on ALIAS apart from the connection, which may break, and prints its log when it ends (~/film-light/log/NAME)
# `. away.sh` with REACH=1 gives only `reached`. A try to connect is never repeated for ever: on l40s each one that finds no open login sends a push to a person's phone, so there
# none is made without one (exit 75: the job runs on, its log can be read later), and elsewhere it ends after ten that failed in a row.
reached() { # ALIAS COMMAND...: the command, again while the connection fails; its own exit code otherwise
  local h=$1 k rc; shift
  for k in 1 2 3 4 5 6 7 8 9 10; do
    [ "$h" != l40s ] || ssh -O check dsmlp 2>/dev/null || { echo "$h: no open login; not tried" >&2; return 75; }
    "$@"; rc=$?
    [ $rc = 255 ] || [ $rc = 12 ] || [ $rc = 30 ] || return $rc
    sleep $((5 * k))
  done
  echo "$h: ten tries failed" >&2; return 75
}
[ -n "$REACH" ] && return 0
h=$1 n=$2; shift 2; S="timeout 100 ssh -o ConnectTimeout=60 $h"; c=$(printf '%s' "$*" | base64 | tr -d '\n')
reached $h $S "mkdir -p film-light/log && cd film-light && rm -f log/$n.done && echo $c | base64 -d > log/$n.sh && (setsid nohup bash -c 'bash log/$n.sh > log/$n 2>&1; echo \$? > log/$n.done' > /dev/null 2>&1 < /dev/null &)" < /dev/null || exit
while :; do reached $h $S "for k in \$(seq 40); do [ -e film-light/log/$n.done ] && exit 0; sleep 2; done; exit 1" 2>/dev/null; rc=$?; [ $rc = 0 ] && break; [ $rc = 75 ] && { echo "$h: not reached; log/$n there will hold the result" >&2; exit 75; }; done
reached $h $S "cat film-light/log/$n; echo exit \$(cat film-light/log/$n.done)"
