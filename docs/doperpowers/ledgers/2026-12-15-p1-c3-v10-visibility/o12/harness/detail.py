"""detail.py CASE RELEASE.json [CASEFILE.jsonl]: per aligned frame, the presence/order/box differences of an
oracle case (the admit.py oracle reader, unswitched), compressed into runs. Run under tools/env from a head tree."""
import json, os, sys, tempfile
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
_a = sys.argv[1:]; sys.argv = sys.argv[:1]
import admit, populations, common  # noqa: E402
PX = admit.PX
o = populations._oracle(); adapter, grammar = o["adapter"], o["grammar"]
sys.path.insert(0, str(common.ROOT / "tests" / "parity" / "oracle"))
import run as orun  # noqa: E402
cid = _a[0]
if len(_a) > 2:
    case = {json.loads(l)["id"]: json.loads(l) for l in open(_a[2]) if l.strip()}[cid]
else:
    case = grammar.sample(int(cid[3:]))
rel = json.loads(Path(_a[1]).read_text())
try:
    s, wire = admit._build_admitted(lambda: adapter.spell(case)[0], [], {}, "x", {})
    ok, got_b = common.engine_build(wire, Path(tempfile.mkdtemp()))
    if not ok:
        print("case", cid, "REFUSED engine", got_b["codes"], got_b["tail"][-300:]); sys.exit(0)
except SystemExit:
    raise
except Exception as e:  # noqa: BLE001
    w = common.where(e)
    print("case", cid, "REFUSED" if w.get("deliberate") else "ERROR", admit.family({**w, "outcome": "refused"}),
          {k: w.get(k) for k in ("file", "line", "qualname", "type", "code")}, str(e)[:400].replace("\n", " "))
    sys.exit(0)
sdk = admit._list_reading(adapter, case, wire)
if sdk.get("sdk") != "compiled":
    print("unreadable", sdk); sys.exit(0)
row = orun.compare(case, rel, sdk, "list")
n, e = rel["frames"], sdk["frames"]
want = [[x for x in (orun._release_name(y) for y in f.split(",") if y) if x != "?"] for f in orun._frames(rel["shown"], n)]
keys = grammar.morph_keys(case)
pairs, _u = orun._morph_pairs(case, sdk, keys)
got = [[x for x in (pairs.get(y) or orun._sdk_name(y, case, keys) for y in f.split(",") if y) if x != "?"]
       for f in orun._frames(sdk["shown"], e)]
segs = orun._segments(case, rel, sdk) if n != e else [((0, n), (0, e))]
ev = admit._GeoEv(wire, Path(tempfile.mkdtemp()))
sdk_keys = [[y for y in f.split(",") if y] for f in orun._frames(sdk["shown"], e)]
pairs_f = [] if segs is None else [(a + i, c + i) for (a, b), (c, d) in segs for i in range(min(b - a, d - c))]
print("case", cid, "row", row.get("key"), "frames rel", n, "sdk", e, "segs", segs)
print("steps", rel["steps"])
lines = []
for k, j in pairs_f:
    msgs = []
    if got[j] != want[k]:
        if sorted(got[j]) == sorted(want[k]):
            msgs.append("ORDER rel=" + ",".join(want[k]) + " sdk=" + ",".join(got[j]))
        else:
            so = sorted(set(got[j]) - set(want[k]))
            vis = []
            for nm in so:
                ks = [y for y in sdk_keys[j] if (pairs.get(y) or orun._sdk_name(y, case, keys)) == nm]
                bb = ev.box(ks, j) if j < len(ev.frames) else None
                vis.append(nm + ("(drawn [" + ",".join(f"{v:+.2f}" for v in bb) + "])" if bb else "(not drawn)"))
            msgs.append("PRES rel-only=" + ",".join(sorted(set(want[k]) - set(got[j]))) + " sdk-only=" + ",".join(vis))
    by_name = {}
    for y in sdk_keys[j]:
        nm = pairs.get(y) or orun._sdk_name(y, case, keys)
        if nm and nm != "?":
            by_name.setdefault(nm, []).append(y)
    geo = rel.get("geo") or []
    if k < len(geo) and j < len(ev.frames):
        for nm, box in geo[k].items():
            nm2 = orun._release_name(nm)
            if nm2 not in by_name:
                continue
            b = ev.box(by_name[nm2], j)
            if b is None:
                continue
            d = max(abs(b[i] - box[i]) for i in range(4)) * PX
            if d > 1:
                msgs.append(f"BOX {nm} {d:.1f}px rel=" + "[" + ",".join(f"{v:+.3f}" for v in box) + "] sdk=[" + ",".join(f"{v:+.3f}" for v in b) + "]")
    lines.append((k, j, msgs))
# print runs of identical message kinds (without numbers) with first/last example
import re
def kind(ms):
    return tuple(re.sub(r"[-+]?\d+\.\d+(px)?|\[[^\]]*\]", "#", m) for m in ms)
i = 0
while i < len(lines):
    k0 = kind(lines[i][2]); j = i
    while j + 1 < len(lines) and kind(lines[j + 1][2]) == k0:
        j += 1
    if lines[i][2]:
        print(f"rel {lines[i][0]}-{lines[j][0]} sdk {lines[i][1]}-{lines[j][1]} ({j-i+1} fr):")
        for m in lines[i][2]: print("   first", m)
        if j > i:
            for m in lines[j][2]: print("   last ", m)
    i = j + 1
