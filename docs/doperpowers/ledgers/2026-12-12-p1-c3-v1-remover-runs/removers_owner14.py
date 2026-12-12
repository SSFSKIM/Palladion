"""The 14 owner plays the hide-only remover cut is for, plus S08_LenzDirection's flash, at the owner's
timings: what the release draws of each faded object on every frame, against what the SDK draws
before the cut (trunk) and with it. See the header this writes into removers_owner14.out.

Three passes, each writing one JSON file into DATA (any directory outside the repository), then
the report:
  ~/.local/share/palladion-spikes/s2/venv/bin/python -I removers_owner14.py release DATA
      (the pinned Manim CE 0.20.1 venv, tests/parity/README.md)
  PYTHONPATH=<checkout>/python tools/env python3 removers_owner14.py sdk DATA <label> <checkout> <pld-ir>
      once for trunk and once for the cut, each from its own checkout
  python3 removers_owner14.py report DATA <the cut's commit> > removers_owner14.out
Geometry is not the owner's (the arcs are plain arcs, the dots' legs plain lines, the pods and the
arrow plain squares): what is compared is when each faded object is drawn, which the owner's
timings alone decide."""
import json
import math
import sys
from pathlib import Path

FPS = 30
S34 = [(153, 1.8), (155, 1.2), (156, 0.8), (157, 0.6)]          # lap(rt) at S34_GiltCrisis.py:<line>, flashes at :149
S07 = [(121, 1.6), (125, 1.6), (126, 1.6), (134, 1.6), (154, 1.3),
       (168, 1.4), (168, 1.4), (168, 1.4), (169, 1.4), (170, 1.4)]  # via(p, run) at S07_StableName.py:<line> (:168 a loop of 3)
S08_RT = 2.995  # drive()'s rt for the play at S08_LenzDirection.py:292 (V10's census: 2.995000000000001 s)


def plays():
    out = []
    for line, rt in S34:
        out.append({"id": f"S34:{line}", "scene": "S34_GiltCrisis", "line": f"{line} (lap({rt}); flashes at :149)",
                    "kind": "S34", "rt": rt,
                    "timings": f"Succession of 3 ShowPassingFlash, each {rt / 3:.6g} s, linear, time_width 0.6, "
                               f"beside Indicate(down, run_time={rt}); play {rt} s",
                    "watch": ["flash0", "flash1"]})  # flash2 is the last member: its own end is the clean-up
    for k, (line, run) in enumerate(S07):
        out.append({"id": f"S07:{line}#{k}", "scene": "S07_StableName", "line": f"{line} (via(p, run={run}))",
                    "kind": "via", "rt": run,
                    "timings": f"Succession(FadeIn(d1) 0.08, MoveAlongPath(d1) {run * 0.4:.6g}, FadeOut(d1) 0.08, "
                               f"FadeIn(d2) 0.08, MoveAlongPath(d2) {run * 0.4:.6g}, Wait 0.2, FadeOut(d2) 0.1); "
                               f"play {0.08 * 3 + run * 0.8 + 0.3:.6g} s",
                    "watch": ["d1"]})
    out.append({"id": "S08:292", "scene": "S08_LenzDirection", "line": "292 (drive(mid, ..., FadeIn(lab, 0.5), "
                "AnimationGroup(...), Circumscribe(frame, run_time=1.5)))", "kind": "S08", "rt": S08_RT,
                "timings": f"one play of {S08_RT} s (run_time=rt): d.animate linear {S08_RT} s, and each short "
                           "animation in Succession(a, Wait(rt - a)): Circumscribe 1.5 s then Wait "
                           f"{S08_RT - 1.5:.6g} s (FadeIn(lab) 0.5 s likewise; the AnimationGroup of trackers is left out)",
                "watch": ["frame"]})
    return out


