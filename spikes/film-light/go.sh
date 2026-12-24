# go.sh ALIAS [--timed] COMMAND...: sends the sources to ~/film-light/src on ALIAS and runs on-l4.sh there. $FL is the program.
h=$1; shift; here=$(cd "$(dirname "$0")" && pwd)
rsync -a "$here"/*.{slang,cpp,h,sh,txt,py} "$here"/../../cpp/render/frame/colour/agx_film_contrast.spi1d "$here"/../../perf/tools/mark.sh $h:film-light/src/ || exit 1
ssh $h "bash ~/film-light/src/on-l4.sh $(printf '%q ' "$@")"
