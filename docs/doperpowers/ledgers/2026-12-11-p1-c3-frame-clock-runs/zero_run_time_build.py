"""zero_run_time.py's three scenes built by part 1 (c3/frame-clock-p1) on the default clock and under
frame_clock="manim": for each, whether it builds or is refused (its message), and where it builds, the marker's
start and the root's end (`pld-ir dump`, `baked.solved`) and per frame of the play what is drawn but the marker
(each draw's colour, ink-box centre and opacity, from tests/parity's `evaluated.draws`). Where the release played
the scene (zero_run_time.out), the frames are set against its rows by the sweep's comparator (test_frame_clock.py's
`_admitted_diff`, 2e-5); where it raised, there is nothing to compare and the build's frames are printed.
Run from the repository's root with the repository's Python and a built pld-ir, zero_run_time.out beside this file:
PALLADION_PLD_IR=build/release/cpp/ir/pld-ir python -B <this file>"""
import json, os, subprocess, sys, tempfile
from pathlib import Path
root = Path.cwd()
sys.path.insert(0, str(root / "python"))
import palladion as P
from palladion import timeline as TL
from palladion.timeline.tests import test_frame_clock as F
exe = os.environ["PALLADION_PLD_IR"]
HERE = Path(__file__).resolve().parent
sq = lambda x, y, c: P.Square(side_length=0.5, color=c, fill_opacity=1.0, stroke_width=0.0).move_to(
    [float(x), float(y), 0.0])
num = lambda v: (f"{v:.6f}".rstrip("0").rstrip(".") if abs(v) > 5e-7 else "0")


def release():
    """zero_run_time.out: name -> ("raised", what) or ((marker start, root end), rows)."""
    out, cur = {}, None
    for line in (HERE / "zero_run_time.out").read_text().splitlines():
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
    a, b = sq(0, 0, "#FF0000"), sq(0, -1, "#0000FF")
    s.add(z, a, b)
    la = a.animate(run_time=0, rate_func=P.linear).shift(P.UP)
    lb = b.animate(run_time=1, rate_func=P.linear).shift(P.RIGHT)
    play = {"beside another leaf": lambda: TL.Parallel(la, lb),
            "in an AnimationGroup": lambda: P.AnimationGroup(la, lb),
            "a non-last member of a Succession": lambda: P.Succession(la, lb)}[name]()
    s.timeline = TL.Sequential(play, z.animate(run_time=0.1).shift(P.UP))
    return s


evaluated = F._parity()[0]
rel = release()
for name in ("beside another leaf", "in an AnimationGroup", "a non-last member of a Succession"):
    r = rel[name]
    print(f"{name}: the release " + (f"raises {r[1]}" if r[0] == "raised" else
                                     f"plays it: marker start {r[0][0]}, root end {r[0][1]}"))
    for clock in ("exact", "manim"):
        try:
            wire = scene(name, clock).to_wire()
        except Exception as e:
            print(f"  [{clock}] refused: {type(e).__name__}: {str(e).replace(str(root) + '/', '')}")
            continue
        d = Path(tempfile.mkdtemp()); pk = d / "s.pldn"
        (d / "s.wire").write_bytes(wire)
        subprocess.run([exe, "build", str(d / "s.wire"), "-o", str(pk)], check=True, capture_output=True)
        pkg = json.loads(subprocess.run([exe, "dump", str(pk)], capture_output=True, text=True, check=True).stdout)
        solved = pkg["baked"]["solved"]
        start = max(solved[c["interval"]]["start"] for t in pkg["composition"]["tracks"] for c in t["clips"])
        end = max(e["end"] for e in solved)
        print(f"  [{clock}] builds: marker start {start}, root end {end}")
        if r[0] != "raised":
            (rs, re_), rows = r
            if (start, end) != (rs, re_):
                print(f"    bounds differ from the release's {rs}, {re_}")
            bad, _, _ = F._admitted_diff(exe, pk, rows[:min(rs, start)])
            print(f"    against the release: differs on frames {sorted(k for k, _, _ in bad) or 'none'}")
        for k in range(start):
            ds = [x for x in evaluated.draws(exe, pk, k) if x["colour"] != "green" and x["box"] is not None
                  and x["opacity"] > 1e-6]
            row = " ".join(f"{x['colour']}:{num((x['box'][0] + x['box'][2]) / 2)},"
                           f"{num((x['box'][1] + x['box'][3]) / 2)},{num(x['opacity'])}" for x in
                           sorted(ds, key=lambda x: str(x["colour"])))
            if k in (0, 1, start - 1):
                print(f"    frame {k}: {row}")
