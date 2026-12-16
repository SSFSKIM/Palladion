"""Per frame, a head and trunk each against the release, on the recorded rows of a list and the hand cases:
(a) wrong at the head, right at trunk; (b) right at the head, wrong at trunk; (c) wrong at both.
    python3 abc48.py <tests dir> <rows list> <dir>   (reads <dir>/{rel,head,trunk}.json, hand.{rel,head,trunk}.jsonl)"""
import json, sys
sys.path.insert(0, ".")
import cmp21_lib as L

tests, listf, D = sys.argv[1:4]
cases = {}
for f in ("scenelist_gen/scenelist.json", "scenelist_gen/owners_manim.json"):
    for c in json.load(open(f"{tests}/{f}"))["cases"]:
        cases[c["name"]] = c
R, H, T = (json.load(open(f"{D}/{n}.json")) for n in ("rel", "head", "trunk"))

def spans(fs):
    out = []
    for f in sorted(fs):
        if out and f == out[-1][1] + 1:
            out[-1][1] = f
        else:
            out.append([f, f])
    return ", ".join(str(a) if a == b else f"{a}-{b}" for a, b in out) or "none"

rows_out, focus = [], []
print("| row | release frames | wrong at head | wrong at trunk | (a) introduced | (b) fixed | (c) both | (a) spans | head wrong frames |")
print("|---|---|---|---|---|---|---|---|---|")
def line(row, n, h, t):
    if t is None:
        print(f"| {row} | {n} | {len(h)} | trunk refused | - | - | - | - | {spans(h)} |")
        return
    a, b, c = h - t, t - h, h & t
    print(f"| {row} | {n} | {len(h)} | {len(t)} | {len(a)} | {len(b)} | {len(c)} | {spans(a)} | {spans(h)} |")
for n, rt in sorted(tuple(l.split()) for l in open(listf) if l.strip()):
    h = L.wrong_frames(cases[n], R[n], H[n][rt]); t = L.wrong_frames(cases[n], R[n], T[n][rt])
    if h is None:
        print(f"| {n} {rt} | {R[n]['frames']} | head: {H[n][rt]['status'][:100]} | | | | | | |")
        continue
    line(f"{n} {rt}", R[n]["frames"], h, t)

sys.argv = ["run.py"]
import run as RUN
rel = {json.loads(l)["id"]: json.loads(l) for l in open(f"{D}/hand.rel.jsonl")}
side = {nm: {json.loads(l)["id"]: json.loads(l) for l in open(f"{D}/hand.{nm}.jsonl")} for nm in ("head", "trunk")}
for c in (json.loads(l) for l in open("hand.jsonl")):
    w = {}
    r = rel[c["id"]]
    for nm in ("head", "trunk"):
        sd = side[nm][c["id"]]
        if sd.get("sdk") not in ("compiled", None) or "shown" not in sd:
            w[nm] = None
            continue
        n, e = r["frames"], sd["frames"]
        keys = RUN.grammar.morph_keys(c)
        want = [[x for x in (RUN._release_name(y) for y in f.split(",") if y) if x != "?"] for f in RUN._frames(r["shown"], n)]
        got = [[x for x in (RUN._sdk_name(y, c, keys) for y in f.split(",") if y) if x != "?"] for f in RUN._frames(sd["shown"], e)]
        segs = RUN._segments(c, r, sd) if n != e else [((0, n), (0, e))]
        bad = set()
        for (a, b), (cc, d) in (segs or [((0, n), (0, e))]):
            for i in range(b - a):
                if i >= d - cc or RUN.kind_of(got[cc + i], want[a + i]) != "match":
                    bad.add(a + i)
        w[nm] = bad
    if w["head"] is None:
        print(f"| {c['id']} | {r['frames']} | head: {side['head'][c['id']].get('sdk')} {(side['head'][c['id']].get('msg') or '')[:100]} | | | | | | |")
    else:
        line(c["id"], r["frames"], w["head"], w["trunk"])