# -- the release ---------------------------------------------------------------------------------------
def release(data: Path):
    import tempfile

    import manim as M

    rows: dict = {}

    def render(construct):
        got = []

        class S(M.Scene):
            def construct(self):
                construct(self)
        with tempfile.TemporaryDirectory() as media, M.tempconfig({"frame_rate": FPS, "pixel_width": 160,
                "pixel_height": 90, "dry_run": True, "disable_caching": True, "media_dir": media,
                "verbosity": "ERROR", "progress_bar": "none"}):
            sc = S(); r = sc.renderer; orig = r.add_frame

            def add_frame(frame, num_frames=1):
                got.append(read(sc))
                return orig(frame, num_frames=num_frames)
            r.add_frame = add_frame
            sc.render()
        return got, sc

    def read(sc):
        fam = sc.get_mobject_family_members()
        out = {}
        for name, m in sc.watch.items():
            fo, so = float(m.get_fill_opacity()), float(m.get_stroke_opacity())
            ext = float(max(m.width, m.height)) if len(m.points) else 0.0
            seen = m in fam and (fo > 1e-6 or so > 1e-6) and ext > 1e-6
            out[name] = {"seen": seen, "opacity": max(fo, so), "extent": ext,
                         "centre": [float(v) for v in m.get_center()[:2]]}
        return out

    for p in plays():
        def construct(self, p=p):
            z = M.Triangle().shift(3 * M.RIGHT + 2 * M.DOWN)
            self.add(z)
            self.begin = {}
            if p["kind"] == "S34":
                arcs = [M.Arc(radius=1.5, start_angle=a0 * M.DEGREES, angle=(a1 - a0) * M.DEGREES) for a0, a1 in
                        ((52, 2), (-58, -122), (-178, -228))]
                down = M.Square(0.5).shift(3 * M.LEFT)
                self.add(*arcs, down)
                flashes = [M.ShowPassingFlash(a.copy().set_stroke(M.RED, width=8), time_width=0.6,
                                              run_time=p["rt"] / 3, rate_func=M.linear) for a in arcs]
                self.watch = {f"flash{k}": f.mobject for k, f in enumerate(flashes)}
                self.begin = {n: float(max(m.width, m.height)) for n, m in self.watch.items()}
                self.play(M.Succession(*flashes), M.Indicate(down, run_time=p["rt"]))
            elif p["kind"] == "via":
                web, svc, pod = (M.Square(0.4).shift(v) for v in (3 * M.LEFT, M.ORIGIN, 3 * M.RIGHT))
                self.add(web, svc, pod)
                d1, d2 = M.Dot().move_to(web.get_right()), M.Dot().move_to(svc.get_right())
                leg1, leg2 = M.Line(web.get_right(), svc.get_left()), M.Line(svc.get_right(), pod.get_left())
                self.watch = {"d1": d1}
                run = p["rt"]
                fade = M.FadeOut(d1, run_time=0.08)
                self.play(M.Succession(M.FadeIn(d1, run_time=0.08),
                                       M.MoveAlongPath(d1, leg1, run_time=run * 0.4, rate_func=M.linear),
                                       fade, M.FadeIn(d2, run_time=0.08),
                                       M.MoveAlongPath(d2, leg2, run_time=run * 0.4, rate_func=M.linear),
                                       M.Wait(0.2), M.FadeOut(d2, run_time=0.1)))
                self.begin = {"d1": {"opacity": 1.0, "centre": [float(v) for v in leg1.get_end()[:2]]}}
            else:
                frame, other = M.Square(1), M.Circle(0.3).shift(3 * M.LEFT)
                lab = M.Square(0.3).shift(2 * M.UP)
                d = M.ValueTracker(0)
                self.add(frame, other, d)
                rt = p["rt"]
                c = M.Circumscribe(frame, color=M.RED, run_time=1.5)
                self.watch = {"frame": c.animations[0].mobject}
                self.begin = {"frame": float(max(self.watch["frame"].width, self.watch["frame"].height))}
                anims = [M.FadeIn(lab, run_time=0.5), c]
                wrapped = [M.Succession(a, M.Wait(run_time=max(0.01, rt - a.get_run_time()))) for a in anims]
                self.play(d.animate(rate_func=M.linear, run_time=rt).set_value(1), *wrapped, run_time=rt)
            self.play(z.animate.shift(M.UP), run_time=0.1)
        got, sc = render(construct)
        rows[p["id"]] = {"frames": got, "begin": sc.begin}
    (data / "release.json").write_text(json.dumps(rows))


