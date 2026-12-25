"""A picture that changes with time (package.fbs Footage), as a node: a generated clip's, or a file's in the blob store. It
draws nothing; an ImagePaint or a shader's texture names it where it would name an image."""

from __future__ import annotations

from palladion.ir import schema_fb as fb

from .nodes import Prop, Tracker


class Footage(Tracker):
    """`clip`: the key of a generated clip of the scene that has its file (`Scene.generated_clip`). Or `file`: the SHA-256, the
    size in bytes and the `ClipMedia` of one in the blob store. `value`: the seconds along it, its first frame at 0, as a
    tracker's, so it is animated and read alike. A clip's that is given none keeps its slot's own clock."""

    KIND = fb.NodeKind.Footage
    value = Prop(fb.PropertyId.SampleTime, 1)

    def __init__(self, *, clip: str | None = None, file=None, **kw):
        if (clip is None) == (file is None):
            raise ValueError("footage is a generated clip's or a file's, one of the two")
        super().__init__(**kw)
        self.clip, self.file = clip, None if file is None else tuple(file)

    def makers(self) -> list:
        """The shaders it reads: none (`Shader.makers`)."""
        return []


def write(emitter, n: Footage, clips: dict[str, int]) -> tuple[int, int]:
    """The kind of a Footage, by the scene's emitter. `clips`: the scene's generated clips' places, by key."""
    b = emitter.b
    file = None if n.file is None else emitter.clip_file(bytes.fromhex(n.file[0]), n.file[2])
    if n.clip is not None and n.clip not in clips:
        raise ValueError(f"footage of the generated clip {n.clip!r}, which is not on this scene's timeline")
    fb.FootageStart(b)
    if file is not None:
        fb.FootageAddFile(b, file)
    else:
        fb.FootageAddClip(b, clips[n.clip])
    return n.KIND, fb.FootageEnd(b)
