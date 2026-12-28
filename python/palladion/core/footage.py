"""A picture that changes with time (package.fbs Footage), as a node: a generated clip's, a file's in the blob store, or what a
camera sees of the scene. It draws nothing; an ImagePaint or a shader's texture names it where it would name an image."""

from __future__ import annotations

import dataclasses

import numpy as np

from palladion.expr import lift
from palladion.ir import schema_fb as fb

from . import lighting
from .nodes import Camera, Group, Light, Node, Prop, Tracker


@dataclasses.dataclass(eq=False)
class View:
    """What a camera sees (package.fbs View), by its nodes. `only`, where it is not None, and `but`: each with all under it.
    `lamps`: with `only`, the lamps and skies that stand where they do too, those that there are where none is stated among them."""

    camera: Camera | None = None
    frame: Group | None = None
    size: tuple[float, float] | None = None
    only: tuple[Node, ...] | None = None
    but: tuple[Node, ...] = ()
    lamps: bool = False
    given: tuple[tuple[Tracker, tuple], ...] = ()  # a Tracker, and the two values that it has there
    shot: bytes | None = None  # another scene's built package, shown whole: then `size` is its frame, and the rest is left out
    blobs: tuple[tuple[bytes, int, str, str], ...] = ()  # what that reads of the blob store: a digest, the size, what for, and its name


class Footage(Tracker):
    """`clip`: the key of a generated clip of the scene that has its file (`Scene.generated_clip`). Or `file`: the SHA-256, the
    size in bytes and the `ClipMedia` of one in the blob store. Or `view`: a `View`. `value`: the seconds along it, its first frame at
    0, as a tracker's, so it is animated and read alike. A clip's that is given none keeps its slot's own clock, and a view's the
    scene's."""

    KIND = fb.NodeKind.Footage
    value = Prop(fb.PropertyId.SampleTime, 1)

    def __init__(self, *, clip: str | None = None, file=None, view: View | None = None, **kw):
        if (clip is not None) + (file is not None) + (view is not None) != 1:
            raise ValueError("footage is a generated clip's, a file's or a view's, one of the three")
        super().__init__(**kw)
        self.clip, self.file, self.view = clip, None if file is None else tuple(file), view

    def makers(self) -> list:
        """The shaders it reads: none (`Shader.makers`)."""
        return []


def write(emitter, n: Footage, clips: dict[str, int]) -> tuple[int, int]:
    """The kind of a Footage, by the scene's emitter. `clips`: the scene's generated clips' places, by key."""
    b = emitter.b
    file = None if n.file is None else emitter.clip_file(bytes.fromhex(n.file[0]), n.file[2])
    if n.clip is not None and n.clip not in clips:
        raise ValueError(f"footage of the generated clip {n.clip!r}, which is not on this scene's timeline")
    view = None if n.view is None else _view(emitter, n)
    fb.FootageStart(b)
    if view is not None:
        fb.FootageAddView(b, view)
    elif file is not None:
        fb.FootageAddFile(b, file)
    else:
        fb.FootageAddClip(b, clips[n.clip])
    return n.KIND, fb.FootageEnd(b)


def _view(emitter, n: Footage) -> int:
    b, v = emitter.b, n.view
    shot = None if v.shot is None else emitter.resource(v.shot)

    def nodes(of) -> int:
        """Those on the scene; the others are seen nowhere."""
        at = sorted({emitter.node_index[id(x)] for x in of if id(x) in emitter.node_index})
        return b.CreateNumpyVector(np.asarray(at, np.uint32)) if at else 0

    sees = None
    if v.only is not None or v.but:
        only, but = (0 if v.only is None else nodes(v.only)), nodes(v.but)
        if v.only is not None and not only:
            raise ValueError(f"{n.label or 'a view'}: nothing of what it is to show is on the scene")
        if only and v.lamps:
            room = lighting.room_of(v.only[0])
            only = nodes((*v.only, *(x for x in emitter.nodes if isinstance(x, Light) and (vars(x).get("_stands_on") or lighting.room_of(x)) is room)))
        if only or but:
            fb.ThingsStart(b)
            if only:
                fb.ThingsAddOnly(b, only)
            if but:
                fb.ThingsAddBut(b, but)
            sees = fb.ThingsEnd(b)
    given = []
    for tracker, values in v.given:
        if id(tracker) in emitter.node_index:  # else nothing reads it
            value = emitter.expr_ref(tuple(lift(x) for x in values))
            fb.ViewGivenStart(b)
            fb.ViewGivenAddTracker(b, emitter.node_index[id(tracker)])
            fb.ViewGivenAddValue(b, value)
            given.append(fb.ViewGivenEnd(b))
    if given:
        fb.ViewStartGivenVector(b, len(given))
        for g in reversed(given):
            b.PrependUOffsetTRelative(g)
        given = b.EndVector()
    fb.ViewStart(b)
    if shot is not None:
        fb.ViewAddShot(b, fb.CreateResourceRef(b, shot))
    if given:
        fb.ViewAddGiven(b, given)
    if sees is not None:
        fb.ViewAddSees(b, sees)
    if v.camera is not None:
        fb.ViewAddCamera(b, emitter.node_index[id(v.camera)])
    if v.frame is not None:
        fb.ViewAddFrame(b, emitter.node_index[id(v.frame)])
    if v.size is not None:
        fb.ViewAddSize(b, fb.CreateVec2(b, *v.size))
    return fb.ViewEnd(b)
