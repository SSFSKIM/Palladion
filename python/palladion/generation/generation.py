"""Generated images and videos: requests a scene declares, as `scene.narrate` declares speech
(C3 V3; C6's `palladion.requests/1`, C6-D6, and its binding status, C6-D10).

`scene.image(...)` returns a `GeneratedImage`, a plain handle (C2's image layer takes it);
`scene.video(...)` returns a `GeneratedVideo`, a fixed leaf of the timeline, conditioned on
frames of the scene (`first=`, `last=`, `scene.frame`, C1's anchor descriptor) when the
author names them, and writing its record (package.fbs GeneratedClip). Each writes one
request, checked by C6's validator at the author's line, and reads its binding from the
scene's lock directory (`scene.lock_dir`) and store (`scene.blob_store`), as a narration
does. Unlike speech, an unbound image or video does not stop the build: it carries C6's
placeholder plate, and everything layout or timing reads (the declared output size, the
video's length) comes from the declaration, so nothing moves when an asset binds or a
final replaces a bound draft. `STALE_CONDITIONING` and `DRAFT_ASSET_BOUND` are warnings at
the author's line; an entry of another kind at the id, an entry whose blob is missing or not
the one its approval names, or an entry that does not parse, is refused at the hand-over
(`scene.to_wire()`).
"""

from __future__ import annotations

import math
import re
import warnings
from fractions import Fraction
from pathlib import Path

from palladion.core import Footage, ImagePaint
from palladion.core.scene import ClipMedia
from palladion.core.timing import FLICKS_PER_SECOND
from palladion.expr import call_site
from palladion.generation.lock import Malformed, read_lock_entry, relpath
from palladion.ir.diagnostics import DiagnosticError
from palladion.rate import linear
from palladion.shader.source import pixels
from palladion.timeline.animation import Animation
from palladion.video_files import VideoFile

PROVIDER = "openrouter"
VIDEO_MODEL = "alibaba/wan-3.0"
IMAGE_MODEL = "openai/gpt-image-2.6-flare"
ASSET_ID = ("an asset id is one or more '/'-separated segments of [a-z0-9][a-z0-9._-]*, at most 200 characters, "
            "none ending in .json (C6's grammar)")


class GenerationWarning(UserWarning):
    """A generated asset the build uses with a caveat, under a registered warning code: its
    request or conditioning changed since it was made (C6's `STALE_CONDITIONING`), a draft is
    bound where the scene wants final (`DRAFT_ASSET_BOUND`), or a video is declared and placed
    on no timeline (`GENERATED_VIDEO_UNPLACED`). The runner reports each as a builder
    diagnostic (`code`, `asset_id`, `text`); its code is registered as a warning
    (cpp/ir/diagnostics/), which the tests check and the constructor does not."""

    def __init__(self, code: str, asset_id: str, message: str):
        # Never consults the registry: a code no registry file defines still reaches the runner,
        # which records it as an error (tests hold every code the SDK uses to the registry).
        self.code, self.asset_id, self.text = code, asset_id, message
        self.reissued = False  # True for a declaration's warning given again with the requests
        super().__init__(code, asset_id, message)  # the args rebuild it (`type(w)(*w.args)`, as pytest-xdist does)

    def __str__(self) -> str:
        return f"{self.code}: {self.asset_id}: {self.text}"


class RequestRefused(DiagnosticError, ValueError):
    """C6's validator refused a request at the author's line: `MANIFEST_INVALID` or
    `CONDITIONING_UNSUPPORTED`."""


class RejectedAssetBlob(DiagnosticError, ValueError):
    """Generated assets whose lock entry C6's binding status rejects: an entry of another kind
    at the id (`LOCK_KIND_MISMATCH`), or one naming a blob the store does not hold at its size
    (`LOCK_BLOB_MISSING`) or one its approval does not name (`LOCK_BLOB_MISMATCH`). Raised at
    the hand-over, as a narration's are, naming every such asset (the code is the first's)."""

    def __init__(self, assets):
        self.ids = tuple(a.asset_id for a in assets)
        why = ", ".join(f"{a.asset_id} ({a.status.status}{': ' + a.status.reason if a.status.reason else ''})"
                        for a in assets)
        file, line = call_site()
        super().__init__(assets[0].status.status, f"generated assets not honoured: {why}.", file, line)


def _source(scene, ref, role: str, drop: str, asset_id=None) -> dict:
    """A conditioning source: a frame of this scene (`render`), an image or video of this scene
    (`asset`) or a blob id (`blob`). A refusal's remedy is `drop`, the input dropped, which
    builds whatever the timeline."""
    if isinstance(ref, ConditioningFrame):
        if ref.scene is not scene:
            raise ValueError(f"{role} {ref!r} is a frame of another scene, and a conditioning frame is this "
                             f"scene's: {drop}")
        return {"kind": "render", "frame": ref.descriptor}
    if isinstance(ref, _Generated):
        if ref.scene is not scene:
            if hasattr(ref.scene, "_source_for"):  # the project's own
                return ref.scene._source_for(scene, ref, role)
            raise ValueError(f"{role} {ref.asset_id!r} is an asset of another scene, and a conditioning asset is "
                             f"declared in the same scene: {drop}")
        if role in ("first", "last") and isinstance(ref, GeneratedVideo):
            file, line = call_site()
            raise RequestRefused("CONDITIONING_UNSUPPORTED", f"{asset_id}: {role}_frame needs an image, and "
                                 f"{ref.asset_id!r} is a video (a frame of it is scene.frame({ref.asset_id!r}, ...)): "
                                 f"{drop}", file, line)
        return {"kind": "asset", "id": ref.asset_id}
    if isinstance(ref, str):
        return {"kind": "blob", "blob": ref}  # C6's validator checks the form, sha256:<64 hex>
    if role in ("first", "last"):
        raise TypeError(f"{role}= takes True, a frame (scene.frame), a GeneratedImage of this scene or a blob id "
                        f"'sha256:...', not {type(ref).__name__}: {drop}")
    raise TypeError(f"a {role} is a frame (scene.frame), a GeneratedImage, a GeneratedVideo or a blob id "
                    f"'sha256:...', not {type(ref).__name__}: {drop}")


