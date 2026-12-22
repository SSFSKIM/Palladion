"""The (a2) wave's figures from playreads.py's record (a mirror over CE 0.20.1, not SDK builds).

    python3 summarize.py OUT.jsonl [PICK.json]

Per scene of the (a2) column's builds: answered by both rules, refused by both (the census's (a2) mirrored no
PLAY_READ_UNKNOWN), newly refused (the new rule refuses a read the old one answered), of which wrong-read (the
release's value differs from the old answer beyond 1/135 unit, or a colour differs) and right-read (an AD14 loss),
newly answered (the old rule refused, the new one answers), and errors. Every right-read and unclassified case is
listed by name, with the leaf that left the read unknown."""
import collections
import json
import sys

rows, units = {}, set()
for line in open(sys.argv[1]):
    d = json.loads(line)
    if d.get("t") == "unit":
        units.add((d["video"], d["unit"]))
        continue
    if d.get("t") != "playreads" or d.get("scene") is None:
        if d.get("t") == "playreads":
            rows[f"{d.get('video')}|{d.get('unit')}|<module>"] = {"got": "error", "error": d.get("error")}
        continue
    rows[f"{d.get('video')}|{d.get('unit')}|{d['scene']}"] = d
want = None
if len(sys.argv) > 2:
    want = {f"{v}|{f}|{s}" for v, f, ss in json.load(open(sys.argv[2])) for s in ss}
c = collections.Counter(r.get("got") for r in rows.values())
newly_answered = [k for k, r in rows.items() if r.get("new_refused") is None and r.get("old_refused") is not None]
print("a mirror over CE 0.20.1, not SDK builds")
print(f"scenes recorded {len(rows)}" + (f" of {len(want)} picked; missing {len(want - set(rows))}" if want else ""))
newly = c["wrong"] + c["right"] + c["unclassified"]
print(f"newly refused {newly}: wrong-read {c['wrong']}, right-read {c['right']}, unclassified {c['unclassified']}")
print(f"refused by both rules {c['both']}; answered by both (or no read after a play) {c['answered']}; "
      f"newly answered {len(newly_answered)}; errors {c['error']}")
for kind in ("right", "unclassified", "wrong"):
    for k, r in sorted(rows.items()):
        if r.get("got") == kind:
            ev = (r.get("newly") or [{}])[0]
            leaf = (ev.get("why") or {}).get("leaf", {})
            print(f"  {kind}: {k}: {ev.get('read')} of {ev.get('obj')} at {ev.get('at')} after {leaf.get('class')} "
                  f"(rate0 {leaf.get('rate0')}, rate1 {leaf.get('rate1')}, reverse {leaf.get('reverse')}, "
                  f"lag {leaf.get('lag')}; {(ev.get('why') or {}).get('why')}); ce {ev.get('ce')} old {ev.get('old')} "
                  f"diff {ev.get('diff')}{' ' + ev['error'] if ev.get('error') else ''}")
for k in newly_answered:
    print(f"  newly answered: {k}")
for k, r in sorted(rows.items()):
    if r.get("got") == "error":
        print(f"  error: {k}: {r.get('error')}")