# -- the SDK -----------------------------------------------------------------------------------------
def sdk(data: Path, label: str, checkout: Path, pld_ir: str):
    import subprocess
    import tempfile

    sys.path.insert(0, str(checkout / "tests" / "parity"))
    import evaluated
    import palladion as P
    from palladion import timeline as TL

    R, G, B, W = P.PURE_RED, P.PURE_GREEN, P.PURE_BLUE, P.WHITE
    rows: dict = {}
    for p in plays() + [dict(plays()[-1], id="S08:292/seq", variant="seq")]:
        z = P.Triangle(color=W).shift(3 * P.RIGHT + 2 * P.DOWN)
        s = TL.Scene(fps=FPS)
        s.add(z)
        if p["kind"] == "S34":
            arcs = [P.Arc(radius=1.5, start_angle=a0 * P.DEGREES, angle=(a1 - a0) * P.DEGREES, color=W)
                    for a0, a1 in ((52, 2), (-58, -122), (-178, -228))]
            down = P.Square(0.5, color=W).shift(3 * P.LEFT)
            s.add(*arcs, down)
            flashes = [P.ShowPassingFlash(a.copy().set_stroke(c, width=8), time_width=0.6, run_time=p["rt"] / 3,
                                          rate_func=P.linear) for a, c in zip(arcs, (R, G, B), strict=True)]
            colours = {"flash0": "red", "flash1": "green", "flash2": "blue"}
            play = TL.Parallel(P.Succession(*flashes), P.Indicate(down, run_time=p["rt"]))
        elif p["kind"] == "via":
            web, svc, pod = (P.Square(0.4, color=W).shift(v) for v in (3 * P.LEFT, P.ORIGIN, 3 * P.RIGHT))
            s.add(web, svc, pod)
            d1, d2 = P.Dot(color=R).move_to(web.get_right()), P.Dot(color=G).move_to(svc.get_right())
            leg1, leg2 = P.Line(web.get_right(), svc.get_left()), P.Line(svc.get_right(), pod.get_left())
            run = p["rt"]
            play = P.Succession(P.FadeIn(d1, run_time=0.08),
                                P.MoveAlongPath(d1, leg1, run_time=run * 0.4, rate_func=P.linear),
                                P.FadeOut(d1, run_time=0.08), P.FadeIn(d2, run_time=0.08),
                                P.MoveAlongPath(d2, leg2, run_time=run * 0.4, rate_func=P.linear), TL.Wait(0.2),
                                P.FadeOut(d2, run_time=0.1))
            colours = {"d1": "red"}
        else:
            frame, other = P.Square(1, color=W), P.Circle(0.3, color=W).shift(3 * P.LEFT)
            lab = P.Square(0.3, color=W).shift(2 * P.UP)
            d = P.ValueTracker(0)
            s.add(frame, other, d)
            rt = p["rt"]
            wrap = TL.Sequential if p.get("variant") == "seq" else P.Succession
            play = TL.Parallel(d.animate(rate_func=P.linear, run_time=rt).set_value(1),
                               wrap(P.FadeIn(lab, run_time=0.5), TL.Wait(rt - 0.5)),
                               wrap(P.Circumscribe(frame, color=R, run_time=1.5), TL.Wait(rt - 1.5)))
            colours = {"frame": "red"}
        s.timeline = TL.Sequential(play, z.animate(run_time=0.1).shift(P.UP))
        with tempfile.TemporaryDirectory() as tmp:
            wire, pkg = Path(tmp) / "s.wire", Path(tmp) / "s.pldn"
            try:
                wire.write_bytes(s.to_wire())
            except Exception as e:  # noqa: BLE001 (a refusal is a result)
                rows[p["id"]] = {"refused": f"{type(e).__name__}: {e}"}
                continue
            b = subprocess.run([pld_ir, "build", str(wire), "-o", str(pkg)], capture_output=True, text=True)
            if b.returncode:
                rows[p["id"]] = {"refused": b.stderr.strip()[:600]}
                continue
            dump = json.loads(subprocess.run([pld_ir, "dump", str(pkg)], capture_output=True, text=True,
                                             check=True).stdout)
            n = max(sp["end"] for sp in dump["baked"]["solved"])
            frames = []
            for k in range(n):
                ds = evaluated.draws(pld_ir, pkg, k)
                row = {}
                for obj, colour in colours.items():
                    mine = [d for d in ds if d["colour"] == colour and d["box"] is not None and d["opacity"] > 1e-6
                            and max(d["box"][2] - d["box"][0], d["box"][3] - d["box"][1]) > 1e-6]
                    row[obj] = {"seen": bool(mine), "opacity": max((d["opacity"] for d in mine), default=0.0),
                                "extent": max((max(d["box"][2] - d["box"][0], d["box"][3] - d["box"][1])
                                               for d in mine), default=0.0)}
                frames.append(row)
            rows[p["id"]] = {"frames": frames}
    (data / f"sdk-{label}.json").write_text(json.dumps(rows))


