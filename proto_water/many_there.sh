one() { IFS='|' read -r n o f <<<"$1"; mkdir -p ~/water/$T/$n.d; SEA="$o" timeout 100 python3 proto_water/scene.py --out ~/water/$T/$n.d --build 2>&1 | grep -E "^[a-z]+: peak|rror|refus|SHADER" | grep -v ADVICE | head -8
  timeout 110 palladion frame ~/water/$T/$n.d/scene.pldn --preset master-1080p --size $SIZE --frame ${f:-24} --png ~/water/$T/$n.png --no-cache 2>&1 | grep -v '"png"' | tail -3; }
while read -r l; do one "$l" & done < ~/water/$T.list; wait
