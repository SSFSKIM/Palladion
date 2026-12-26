#!/bin/bash
# get.sh <shot> <variant> [finish keys...]: finish on the machine that drew it (FROM=, the L40S by default) what the farm drew there, make clips/<shot>-<variant>.mp4 there and bring it; PNG=1 brings the pictures too, to frames/<shot>/<variant>-full/
# The work runs there by itself and is asked after: a line that drops costs nothing.
S=$1; V=$2; shift 2; cd "$(dirname "$0")/.."; mkdir -p clips; H=${FROM:-l40s}; K="${*:-bloom=.08 halation=.03 vignette=.2 grain=.006}"; T=fin-$S-$V
N="nice -n 10"; [[ $H == palladion-l4* ]] && N="~/bin/l4-run --background --name C5-cinematic-3d:_finish --limit 10 --cores 4 --gb 8 -- nice"
go() { for i in 1 2 3 4 5 6; do timeout ${W:-60} "$@" && return; sleep 10; done; return 1; }
go rsync -a -e "ssh -o ConnectTimeout=50" src/finish.py src/film.py $H:cin3d/src/ || exit 1
go ssh -o ConnectTimeout=50 $H "cd ~/cin3d && mkdir -p clips && { [ -f $T.run ] || { rm -f $T.done; touch $T.run; setsid nohup bash -c '$N venv/bin/python src/finish.py exr/$S/$V png/$S/$V $K --jobs 3 --mp4 clips/$S-$V.mp4; echo \$? > $T.done; rm -f $T.run' > $T.log 2>&1 < /dev/null & }; }" || exit 1
for i in $(seq 1 180); do sleep 20; r=$(timeout 60 ssh -o ConnectTimeout=50 $H "cat ~/cin3d/$T.done 2>/dev/null"); [ -n "$r" ] && break; done
[ "$r" = 0 ] || { echo "finish ended with '$r'"; timeout 60 ssh $H "tail -5 ~/cin3d/$T.log"; exit 1; }
W=400 go rsync -a --partial --timeout=90 $H:cin3d/clips/$S-$V.mp4 clips/ || exit 1
[ -z "$PNG" ] || { mkdir -p frames/$S/$V-full; W=900 go rsync -a --timeout=90 $H:cin3d/png/$S/$V/ frames/$S/$V-full/; }
ls -la clips/$S-$V.mp4; ffprobe -v error -count_packets -select_streams v -show_entries stream=width,height,nb_read_packets -of csv clips/$S-$V.mp4
