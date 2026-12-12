"""seventh_read_items.py's scenes built by this branch on the default clock and under frame_clock="manim", set
against the release's rows in seventh_read_items.out by the sweep's comparator (test_frame_clock.py's
`_admitted_diff`: everything drawn but the marker, each draw's ink-box centre and opacity within 2e-5 of a release
value, with the sweep's visibility rule) and the sweep's bounds (`pld-ir dump`, `baked.solved`: the marker's start
and the root's end, which fix the play's frame count). "Wait(23/30) alone" is built as Parallel(Wait(23/30)),
"empty play" as Parallel().

Each scene's documented difference (the frame-clock plan's section 10, known differences) is a fixed set of
frames on a named clock: "sibling reader" frames 1-15 on the default clock (refused under the option, G5); "group
at 0.5 t" frames 15-29 on both clocks; "lagged FadeOut under ease_out_expo" frame 15 on both clocks; every other
built scene none. A MISMATCH line is printed, and the script exits 1, for a frame that differs outside its scene's
set, a documented frame that matches, a bound unlike the release's, a scene the option should refuse that builds
or is refused with another message, and a scene that should build that is refused. Three sections: the refusals
under the option, the built scenes against the release, and the default clock's builds of the scenes the release
refuses to play (no release frames to compare; their bounds only).
Run from the repository's root with the repository's Python and a built pld-ir:
PALLADION_PLD_IR=build/release/cpp/ir/pld-ir python -B docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/seventh_read_items_build.py"""
import json, os, subprocess, sys, tempfile
from pathlib import Path
root = Path.cwd()
sys.path.insert(0, str(root / "python"))
import palladion as P
from palladion import timeline as TL
from palladion.timeline.tests import test_frame_clock as F
exe = os.environ["PALLADION_PLD_IR"]
RUNS = Path(__file__).resolve().parent
sq = lambda x, y, c="#FF0000": P.Square(side_length=0.5, color=c, fill_opacity=1.0, stroke_width=0.0).move_to(
    [float(x), float(y), 0.0])
fmt = lambda row: " ".join(",".join(f"{v:.6f}".rstrip("0").rstrip(".") for v in e) for e in row)

# what the option refuses (its message's words) and, where it builds, the frames documented to differ
REFUSED = {"Wait(23/30) alone": "holds one item, the Wait at",
           "empty AnimationGroup": "holds no animation: this build does not draw an empty group",
           "empty LaggedStart": "holds no animation: this build does not draw an empty group",
           "empty Succession": "holds no animation: this build does not draw an empty group",
           "empty LaggedStartMap": "holds no animation: this build does not draw an empty group",
           "sibling reader": "reads Line, which AnimationBuilder at",
           "empty play": "holds no item: a Parallel of no item is not among the plays"}
DIFFERS = {("sibling reader", "exact"): set(range(1, 16)),
           ("group at 0.5 t", "exact"): set(range(15, 30)), ("group at 0.5 t", "manim"): set(range(15, 30)),
           ("lagged FadeOut under ease_out_expo", "exact"): {15},
           ("lagged FadeOut under ease_out_expo", "manim"): {15}}


def release():
    """seventh_read_items.out: name -> ("raised", what) or ((marker start, root end), rows)."""
    out, cur = {}, None
    for line in (RUNS / "seventh_read_items.out").read_text().splitlines():
        if not line.startswith(" "):
            cur = None
            if ": raised " in line:
                name, what = line.split(": raised ", 1)
                out[name] = ("raised", what)
            elif ": marker start " in line:
                name, rest = line.split(": marker start ", 1)
                cur = out[name] = (tuple(int(v) for v in rest.split(", root end ")), [])
        elif cur is not None and line.startswith(("  frame ", "  frames ")):
            head, body = line.strip().split(":", 1)
            span = head.split()[1]
            a, b = (int(v) for v in span.split("-")) if "-" in span else (int(span), int(span))
            cur[1].extend([sorted(tuple(float(v) for v in e.split(",")) for e in body.split())] * (b - a + 1))
    return out


