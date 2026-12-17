"""A play adds its subject again where Manim's lists do not hold it (C3 V3, own0558's class):
Manim's `Scene.add_mobjects_from_animations` (scene.py:523-533 of the pinned 0.20.1) adds each
non-introducer's mobject that is not among the scene's family members, with its whole family,
so a member a remover took off comes back when a later play acts on its collection, in the state
the remover's clean-up left. The scene-list model draws this on its arm; the tree's presence,
which draws a scene the model stops on, does it by the same check (`PresenceMixin._readds`).

Each scene is checked against what the pinned release draws (`group_readd_ce.json`, recorded on
palladion-cpu): on both clocks as written, and on the default clock with a trailing play under
one frame, which makes the model stop before it runs, so the tree draws the whole scene."""

from __future__ import annotations

import json
from pathlib import Path

import pytest

import palladion as P
from palladion import timeline as TL
from palladion.animation import Add



def _shown(pld_ir, scene) -> list:
    """Per frame, the shapes drawn with paint that shows, as `(fill opacity, stroke opacity)`
    rounded to 2 places and sorted: what `group_readd_ce.json` holds per frame."""
    from palladion.animation.tests import golden

    ev = golden.Evaluated(pld_ir.exe, scene, Path(pld_ir.tmp))
    by_id = {n["id"]: n for n in ev.nodes}
    out = []
    for at in ev.frames:
        got = []
        for n in ev.nodes:
            f, p, on = at[str(n["id"])], n["parent"], bool(at[str(n["id"])]["visible"])
            while on and p in by_id:
                on, p = bool(at[str(p)]["visible"]), by_id[p]["parent"]
            if not on or not f.get("geometry") or f["geometry"]["kind"] not in ("PathResource", "Path"):
                continue
            key = f"#{n['id']}"
            ev.ids.setdefault(key, str(n["id"]))
            s = ev.style(key, len(out))
            if s[3] > 1e-9 or (s[7] > 1e-9 and s[8] > 1e-9):
                got.append((round(float(s[3]), 2), round(float(s[7]), 2)))
        out.append(sorted(got))
    return out

CE = json.loads((Path(__file__).parent / "group_readd_ce.json").read_text())["rows"]


def _g():
    """own0558's collection: g0 = VGroup(x1, x0, x3), x0 the Star."""
    x1, x0, x3 = P.Circle(key="Ci"), P.Star(key="St"), P.Triangle(key="Tr")
    return x1, x0, x3, P.VGroup(x1, x0, x3)


def _target():
    return P.VGroup(P.Square(key="T1"), P.Dot(key="T2"), P.Square(key="T3")).shift(P.RIGHT * 2)


def _scene(name: str, clock: str, stop: bool) -> TL.Scene:
    s = TL.Scene(fps=30, frame_clock=clock)
    x1, x0, x3, g0 = _g()
    if name in ("cp_direct", "cp_top"):
        s.add(x1, x0, x3)
    elif name in ("cp_parent", "cp_parent_add"):
        h = P.VGroup(g0, P.Square(key="Sq"))
        s.add(h)
    else:
        s.add(g0)
    if name.startswith("rm_"):
        s.remove(x0)
    items = {
        "cp_indicate": lambda: [P.FadeOut(x0), P.Indicate(g0)],
        "cp_add": lambda: [P.FadeOut(x0), Add(g0), TL.Wait(1)],
        "cp_shift": lambda: [P.FadeOut(x0), g0.animate.shift(P.RIGHT)],
        "cp_uncreate": lambda: [P.Uncreate(x0), P.Indicate(g0)],
        "cp_parent": lambda: [P.FadeOut(x0), P.Indicate(h)],
        "cp_parent_add": lambda: [P.FadeOut(x0), Add(h), TL.Wait(1)],
        "cp_fadein": lambda: [P.FadeOut(x0), P.FadeIn(g0)],
        "cp_fadeout": lambda: [P.FadeOut(x0), P.FadeOut(g0)],
        "cp_direct": lambda: [P.FadeOut(x0), P.Indicate(g0)],
        "cp_member": lambda: [P.FadeOut(x0), P.Indicate(x1)],
        "cp_rt": lambda: [P.FadeOut(x0), P.ReplacementTransform(g0, _target())],
        "cp_tfc": lambda: [P.FadeOut(x0), P.TransformFromCopy(g0, _target())],
        "cp_top": lambda: [P.FadeOut(x0), P.Indicate(x0)],
        "rm_indicate": lambda: [TL.Wait(1), P.Indicate(g0)],
        "rm_add": lambda: [TL.Wait(1), Add(g0), TL.Wait(1)],
    }[name]()
    if stop:  # a play under one frame: on the default clock the model stops before it runs
        items.append(P.Indicate(x1, run_time=0.01))
    s.timeline = TL.Sequential(*items)
    return s