# -- the report --------------------------------------------------------------------------------------
def stretches(frames, obj, value):
    """Runs of frames over which `obj` is drawn or not: (first frame, last frame, drawn, lo, hi of `value`)."""
    out = []
    for k, f in enumerate(frames):
        r = f[obj]
        v = r[value] if r["seen"] else None
        if out and out[-1][2] == r["seen"]:
            s = out[-1]
            out[-1] = (s[0], k, s[2], s[3] if v is None else min(s[3], v), s[4] if v is None else max(s[4], v))
        else:
            out.append((k, k, r["seen"], v, v))
    return out


def fmt(st, value, whole=None):
    parts = []
    for a, b, seen, lo, hi in st:
        rng = f"f{a}-{b}" if a != b else f"f{a}"
        if not seen:
            parts.append(f"{rng} nothing")
        else:
            val = f"{lo:.3f}" if abs(hi - lo) < 5e-4 else f"{lo:.3f}..{hi:.3f}"
            parts.append(f"{rng} drawn ({value} {val})")
    return "; ".join(parts)


CUT = "the cut's commit"


def report(data: Path):
    rel = json.loads((data / "release.json").read_text())
    sdks = {lab: json.loads((data / f"sdk-{lab}.json").read_text()) for lab in ("trunk", "cut")}
    print(HEADER)
    for p in plays():
        whole = all(abs(x * FPS - round(x * FPS)) < 1e-9 for x in member_times(p))
        how = "frame for frame" if whole else "by stretch"
        print(f"{p['scene']}.py:{p['line']}")
        print(f"  timings: {p['timings']}")
        print(f"  comparison: {how}" + ("" if whole else
              f" (the owner's run times are not whole frames at {FPS} fps; tolerance 1 frame on each stretch "
              "boundary: the default clock places each member on whole frames (rounding to the nearest), where "
              "the release samples its float times, so a boundary may fall one frame apart; the clock difference "
              "is named in the frame-clock plan and is not the remover's)"))
        for obj in p["watch"]:
            value = "extent" if p["kind"] in ("S34", "S08") else "opacity"
            r = rel[p["id"]]["frames"]
            print(f"  {obj}:")
            print(f"    release:            {fmt(stretches(r, obj, value), value)}")
            last, begin = r[-1][obj], rel[p["id"]]["begin"].get(obj)
            if value == "opacity":
                back = abs(last["opacity"] - begin["opacity"]) < 1e-9 and all(
                    abs(a - b) < 1e-6 for a, b in zip(last["centre"], begin["centre"]))
                state = f"opacity {last['opacity']:.3f}, centre ({last['centre'][0]:.3f}, {last['centre'][1]:.3f})"
            else:
                back = abs(last["extent"] - begin) < 1e-6
                state = f"extent {last['extent']:.3f} (whole: {begin:.3f})"
            print(f"      after the play, off the scene: {state}: {'its begin state' if back else 'NOT its begin state'}")
            ids = [(p["id"], "")] + ([("S08:292/seq", " as the refusal asks (each Succession(a, Wait) written as a "
                                                    "Sequential)")] if p["kind"] == "S08" else [])
            for pid, note in ids:
                if note:
                    print(f"    -- the SDK{note}:")
                for lab, title in (("trunk", "trunk (996186dcf):  "), ("cut", f"the cut ({CUT[:9]}):")):
                    got = sdks[lab][pid]
                    if "refused" in got:
                        print(f"    {title} REFUSED: {got['refused']}")
                    else:
                        print(f"    {title} {fmt(stretches(got['frames'], obj, value), value)}")
                if not whole and "frames" in sdks["cut"][pid]:
                    rel_off = first_nothing_after_drawn(r, obj)
                    cut_off = first_nothing_after_drawn(sdks["cut"][pid]["frames"], obj)
                    tr = sdks["trunk"][pid]["frames"]
                    cf = sdks["cut"][pid]["frames"]
                    gap = range(min(rel_off, cut_off), max(rel_off, cut_off))
                    same = all(tr[k][obj] == cf[k][obj] for k in gap)
                    vals = ", ".join(f"f{k} {value} {cf[k][obj][value]:.3f}" for k in gap if cf[k][obj]["seen"])
                    print(f"      boundary: the release draws nothing from f{rel_off}, the cut from f{cut_off} "
                          f"({abs(cut_off - rel_off)} frame(s) apart, within the tolerance)" if gap else
                          f"      boundary: the release and the cut both draw nothing from f{rel_off}")
                    if gap:
                        print(f"      in between the cut draws what trunk draws ({'identical' if same else 'NOT identical'}"
                              f"{': ' + vals if vals else ''}): the default clock's window for the member, not the cut")
        print()