def scene(name, clock):
    s = TL.Scene(fps=30, frame_clock=clock)
    z = sq(0, 3, "#00FF00")
    s.add(z)
    if name == "Wait(23/30) alone":
        play = TL.Parallel(TL.Wait(23 / 30))
    elif name == "empty play":
        play = TL.Parallel()
    elif name.startswith("empty "):
        kind = name.split()[1]
        play = P.LaggedStartMap(P.FadeOut, P.VGroup(), run_time=1) if kind == "LaggedStartMap" else \
            getattr(P, kind)(run_time=1)
    elif name == "sibling reader":
        a, path = sq(-1, 0), P.Line(P.LEFT, P.RIGHT)
        s.add(a, path)
        play = TL.Parallel(P.AnimationGroup(P.MoveAlongPath(a, path, run_time=0.5, rate_func=P.linear),
                                            path.animate(run_time=0.5, rate_func=P.linear).shift(P.UP)),
                           TL.Wait(1.0))
    elif name == "group at 0.5 t":
        a = sq(0, 0)
        s.add(a)
        play = TL.Parallel(P.AnimationGroup(P.FadeOut(a, run_time=0.5, rate_func=P.linear),
                                            rate_func=lambda t: 0.5 * t), TL.Wait(1.0))
    else:
        p, q = sq(0, 0), sq(0, 0.6)
        s.add(p, q)
        play = TL.Parallel(P.FadeOut(P.VGroup(p, q), lag_ratio=0.4, run_time=0.5, rate_func=P.ease_out_expo),
                           TL.Wait(1.0))
    s.timeline = TL.Sequential(play, z.animate(run_time=0.1).shift(P.UP))
    return s


def span(ks):
    ks, out = sorted(ks), []
    for k in ks:
        if out and k == out[-1][1] + 1:
            out[-1][1] = k
        else:
            out.append([k, k])
    return ", ".join(str(a) if a == b else f"{a}-{b}" for a, b in out) or "none"


rel = release()
NAMES = ("Wait(23/30) alone", "empty AnimationGroup", "empty LaggedStart", "empty Succession", "empty LaggedStartMap",
         "sibling reader", "group at 0.5 t", "lagged FadeOut under ease_out_expo", "empty play")
refusals, built, unmatched, bad_count = [], [], [], 0
for name in NAMES:
    for clock in ("exact", "manim"):
        expect_refusal = REFUSED.get(name) if clock == "manim" else None
        try:
            wire = scene(name, clock).to_wire()
        except Exception as e:
            msg = str(e).replace(str(root) + "/", "")  # sites relative to the checkout, as in the repository
            ok = expect_refusal is not None and isinstance(e, NotImplementedError) and expect_refusal in msg
            bad_count += not ok
            refusals.append(f"{name} [{clock}]: refused: {type(e).__name__}: {msg}" + (
                "" if ok else f"\n  MISMATCH: {'refused with another message' if expect_refusal else 'should build'}"))
            continue
        if expect_refusal is not None:
            bad_count += 1
            refusals.append(f"{name} [{clock}]: built\n  MISMATCH: the option should refuse it ({expect_refusal!r})")
            continue
        d = Path(tempfile.mkdtemp()); pk = d / "s.pldn"
        (d / "s.wire").write_bytes(wire)
        subprocess.run([exe, "build", str(d / "s.wire"), "-o", str(pk)], check=True, capture_output=True)
        pkg = json.loads(subprocess.run([exe, "dump", str(pk)], capture_output=True, text=True, check=True).stdout)
        solved = pkg["baked"]["solved"]
        got = (max(solved[c["interval"]]["start"] for t in pkg["composition"]["tracks"] for c in t["clips"]),
               max(e["end"] for e in solved))
        r = rel[name]
        if r[0] == "raised":
            unmatched.append(f"{name} [{clock}]: marker start {got[0]}, root end {got[1]} (the release raises "
                             f"{r[1]})")
            continue
        (start, end), rows = r
        lines = [f"{name} [{clock}]: marker start {got[0]}, root end {got[1]}; the release's {start}, {end}"]
        if got != (start, end) or len(rows) != start:
            bad_count += 1
            lines.append(f"  MISMATCH: bounds {got}, the release's {(start, end)} over {len(rows)} frames")
        else:
            bad, _, _ = F._admitted_diff(exe, pk, rows)
            differ = {k for k, _, _ in bad}
            want = DIFFERS.get((name, clock), set())
            lines.append(f"  differs on frames {span(differ)}; documented: {span(want)}")
            for k, g, w in bad:
                tag = "documented" if k in want else "MISMATCH, not documented"
                lines.append(f"  frame {k} ({tag}): built {fmt(g)}; release {fmt(w)}")
            for k in sorted(want - differ):
                lines.append(f"  frame {k} (MISMATCH, documented to differ): matches")
            bad_count += len(differ - want) + len(want - differ)
        built.append("\n".join(lines))
print("Refused under the option:")
print("\n".join(refusals))
print("Built, against the release:")
print("\n".join(built))
print("Built on the default clock where the release refuses to play (bounds only):")
print("\n".join(unmatched))
print(f"MISMATCH: {bad_count}" if bad_count else "every scene as documented: 0 mismatches")
sys.exit(1 if bad_count else 0)
