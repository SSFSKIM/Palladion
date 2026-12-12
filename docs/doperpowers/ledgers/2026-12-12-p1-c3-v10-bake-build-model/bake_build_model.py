"""A MODEL, not a run: the build time added if every updater of a bake scene runs in Python at build, over the decisive
pass's per-scene updater data (V10 for C3, 2026-12-12).

    python3 -I bake_build_model.py DECISIVE-SCENES.json DECISIVE-PART1.jsonl DECISIVE2.jsonl

Per scene of the decisive pass's core group (the 557 bake scenes): its frame count (the scene line's `frames`), its
updater attachments (the scene line's `updaters`: distinct (updater, object) pairs the release called, an updater met
first on a play's copy included), and the attachment-frames (the sum over its updater lines of `frames_attached`, the
frames each attachment was attached for), and the release's updater calls (the sum of `calls`, copies and boundary calls
included: the builder makes every call the release makes). Modelled added time = release calls x a per-call cost (V5's
estimate, 10-50 us, 30 us central; a traced updater's cost taken as zero); attachment-frames x cost and the bound,
attachments x frames x cost, beside it."""
import json, statistics as st, sys, collections as C
core = [(x["video"], x["unit"], x["scene"]) for x in json.load(open(sys.argv[1]))["groups"]["core"]]
sc, af, calls = {}, C.Counter(), C.Counter()
for f in sys.argv[2:4]:
    for l in open(f):
        d = json.loads(l)
        k = (d.get("video"), d.get("unit"), d.get("scene"))
        if d["t"] == "scene":
            sc[k] = d
        elif d["t"] == "updater":
            af[k] += d["frames_attached"]; calls[k] += d["calls"]
rows = [(k, sc[k]["frames"], sc[k]["updaters"], af[k], calls[k]) for k in core if k in sc]
P = print
def q(v, p):
    v = sorted(v); i = (len(v) - 1) * p; f = int(i); return v[f] + (v[min(f + 1, len(v) - 1)] - v[f]) * (i - f)
def dist(name, v, unit=""):
    P(f"  {name:38} median {st.median(v):>12,.1f}{unit}  p90 {q(v, .9):>12,.1f}{unit}  max {max(v):>12,.1f}{unit}  total {sum(v):>14,.1f}{unit}")
P("# A MODEL of the build time added at bake if every updater of a bake scene runs in Python (V10 for C3, 2026-12-12).")
P("# Not a run: per-call cost assumed, not measured (V5's estimate, 10-50 us per updater per frame; traced cost zero).")
P(f"# Data: the decisive pass's record (decisive.record and decisive-scenes.json in 2026-12-12-p1-c3-v10-decisive-runs), core group: {len(rows)} of {len(core)}")
P(f"# scenes, {len({k[:2] for k, *_ in rows})} files, {len({k[0] for k, *_ in rows})} videos. Frames and attachments are counted by the release (30 fps).")
P("# attachments = distinct (updater, object) pairs the release called, an updater first met on a play's copy included;")
P("# release calls = every updater call the release makes, on play copies and at boundaries included: the builder makes each")
P("#   of them, so this is the model's count of Python calls at build;")
P("# attachment-frames = the frames each attachment was attached for (calls on the scene's own objects, one per frame), beside;")
P("# attachments x frames = the bound if every attachment ran on every frame.")
P("")
P("## Per scene")
dist("frames", [r[1] for r in rows])
dist("updater attachments", [r[2] for r in rows])
dist("attachment-frames", [r[3] for r in rows])
dist("attachments x frames (bound)", [r[2] * r[1] for r in rows])
dist("release updater calls", [r[4] for r in rows])
P("")
P("## Modelled added build time per scene, seconds: release calls x cost (the model)")
for us in (10, 30, 50):
    v = [r[4] * us * 1e-6 for r in rows]
    over = sum(1 for x in v if x > 1.0)
    P(f"  at {us} us: median {st.median(v):.3f} s  p90 {q(v, .9):.3f} s  max {max(v):.2f} s  total {sum(v):.1f} s; "
      f"scenes above 1 s: {over} of {len(rows)} ({100 * over / len(rows):.1f}%)")
P("## Beside it: attachment-frames x cost, and the bound attachments x frames x cost")
for us in (10, 30, 50):
    v = [r[3] * us * 1e-6 for r in rows]; b = [r[2] * r[1] * us * 1e-6 for r in rows]
    over = sum(1 for x in v if x > 1.0); overb = sum(1 for x in b if x > 1.0)
    P(f"  at {us} us: attachment-frames: median {st.median(v):.3f} s, p90 {q(v, .9):.3f} s, max {max(v):.2f} s, total "
      f"{sum(v):.1f} s, above 1 s {over} ({100 * over / len(rows):.1f}%);  bound: median {st.median(b):.3f} s, p90 "
      f"{q(b, .9):.3f} s, max {max(b):.2f} s, above 1 s {overb} ({100 * overb / len(rows):.1f}%)")
P("")
P("## The ten largest scenes by release calls, with the model at 30 us")
for k, fr, n, a, c in sorted(rows, key=lambda r: -r[4])[:10]:
    P(f"  {k[0]} {k[1]} {k[2]}: release calls {c:,} -> {c * 30e-6:.2f} s; {n} attachments, {fr} frames, attachment-frames {a:,}")
P("")
P("## The ten largest scenes by attachments x frames (and their attachment-frames), with the model at 30 us")
for k, fr, n, a, c in sorted(rows, key=lambda r: -r[2] * r[1])[:10]:
    P(f"  {k[0]} {k[1]} {k[2]}: {n} attachments x {fr} frames = {n * fr:,}; attachment-frames {a:,} -> {a * 30e-6:.2f} s "
      f"(bound {n * fr * 30e-6:.2f} s); release calls {c:,} -> {c * 30e-6:.2f} s")
P("")
P("## The ten largest by attachment-frames, at 30 us")
for k, fr, n, a, c in sorted(rows, key=lambda r: -r[3])[:10]:
    P(f"  {k[0]} {k[1]} {k[2]}: attachment-frames {a:,} -> {a * 30e-6:.2f} s; {n} attachments, {fr} frames")
