# go.sh ALIAS [--now | --timed] COMMAND...: sends the sources to ~/film-light/src on ALIAS and runs on-l4.sh there. $FL is the program. NAME: the log's name there; LIMIT: seconds a command may take (600).
h=$1; shift; here=$(cd "$(dirname "$0")" && pwd)
REACH=1 . "$here/away.sh"
reached $h rsync -a --timeout=60 "$here"/*.{slang,cpp,h,sh,txt,py} "$here"/../../cpp/render/frame/colour/agx_film_contrast.spi1d "$here"/../../perf/tools/mark.sh $h:film-light/src/ || exit
bash "$here/away.sh" $h ${NAME:-go$$} "LIMIT=${LIMIT:-600} bash ~/film-light/src/on-l4.sh $(printf '%q ' "$@")"
