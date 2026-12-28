bash perf/workloads/debris/build.sh || exit 1; T=$PWD/build/release/bin/pld-frame-stages
ls a7walk/keep/*.pldn | xargs -P 1 -I{} bash -c 'echo "$(basename {}) $('$T' alone vulkan_core 1920 1080 film {} 40 6 2>&1 | grep "^ALONE" | cut -c1-300)"' > held.txt
grep -c ALONE held.txt; python3 - <<'P'
import re
r=[]
for l in open('held.txt'):
    m=re.findall(r'stays ([-0-9.]+) MB',l); w=re.findall(r'(?:another|once) ([0-9.]+) ms',l)
    if len(m)==2 and len(w)==2: r.append((float(m[1])-float(m[0]),*map(float,m),*map(float,w),l.split()[0]))
for x in sorted(r,reverse=True)[:88]: print(*x)
P
uptime