def _drop(role: str, has_last: bool = False, what: str = "") -> str:
    """The remedy for an input refused in `role` (first, last, reference, reference_video): the
    input dropped, which builds whatever the timeline; a last frame goes with its first, since
    C6 refuses a last alone."""
    if role == "first":
        return f"drop first= and last={_PAIRED}" if has_last else "drop first="
    if role == "reference":
        return f"drop {what} from references="
    return f"drop {role}="


_PAIRED = " (a last frame goes with its first)"


def _conditioning(scene, references, reference_video, first=None, last=None, asset_id=None) -> list[dict]:
    """The inputs in order: the first and last frames, then the references. `first=True` is
    the frame just before the clip's span starts, `last=True` the one just after it ends."""
    out = []
    for role, edge, ref in (("first_frame", "start", first), ("last_frame", "end", last)):
        name = role.removesuffix("_frame")
        if ref is False:
            raise TypeError(f"{name}=False is no {name} frame: {_drop(name, last is not None)}")
        if ref is None:
            continue
        src = (_render(asset_id, edge, -1 if edge == "start" else 0) if ref is True
               else _source(scene, ref, name, _drop(name, last is not None), asset_id))
        out.append({"role": role, "source": src})
    if isinstance(references, (str, _Generated, ConditioningFrame)):
        references = (references,)
    try:
        references = iter(references)
    except TypeError:
        file, line = call_site()
        raise RequestRefused("MANIFEST_INVALID", f"{asset_id}: references= is a frame, an image, a blob id or an "
                             f"iterable of them, not {type(references).__name__}: drop references=",
                             file, line) from None
    for r in references:
        what = repr(r.asset_id) if isinstance(r, _Generated) else repr(r)
        out.append({"role": "reference", "source": _source(scene, r, "reference", _drop("reference", what=what))})
    if reference_video is not None:
        out.append({"role": "reference_video",
                    "source": _source(scene, reference_video, "reference_video", _drop("reference_video"))})
    return out


def _frame_text(d: dict) -> str:
    return f"scene.frame({d['anchor']!r}, {d['edge']!r}, {d['offset']})"


def _input_text(item: dict) -> str:
    """How the author wrote a request's input, for a remedy that drops it."""
    role, src = item["role"], item["source"]
    if role in ("first_frame", "last_frame"):
        return role.removesuffix("_frame") + "="
    if role == "reference_video":
        return "reference_video="
    what = (_frame_text(src["frame"]) if src["kind"] == "render" else
            repr(src["id"]) if src["kind"] == "asset" else repr(src["blob"]))
    return f"{what} from references="


def _drop_items(g, drop: list[int]) -> str:
    """The text dropping the inputs `drop` (indices into g's conditioning), with its last frame
    too when its first goes."""
    cond = g.request.get("conditioning", ())
    drop = set(drop)
    roles = {cond[i]["role"] for i in drop}
    lasts = [i for i, item in enumerate(cond) if item["role"] == "last_frame" and i not in drop]
    texts = [_input_text(cond[i]) for i in sorted(drop)]
    if "first_frame" in roles and lasts:
        return "drop " + " and ".join(texts + ["last="]) + _PAIRED
    return "drop " + " and ".join(texts)


def _render(anchor: str, edge: str, offset: int) -> dict:
    return {"kind": "render", "frame": {"v": 1, "anchor": anchor, "edge": edge, "offset": offset}}


class ConditioningFrame:
    """A frame of the scene named by `scene.frame(anchor, edge, offset)`: C1's frame descriptor
    in its anchor form, `{"v": 1, "anchor", "edge", "offset"}`, which the daemon resolves after
    the solve to the anchor clip's solved start or end plus `offset` frames, over the half-open
    span [start, end): `start, -1` is the frame before the clip, `end, -1` its last frame and
    `end, 0` the frame after it. The anchor is a generated video's asset id (narrations and other
    items are not anchors until the package records their intervals). Its text is outside the
    request's identity, so moving it changes no request."""

    def __init__(self, scene, anchor, edge: str = "start", offset: int = 0):
        if isinstance(anchor, _Generated):
            if anchor.scene is not scene:
                raise ValueError(f"{anchor.asset_id!r} is an asset of another scene: anchor on a video of this "
                                 "scene")
            declared, anchor = anchor, anchor.asset_id
        elif isinstance(anchor, str):
            declared = next((d for d in scene._declared if d.asset_id == anchor), None)
        else:
            raise TypeError(f"an anchor is a GeneratedVideo of this scene or its asset id, not "
                            f"{type(anchor).__name__}")
        if declared is not None and not isinstance(declared, GeneratedVideo):
            kind = declared.request["kind"]
            raise ValueError(f"{anchor!r} is {'an' if kind == 'image' else 'a'} {kind} request: a frame is named "
                             "from a generated clip's span, so anchor on a generated video of this scene (an "
                             "image or a narration is not an anchor)")
        if edge not in ("start", "end"):
            raise ValueError(f"a frame's edge is 'start' or 'end' (of the anchor clip's span), not {edge!r}")
        if isinstance(offset, bool) or not isinstance(offset, int):
            raise TypeError(f"a frame's offset is a whole number of frames from its edge, not {offset!r}")
        self.scene, self.anchor, self.edge, self.offset = scene, anchor, edge, offset

    @property
    def descriptor(self) -> dict:
        return {"v": 1, "anchor": self.anchor, "edge": self.edge, "offset": self.offset}

    def __repr__(self) -> str:
        return f"scene.frame({self.anchor!r}, {self.edge!r}, {self.offset})"


