"""`--measure-exposure[=THING]`, beside `--at`: the `scene.camera.exposure` that brings what the frame is about to a middle
grey. The daemon measures (`meter`, cpp/daemon/jobs/src/exposure.h); here the author's name for a thing becomes the nodes
that are drawn of it, and the answer a line to paste.

A thing is named as the script names it: a variable of `construct` or of the function that makes the scene, a global, an
attribute of the scene (`self.clock` or `clock`), or what is reached from one, `clock.hands[0]`."""

from __future__ import annotations

import contextlib
import difflib
import sys

import flatbuffers

from . import jobs_fb as J


class Things:
    """What a scene's script calls its things, and which of a package's nodes each is."""

    def __init__(self, scene):
        self.scene, self._body, self._places = scene, {}, {}

    @contextlib.contextmanager
    def watching(self):
        """Keeps the variables of `construct` as it leaves them, where it runs within; and the places of the nodes in the
        wire that is written within."""
        from palladion.core import scene as core

        of = getattr(self.scene, "core", self.scene)

        def written(scene, _wire, places) -> None:
            if scene is of:
                self._places = dict(places)

        core.WRITTEN_CHECKS.append(written)
        try:
            with self._left_by(_bodies(type(self.scene))):
                yield
        finally:
            core.WRITTEN_CHECKS.remove(written)

    @contextlib.contextmanager
    def _left_by(self, codes: list):
        if not codes:
            yield
            return
        if not hasattr(sys, "monitoring"):  # before Python 3.12
            def left(frame, event, _arg):
                if event == "return" and frame.f_code in codes:
                    self._body.update(frame.f_locals)

            before = sys.getprofile()
            sys.setprofile(left)
            try:
                yield
            finally:
                sys.setprofile(before)
            return
        m = sys.monitoring
        tool = next((i for i in range(6) if m.get_tool(i) is None), None)
        if tool is None:
            yield
            return
        m.use_tool_id(tool, "palladion")
        try:
            m.register_callback(tool, m.events.PY_RETURN, lambda *_: self._body.update(sys._getframe(1).f_locals))
            for code in codes:
                m.set_local_events(tool, code, m.events.PY_RETURN)
            yield
        finally:
            m.free_tool_id(tool)

    def names(self) -> dict:
        found = {}
        for frame in reversed(getattr(self.scene, "made_in", ())):
            found |= frame.f_globals | frame.f_locals
        module = sys.modules.get(type(self.scene).__module__)  # of a scene that is a class
        return {**vars(module), **found, **vars(self.scene), **self._body}

    def nodes(self, text: str) -> list[int]:
        """The places of what `text` names. A LookupError that says what is wrong with it."""
        names = self.names()
        try:
            thing = eval(text, {"__builtins__": {}}, names)  # noqa: S307 - the script's own words, by who runs the script
        except NameError as e:
            near = difflib.get_close_matches(e.name or text, [n for n, v in names.items() if _drawn(v)], n=3)
            raise LookupError(f"the script has no {e.name or text!r}" + (f": is it {' or '.join(near)}?" if near else
                              "; a thing is named by a variable of construct or of the function that makes the scene, a global, or self.name")) from None
        except Exception as e:  # noqa: BLE001 - whatever the words do
            raise LookupError(f"{type(e).__name__}: {e}") from None
        if not (drawn := _drawn(thing)):
            raise LookupError(f"it is {'an' if type(thing).__name__[:1] in 'AEIOaeio' else 'a'} {type(thing).__name__}, and nothing is drawn of it")
        places = sorted({self._places[id(n)] for n in drawn if id(n) in self._places})
        if not places:
            raise LookupError("it is not in the scene")
        return places


def _bodies(cls) -> list:
    fns = (b.__dict__.get("construct") for b in cls.__mro__)
    return [code for fn in fns if (code := getattr(getattr(fn, "__wrapped__", fn), "__code__", None)) is not None]


