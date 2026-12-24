import json,sys
rows=[json.loads(l) for l in open(sys.argv[1])]
forms=sys.argv[2].split(",") if len(sys.argv)>2 else [k for k in rows[0]["error"]]
print(f"{'':20s}"+"".join(f"{f[:9]:>10s}" for f in forms))
for r in rows:
    if "error" not in r: continue
    print(f"{r['file'].split('/')[-1]:20s}"+"".join(f"{r['error'][f][0]:10.3f}" for f in forms))
if "visible" in rows[0]:
    print("OKLab x 100: the worst hundredth of a frame's pixels / of the pixels with an edge begins at")
    for r in rows:
        if "visible" in r: print(f"{r['file'].split('/')[-1]:20s}"+"".join(f"{r['visible'][f][0]:5.1f}{r['visible'][f][2]:5.1f}" for f in forms if f != "truth"))
print("to mean of shown / own stats")
for r in rows:
    if "error" not in r: continue
    print(f"{r['file'].split('/')[-1]:20s} today {r['to_mean_of_shown']['today'][0]:.3f} truth {r['to_mean_of_shown']['truth'][0]:.3f} area16 {r['to_mean_of_shown']['area16'][0]:.3f} | tris {r['triangles']/1e3:.0f}k glass {r['glass_triangles']/1e3:.0f}k cards {r['cards']} edge4 {r['edge4']:.3f} true {r['edge_true']:.3f} near {r['near_open']:.3f} tiles8 {r['tiles_edge']:.2f} own {r['own_tris']:.2f} neart {r['near_tris']:.2f} grown {r['grown_tris']:.2f}")
print("triangles a pixel near an edge, by form; tiles of 8 x 8 with an edge and the triangles they name (half, 90%, 99%, most; all)")
for r in rows:
    if "tile_named" in r and r["near_open"]:
        print(f"{r['file'].split('/')[-1]:20s} " + " ".join(f"{k} {r[k]/r['near_open']:.1f}" for k in ("near_tris","ring_tris","index_tris","index_grown","grown_tris","tile_tris")) + f" | {r['open_tiles']} {r['tile_named']} {r['tile_named_all']/1e3:.0f}k | surfaces a pixel by 4, 8, 64: {r.get('shades')}")
print("a white label along the outline, rms at those pixels: four samples, areas with the label at four, areas with it at 64")
for r in rows:
    if "label" in r: print(f"{r['file'].split('/')[-1]:20s} {r['label']}")