def _aspect(scene, aspect):
    """The aspect as written: the author's as a list, else the scene's frame reduced."""
    if aspect is None:
        a = scene._pixel_aspect
        return [a.numerator, a.denominator]
    return list(aspect) if isinstance(aspect, (tuple, list)) else aspect


def _validate(scene, request: dict) -> None:
    """C6's validator over the scene's generated requests so far and this one (an `asset`
    source names another of them), raised at the author's line."""
    from palladion_materializer.codes import MaterializerError
    from palladion_materializer.formats import validate_requests

    requests = [g.request for g in scene.generated] + [request]  # the whole list so far, never one request
    try:
        validate_requests(requests)
    except MaterializerError as e:
        where = (e.where or "").replace(f"$.requests[{len(requests) - 1}]", "request")
        message = e.message
        if where == "request.id":  # the engine checks a clip's key by this grammar too, naming only its index
            message += f"; {ASSET_ID}"
        drop = _validator_drop(request, where, e.message)
        if drop:
            message += f": {drop}"
        file, line = call_site()
        raise RequestRefused(e.code, f"{request['id']}: {where + ': ' if where else ''}{message}",
                             file, line) from None


def _validator_drop(request: dict, where: str, message: str) -> str | None:
    """For a conditioning refusal of C6's validator, the argument or arguments it refused,
    dropped: the input its path names, a last frame alone, the references a model takes none
    of, over its count, or not beside frames; None for anything else."""
    cond = request.get("conditioning", [])
    m = re.match(r"request\.conditioning\[(\d+)\]", where)
    if m and int(m.group(1)) < len(cond):
        return _drop_items(_Request(cond), [int(m.group(1))])
    if not where.startswith("request.conditioning"):
        return None
    if "last_frame requires a first_frame" in message:
        return "drop last="
    if "together with first/last frames" in message:  # the reference arguments given, all of them
        given = [a for role, a in (("reference", "references="), ("reference_video", "reference_video="))
                 if any(c["role"] == role for c in cond)]
        return "drop " + " and ".join(given)
    if "together with a reference video" in message:
        return "drop reference_video="
    m = re.search(r"accepts no (\w+) input", message)
    if m:
        role = m.group(1)
        return {"first_frame": _drop("first", any(c["role"] == "last_frame" for c in cond)),
                "last_frame": "drop last=", "reference": "drop references="}.get(role, f"drop {role}=")
    m = re.search(r"accepts at most (\d+) reference input", message)
    if m:
        extra = [k for k, c in enumerate(cond) if c["role"] == "reference"][int(m.group(1)):]
        return _drop_items(_Request(cond), extra) if extra else None
    return None


def _status(request: dict, entry, lock_dir, store):
    """C6's binding status, its conditioning inputs checked as C6's driver checks them
    (`Conditioner.input_fresh`) for the blob and asset sources this verb takes, the project's
    own in the project's lock: a changed reference is STALE_CONDITIONING. An input that cannot be read yet (an asset not bound,
    a blob not in the store), or a changed image whose pixels cannot be compared here, leaves
    the status unchecked, as the driver leaves an input it cannot read."""
    from palladion_materializer.codes import MaterializerError
    from palladion_materializer.conditioning import Conditioner, ConditioningUnavailable
    from palladion_materializer.formats import LockDirectory, binding_status
    from palladion_materializer.formats.lockfile import lock_dir_for
    from palladion_materializer.formats.made import sources
    from palladion_materializer.formats.project import assets_script, project_of_directory

    inputs = sources(request)
    if entry is None or not inputs:
        return binding_status(request, entry, store)
    conditioner = Conditioner(store)
    inner = conditioner.input_fresh(request, LockDirectory(lock_dir), remember=False)

    def fresh(i, pin) -> bool:
        try:
            return inner(i, pin)  # a reference video is compared by its id alone
        except ImportError:  # a changed reference image, whose pixels need the materializer's image
            raise ConditioningUnavailable("no image comparison here") from None  # libraries: unchecked
    try:
        if any("scope" in i["source"] for i in inputs) and (own := assets_script(project_of_directory(Path(lock_dir).parent).root)):
            conditioner.project_lock = LockDirectory(lock_dir_for(own))
        return binding_status(request, entry, store, input_fresh=fresh)
    except (ConditioningUnavailable, MaterializerError):
        return binding_status(request, entry, store)


def _encodable(request: dict, asset_id, file: str, line: int) -> None:
    """Refuses, naming the field, a declared string UTF-8 cannot encode (an unpaired surrogate):
    the request is hashed and written as UTF-8, so it would fail there, after the scene's lock
    directory had been read."""
    def walk(value, where: str) -> None:
        if isinstance(value, str):
            try:
                value.encode("utf-8")
            except UnicodeEncodeError as e:
                raise RequestRefused("MANIFEST_INVALID", f"{asset_id!r}: {where} holds an unpaired surrogate "
                                     f"({value[e.start]!r} at index {e.start}), which UTF-8 cannot encode: write "
                                     "the character it stands for, or remove it", file, line) from None
        elif isinstance(value, dict):
            for k, v in value.items():
                walk(k, f"{where} key")
                walk(v, f"{where}.{k}" if isinstance(k, str) and k.isascii() else f"{where}[{k!r}]")
        elif isinstance(value, (list, tuple)):
            for k, v in enumerate(value):
                walk(v, f"{where}[{k}]")

    for key, value in request.items():
        walk(value, f"request.{key}")