def _drawn(thing) -> list:
    """The nodes of a thing, or of the things in a list of them; none of what is neither."""
    from palladion.core import Node
    from palladion.mobject.handle import Mobject, family_nodes

    if isinstance(thing, Node):
        return [thing]
    if isinstance(thing, Mobject):
        return family_nodes([thing], "--measure-exposure")
    if isinstance(thing, (list, tuple, set, frozenset)):
        return [n for x in thing for n in _drawn(x)]
    if isinstance(thing, dict):
        return _drawn(list(thing.values()))
    return []


def _share(x: float) -> str:
    return "none" if x == 0 else "under 0.1%" if x < .001 else f"{100 * x:.1f}%" if x < .1 else f"{100 * x:.0f}%"


def _stands(stops: float) -> str:
    """How far from a middle grey, to a tenth."""
    far = f"{abs(stops):.1f}"
    return "at a middle grey" if far == "0.0" else f"{far} stop{'' if far == '1.0' else 's'} {'over' if stops > 0 else 'under'} a middle grey"


def _why(none: int, what: str, when: str) -> str:
    no = J.Unmetered
    return {no.Hidden: f"too little of {what} is seen at {when} to measure: it is hidden, outside the frame or very small",
            no.Flat: f"{what} is drawn flat over the 3D scene, where no light falls on it: name something that stands in the scene",
            no.Empty: f"nothing solid is seen at {when}",
            no.Dark: f"{what} has no light at {when}: put a light on it first",
            no.Drawn: f"nothing is lit at {when}: what is drawn flat has the colours it was given, and its exposure is 0"}[none]


def _asked(runner, package, preset: str, size: tuple[int, int], at, thing: str | None, nodes: list[int]):
    """The daemon's answer for the frame at `at` seconds, a `J.MeterReply`; None where it has none."""
    from palladion.runner import Fraction, _frame_at, _schema_id

    built = next(j for j in reversed(runner.report["jobs"]) if j["job"] == "build")
    index = _frame_at(at, built["frames"], Fraction(*built["rate"]))
    b = flatbuffers.Builder(256)
    sid, pkg, ph = b.CreateString(_schema_id()), b.CreateString(str(package)), b.CreateString(runner.package_hash)
    st = runner._settings(b, preset, size, blurred=False)
    J.MeterRequestStartNodesVector(b, len(nodes))
    for n in reversed(nodes):
        b.PrependUint32(n)
    nv = b.EndVector()
    J.MeterRequestStart(b)
    J.MeterRequestAddJobsSchema(b, sid)
    J.MeterRequestAddPackage(b, pkg)
    J.MeterRequestAddPackageHash(b, ph)
    J.MeterRequestAddSettings(b, st)
    J.MeterRequestAddFrame(b, index)
    J.MeterRequestAddNodes(b, nv)
    b.Finish(J.MeterRequestEnd(b))
    payload, dt = runner._job("meter", bytes(b.Output()), (), "MeterReply")
    r = J.MeterReply.GetRootAs(payload, 0)
    oc = r.Outcome()
    ok, no = bool(oc and oc.Ok()) and r.BackendErrors() == 0, r.None_()
    runner._record("meter", dt, oc, {"frame": index, "thing": thing or None, "asked": thing is not None, "none": no, "of": r.Of(), "exposure": r.Exposure(),
                                     "stated": r.Stated(), "light": r.Light(), "share": r.Share(), "nearest": r.Nearest(),
                                     "farthest": r.Farthest(), "above_white": r.AboveWhite(), "below_black": r.BelowBlack(),
                                     "job_seconds": round(r.JobSeconds(), 6)})
    return r if ok else None


