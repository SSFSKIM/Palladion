"""The two corpus cases whose outcome the remover cut moves (base_outcomes.json's `moved`: own0529,
own0552), each run as recorded through a real Scene of the pinned Manim CE 0.20.1, with a frame hook,
against what the SDK draws with the cut and without it. See the header this writes into corpus_moves.out.

Passes, each writing one JSON file into DATA (a directory outside the repository), then the report:
  ~/.local/share/palladion-spikes/s2/venv/bin/python -I corpus_moves.py release DATA <repo>
      (the pinned venv, tests/parity/README.md; <repo> is a checkout, for the recorded cases)
  tools/env python3 corpus_moves.py sdk DATA <repo> <pld-ir>     (from a checkout of the head)
  python3 corpus_moves.py report DATA <the head's commit> > corpus_moves.out"""
import json
import sys
from pathlib import Path

FPS = 30
CASES = {"own0529": ["x3"], "own0552": ["g0", "x3"]}  # the case: the objects its non-last FadeOut removes
RECORD = "python/palladion/timeline/tests/scenelist_gen/owners_manim.json"


def record(repo: Path) -> dict:
    cases = json.loads((repo / RECORD).read_text())["cases"]
    return {c["name"]: c for c in cases if c["name"] in CASES}


# -- the release: the recorded steps, played as recorded --------------------------------------------
def release(data: Path, repo: Path):
    import tempfile

    import manim as M

    rows = {}
    for name, case in record(repo).items():
        def construct(self, case=case):
            ns = {n: getattr(M, cls)() for n, cls in case["leaves"].items()}
            for n, members in case["groups"]:
                ns[n] = M.VGroup(*[ns[m] for m in members])
            self.watch = {w: ns[w] for w in CASES[case["name"]]}

            def anim(a):
                kind = a["a"]
                if kind in ("Succession", "AnimationGroup"):
                    return getattr(M, kind)(*[anim(x) for x in a["anims"]])
                if kind == "Wait":
                    return M.Wait()
                ms = a["m"] if isinstance(a["m"], list) else [a["m"]]
                if "t" in a:
                    return getattr(M, kind)(ns[ms[0]], ns[a["t"]])
                return getattr(M, kind)(*[ns[m] for m in ms])
            for step, arg in case["steps"]:
                if step == "add":
                    self.add(*[ns[n] for n in arg])
                elif step == "remove":
                    self.remove(*[ns[n] for n in arg])
                elif step == "play":
                    self.play(*[anim(a) for a in arg])
            self.wait(0.1)
        got = []

        class S(M.Scene):
            def construct(self):
                construct(self)
        with tempfile.TemporaryDirectory() as media, M.tempconfig({"frame_rate": FPS, "pixel_width": 160,
                "pixel_height": 90, "dry_run": True, "disable_caching": True, "media_dir": media,
                "verbosity": "ERROR", "progress_bar": "none"}):
            sc = S(); r = sc.renderer; orig = r.add_frame

            def add_frame(frame, num_frames=1, sc=sc):
                fam = sc.get_mobject_family_members()
                row = {}
                for w, m in sc.watch.items():
                    parts = m.family_members_with_points()
                    drawn = [p for p in parts if p in fam and max(float(p.get_fill_opacity()),
                                                                 float(p.get_stroke_opacity())) > 1e-6]
                    row[w] = {"drawn": bool(drawn), "listed": m in fam,
                              "opacity": max([max(float(p.get_fill_opacity()), float(p.get_stroke_opacity()))
                                              for p in parts] or [0.0])}
                got.extend([row] * num_frames)
                return orig(frame, num_frames=num_frames)
            r.add_frame = add_frame
            sc.render()
        rows[name] = got
    (data / "release.json").write_text(json.dumps(rows))


# -- the SDK: the recorded case's SDK script, with the cut and without it ---------------------------
def sdk(data: Path, repo: Path, pld_ir: str):
    import subprocess
    import tempfile

    sys.path.insert(0, str(repo / "python"))
    sys.path.insert(0, str(repo / "tests" / "parity"))
    import evaluated
    import palladion as P
    from palladion.timeline.compile import Compiler
    from palladion.timeline.tests import base_outcomes as B
    from palladion.timeline.tests.test_owners import Script

    pinned = json.loads((repo / "python/palladion/timeline/tests/base_outcomes.json").read_text())
    rows = {}
    orig = Compiler._leaves_at_own_end
    for name, case in record(repo).items():
        src = Script(case).source()[0]
        out = {}
        for label, gate in (("head", orig), ("gate off", lambda self, item, end_iv, events, nodes: False)):
            Compiler._leaves_at_own_end = gate
            try:
                import os

                here = os.getcwd()
                os.chdir(repo)  # the outcome as test_base_outcomes takes it (`base_outcomes.outcomes`)
                try:
                    digest = B.outcomes({name: {"source": src, "leaves": list(case["leaves"])}})[name]
                finally:
                    os.chdir(here)
                red = "".join(f"for _m in {w}.family_members_with_points():\n    _m.set_stroke(color=PURE_RED)\n"
                              f"    _m.set_fill(color=PURE_RED)\n" for w in CASES[name])
                at = src.index("s.timeline = ")  # drawn red before the timeline, to be found in a frame
                ns = {"__name__": name}
                exec(compile(src[:at] + red + src[at:], f"{name}.py", "exec"), ns)  # noqa: S102
                with tempfile.TemporaryDirectory() as tmp:
                    wire, pkg = Path(tmp) / "s.wire", Path(tmp) / "s.pldn"
                    wire.write_bytes(ns["s"].to_wire())
                    subprocess.run([pld_ir, "build", str(wire), "-o", str(pkg)], check=True, capture_output=True)
                    dump = json.loads(subprocess.run([pld_ir, "dump", str(pkg)], capture_output=True, text=True,
                                                     check=True).stdout)
                    n = max(sp["end"] for sp in dump["baked"]["solved"])
                    frames = [any(d["colour"] == "red" and d["box"] is not None and d["opacity"] > 1e-6
                                  for d in evaluated.draws(pld_ir, pkg, k)) for k in range(n)]
            finally:
                Compiler._leaves_at_own_end = orig
            out[label] = {"digest": digest, "frames": frames}
        out["pinned now"] = pinned["outcomes"][name]
        rows[name] = out
    (data / "sdk.json").write_text(json.dumps(rows))


