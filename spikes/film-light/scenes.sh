# scenes.sh OUT DAEMON: the four lit example scenes as packages (DAEMON: a palladiond of this schema), and their stretches (stage.cpp)
O=$1; mkdir -p $O/pkg $O/stage; export PALLADION_DAEMON=$2 PALLADION_RUNTIME_DIR=$(mktemp -d /tmp/fl-rt.XXXX)
one() { python3 examples/$1/scene.py --build --out $O/pkg/$1 > $O/pkg/$1.log 2>&1 || { tail -3 $O/pkg/$1.log; return 1; }
  build/release/bin/pld-film-stage $(ls $O/pkg/$1/*.pldn | head -1) $2 $3 8 180 $O/stage/$1; }
one classroom 276 48 & one gearbox 276 48 & one diorama 276 48 & one ripple 276 48 & wait
$(dirname $2)/palladion daemon stop > /dev/null 2>&1
du -sh $O/stage/*
