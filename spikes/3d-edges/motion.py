import json, sys
forms = "truth today area4 area8 area2x2 area16m area64 clip_tile clip_tile_ring clip_tile64 clip_tile_ring64".split()
print(f"{'rms, worst':28s}" + "".join(f"{f[:14]:>15s}" for f in forms))
for r in map(json.loads, open(sys.argv[1])):
    if "motion" in r: print(f"{r['file'].split('/')[-1] + (' sliding' if any(r['pan']) else ' as filmed'):28s}" + "".join(f"{r['motion'][f][0]:9.3f},{r['motion'][f][1]:4.0f} " for f in forms))