def _extend(spec: dict, extra: dict) -> None:
    """Puts the author's other keywords into the spec unchanged (C6's validator judges them),
    refusing one that would overwrite a field the verb writes (`prompt`, `provider`)."""
    clash = sorted(set(extra) & set(spec))
    if clash:
        file, line = call_site()
        raise RequestRefused("MANIFEST_INVALID", f"spec field(s) {', '.join(clash)} given twice: the verb writes "
                             "them from its own arguments", file, line)
    spec.update(extra)


# C6's `media.colour` names (its own for what it measured, ffprobe's otherwise) as H.273 code points.
_PRIMARIES = {"bt709": 1, "bt470bg": 5, "smpte170m": 6, "smpte240m": 7, "bt2020": 9, "smpte432": 12}
_TRANSFER = {"bt709": 1, "smpte170m": 6, "srgb": 13, "iec61966-2-1": 13, "bt2020-10": 14, "bt2020-12": 15,
             "smpte2084": 16, "arib-std-b67": 18}
_MATRIX = {"rgb": 0, "bt709": 1, "bt470bg": 5, "bt601": 6, "smpte170m": 6, "bt2020": 9, "bt2020nc": 9}
_CHROMA = {"left": 0, "center": 1, "topleft": 2}


def clip_media(media: dict) -> ClipMedia:
    """What a lock entry's `media` says a video's file is, as the package states it. ValueError,
    with the reason, for a file the engine cannot decode as it stands."""
    from palladion_materializer.ingest import UNTAGGED_COLOUR

    if media.get("irregular") and "shown" not in media:  # an author's own is read as it is (`video_files.py`)
        raise ValueError(f"the file has {', '.join(media['irregular'])}")
    stated = media.get("colour", {})
    colour = {**UNTAGGED_COLOUR, **({"chroma_location": "left"} if stated.get("tagged") else {}),
              **{k: v for k, v in stated.items() if v not in ("unknown", "unspecified")}}  # as older entries say it

    def code(table: dict, what: str) -> int:
        if colour[what] not in table:
            raise ValueError(f"its {what.replace('_', ' ')}, {colour[what]!r}, is not one of {', '.join(table)}")
        return table[colour[what]]

    return ClipMedia(media["frames"], Fraction(*media["frame_rate"]), media["width"], media["height"],
                     primaries=code(_PRIMARIES, "primaries"), transfer=code(_TRANSFER, "transfer"),
                     matrix=code(_MATRIX, "matrix"), chroma_location=code(_CHROMA, "chroma_location"),
                     full_range=colour["range"] == "full", sound=media.get("audio") is not None)


class _Generated:
    """What an image and a video share: the request, and its binding read back."""

    def _request(self, scene, asset_id: str, kind: str, spec: dict, *, tier, conditioning, renditions,
                 attempt_cap, takes=1) -> tuple[str, int]:
        """The request, its strings checked encodable and the whole checked by C6's validator:
        the last of a declaration's checks, all made before anything of the scene is changed.
        Returns the author's (file, line)."""
        self.scene, self.asset_id = scene, asset_id
        request = {"id": asset_id, "kind": kind, **({"tier": tier} if tier is not None else {}), "spec": spec}
        if takes != 1:
            request["takes"] = takes
        if conditioning:
            request["conditioning"] = conditioning
        if renditions:
            request["renditions"] = renditions
        if attempt_cap is not None:
            request["attempt_cap"] = attempt_cap
        file, line = call_site()
        self.declared_at = (file, line)
        _encodable(request, asset_id, file, line)
        if line > 0:
            request["origin"] = {"file": relpath(file), "line": line}
        _validate(scene, request)
        self.request = request
        return file, line

    def _bind(self, file: str, line: int) -> None:
        """Reads the binding from the scene's lock directory and store without changing the
        scene, warns of what it finds, and only then, the declaration's last step, records the
        lock directory and store as read and registers the asset in the scene (`scene.generated`,
        `scene.requests`), whether made by the scene's verb or constructed directly. A
        declaration refused anywhere before leaves every attribute of the scene as it was and
        its id free. (A placeholder plate written into the store stays: the store is content
        addressed, so an orphan plate is inert.)"""
        scene = self.scene
        lock_dir, store = scene._lock_sources()
        # An entry of another kind at the id is C6's binding status's (LOCK_KIND_MISMATCH).
        entry, self.malformed = read_lock_entry(scene, self.asset_id, lock_dir)
        self._read = entry
        if self.malformed is not None:
            self.status, self.entry = Malformed(self.malformed), None
        else:
            self.status = _status(self.request, entry, lock_dir, store)
            self.entry = entry if self.status.bound else None
        self._stand_in(store)
        if self.status.status == "STALE_CONDITIONING":
            self._warn("STALE_CONDITIONING", f"bound to an asset made before {self.status.reason}; the build "
                       "keeps using it", file, line)
        if self.bound and self.status.draft_bound:
            self._warn("DRAFT_ASSET_BOUND", "the scene wants the final tier and the bound entry is a draft",
                       file, line)
        scene._lock_sources_read(lock_dir, store)
        scene.generated.append(self)
        scene._declared.append(self)

    def _stand_in(self, store) -> None:
        """What it is laid out as, and what is shown until it is bound."""
        from palladion_materializer.plates import declared_size, plate

        # The final rendition's declared output size, whatever the tier: a draft is the same
        # request rendered smaller, scaled to it, so nothing moves when an asset binds, when a
        # final replaces a bound draft, or when the author switches tier. Never the delivered
        # media's size.
        self.size = declared_size(self.request)
        self.plate = None if self.bound else plate(self.request, store)

    def _warn(self, code: str, message: str, file: str, line: int) -> None:
        """Warns at the author's line, and keeps the warning for the runner (`check_requests`)."""
        self.__dict__.setdefault("_warned", []).append((code, message, file, line))
        warnings.warn_explicit(GenerationWarning(code, self.asset_id, message), GenerationWarning, file, line)

    @property
    def bound(self) -> bool:
        return self.entry is not None

    @property
    def blob(self) -> str | None:
        """The bound asset's blob id; None when unbound (the plate's is `.plate.blob`)."""
        return self.entry["blob"] if self.entry is not None else None

    @property
    def media(self) -> dict | None:
        """What the bound file does not say about itself (C6's `media`); None when unbound.
        Its pixel size is the delivered tier's: layout reads `.size`."""
        return self.entry["media"] if self.entry is not None else None

    @property
    def rejected(self) -> bool:
        """Whether C6's binding status rejects the entry: of another kind, or naming a blob the
        build may not use (refused at the hand-over)."""
        from palladion_materializer.formats.status import REJECTED

        return self.status.status in REJECTED