def measure(runner, package, preset: str, size: tuple[int, int], at, thing: str, nodes: list[int], air: bool = False) -> bool:
    """Measures the frame at `at` seconds, on `nodes`, which `thing` names, or, with none, on what the frame is about; and
    prints the line to paste. `air`: the scene has mist or light in the air (`in_the_air`)."""
    if (r := _asked(runner, package, preset, size, at, thing, nodes)) is None:
        return False
    no = r.None_()
    what = thing or ("what is in focus" if r.Of() == J.Metered.Focus else "the middle of the frame")
    if no != J.Unmetered.No:
        print(f"palladion: --measure-exposure: {_why(no, what if thing else 'the frame', f'{float(at):g} s')}", file=sys.stderr)
        return False
    alone = "" if thing or r.Of() == J.Metered.Focus else "--measure-exposure=NAME measures one thing. "
    away = "" if not r.Farthest() else f", {r.Nearest():.3g} m away" if f"{r.Nearest():.3g}" == f"{r.Farthest():.3g}" else \
        f", {r.Nearest():.3g} to {r.Farthest():.3g} m away"
    print(f"palladion: scene.camera.exposure = {r.Exposure():.1f}\n"
          f"    measured on {what} at {float(at):g} s ({_share(r.Share())} of the frame{away}); the scene has {r.Stated():.1f} there, "
          f"and it stands {_stands(r.Stated() - r.Exposure())} as it is. {alone}"
          f"Under {r.Exposure():.1f}, {_share(r.AboveWhite())} of the frame is above white (light over {r.White():g}) and "
          f"{_share(r.BelowBlack())} below black (under {r.Black():g})"
          + ("\n    the mist and the light in the air aren't counted: where they lie before it, judge by the picture" if air else ""),
          file=sys.stderr, flush=True)
    return True


_FAR = 2.0  # stops: beyond, it is said without being asked for. Nearer, a scene is mostly meant so: a white room, an evening
_LINES = 360  # a picture so high is measured then: within a tenth of a stop of the whole one, at a small part of its price


def _nodes(scene):
    stack = [getattr(scene, "core", scene).root]
    while stack:
        n = stack.pop()
        yield n
        stack.extend(n.children)


def in_the_air(scene) -> bool:
    """Whether the scene has mist or light in its air at some time, which the measure leaves out: it takes the light that comes
    from things. A point of light covers none of them."""
    from palladion.core import Density
    from palladion.ir.schema_fb import DensityKind

    return any(isinstance(n, Density) and n.density_kind != DensityKind.Point for n in _nodes(scene))


def unstated(scene) -> bool:
    """Whether the 3D scene is lit, and nothing in the script says with what exposure it is shown. Not where there is mist or
    light in its air: the picture there isn't as bright or as dark as what is measured."""
    from palladion.core import Camera, Surface

    core = getattr(scene, "core", scene)
    if "exposure" in core.own_finish or "exposure" in core.film_finish:
        return False
    camera = scene.__dict__.get("_camera_handle")
    if camera is not None and "exposure" in camera._finish._said:
        return False
    solid = False
    for n in _nodes(scene):
        if isinstance(n, Camera) and "exposure" in n.stated_properties():
            return False
        solid = solid or isinstance(n, Surface)
    return solid and not in_the_air(scene)


def suggest(runner, package, preset: str, at) -> None:
    """Says by how much the frame at `at` seconds, which was drawn just now, is lighter or darker than a middle grey, where that
    is much and no exposure is stated. It states the measure and judges nothing: most such scenes are meant so."""
    drawn = next(j for j in reversed(runner.report["jobs"]) if j["job"] == "frame")
    if drawn["source"] == "cached":  # it was said when it was drawn
        return
    size = drawn["size"]
    high = min(_LINES, size[1])
    r = _asked(runner, package, preset, (max(1, round(size[0] * high / size[1])), high), at, None, [])
    if r is None or r.None_() != J.Unmetered.No or r.BackendErrors() or abs(r.Exposure()) <= _FAR:
        return
    print(f"palladion: what is lit in this frame measures {abs(r.Exposure()):.1f} stops {'darker' if r.Exposure() > 0 else 'lighter'} than a "
          f"middle grey; scene.camera.exposure changes it ({r.Exposure():.1f} is a middle grey, 0 is as it is now), and a script that "
          "states it isn't told", file=sys.stderr, flush=True)


__all__ = ["Things", "in_the_air", "measure", "suggest", "unstated"]
