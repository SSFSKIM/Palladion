"""Upper bound on Y rebuild rounds per bake scene, from V10 decisive record (read-only).
python3 -I rounds.py decisive-scenes.json decisive.jsonl decisive2.jsonl > rounds.out
A traced updater T moves into the bake in a round when: a bake reads its drawn write (b.writers names T); it keeps
state and reads a bake write; the body edits its state between plays (Do move); or another updater or a play changes
its kept state (export). Moves iterate to a fixpoint; round k = moves first possible once round k-1 moves are bakes.
Edges are Manim-run reads (the steps pass), so a chain the trace already shows counts too: an upper bound."""
import json, sys, collections
POP = json.load(open(sys.argv[1]))["groups"]
group = {(r["video"], r["unit"], r["scene"]): (g, set(r["baked"])) for g, rows in POP.items() for r in rows}
ups = collections.defaultdict(dict)
for path in sys.argv[2:]:
    with open(path) as f:
        for l in f:
            if "\"t\": \"updater\"" not in l[:40]:
                continue
            d = json.loads(l)
            sk = (d["video"], d["unit"], d["scene"])
            if sk not in group or not d.get("author"):
                continue
            k = d["qualname"] + "@" + str(d["line"])
            u = ups[sk].setdefault(k, {"reads": set(), "state": False, "do": False, "export": False})
            for who in d.get("writers") or {}:
                w = who.split(" | ")[0].rsplit(" on ", 1)[0]
                q, _, ln = w.partition(" @ ")
                u["reads"].add(f"{q}@{ln}")
            u["state"] |= bool(d.get("state"))
            u["do"] |= bool(d.get("body_edits"))
            u["export"] |= "state, by another updater or the play" in (d.get("external_by") or {})
res = collections.defaultdict(collections.Counter); ex = collections.defaultdict(list)
for sk, (g, baked) in group.items():
    U = ups.get(sk, {})
    bake = set(baked)
    traced = {k for k in U if k not in baked}
    rnd = 0; moved_by_round = []
    while True:
        new = set()
        for t in traced:
            u = U[t]
            if any(t in U[b]["reads"] for b in bake if b in U) or (u["state"] and u["reads"] & bake) \
                    or (rnd == 0 and (u["do"] or u["export"])):
                new.add(t)
        if not new:
            break
        moved_by_round.append(new); bake |= new; traced -= new; rnd += 1
    res[g]["scenes"] += 1
    res[g][f"rounds={min(rnd, 3)}"] += 1
    if rnd >= 2:
        ex[g].append((sk, [sorted(m) for m in moved_by_round]))
for g in ("core", "sample", "control"):
    print(g, dict(sorted(res[g].items())))
print("# scenes whose moves need two or more rounds (rnd>=2), core:")
for sk, m in ex["core"]:
    print(" ", "/".join(sk), m)
print("# sample:", len(ex["sample"]))