class GeneratedImage(_Generated):
    """A generated image declared by `Scene.image`: a handle, not a drawn node. `P.ImageMobject(image, height=5)` draws it, and
    `P.ImagePaint(image)` paints with it.

    Carries `.request`, `.status` (C6's binding status), `.bound`, `.size` (the final
    rendition's declared output size, whatever the tier and whether or not bound),
    `.entry`, `.blob` and `.media` when bound, and `.plate` (C6's placeholder) when not."""

    def __init__(self, scene, /, asset_id: str, prompt: str, *, model=IMAGE_MODEL, aspect=None, background=None, seed=None,
                 references=(), tier="draft", quality=None, attempt_cap=None, **extra):
        scene._unique(asset_id)  # before anything else the call could refuse
        spec = {"provider": PROVIDER, "model": model, "prompt": prompt, "aspect": _aspect(scene, aspect)}
        if background is not None:
            spec["background"] = background
        if seed is not None:
            spec["seed"] = seed
        _extend(spec, extra)
        file, line = self._request(scene, asset_id, "image", spec, tier=tier,
                                   conditioning=_conditioning(scene, references, None, asset_id=asset_id),
                                   renditions={"final": {"quality": quality}} if quality is not None else None,
                                   attempt_cap=attempt_cap)
        self._bind(file, line)

    def as_picture(self):
        """Its pixels for whoever draws it (`ImageMobject`, `ImagePaint`): the bound file's, or its plate's until one is bound."""
        return pixels(Path(self.scene._lock_sources()[1].get(self.blob or self.plate.blob)), repr(self))

    def __repr__(self) -> str:
        return f"GeneratedImage({self.asset_id!r}, {self.status.status})"


