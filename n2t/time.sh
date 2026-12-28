# Whole films by several engines in turn on one card. FILMS, ARMS="name:dir:poolvalue ...", ORDER="name name ...", LAPS (the first two
# are left out), SIZE, PRESET. FIGS=1 also writes what products held (a lap of its own, after the timed ones). HASH=1 hashes the frames.
eval "$(tools/env --print 2>/dev/null)"; N=$PWD/n2t; O=$PWD/n2o; mkdir -p $O; : > $O/films.txt; P=$PWD/n2p; SIZE=${SIZE:-1920x1080}; PRESET=${PRESET:-master-1080p}
export PALLADION_GPU_NO_VALIDATION=1 PALLADION_GPU_SHARE_MEMORY=0; K=0; chmod +x n2b*/* 2>/dev/null
nvidia-smi --query-gpu=name,driver_version,utilization.gpu,memory.used --format=csv,noheader; uptime
for a in $ORDER; do K=$((K+1)); s=$(echo $ARMS | tr ' ' '\n' | grep "^$a:"); B=$PWD/$(echo $s | cut -d: -f2); v=$(echo $s | cut -d: -f3); unset PALLADION_GPU_POOL_PRODUCTS; [ -n "$v" ] && export PALLADION_GPU_POOL_PRODUCTS=$v
 for f in $FILMS; do
  X=/tmp/n2t-$$-$K-$f; mkdir -p -m 700 $X; export PALLADION_DAEMON=$B/palladiond PALLADION_RUNTIME_DIR=$X PALLADION_SHADERC=$PWD/n2b-pool/pld-shaderc
  rm -f $O/f.tmp; [ -n "${FIGS:-}" ] && export PALLADION_PRODUCT_FIGURES=$O/f.tmp
  $B/palladion daemon start --wait 60 > $X/start.txt 2>&1; D=$(grep -o 'pid [0-9]*' $X/start.txt | head -1 | cut -d' ' -f2); cpu() { awk '{print ($14+$15)*10}' /proc/$D/stat 2>/dev/null || echo 0; }
  for i in $(seq 25); do x=$(cpu); sleep 1; [ $(($(cpu)-x)) -lt 60 ] && break; done
  case $f in busy|rests) SH="--shutter-angle 180";; *) SH="";; esac
  for lap in $(seq 0 $((${LAPS:-6}-1))); do [ -f $O/f.tmp ] && echo "LAP $lap" >> $O/f.tmp; t=$(date +%s%N); c=$(cpu)
   timeout --foreground ${T:-240} $B/palladion master $P/$f.pldn --preset $PRESET --size $SIZE $SH --out $X/o.mp4 --no-cache > $X/o.txt 2>&1 || { echo "FAILED $a $f $lap"; tail -3 $X/o.txt | cut -c1-500; }
   echo "$K $a $f $lap $((($(date +%s%N)-t)/1000000)) $(($(cpu)-c)) $(cut -d' ' -f1 /proc/loadavg)" >> $O/films.txt; done
  [ -n "${HASH:-}" ] && echo "HASH $f $a $(md5sum < $X/o.mp4 | cut -c1-32) $(ffmpeg -v error -i $X/o.mp4 -map 0:v -f md5 - 2>/dev/null)"
  [ -f $O/f.tmp ] && gzip -c $O/f.tmp > $O/figs-$f-$a-$K.gz; $B/palladion daemon stop > /dev/null 2>&1; rm -rf $X; done; done; rm -f $O/f.tmp
uptime; python3 - $O/films.txt ${SKIP:-2} <<'P'
import sys,collections,statistics as S
d=collections.defaultdict(list)
for l in open(sys.argv[1]):
    k,a,f,lap,ms,c,load=l.split()
    if int(lap)>=int(sys.argv[2]): d[f,a].append((int(ms),int(c),k))
for (f,a),v in sorted(d.items()):
    m=[x[0] for x in v]; r=[S.median(x[0] for x in v if x[2]==k) for k in dict.fromkeys(x[2] for x in v)]
    print(f"{f:16}{a:10} n {len(m):3} median {S.median(m):8.0f} least {min(m):6} rounds {r} cpu {S.median(x[1] for x in v):.0f}")
P
