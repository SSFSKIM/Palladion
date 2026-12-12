"""nested_frames.py's scenes built by this branch on the default clock and under frame_clock="manim": per block
and clock, the built package's solved bounds (`pld-ir dump`, `baked.solved`: the marker's start, the root's
end) and per frame the values nested_frames.out prints, read from the package (tests/parity/evaluated.py for
the overlay; the rigid carrier, an in-world card, from the snapshot's tier-1 card draws, with a Camera added),
or the refusal. The nested Succession and the Succession in a group are nestings the option refuses (page v7).
Run from the repository's root with the repository's Python and a built pld-ir:
PALLADION_PLD_IR=build/release/cpp/ir/pld-ir python -B docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/nested_frames_build.py"""
import json, os, struct, subprocess, sys, tempfile
from pathlib import Path
import palladion as P
from palladion import timeline as TL
from palladion.core.nodes import Camera
from palladion.mobject.handle import Mobject
root = Path.cwd()
sys.path[:0] = [str(root / "tests" / "parity"), str(root / "tests" / "parity" / "scenes")]
import evaluated
exe = os.environ["PALLADION_PLD_IR"]
r6 = lambda v: round(float(v), 6)
f32 = lambda t: struct.unpack(">f", bytes.fromhex(t.split(":")[1]))[0]
sq = lambda x, y, c="#FF0000": P.Square(side_length=0.5, color=c, fill_opacity=1.0, stroke_width=0.0).move_to([float(x), float(y), 0.0])
shift_x = lambda x, y, z, t: (x + t, y, z)


def scene(name, clock, lin=P.linear):
    fps = 30 if name in ("nested Succession", "scaled member, one member") else 10
    s = TL.Scene(fps=fps, frame_clock=clock)
    z = sq(0, 3, "#00FF00")
    s.add(z)
    keys = {}
    if name == "nested Succession":
        a, b = sq(0, 0), sq(0, 1); s.add(a, b)
        play = P.AnimationGroup(P.Succession(P.FadeToColor(P.VGroup(a, b), P.GREEN, run_time=3.7, lag_ratio=0.5,
                                                           rate_func=P.smooth)))
    elif name == "scaled member, two members":
        a, b, c = sq(-2, -1), sq(-1, -1), sq(0, 0, "#0000FF"); s.add(a, b, c)
        play = TL.Parallel(P.AnimationGroup(P.FadeToColor(P.VGroup(a, b), P.GREEN, run_time=0.5, lag_ratio=0.5,
                                                          rate_func=P.smooth),
                                            P.Homotopy(shift_x, c, run_time=0.5, rate_func=lin)), TL.Wait(1.0))
        keys = {"c": "blue"}
    elif name == "scaled member, one member":
        a, b = sq(0, 0), sq(0, 1, "#0000FF"); s.add(a, b)
        play = P.AnimationGroup(P.Homotopy(shift_x, P.VGroup(a, b), run_time=23 / 30, lag_ratio=0.5,
                                           rate_func=lin))
        keys = {"a": "red", "b": "blue"}
    elif name == "Succession in a group under 0.5 t":
        a = sq(0, 0); s.add(a)
        play = TL.Parallel(P.AnimationGroup(P.Succession(a.animate(run_time=0.5, rate_func=P.linear).shift(P.UP),
                                                         rate_func=lambda t: 0.5 * t)), TL.Wait(1.0))
        keys = {"a": "red"}
    else:
        a, b = sq(0, 0), sq(0, 1); g = P.InWorld(a, b)
        s.add(Mobject(Camera(key="camera")), g)
        lag = 0.4 if name.endswith("lag 0.4") else 0.2
        play = TL.Parallel(P.FadeOut(g, run_time=0.5, lag_ratio=lag, rate_func=P.linear), TL.Wait(1.0))
    s.timeline = TL.Sequential(play, z.animate(run_time=0.1).shift(P.UP))
    return s, keys


# The scaled members also with the rate written as a lambda: the release's linear and a lambda are
# one rate there; here a lambda is traced and P.linear is known.
CASES = (("nested Succession", None), ("scaled member, two members", "linear"),
         ("scaled member, two members", "lambda t: t"), ("scaled member, one member", "linear"),
         ("scaled member, one member", "lambda t: t"), ("rigid carrier", None), ("rigid carrier, lag 0.4", None),
         ("Succession in a group under 0.5 t", None))
for name, rate in CASES:
    label = name if rate is None else f"{name}, rate {rate}"
    for clock in ("exact", "manim"):
        s, keys = scene(name, clock, (lambda t: t) if rate == "lambda t: t" else P.linear)
        try:
            wire = s.to_wire()
        except Exception as e:
            print(f"{label} [{clock}]: refused: {type(e).__name__}: {str(e).split(': ', 1)[-1]}")
            continue
        d = tempfile.mkdtemp(); pk = Path(d) / "s.pldn"
        (Path(d) / "s.wire").write_bytes(wire)
        subprocess.run([exe, "build", str(Path(d) / "s.wire"), "-o", str(pk)], check=True, capture_output=True)
        pkg = json.loads(subprocess.run([exe, "dump", str(pk)], capture_output=True, text=True, check=True).stdout)
        solved = pkg["baked"]["solved"]
        start = max(solved[c["interval"]]["start"] for t in pkg["composition"]["tracks"] for c in t["clips"])
        end = max(e["end"] for e in solved)
        print(f"{label} [{clock}]: marker start {start}, root end {end}")
        if name == "nested Succession":
            continue
        for k in range(end):
            if name.startswith("rigid carrier"):
                snap = json.loads(subprocess.run([exe, "snapshot", str(pk), "--frame", str(k)], capture_output=True,
                                                 text=True, check=True).stdout)
                ops = [r6(f32(x["opacity"])) for c in snap["tier1"].get("cards", []) for x in c.get("draws", [])]
                print(f"  frame {k}: drawn opacities {ops}")
                continue
            ds = evaluated.draws(exe, pk, k)
            vals = []
            for n, col in keys.items():
                got = [x for x in ds if x["colour"] == col and x["box"] is not None]
                if name == "Succession in a group under 0.5 t":
                    vals.append(f"{n} y {r6((got[0]['box'][1] + got[0]['box'][3]) / 2) if got else None}")
                    continue
                vals.append(f"{n} x {r6((got[0]['box'][0] + got[0]['box'][2]) / 2) if got else None}")
            print(f"  frame {k}: " + " ".join(vals))
