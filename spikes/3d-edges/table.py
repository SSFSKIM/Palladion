import json,sys
rows=[json.loads(l) for l in open(sys.argv[1])]
forms=sys.argv[2].split(",") if len(sys.argv)>2 else [k for k in rows[0]["error"]]
print(f"{'':20s}"+"".join(f"{f[:9]:>10s}" for f in forms))
for r in rows:
    if "error" not in r: continue
    print(f"{r['file'].split('/')[-1]:20s}"+"".join(f"{r['error'][f][0]:10.3f}" for f in forms))
print("to mean of shown / own stats")
for r in rows:
    if "error" not in r: continue
    print(f"{r['file'].split('/')[-1]:20s} today {r['to_mean_of_shown']['today'][0]:.3f} truth {r['to_mean_of_shown']['truth'][0]:.3f} area16 {r['to_mean_of_shown']['area16'][0]:.3f} | tris {r['triangles']/1e3:.0f}k glass {r['glass_triangles']/1e3:.0f}k cards {r['cards']} edge4 {r['edge4']:.3f} true {r['edge_true']:.3f} near {r['near_open']:.3f} tiles8 {r['tiles_edge']:.2f} own {r['own_tris']:.2f} neart {r['near_tris']:.2f} grown {r['grown_tris']:.2f}")