class GeneratedVideo(_Generated, Animation):
    """A generated video declared by `Scene.video`: a fixed leaf of the timeline, placed
    like any leaf (a parent, `.at`); an animation group or a wrapper that would absorb,
    retime or relabel it is refused at the compile. Its length is `duration_s`
    seconds rounded up to the scene's frame grid, from the declaration whether or not it is
    bound, so the solve is the same before and after; fitting the clip's own 30 fps frames
    to that slot is C7's.
    On the timeline it fills the frame while it plays, with the clip or, until one is bound, its
    placeholder plate, and it writes its record (package.fbs GeneratedClip): its
    asset id, its leaf, its declared length, and its blob (role generated-video) when the lock
    binds it. A video declared and not placed writes none. Carries what a `GeneratedImage` does."""

    def __init__(self, scene, /, asset_id: str, prompt: str, *, duration_s, model=VIDEO_MODEL, aspect=None,
                 audio=False, seed=None, first=None, last=None, references=(), reference_video=None, tier="draft",
                 resolution=None, attempt_cap=None, **extra):
        scene._unique(asset_id)  # before anything else the call could refuse
        spec = {"provider": PROVIDER, "model": model, "prompt": prompt, "duration_s": duration_s,
                "aspect": _aspect(scene, aspect), "audio": audio}
        if seed is not None:
            spec["seed"] = seed
        _extend(spec, extra)
        conditioning = _conditioning(scene, references, reference_video, first, last, asset_id)
        file, line = self._request(scene, asset_id, "video", spec, tier=tier, conditioning=conditioning,
                                   renditions={"final": {"resolution": resolution}} if resolution is not None
                                   else None, attempt_cap=attempt_cap)
        # the leaf's length, from a duration C6 accepted (whole seconds, 2 to 30)
        frame = scene.core.frame  # flicks per frame
        frames = math.ceil(Fraction(duration_s * FLICKS_PER_SECOND, frame))
        _refuse_own_span(asset_id, frames, conditioning)
        from palladion.mobject.picture import FullFrame
        from palladion_materializer.plates import declared_size

        picture = FullFrame(scene, Fraction(*declared_size(self.request)))
        Animation.__init__(self, picture, run_time=Fraction(frames * frame, FLICKS_PER_SECOND), rate_func=linear,
                           key=asset_id)
        self._declared_length = self.length
        self.frames = frames
        self._bind(file, line)  # last: nothing of the scene changes before
        picture._painted(ImagePaint(None, footage=(clip := Footage(clip=asset_id)), type_name="Video").add(clip)
                         if self.bound else ImagePaint(self._plate()))

    def _plate(self):
        """The pixels of what stands for it until it is bound."""
        return pixels(Path(self.scene._lock_sources()[1].get(self.plate.blob)), repr(self))

    def _file_media(self) -> ClipMedia:
        from palladion_materializer.ingest import has_alpha

        try:
            if has_alpha(self.entry["media"].get("pix_fmt") or ""):
                raise ValueError("the file has an alpha, which a generated clip is drawn without; the file itself, as a P.VideoMobject, has it")
            return clip_media(self.entry["media"])
        except ValueError as why:
            raise DiagnosticError("CLIP_NOT_READABLE", f"video {self.asset_id!r} ({self.entry['blob']}): {why}", *self.declared_at) from None

    def as_file(self) -> VideoFile:
        """The clip as what a `VideoMobject` shows. Its size and its seconds are those it was asked for, bound or not, so that nothing
        moves when it is."""
        wide, high = self.size
        lasts = self.request["spec"]["duration_s"]
        if self.bound:
            return VideoFile(self.asset_id, self.entry["blob"].removeprefix("sha256:"), self.entry["size"], self._file_media(), wide / high,
                             lasts=lasts)
        return VideoFile(self.asset_id, "", 0, ClipMedia(lasts * 30, Fraction(30), wide, high, 1, 1, 1), wide / high, lasts=lasts,
                         plate=self._plate())

    # The picture is on the scene while the clip plays, over what is there; what comes on later stands over it.
    def introduces(self):
        return self.mobjects

    def removes(self):
        return self.mobjects

    def _plan(self, compiler) -> None:
        """Refuses, at the compile, a video on another scene's timeline (its request is that
        scene's, its length rounded on that scene's grid), and any composition that does not
        build the video's own interval, under its asset id, at its declared length on the
        grid: an animation group that absorbs or retimes it, or a wrapper that takes its
        place under another key or length. A Sequential, a Parallel, a Succession that plays
        it at its length, or `.at`, builds it. Refuses a second placement of the same asset (a
        copy beside its original), and keeps the interval for the clip's record
        (`write_records`)."""
        if compiler.s is not self.scene:
            raise ValueError(f"video {self.asset_id!r} belongs to another scene: declare it with this scene's "
                             "video()")
        from palladion.core.timing import to_flicks

        iv = compiler.intervals.get(id(self))
        want = to_flicks(self._declared_length[1])
        if iv is None or iv.label != self.asset_id or not iv.min == iv.max == want:
            got = ("no interval of its own" if iv is None else
                   f"an interval {iv.label!r} of {iv.min}..{iv.max} flicks, not {self.asset_id!r} of {want}")
            raise ValueError(f"video {self.asset_id!r} is built as {got}: its length is fixed by its request, and "
                             "an animation group or a wrapper that absorbs, retimes or relabels it is refused; "
                             "place it in a Sequential or Parallel (or with .at)")
        # One placement per asset: its record's key is the asset id, which the engine refuses
        # on two intervals with a clip index only.
        placed = compiler.__dict__.setdefault("generated_placed", {})
        first = placed.get(self.asset_id)
        if first is not None:
            raise self.placed_twice(first[0].site, self.site)
        placed[self.asset_id] = (self, iv)
        self.mobject._follow_camera()

    def placed_twice(self, first, second) -> DiagnosticError:
        """GENERATED_CLIP_PLACED_TWICE at `second`, the (file, line) of the second placement (a
        copy's `.copy()`, or the group that holds the same handle a second time)."""
        return DiagnosticError("GENERATED_CLIP_PLACED_TWICE", f"video {self.asset_id!r} is placed twice on the "
                               f"timeline (first by {first[0]}:{first[1]}): a video's request is one clip on one "
                               "interval, so declare the second with its own id: "
                               f"scene.video('{_unused_id(self.scene, self.asset_id)}', ...)", *second)

    def _copy_tree(self, made: dict):
        """A copy is a second placement of the same request: its site is where it was copied,
        so a refusal of it names that line."""
        new = super()._copy_tree(made)
        new.site = call_site()
        return new

    def _write_record(self, compiler, iv) -> None:
        """The clip's record (package.fbs GeneratedClip) on `iv`, bound or not: its key is the
        asset id (its grammar and its uniqueness in the scene refused at the declaration, where
        the author's line is known), its file the bound entry's, and its first and last pictures
        those the entry was conditioned on."""
        bound = {}
        if (e := self.entry) is not None:
            pins = {p["role"]: (p["blob"].removeprefix("sha256:"), 0) for p in e["conditioning"]}
            bound = {"sha256": e["blob"].removeprefix("sha256:"), "size": e["size"], "media": self._file_media(),
                     "first": pins.get("first_frame"), "last": pins.get("last_frame")}
        compiler.core.generated_clip(self.asset_id, iv, duration_flicks=self.duration_flicks, site=self.site, **bound)

    @property
    def duration_flicks(self) -> int:
        """The declared clip's length, `duration_s` seconds in flicks (the leaf's is that
        rounded up to the frame grid)."""
        return self.request["spec"]["duration_s"] * FLICKS_PER_SECOND

    def __repr__(self) -> str:
        return f"GeneratedVideo({self.asset_id!r}, {self.status.status})"



def _refuse_own_span(asset_id: str, frames: int, conditioning: list[dict]) -> None:
    """A frame of the requesting clip's own span shows the clip itself (its plate before it is
    bound): C6-D10's CONDITIONING_CYCLE, refused at the author's line, which the descriptor alone
    proves. The remedy drops the input."""
    for k, item in enumerate(conditioning):
        d = item["source"].get("frame") if item["source"]["kind"] == "render" else None
        if d is None or d.get("anchor") != asset_id:
            continue
        rel = d["offset"] if d["edge"] == "start" else frames + d["offset"]
        if 0 <= rel < frames:
            file, line = call_site()
            raise RequestRefused("CONDITIONING_CYCLE", f"{asset_id}: its {item['role']} ({d['edge']}, {d['offset']}) "
                                 f"is frame {rel} of its own span [0, {frames}), which shows the clip itself: "
                                 f"{_drop_items(_Request(conditioning), [k])}", file, line)


class _Request:
    """A request's conditioning, for `_drop_items` before its asset exists."""

    def __init__(self, conditioning):
        self.request = {"conditioning": conditioning}


