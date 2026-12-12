"""Summary of run_timing.py's record (V10 for C3, 2026-12-12).  python3 -I timing_summary.py TIMING.jsonl"""
import json, statistics as st, sys, collections as C
R = [json.loads(l) for l in open(sys.argv[1])]
start, end = R[0], R[-1]
by = C.defaultdict(lambda: C.defaultdict(list))
imp, mods, pld = [], {}, C.defaultdict(list)
for d in R:
    if d["t"] == "import_palladion":
        imp.append(d["s"])
    elif d["t"] == "pass" and d["rc"] == 0:
        b = by[d["scene"]]
        b["imports"].append(d["imports_s"]); b["construct"].append(d["construct_s"]); b["to_wire"].append(d["to_wire_s"])
        b["sum"].append(d["imports_s"] + d["construct_s"] + d["to_wire_s"]); b["wall"].append(d["wall_s"])
        mods[d["scene"]] = (d["imported_by_imports"], d["imported_by_construct"], d["imported_by_to_wire"], d["wire_bytes"])
    elif d["t"] == "build":
        pld[d["scene"]].append((d["rc"], d["s"], d["err"][:90]))
    elif d["t"] == "runner" and d["rc"] == 0:
        by[d["scene"]]["daemon_build"].append(d["build_s"]); by[d["scene"]]["runner_wall"].append(d["wall_s"])
med = st.median
ms = lambda x: f"{1000 * x:8.1f}"
def spread(v):
    m = med(v)
    return "*" if m > 0 and (max(v) - min(v)) / m > 0.2 else " "
P = print
P("# The Python side's one pass of a scene, split in three, beside the build of its wire (V10 for C3, 2026-12-12).")
P("# A RUN, on trunk's supported examples, none of which has a bake: a proxy for the owner's bake scenes, not a measurement of them.")
P(f"# Host: palladion-cpu (64 vCPU, shared), through tools/on. Head: {start['head']}. Started {start['utc']}, ended {end['utc']}.")
P(f"# One-minute/five/fifteen load at start {' '.join(start['load'])}, at end {' '.join(end['load'])} (other sessions' work; not idle).")
P(f"# Population: examples/SUPPORTED's {len(start['scenes']) - len(start['outside_supported'])} scenes; outside the list, in their own table: "
  f"{', '.join(start['outside_supported'])} (the only other example with a script; no registered parity scene is a runnable script).")
P("# Each part a median of 3 fresh interpreters, one scene at a time, not niced, after one untimed warm-up pass per scene")
P("# (it starts this checkout's palladiond, under its own PALLADION_RUNTIME_DIR; a second builder process would meet it warm).")
P("# Parts, in ms, from the parent's CLOCK_MONOTONIC just before it spawns the process:")
P("#   imports   = interpreter start + the script's leading imports and sys.path lines, as it runs them;")
P("#   construct = the rest of its top level (no __main__ block), then palladion.run's argument (scene or build());")
P("#   to_wire   = scene.to_wire(), the compile;  sum = the three.")
P("# daemon build = the build job's seconds from the report of `python3 scene.py --out DIR` (the gate's command, no artifact")
P("#   flag: a build through the warm daemon, typesetting included); pld-ir build = the daemon-free `pld-ir build`, which")
P("#   refuses a scene whose package needs typesetting (PACKAGE_INVALID: the daemon typesets), so it is given where it builds.")
P("# Python's interpreter runs without -I, as the gate runs the scripts (tools/env's PYTHONPATH carries palladion_materializer).")
P(f"# `python3 -c \"import palladion\"` alone, median of 3: {ms(med(imp)).strip()} ms (runs {', '.join(ms(x).strip() for x in imp)}; "
  f"{'spread above 20%' if (max(imp) - min(imp)) / med(imp) > 0.2 else 'spread within 20%'}), timed from spawn to exit.")
st0 = [d["start_to_main_ns"] / 1e6 for d in R if d["t"] == "pass" and d["rc"] == 0]
P(f"# Of the imports part, the interpreter's own start (spawn to the harness's first line): median {med(st0):.1f} ms over all runs.")
P("# A * after a median: its three runs spread by more than 20% of it.")
P("")
def table(names, title):
    P(f"## {title}")
    P(f"{'scene':18} {'imports':>9} {'construct':>10} {'to_wire':>9} {'sum':>9} {'daemon build':>13} {'pld-ir build':>13} {'sum/build':>10} {'wire B':>8}")
    for s in names:
        b = by[s]
        ok = [x[1] for x in pld[s] if x[0] == 0]
        pl = f"{ms(med(ok))}{spread(ok)}" if ok else "  refused "
        P(f"{s:18} {ms(med(b['imports']))}{spread(b['imports'])} {ms(med(b['construct']))}{spread(b['construct'])}  "
          f"{ms(med(b['to_wire']))}{spread(b['to_wire'])} {ms(med(b['sum']))}{spread(b['sum'])}     {ms(med(b['daemon_build']))}{spread(b['daemon_build'])}    {pl:>10} "
          f"{med(b['sum']) / med(b['daemon_build']):9.0f}x {mods[s][3]:8d}")
    P("")
sup = [s for s in start["scenes"] if s not in start["outside_supported"]]
table(sup, "Supported scenes (examples/SUPPORTED)")
table(start["outside_supported"], "Outside the supported list")
def q(v, p):
    v = sorted(v); k = (len(v) - 1) * p; f = int(k); return v[f] + (v[min(f + 1, len(v) - 1)] - v[f]) * (k - f)
P(f"## Over the {len(sup)} supported scenes (each scene's median; p90 interpolated, so with 5 scenes it lies between the two largest)")
P(f"{'':22} {'median':>9} {'p90':>9} {'max':>9}")
for part in ("imports", "construct", "to_wire", "sum", "daemon_build", "runner_wall"):
    v = [med(by[s][part]) for s in sup]
    P(f"{part:22} {ms(med(v))} {ms(q(v, .9))} {ms(max(v))}   ms")
v = [med(by[s]["sum"]) / med(by[s]["daemon_build"]) for s in sup]
P(f"{'sum / daemon build':22} {med(v):8.0f}x {q(v, .9):8.0f}x {max(v):8.0f}x")
v = [med(by[s]["imports"]) / med(by[s]["sum"]) for s in sup]
P(f"{'imports / sum':22} {100 * med(v):8.0f}% {100 * q(v, .9):8.0f}% {100 * max(v):8.0f}%")
P("")
P("# runner_wall: the whole `python3 scene.py --out DIR` process (pass, build through the daemon, report), for scale.")
P("")
P("## Modules each part newly imports (top-level names; the interpreter's own at start left out)")
P("# Outside the standard library, the imports part brings in numpy, flatbuffers and palladion in every scene; the")
P("# construction brings in palladion_materializer where the scene narrates (foundation_seams, circle_area).")
for s in start["scenes"]:
    a, c, w, _ = mods[s]
    big = lambda xs: ", ".join(x for x in xs if not x.startswith("_")) or "-"
    P(f"{s}: imports: {big(a)}")
    P(f"{'':{len(s)}}  construct: {big(c)}")
    P(f"{'':{len(s)}}  to_wire: {big(w)}")
P("")
P("## pld-ir build outcomes (rc, seconds, message) per scene")
for s in start["scenes"]:
    P(f"{s}: " + "; ".join(f"rc {r} {ms(x).strip()} ms{(' ' + e) if e else ''}" for r, x, e in pld[s]))
