"""C3's remover split over the follow-up's `succx` lines (2026-12-12): Successions holding a remover member that is
not the last member, or whose Succession ends before its play. The record keeps each member's class and MRO, not
its `remover` flag, so removers are taken from the class list (by MRO).
python3 -I remover_split.py SUCCX.jsonl DIFF.json"""
import json, sys, collections as C
LEFT = {tuple(k) for k in json.load(open(sys.argv[2]))}
REMOVERS = {"FadeOut", "ShowPassingFlash", "Uncreate", "Unwrite", "RemoveTextLetterByLetter", "UntypeWithCursor",
            "Broadcast", "ShowPassingFlashWithThinningStrokeWidth"}
key = lambda d: (d.get("video"), d.get("unit"), d["scene"])
fv = lambda ks: f"{len(ks)} plays; {len({k[:3] for k in ks})} scenes, {len({k[:2] for k in ks})} files, {len({k[0] for k in ks})} videos"
rem = lambda m: next((c for c in m[1] if c in REMOVERS), None)
by_cls, not_last, ends_early = C.defaultdict(set), set(), set()
notown = {fps: C.Counter() for fps in ("15", "30", "60")}
notown_all = {fps: C.Counter() for fps in ("15", "30", "60")}
for l in open(sys.argv[1]):
    d = json.loads(l)
    if d["t"] != "succx" or key(d) in LEFT:
        continue
    k = key(d) + (d["play"],)
    early = d["run_time"] < d["duration"] - 1e-9 if not d["depth"] else None  # a nested one: see below
    n = len(d["members"])
    for i, m in enumerate(d["members"]):
        r = rem(m)
        if r is None:
            continue
        pos = i < n - 1
        # a nested Succession ends before its play when its own finish frame precedes the play's last frame
        rel = d["release"]["30"]
        ends = early if early is not None else (rel.get("own_finish") is not None and rel["own_finish"] < rel["frames"])
        if pos or ends:
            by_cls[r].add(k)
            (not_last if pos else ends_early).add(k)
            for fps in notown:
                if not d["windows"][fps][i][4]:
                    notown[fps][m[0]] += 1
        for fps in notown_all:
            if not d["windows"][fps][i][4]:
                notown_all[fps][m[0]] += 1
P = print
P("removers by class list (the record holds no remover flag):", sorted(REMOVERS))
P(f"plays with a remover member not last, or in a Succession that ends before its play: {fv(set().union(*by_cls.values()) if by_cls else set())}")
P(f"  a remover member that is not the last: {fv(not_last)}")
P(f"  only as the last member of a Succession that ends before its play: {fv(ends_early - not_last)}")
for c, ks in sorted(by_cls.items(), key=lambda x: -len(x[1])):
    P(f"  {c}: {fv(ks)}")
for fps in ("30", "15", "60"):
    P(f"at {fps} fps, windows not their own in that position / all not-own: " +
      ", ".join(f"{c} {notown[fps][c]} of {notown_all[fps][c]}" for c in ("ShowPassingFlash", "FadeOut") ) +
      "; others in position: " + str({c: v for c, v in notown[fps].items() if c not in ("ShowPassingFlash", "FadeOut")}))