def check_conditioning(compiler) -> None:
    """At the compile, what the timeline proves about the scene's conditioning frames, each
    refused at the line of the request that names it: an anchor that is no video on this
    timeline, a frame before the scene's first frame or after its last (C1 refuses an index
    off the grid, never clamps it), and a ring (C6-D10's CONDITIONING_CYCLE) over frames proved
    within a clip and over `asset` sources. A frame is proved within a clip by its offset into
    the anchor's span, or into a clip that starts with the anchor or meets it in a Sequential
    with nothing between; a ring the solve alone would show is C6's, at materialize (named
    limits: a clip after a zero-length item such as `Wait(0)` is not proved to meet the one
    before it, and nothing under an item pinned with `.at` or `.until`, such as
    `Parallel(...).at(t)`, is proved to meet its neighbours; C6's CONDITIONING_CYCLE refuses
    both rings once the solve resolves the frames). Each remedy drops inputs, so it builds
    whatever the timeline."""
    generated = getattr(compiler.s, "generated", ())
    if not any(item["source"]["kind"] in ("render", "asset") for g in generated
               for item in g.request.get("conditioning", ())):
        return
    shape = _Shape(compiler)
    videos = {g.asset_id: g for g in generated if isinstance(g, GeneratedVideo)}
    # each asset's one placement (its declared video or a copy of it), as `_plan` kept it
    placed = {a: item for a, (item, _) in compiler.__dict__.get("generated_placed", {}).items()}
    edges: dict[str, list[tuple[str, str, int]]] = {}  # request id -> (the id it waits on, why, its input)
    for g in generated:
        out = edges.setdefault(g.asset_id, [])
        for k, item in enumerate(g.request.get("conditioning", ())):
            src, role = item["source"], item["role"]
            if src["kind"] == "asset":
                out.append((src["id"], f"takes {src['id']}'s output as its {role}", k))
                continue
            if src["kind"] != "render":
                continue
            d = src["frame"]
            anchor = placed.get(d["anchor"])
            drop = _drop_items(g, [k])
            if anchor is None:
                where = (f"not on this scene's timeline: {drop}" if d["anchor"] in videos
                         else f"no video of this scene: {drop}")
                raise ValueError(f"{_at(g)}: {g.asset_id}'s {role} is anchored on {d['anchor']!r}, which is {where} "
                                 "(a frame is resolved from a placed clip's solved span)")
            rel = d["offset"] if d["edge"] == "start" else anchor.frames + d["offset"]
            if rel < 0 and shape.starts_scene(anchor):
                raise ValueError(f"{_at(g)}: {g.asset_id}'s {role} ({d['edge']}, {d['offset']} of "
                                 f"{d['anchor']}) is before the scene's first frame, since {d['anchor']} starts the "
                                 f"scene: {drop}")
            if rel >= anchor.frames and shape.ends_scene(anchor):
                raise ValueError(f"{_at(g)}: {g.asset_id}'s {role} ({d['edge']}, {d['offset']} of "
                                 f"{d['anchor']}) is after the scene's last frame, since {d['anchor']} ends the "
                                 f"scene: {drop}")
            for shown in shape.within(anchor, rel, placed.values()):
                out.append((shown, f"its {role} is a frame of {shown}", k))
    ring = _ring(edges)
    if ring:
        raise _ring_refusal(ring, edges, generated)


def _ring_refusal(ring, edges, generated) -> DiagnosticError:
    """CONDITIONING_CYCLE for `ring`, at its last-declared request's line. The remedy is over
    the ring set (every request on a ring through `ring`'s): each member drops every input it
    takes from a member, itself included (with its last frame when its first goes), so no ring
    is left among them; conditioning forward inside the ring is the author's to re-add (the
    registry's fix line words the same remedy)."""
    order = list(edges)
    members = _ring_set(ring[0], edges)
    inside = set(members)
    rewrites = []
    for m in members:
        drop = sorted({k for c, _, k in edges[m] if c in inside})
        if drop:
            rewrites.append(f"rewrite {m}: {_drop_items(_find(generated, m), drop)}")
    steps = "; ".join(f"{a} ({_at(_find(generated, a))}) {why}" for a, _, why in _ring_steps(ring, edges))
    last = max(ring, key=order.index)
    file, line = _find(generated, last).declared_at
    return RequestRefused("CONDITIONING_CYCLE", f"{' -> '.join(ring + [ring[0]])} is a ring, so each waits on its own "
                          f"output: {steps}. Drop the conditioning inside the ring ({', '.join(members)}): "
                          f"{'; '.join(rewrites)}. Conditioning forward inside the ring is then yours to re-add.",
                          file, line)


def _ring_set(node: str, edges) -> list[str]:
    """Every request on a ring through `node` (its strongly connected set), in declaration order."""
    def reach(start, step):
        seen, todo = {start}, [start]
        while todo:
            for b in step(todo.pop()):
                if b in edges and b not in seen:
                    seen.add(b)
                    todo.append(b)
        return seen

    back: dict[str, list[str]] = {}
    for a, out in edges.items():
        for b, *_ in out:
            back.setdefault(b, []).append(a)
    both = reach(node, lambda a: [b for b, *_ in edges[a]]) & reach(node, lambda b: back.get(b, ()))
    return [a for a in edges if a in both]


def _find(generated, asset_id):
    return next(g for g in generated if g.asset_id == asset_id)


def _at(g) -> str:
    file, line = g.declared_at
    return f"{file}:{line}"


def _ring(edges: dict[str, list[tuple]]) -> list[str]:
    """A cycle of `edges` (ids in order), or [] when there is none; an id no request carries
    is not a node (C6-D10). A depth-first search on an explicit stack, so a chain of any length
    is walked."""
    state: dict[str, int] = {}  # 1 on the path, 2 done
    for root in edges:
        if root in state:
            continue
        path: list[str] = [root]
        nexts = [iter(edges[root])]
        state[root] = 1
        while path:
            for b, *_ in nexts[-1]:
                if b not in edges:
                    continue
                if state.get(b) == 1:
                    return path[path.index(b):]
                if b not in state:
                    state[b] = 1
                    path.append(b)
                    nexts.append(iter(edges[b]))
                    break
            else:
                state[path.pop()] = 2
                nexts.pop()
    return []


