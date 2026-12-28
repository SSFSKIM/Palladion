nvidia-smi --query-gpu=name,utilization.gpu,clocks.gr,power.draw --format=csv,noheader; uptime
F="wide/1/buildings_and_cities $(python3 - <<'P'
from perf.c11.landed import lot
print(*lot("fc814012c100165d35769c7d6f41f364ff12072a")[1:])
P
) unseen/1/orbits"; echo "films: $F"
python3 -u -B -m perf.c11.landed before . films-out --films $F; r=$?
nvidia-smi --query-gpu=name,utilization.gpu,clocks.gr,power.draw --format=csv,noheader; uptime; exit $r
