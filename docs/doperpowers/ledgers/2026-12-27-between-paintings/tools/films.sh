# The films side by side: films.sh smith|girl -> ../films/*.mp4
cd "$(dirname "$0")/.."; mkdir -p films; P=v/bin/python; A="1  As in the film: each painting held"; B="2  Plain interpolation between the paintings"; C="3  The video model's own picture"; D="4  Motion by match or model, paint from the paintings"
S=60,30,880,690; G=560,130,1500,864; go() { [ -e "films/$1" ] || $P tools/side.py "films/$1" "${@:2}"; }
if [ "${1:-smith}" = smith ]; then
  go smith-four-ways.mp4 $S 2 940 2 "$A=out/wipe_asis" "$B=out/wipe_rife" "$C=out/wipe_gap16_guide" "$D=out/wipe_mixed_paint"
  go smith-moves-given-time.mp4 $S 3 800 2 "As in the film=out/wipe_asis" "Continuous, at the film's own moments=out/wipe_mixed_paint" "Continuous, moves given part of the standing=out/wipe_mixed_paint_spread" &
  go smith-full-before.mp4 0,0,1536,864 1 1536 1 "As in the film=out/wipe_asis"; go smith-full-after.mp4 0,0,1536,864 1 1536 1 "Continuous=out/wipe_mixed_paint_spread"; wait
elif [ "$1" = girl3 ]; then
  go girl-with-three-drawings-more.mp4 $G 2 940 4 "$A=out/girl_asis" "$B=out/girl_rife" "3  Motion by match or model, the film's 15 paintings=out/girl_mixed11_paint" "4  The same with three drawings more=out/girl3_mixed_paint"
  go girl-full-after-three-more.mp4 0,0,1536,864 1 1536 2 "Continuous, three drawings more=out/girl3_mixed_paint"
else
  go girl-four-ways.mp4 $G 2 940 4 "$A=out/girl_asis" "$B=out/girl_rife" "$C=out/girl_gap16_guide" "$D=out/girl_mixed11_paint"
  go girl-full-before.mp4 0,0,1536,864 1 1536 2 "As in the film=out/girl_asis"; go girl-full-after.mp4 0,0,1536,864 1 1536 2 "Continuous=out/girl_mixed11_paint"
fi
mkdir -p ~/.local/share/c2-between/keep/films; cp films/* ~/.local/share/c2-between/keep/films/; ls -la films
