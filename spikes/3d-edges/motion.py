import json, sys
forms = "truth today area8 area2x2 area16m area64 clip_tile64 clip_tile_ring64 ring3 ring3_64 over8 over16".split()
print(f"{'rms, worst':28s}" + "".join(f"{f[:14]:>15s}" for f in forms))
for r in map(json.loads, open(sys.argv[1])):
    if "motion" in r: print(f"{r['file'].split('/')[-1] + (' sliding' if any(r['pan']) else ' as filmed'):28s}" + "".join(f"{r['motion'][f][0]:9.3f},{r['motion'][f][1]:4.0f} " for f in forms))
print("OKLab x 100, change between neighbouring frames that the truth's doesn't have: the worst hundredth of all pixels / of those with an edge begins at")
for r in map(json.loads, open(sys.argv[1])):
    if "flicker" in r: print(f"{r['file'].split('/')[-1] + (' sliding' if any(r['pan']) else ' as filmed'):28s}" + "".join(f"{r['flicker'][f][0]:8.1f}{r['flicker'][f][2]:6.1f} " for f in forms[1:]))
