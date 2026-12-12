"""read_rows.py's scenes built by this branch, on the default clock and under frame_clock="manim" (part 1
checks no read, C3's ruling of 2026-12-12), each frame of the built package read
(tests/parity/evaluated.py) and set against read_rows.out: per block and clock, the frames where the reader's
object or the object it reads differs from the release, every draw but the marker compared as one sorted
list of (centre, opacity), within 2e-5 (a morph's colour is a blend, so colours are not matched), or
"matches". The release's object on the scene is the ink drawn (an opacity
above 1e-6 and a box of some extent).
Run from the repository's root with the repository's Python and a built pld-ir:
PALLADION_PLD_IR=build/release/cpp/ir/pld-ir python -B docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/read_rows_build.py"""
import ast, os, subprocess, sys, tempfile
from pathlib import Path
import palladion as P
from palladion import timeline as TL
root = Path.cwd()
RUNS = root / "docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs"
sys.path[:0] = [str(root / "tests" / "parity"), str(root / "tests" / "parity" / "scenes")]
import evaluated
exe = os.environ["PALLADION_PLD_IR"]
R, B, G = "#FF0000", "#0000FF", "#00FF00"
sq = lambda c, x, y: P.Square(side_length=0.5, color=c, fill_opacity=1.0, stroke_width=0.0).move_to([float(x), float(y), 0.0])


def want():
    out, rows = {}, None
    for line in (RUNS / "read_rows.out").read_text().splitlines():
        if ": covered " in line and not line.startswith(" "):
            rows = out[line.split(": covered ", 1)[0]] = []
        elif line.startswith("  frame ") and rows is not None:
            row = {}
            for part in line.split(": ", 1)[1].split("; "):
                colour, on, rest = part.split(" ", 2)
                centre = ast.literal_eval(rest.split("centre ", 1)[1].split(" box ", 1)[0])
                box = ast.literal_eval(rest.split(" box ", 1)[1].split(" opacity ", 1)[0])
                op = float(rest.split(" opacity ", 1)[1])
                inked = box is not None and (box[2] - box[0] > 1e-6 or box[3] - box[1] > 1e-6)
                row[colour] = (centre, op) if on == "on" and op > 1e-6 and inked else None
            rows.append(row)
    return out


def pair(s, on=True):
    a, b = sq(R, -2, 0), sq(B, 0, 1)
    s.add(b, *((a,) if on else ()))
    return a, b


def scene(name, clock):
    s = TL.Scene(fps=10, frame_clock=clock)
    z = sq(G, 0, 3)
    s.add(z)
    if name == "FadeIn target_position":
        a, b = pair(s, False); play = [b.animate.shift(P.RIGHT), P.FadeIn(a, target_position=b)]
    elif name == "FadeOut target_position":
        a, b = pair(s); play = [b.animate.shift(P.RIGHT), P.FadeOut(a, target_position=b)]
    elif name == "GrowFromPoint":
        a, b = pair(s, False); play = [b.animate.shift(P.RIGHT), P.GrowFromPoint(a, b)]
    elif name == "builder next_to":
        a, b = pair(s); play = [b.animate.shift(P.RIGHT), a.animate.next_to(b, P.DOWN)]
    elif name == "builder move_to":
        a, b = pair(s); play = [b.animate.shift(P.RIGHT), a.animate.move_to(b)]
    elif name == "builder align_to":
        a, b = pair(s); play = [b.animate.shift(P.RIGHT), a.animate.align_to(b, P.LEFT)]
    elif name == "FocusOn":
        _, b = pair(s, False); play = [b.animate.shift(P.RIGHT), P.FocusOn(b, color=P.RED, run_time=1)]
    elif name == "MoveAlongPath":
        a, path = sq(R, -2, 0), P.Line(P.LEFT, P.RIGHT)
        s.add(a, path); play = [path.animate.shift(P.UP), P.MoveAlongPath(a, path)]
    elif name == "TransformFromCopy source":
        a, b = pair(s, False); play = [b.animate.shift(P.RIGHT), P.TransformFromCopy(b, a)]
    elif name.endswith("beside a move"):
        mv = lambda b: P.MoveAlongPath(b, P.Line([-1.0, -1.0, 0.0], [1.0, -1.0, 0.0]), rate_func=P.linear)
        base = name[:-len(" beside a move")]
        a, b = pair(s, on=base not in ("GrowFromPoint", "FocusOn", "TransformFromCopy source"))
        reader = {"FadeOut target_position": lambda: P.FadeOut(a, target_position=b),
                  "GrowFromPoint": lambda: P.GrowFromPoint(a, b),
                  "builder next_to": lambda: a.animate.next_to(b, P.DOWN),
                  "builder move_to": lambda: a.animate.move_to(b),
                  "FocusOn": lambda: P.FocusOn(b, color=P.RED, run_time=1),
                  "TransformFromCopy source": lambda: P.TransformFromCopy(b, a)}[base]()
        play = [mv(b), reader]
    elif name == "MoveAlongPath beside Create(path)":
        a, path = sq(R, -2, 0), P.Line(P.LEFT, P.RIGHT)
        s.add(a); play = [P.Create(path), P.MoveAlongPath(a, path)]
    s.timeline = TL.Sequential(TL.Parallel(*play), z.animate(run_time=0.1).shift(P.UP))
    return s


for name, rows in want().items():
    for clock in ("exact", "manim"):
        try:
            s = scene(name, clock)
            wire = s.to_wire()
        except Exception as e:
            print(f"{name} [{clock}]: refused: {type(e).__name__}: {str(e).split(' at ')[0]}")
            continue
        d = tempfile.mkdtemp()
        w = Path(d) / "s.wire"; w.write_bytes(wire)
        subprocess.run([exe, "build", str(w), "-o", str(Path(d) / "s.pldn")], check=True, capture_output=True)
        bad = []
        for k, row in enumerate(rows):
            ds = [x for x in evaluated.draws(exe, Path(d) / "s.pldn", k) if x["colour"] != "green" and
                  x["box"] is not None and x["opacity"] > 1e-6 and
                  (x["box"][2] - x["box"][0] > 1e-6 or x["box"][3] - x["box"][1] > 1e-6) and
                  not (name.startswith("MoveAlongPath") and x["box"][3] - x["box"][1] < 0.1)]  # the path, not a subject there
            got = sorted((round((x["box"][0] + x["box"][2]) / 2, 5), round((x["box"][1] + x["box"][3]) / 2, 5),
                          round(x["opacity"], 5)) for x in ds)
            rel = sorted((round(v[0][0], 5), round(v[0][1], 5), round(v[1], 5)) for v in row.values() if v is not None)
            if len(got) != len(rel) or any(max(abs(g - r) for g, r in zip(gg, rr)) > 2e-5 for gg, rr in zip(got, rel)):
                bad.append(f"{k}: built {got}, release {rel}")
        print(f"{name} [{clock}]: " + ("matches" if not bad else "differs on " + "; ".join(bad[:4]) +
                                       (f"; and {len(bad) - 4} more" if len(bad) > 4 else "")))
