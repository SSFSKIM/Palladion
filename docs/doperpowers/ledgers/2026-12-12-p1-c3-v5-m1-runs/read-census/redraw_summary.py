"""The redraw closures' summary (V10, 2026-12-13): redraw.py's records over the census's scenes that call become in
an updater.

    python3 redraw_summary.py redraw3.jsonl > redraw-summary-run3.out   # and runs 1 and 2 the same"""
import collections as C, json, statistics, sys

recs = [json.loads(x) for x in open(sys.argv[1])]
sc = [d for d in recs if d.get("t") == "redraw"]
units = [d for d in recs if d.get("t") == "unit"]
print(f"units {len(units)}, late {sum(1 for u in units if u['late'])}, nonzero exit {sum(1 for u in units if u['code'])},"
      f" unit-seconds {sum(u['seconds'] for u in units):.0f}; scenes {len(sc)}, raised {sum(1 for d in sc if d['error'])};"
      f" rider errors {dict(sum((C.Counter(d['errors']) for d in sc), C.Counter()))}")
cl = [(d, c) for d in sc for c in d["closures"]]
with_any = [d for d in sc if any(c["calls"] for c in d["closures"])]
print(f"scenes with a closure that ran: {len(with_any)}; closures {len(cl)} (ran {sum(1 for _d, c in cl if c['calls'])})")
print("\nclosures by kind and form (closures, scenes):")
g = C.defaultdict(set)
n = C.Counter()
for d, c in cl:
    k = (c["kind"], c["form"])
    n[k] += 1
    g[k].add((d["video"], d["unit"], d["scene"]))
for k, v in n.most_common():
    print(f"   {v:6d} {len(g[k]):5d}  {k[0]} | {k[1]}")
print("\nscenes by the worst form they hold (c > b > a-text > a): a scene opens with the forms it needs")
rank = {"a": 0, "a-text": 1, "b": 2, "c": 3}
worst = C.Counter()
for d in with_any:
    f = max((c["form"] for c in d["closures"] if c["calls"]), key=lambda x: rank.get(x, 4))
    worst[f] += 1
for k, v in worst.most_common():
    print(f"   {v:6d}  {k}")
print("\nform (a): the recognised constructor (closures, scenes)")
a = C.Counter(c["why"] for _d, c in cl if c["form"] == "a")
asc = C.defaultdict(set)
for d, c in cl:
    if c["form"] == "a":
        asc[c["why"]].add((d["video"], d["unit"], d["scene"]))
for k, v in a.most_common():
    print(f"   {v:6d} {len(asc[k]):5d}  {k}")
print("\nform (c): why (closures)")
for k, v in C.Counter(c["why"].split(" x")[0] if c["why"].startswith("recipe") else c["why"]
                      for _d, c in cl if c["form"] == "c").most_common(30):
    print(f"   {v:6d}  {k}")
print("\nper closure that ran: (1) members change, (2) style changes, (3) anchors a frame, distinct outputs, (4) strings,"
      " (5) read by another updater / animated by a play")
ran = [(d, c) for d, c in cl if c["calls"]]


def pct(xs, q):
    xs = sorted(xs)
    return xs[min(len(xs) - 1, int(q * (len(xs) - 1) + 0.5))] if xs else None
def frac(p):
    return f"{sum(1 for _d, c in ran if p(c))} of {len(ran)}"
print(f"   (1) members change: {frac(lambda c: len(c['members']) > 1)}")
print(f"   (2) style changes: {frac(lambda c: c['styles'] > 1)}")
med = [c["anchors"]["median"] for _d, c in ran if c["anchors"]["median"] is not None]
mx = [c["anchors"]["max"] for _d, c in ran if c["anchors"]["max"] is not None]
print(f"   (3) anchors a frame, over closures: median of medians {statistics.median(med) if med else None}, "
      f"p90 of maxima {sorted(mx)[int(0.9 * (len(mx) - 1))] if mx else None}, max {max(mx) if mx else None}")
tot_frames = sum(c["frames_called"] for _d, c in ran)
tot_out = sum(c["outputs"] for _d, c in ran)
tot_anch = sum((c["anchors"]["median"] or 0) * c["frames_called"] for _d, c in ran)
tot_anch_o = sum((c["anchors"]["median"] or 0) * c["outputs"] for _d, c in ran)
print(f"   frames called {tot_frames}, distinct outputs {tot_out} ({100 * tot_out / max(tot_frames, 1):.0f}%); anchors x "
      f"frames ~{tot_anch}, anchors x distinct outputs ~{tot_anch_o} (each at the closure's median anchors)")