# -- the report ---------------------------------------------------------------------------------
def runs(frames, key=None):
    out = []
    for k, f in enumerate(frames):
        v = f if key is None else f[key]
        if out and out[-1][2] == v:
            out[-1] = (out[-1][0], k, v)
        else:
            out.append((k, k, v))
    return "; ".join(f"f{a}-{b}" if a != b else f"f{a}" for a, b, v in out if v) or "none"


STRETCH = {"own0529": (30, 59, 60), "own0552": (90, 119, 120)}  # FadeOut's end, the play's last frame, the next


def report(data: Path, repo: Path, head: str):
    rel = json.loads((data / "release.json").read_text())
    sdk = json.loads((data / "sdk.json").read_text())
    print(HEADER)
    for name, case in record(repo).items():
        a, b, nxt = STRETCH[name]
        print(f"{name}  (recorded in {RECORD})")
        print("  steps: " + json.dumps(case["steps"]))
        for w in CASES[name]:
            r = rel[name]
            seen = [k for k in range(a, b + 1) if r[k][w]["drawn"]]
            print(f"  {w}:")
            print(f"    release, drawn on frames: {runs(r, None) if False else runs([f[w]['drawn'] for f in r])}")
            print(f"    release, FadeOut's end to the play's end (f{a}-f{b}): "
                  + ("NOTHING DRAWN" if not seen else f"DRAWN at {seen}")
                  + f"; its opacity there {max(r[k][w]['opacity'] for k in range(a, b + 1)):.3f} at most")
            print(f"    release, after the play (f{nxt}): {'on the lists' if r[nxt][w]['listed'] else 'off the lists'}, "
                  f"opacity {r[nxt][w]['opacity']:.3f} (its state as FadeOut began)")
        s = sdk[name]
        print(f"  the SDK (the objects above drawn red; the digest is the case's outcome as test_base_outcomes takes it):")
        print(f"    without the cut (the gate off): drawn on {runs(s['gate off']['frames'])}; "
              f"digest {s['gate off']['digest'][:23]}...")
        print(f"    with the cut ({head[:9]}):     drawn on {runs(s['head']['frames'])}; "
              f"digest {s['head']['digest'][:23]}...")
        print(f"    base_outcomes.json's outcome now: {s['pinned now'][:23]}..."
              f" ({'the head' if s['pinned now'] == s['head']['digest'] else 'NOT the head'}'s)")
        print()


HEADER = """The two corpus cases whose outcome the hide-only remover cut moves (corpus_moves.py), each a recorded case
(a sequence of Manim calls, python/palladion/timeline/tests/scenelist_gen/owners_manim.json) whose first play is a
Succession whose first member is a FadeOut. The release rows are that record played once through a real Scene of the
pinned Manim CE 0.20.1 (the venv of tests/parity/README.md), with a frame hook reading, on every frame, whether any
part of each faded object draws (it is in the scene's family and has a paint opacity above 0), whether it is on the
lists, and its opacity. The SDK rows are the case's SDK script as the corpus writes it (test_owners.Script), built
without the cut (today's emission) and with it, with the faded objects drawn red so a frame can find them: on which
frames they draw. Default run times: each animation 1 s, so the Succession lasts 2 s and FadeOut ends 1 s in, at 30 fps.
The question each block answers: from FadeOut's own end to the play's end, does the release draw the faded object?
(It must not, or the cut's take would be false.) Without the cut the SDK draws it restored there; with the cut it does
not. Outside that stretch the two SDK rows are the same frames; where they part from the release in a later play
(own0529's later morphs of x3) is not the cut's, and not this file's question. The digests show the gate-off outcome is
the base's (base_outcomes.json before this head) and the head's is the one the file now pins. Hosts: the release pass on
the MacBook, the SDK pass on palladion-cpu (Linux, whose digests the file pins).
"""

if __name__ == "__main__":
    cmd, data = sys.argv[1], Path(sys.argv[2])
    if cmd == "release":
        release(data, Path(sys.argv[3]))
    elif cmd == "sdk":
        sdk(data, Path(sys.argv[3]), sys.argv[4])
    else:
        report(data, Path(sys.argv[3]), sys.argv[4])