def _ce(name: str) -> list:
    out = []
    for pairs, n in CE[name]:
        out += [[tuple(p) for p in pairs]] * n
    return out


def _model_stop(scene) -> str | None:
    import palladion.timeline.presence as PR

    got = {}
    real = PR.PresenceMixin.presence

    def presence(self):
        real(self)
        got["v"] = self.model_verdicts

    PR.PresenceMixin.presence = presence
    try:
        scene.to_wire()
    finally:
        PR.PresenceMixin.presence = real
    return got["v"].stop


def _differs(got: list, want: list) -> list:
    """The frames (of the release's) where the shapes whose paint shows differ, in count or by
    more than the 2-place rounding of either side."""
    bad = []
    for k, w in enumerate(want):
        g = got[k]
        if len(g) != len(w) or any(abs(a - b) > 0.011 for gp, wp in zip(g, w) for a, b in zip(gp, wp)):
            bad.append(k)
    return bad


ROWS = sorted(CE)


@pytest.mark.parametrize("clock", ["exact", "manim"])
@pytest.mark.parametrize("name", ROWS)
def test_a_play_draws_what_the_releases_lists_add_back(pld_ir, name, clock) -> None:
    scene = _scene(name, clock, stop=False)
    assert _model_stop(scene) is None
    bad = _differs(_shown(pld_ir, _scene(name, clock, stop=False)), _ce(name))
    assert not bad, f"{name} [{clock}]: frames {bad[:5]}... differ from the release"


@pytest.mark.parametrize("name", [n for n in ROWS if n != "rm_indicate"])
def test_the_trees_presence_adds_back_what_the_release_adds_back(pld_ir, name) -> None:
    """The regression: with the model stopped, the tree draws the release's frames (cp_indicate,
    cp_shift, cp_uncreate, cp_parent, cp_fadeout, cp_direct and cp_top lost the Star from frame
    30 before `_readds`)."""
    assert _model_stop(_scene(name, "exact", stop=True)) is not None
    bad = _differs(_shown(pld_ir, _scene(name, "exact", stop=True)), _ce(name))
    assert not bad, f"{name} (the tree's presence): frames {bad[:5]}... differ from the release"


def test_a_member_taken_off_before_the_timeline_is_never_on_screen_for_the_tree() -> None:
    """`Scene.remove` before the timeline prunes the member out of its collection's tree, so the
    tree's presence names a later play of the collection as acting on what is never on screen
    (a refusal by name, not a silent frame); the model's arm draws the release's frames
    (`rm_indicate` above)."""
    with pytest.raises(ValueError, match="which is never on screen"):
        _scene("rm_indicate", "exact", stop=True).to_wire()


def test_uncreates_end_state_comes_back_degenerate(pld_ir) -> None:
    """Uncreate leaves its object as its last frame made it (no restore at its clean-up): the
    Star comes back with the play of its collection as one point, the release's, scaled by the
    Indicate about the collection's centre."""
    from palladion.animation.tests import golden

    for stop in (False, True):
        ev = golden.Evaluated(pld_ir.exe, _scene("cp_uncreate", "exact", stop), Path(pld_ir.tmp),
                              name=f"uncreate_{stop}")
        star = next(n for n in ev.nodes if n.get("key") == "St")
        key = f"#{star['id']}"
        ev.ids.setdefault(key, str(star["id"]))
        for frame, y in ((30, 1.0), (45, 1.2), (59, 1.0012691639718057)):
            pts = ev.points(key, frame)
            assert pts.max(axis=0)[:2] - pts.min(axis=0)[:2] == pytest.approx([0.0, 0.0], abs=1e-6), frame
            assert pts[0][:2] == pytest.approx([0.0, y], abs=1e-5), frame