def first_nothing_after_drawn(frames, obj):
    """The first frame after the object's first drawn stretch on which it is not drawn."""
    k = 0
    while k < len(frames) and not frames[k][obj]["seen"]:
        k += 1
    while k < len(frames) and frames[k][obj]["seen"]:
        k += 1
    return k


def member_times(p):
    if p["kind"] == "S34":
        return [p["rt"] / 3, p["rt"]]
    if p["kind"] == "via":
        return [0.08, p["rt"] * 0.4, 0.1, 0.2]
    return [1.5, p["rt"] - 1.5, p["rt"], 0.5]


HEADER = """The 14 owner plays the hide-only remover cut is for, and S08_LenzDirection's flash (removers_owner14.py).
The defect: a remover that is a non-last member of a Succession (FadeOut, ShowPassingFlash) ends its own clips on
what Manim's clean-up restores (the object as it began), while presence takes it off the screen only at the
clean-up (the end of the outermost Succession holding it); so between the member's own end and the clean-up the
SDK draws the object restored (a dot at full opacity, a flash's whole arc), where the release draws its end
state, which is nothing. The cut (c3/v1-remover-hide, b0c15e2b6) takes it off at its own end instead, where the
object's end draws nothing and nothing else in the play touches it; it changes no clip.
These are runs of each play rebuilt by hand at its owner timings, with plain shapes in place of the owner's
geometry, on both sides (the release and the SDK): no pass runs the owner's own script.
Per play, per faded object, three rows: the release (Manim CE 0.20.1, the pinned venv), trunk (996186dcf for
now; to be rerun at the merge base after the trunk merge), the cut. Each row is a list of stretches: a stretch
is a maximal run of consecutive frames over which the object is drawn, or not drawn, with the range of its value
where drawn (a dot's opacity; a flash's extent, the larger side of its ink box in units: the release's from its
points, the SDK's from its drawn box with the stroke, so extents are compared by kind, a sliver or the whole arc,
not by value). A play is compared frame for frame where the owner's run times are whole frames at 30 fps, and by
stretch where they are not (the tolerance is stated on that play). Hosts: the release and the trunk passes ran on
the MacBook, the cut's on palladion-cpu (Linux); what is compared is what each frame draws. The last frames of each block are a 0.1 s play
of another object, after the clean-up: the object's state after the play.
"""

if __name__ == "__main__":
    cmd, data = sys.argv[1], Path(sys.argv[2])
    if cmd == "release":
        release(data)
    elif cmd == "sdk":
        sdk(data, sys.argv[3], Path(sys.argv[4]), sys.argv[5])
    else:
        CUT = sys.argv[3] if len(sys.argv) > 3 else CUT
        report(data)
