"""seventh_read_items.py's scenes built by this branch on the default clock and under frame_clock="manim": per
scene and clock, the built package's solved bounds (`pld-ir dump`, `baked.solved`: the marker's start, the root's
end) and per frame the values seventh_read_items.out prints, read from the package (tests/parity/evaluated.py;
on or off is drawn or not), or the refusal. "Wait(23/30) alone" is built as the author would write Manim's play of
one Wait in a Parallel: Parallel(Wait(23/30)).
Run from the repository's root with the repository's Python and a built pld-ir:
PALLADION_PLD_IR=build/release/cpp/ir/pld-ir python -B docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/seventh_read_items_build.py"""
import json, os, subprocess, sys, tempfile
from pathlib import Path
import palladion as P
from palladion import timeline as TL
root = Path.cwd()
sys.path[:0] = [str(root / "tests" / "parity"), str(root / "tests" / "parity" / "scenes")]
import evaluated
exe = os.environ["PALLADION_PLD_IR"]
r = lambda v: repr(round(float(v), 10) + 0.0)
sq = lambda x, y, c="#FF0000": P.Square(side_length=0.5, color=c, fill_opacity=1.0, stroke_width=0.0).move_to(
    [float(x), float(y), 0.0])


def scene(name, clock):
    s = TL.Scene(fps=30, frame_clock=clock)
    z = sq(0, 3, "#00FF00")
    s.add(z)
    read = None
    if name == "Wait(23/30) alone":
        play = TL.Parallel(TL.Wait(23 / 30))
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

        def read(ds):
            (d,) = [d for d in ds if d["colour"] == "red"]
            return f"a at {r((d['box'][0] + d['box'][2]) / 2)},{r((d['box'][1] + d['box'][3]) / 2)}"
    elif name == "group at 0.5 t":
        a = sq(0, 0)
        s.add(a)
        play = TL.Parallel(P.AnimationGroup(P.FadeOut(a, run_time=0.5, rate_func=P.linear),
                                            rate_func=lambda t: 0.5 * t), TL.Wait(1.0))

        def read(ds):
            got = [d for d in ds if d["colour"] == "red" and d["opacity"] > 0]
            return f"a {'on' if got else 'off'} opacity {r(got[0]['opacity']) if got else '-'}"
    else:
        p, q = sq(0, 0), sq(0, 0.6)
        s.add(p, q)
        play = TL.Parallel(P.FadeOut(P.VGroup(p, q), lag_ratio=0.4, run_time=0.5, rate_func=P.ease_out_expo),
                           TL.Wait(1.0))

        def read(ds):
            out = []
            for n, y in (("p", 0.0), ("q", 0.6)):
                got = [d for d in ds if d["colour"] == "red" and d["opacity"] > 0 and
                       abs((d["box"][1] + d["box"][3]) / 2 - y) < 1e-3]
                out.append(f"{n} {'on' if got else 'off'} opacity {r(got[0]['opacity']) if got else '-'}")
            return ", ".join(out)
    s.timeline = TL.Sequential(play, z.animate(run_time=0.1).shift(P.UP))
    return s, read


NAMES = ("Wait(23/30) alone", "empty AnimationGroup", "empty LaggedStart", "empty Succession", "empty LaggedStartMap",
         "sibling reader", "group at 0.5 t", "lagged FadeOut under ease_out_expo")
for name in NAMES:
    for clock in ("exact", "manim"):
        try:
            s, read = scene(name, clock)
            wire = s.to_wire()
        except Exception as e:
            msg = str(e).replace(str(root) + "/", "")  # sites relative to the checkout, as in the repository
            print(f"{name} [{clock}]: refused: {type(e).__name__}: {msg.split(': ', 1)[-1]}")
            continue
        d = tempfile.mkdtemp(); pk = Path(d) / "s.pldn"
        (Path(d) / "s.wire").write_bytes(wire)
        subprocess.run([exe, "build", str(Path(d) / "s.wire"), "-o", str(pk)], check=True, capture_output=True)
        pkg = json.loads(subprocess.run([exe, "dump", str(pk)], capture_output=True, text=True, check=True).stdout)
        solved = pkg["baked"]["solved"]
        start = max(solved[c["interval"]]["start"] for t in pkg["composition"]["tracks"] for c in t["clips"])
        end = max(e["end"] for e in solved)
        print(f"{name} [{clock}]: marker start {start}, root end {end}")
        if read is None:
            continue
        for k in range(start):
            ds = [x for x in evaluated.draws(exe, pk, k) if x["box"] is not None]
            print(f"  frame {k}: {read(ds)}")