def _ring_steps(ring: list[str], edges):
    for k, a in enumerate(ring):
        b = ring[(k + 1) % len(ring)]
        yield a, b, next(why for c, why, *_ in edges[a] if c == b)


class _Shape:
    """What the timeline's structure alone proves about where clips sit, from the compiler's
    tree (`compiler.places`): an item with no `.at` or `.until` of its own in a Sequential
    starts where the item before it ends, a Sequential ends where its last item does, and a
    Parallel's items start where it does. Anything else proves nothing."""

    def __init__(self, compiler):
        from palladion.timeline.animation import Parallel, Sequential

        self.places, self.root = compiler.places, compiler.root_item
        self.Sequential, self.Parallel = Sequential, Parallel

    def _climb(self, item):
        """The item before which `item`'s start lies, structurally: (the item that ends where
        `item` starts, or None at the scene's start); False when nothing is proved."""
        x = item
        while True:
            if x._at is not None or x._until is not None:
                return False
            place = self.places[id(x)]
            parent = place.parent
            if parent is None:
                return None if x is self.root else False
            if isinstance(parent, self.Sequential):
                if place.index > 0:
                    return parent.items[place.index - 1]
            elif not isinstance(parent, self.Parallel):
                return False
            x = parent

    def _ends_with(self, item, clip) -> bool:
        while item is not clip:
            if (not isinstance(item, self.Sequential) or not item.items or item._until is not None):
                return False
            item = item.items[-1]
        return True

    def starts_scene(self, clip) -> bool:
        return self._climb(clip) is None

    def ends_scene(self, clip) -> bool:
        return self.root is not None and self.root._until is None and self._ends_with(self.root, clip)

    def meets(self, a, b) -> bool:
        """Whether `a` ends exactly where `b` starts."""
        before = self._climb(b)
        return before is not None and before is not False and self._ends_with(before, a)

    def together(self, a, b) -> bool:
        """Whether `a` and `b` start on the same frame: both after the same item, or both at the
        scene's start."""
        ca, cb = self._climb(a), self._climb(b)
        return ca is not False and cb is not False and ca is cb

    def within(self, anchor, rel: int, clips) -> list[str]:
        """The asset ids of every clip proved to show frame `rel` of `anchor`'s span (counted
        from its start): the anchor's own and each clip that starts with it and is long enough,
        or each clip that meets it there (siblings that start or end together all do)."""
        out = []
        for v in clips:
            if v is anchor:
                if 0 <= rel < anchor.frames:
                    out.append(v.asset_id)
            elif 0 <= rel < anchor.frames:
                if rel < v.frames and self.together(v, anchor):
                    out.append(v.asset_id)
            elif rel < 0:
                if -rel <= v.frames and self.meets(v, anchor):
                    out.append(v.asset_id)
            elif rel - anchor.frames < v.frames and self.meets(anchor, v):
                out.append(v.asset_id)
        return out


def check_requests(scene) -> None:
    """What the runner reads when it writes the scene's requests, before anything is built or
    bought, as GenerationWarnings at the declaring lines: each asset's warnings of its
    declaration again (STALE_CONDITIONING, DRAFT_ASSET_BOUND), and a warning of each video
    declared and placed on no timeline as authored (main's ruling): its declaration still
    orders it, so the materializer would buy a draft no frame shows. A copy of a video placed
    on the timeline places it."""
    placed = {g.asset_id for g in scene.generated if "shown_apart" in vars(g)}  # by a VideoMobject or a VideoPaint
    placed |= {it.asset_id for it in scene._timeline_items() if isinstance(it, GeneratedVideo) and it.scene is scene}
    for g in scene.generated:
        for code, message, file, line in g.__dict__.get("_warned", ()):
            again = GenerationWarning(code, g.asset_id, message)
            again.reissued = True  # shown at its declaration: the runner records it without showing it again
            warnings.warn_explicit(again, GenerationWarning, file, line)
        if isinstance(g, GeneratedVideo) and g.asset_id not in placed:
            file, line = g.declared_at
            warnings.warn_explicit(GenerationWarning(
                "GENERATED_VIDEO_UNPLACED", g.asset_id, "is on no timeline: its declaration still orders it, so "
                "the materializer buys it (a draft by default) for no frame; place it (scene.timeline, a "
                "Sequential or Parallel), or remove the declaration"), GenerationWarning, file, line)


def write_records(compiler) -> None:
    """Every placed video's record, in `scene.video()` declaration order (Composition.generated's
    order), each on the interval its placement was given; a video declared and not placed
    writes none."""
    placed = compiler.__dict__.get("generated_placed")
    if not placed:
        return
    for g in compiler.s.generated:
        got = placed.get(g.asset_id) if isinstance(g, GeneratedVideo) else None
        if got is not None:
            item, iv = got
            item._write_record(compiler, iv)


def _unused_id(scene, asset_id: str) -> str:
    """An id for a second declaration of `asset_id`: `<id>-2`, `-3`, ... with the stem trimmed
    to C6's length limit, the first that meets the grammar and names no request of the scene."""
    from palladion_materializer.codes import MANIFEST_INVALID, MaterializerError
    from palladion_materializer.formats._check import ID_MAX, Checker

    taken = {d.asset_id for d in scene._declared}
    n = 2
    while True:
        suffix = f"-{n}"
        candidate = asset_id[:ID_MAX - len(suffix)].rstrip("/") + suffix
        try:
            Checker(MANIFEST_INVALID).asset_id(candidate, "$")
        except MaterializerError:
            candidate = None
        if candidate is not None and candidate not in taken:
            return candidate
        n += 1