print(f"   (4) text-bearing closures: {frac(lambda c: c['strings'] and any(c['string_examples']) and any(s for s in c['string_examples'][0]))};"
      f" distinct strings over them: {sum(c['strings'] for _d, c in ran if any(any(s) for s in c['string_examples']))}")
print(f"   (5) read by another updater: {frac(lambda c: c['read_by'])}; animated by a play: {frac(lambda c: c['animated_by'])}")
an = C.Counter()
for _d, c in ran:
    an.update(c["animated_by"].keys())
print("       animating classes (closures): " + ", ".join(f"{k} {v}" for k, v in an.most_common(15)))
print("\nper scene: frames, and the closures' anchors a frame summed at each closure's median (what one frame redraws)")
fr = [d["frames"] for d in with_any]
apf = [sum((c["anchors"]["median"] or 0) for c in d["closures"] if c["calls"]) for d in with_any]
def mpm(xs):
    return f"median {pct(xs, 0.5)}, p90 {pct(xs, 0.9)}, max {max(xs) if xs else None}"
print(f"   frames per scene: {mpm(fr)}; anchors a frame per scene: {mpm(apf)}")
txt = [c for _d, c in ran if any(any(s) for s in c["string_examples"])]
ns = [c["strings"] for c in txt]
print(f"   text-bearing closures {len(txt)}: distinct strings {mpm(ns)}, total {sum(ns)}")
if ran and "outputs_all_calls" in ran[0][1]:
    print("\nshown only (the second rider): calls against shown frames, distinct outputs shown against every call's")
    calls = sum(c["calls"] for _d, c in ran)
    allo = sum(c["outputs_all_calls"] for _d, c in ran)
    print(f"   calls {calls}, shown frames {tot_frames} ({calls / max(tot_frames, 1):.2f} calls a shown frame); distinct outputs "
          f"shown {tot_out}, over every call {allo}")
    shownless = [(d, c) for d, c in ran if c["frames_called"] == 0]
    print(f"   closures that ran but never on a shown object: {len(shownless)}")
    ratio = sorted(((c["outputs_all_calls"] - c["outputs"], c["closure"], d["scene"]) for d, c in ran), reverse=True)[:8]
    for x in ratio:
        print(f"      {x[0]:6d} more outputs over every call: {x[1]} | {x[2]}")
    if "instances" in ran[0][1]:
        ins = [c["instances"] for _d, c in ran]
        multi = [(d, c) for d, c in ran if c["instances"] > 1]
        ifr = sum(c["instance_frames"] for _d, c in ran)
        print(f"   instances (objects a closure's site redraws): closures with more than one {len(multi)} of {len(ran)} "
              f"(scenes {len({(d['video'], d['unit'], d['scene']) for d, _c in multi})}); per closure median "
              f"{pct(ins, 0.5)}, p90 {pct(ins, 0.9)}, max {max(ins)}; shown instance-frames {ifr}, distinct outputs "
              f"{tot_out} ({100 * tot_out / max(ifr, 1):.0f}% of instance-frames)")
        op = [c["outputs"] / max(c["instance_frames"], 1) for _d, c in ran if c["instance_frames"]]
        print(f"   distinct outputs per shown instance-frame, over closures: median {pct(op, 0.5):.2f}, p90 {pct(op, 0.9):.2f}, max {max(op):.2f}")
    op = [c["outputs"] / max(c["frames_called"], 1) for _d, c in ran if c["frames_called"]]
    print(f"   distinct outputs per shown frame, over closures: median {pct(op, 0.5):.2f}, p90 {pct(op, 0.9):.2f}, max {max(op):.2f}")

print("\nper scene (scene, frames, closures: form/why, outputs, anchors median/max, strings, read_by, animated_by):")
for d in with_any:
    print(f"   {d['video']}/{d['unit']}/{d['scene']} frames {d['frames']}")
    for c in d["closures"]:
        if c["calls"]:
            print(f"      {c['closure']} | {c['form']} {c['why']} | out {c['outputs']} of {c['frames_called']} | anchors "
                  f"{c['anchors']['median']}/{c['anchors']['max']} | strings {c['strings']} | read_by "
                  f"{len(c['read_by'])} | animated {dict(c['animated_by'])}")
