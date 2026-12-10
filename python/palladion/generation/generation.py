"""Generated images and videos: requests a scene declares, as `scene.narrate` declares speech
(C3 V3; C6's `palladion.requests/1`, C6-D6, and its binding status, C6-D10).

`scene.image(...)` returns a `GeneratedImage`, a plain handle (C2's image layer takes it);
`scene.video(...)` returns a `GeneratedVideo`, a fixed leaf of the timeline. Each writes one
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
import warnings
from fractions import Fraction

from palladion.core.timing import FLICKS_PER_SECOND
from palladion.expr import call_site
from palladion.generation.lock import Malformed, read_lock_entry, relpath
from palladion.ir.diagnostics import DiagnosticError
from palladion.rate import linear
from palladion.timeline.animation import Animation

PROVIDER = "openrouter"
VIDEO_MODEL = "alibaba/wan-3.0"
ASSET_ID = ("an asset id is one or more '/'-separated segments of [a-z0-9][a-z0-9._-]*, at most 200 characters, "
            "none ending in .json (C6's grammar)")


class GenerationWarning(UserWarning):
    """A bound image or video the build uses with a caveat (C6's warning codes): its
    request or conditioning changed since it was made (`STALE_CONDITIONING`), or a draft
    is bound where the scene wants final (`DRAFT_ASSET_BOUND`)."""

    def __init__(self, code: str, asset_id: str, message: str):
        self.code, self.asset_id = code, asset_id
        super().__init__(f"{code}: {asset_id}: {message}")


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


def _source(scene, ref, role: str) -> dict:
    """A conditioning source: an image or video of this scene (`asset`) or a blob id (`blob`)."""
    if isinstance(ref, _Generated):
        if ref.scene is not scene:
            raise ValueError(f"{role} {ref.asset_id!r} is an asset of another scene: a conditioning asset is "
                             "declared in the same scene")
        return {"kind": "asset", "id": ref.asset_id}
    if isinstance(ref, str):
        return {"kind": "blob", "blob": ref}  # C6's validator checks the form, sha256:<64 hex>
    raise TypeError(f"a {role} is a GeneratedImage, a GeneratedVideo or a blob id 'sha256:...', "
                    f"not {type(ref).__name__}")


def _conditioning(scene, references, reference_video) -> list[dict]:
    if isinstance(references, (str, _Generated)):
        references = (references,)
    out = [{"role": "reference", "source": _source(scene, r, "reference")} for r in references]
    if reference_video is not None:
        out.append({"role": "reference_video", "source": _source(scene, reference_video, "reference_video")})
    return out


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
        file, line = call_site()
        raise RequestRefused(e.code, f"{request['id']}: {where + ': ' if where else ''}{message}",
                             file, line) from None


def _status(request: dict, entry, lock_dir, store):
    """C6's binding status, its conditioning inputs checked as C6's driver checks them
    (`Conditioner.input_fresh`) for the blob and asset sources this verb takes: a changed
    reference is STALE_CONDITIONING. An input that cannot be read yet (an asset not bound,
    a blob not in the store), or a changed image whose pixels cannot be compared here, leaves
    the status unchecked, as the driver leaves an input it cannot read."""
    from palladion_materializer.codes import MaterializerError
    from palladion_materializer.conditioning import Conditioner, ConditioningUnavailable
    from palladion_materializer.formats import LockDirectory, binding_status

    if entry is None or not request.get("conditioning"):
        return binding_status(request, entry, store)
    inner = Conditioner(store).input_fresh(request, LockDirectory(lock_dir), remember=False)

    def fresh(i, pin) -> bool:
        try:
            return inner(i, pin)  # a reference video is compared by its id alone
        except ImportError:  # a changed reference image, whose pixels need the materializer's image
            raise ConditioningUnavailable("no image comparison here") from None  # libraries: unchecked
    try:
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


class _Generated:
    """What an image and a video share: the request, and its binding read back."""

    def _request(self, scene, asset_id: str, kind: str, spec: dict, *, tier, conditioning, renditions,
                 attempt_cap) -> tuple[str, int]:
        """The request, its strings checked encodable and the whole checked by C6's validator:
        the last of a declaration's checks, all made before anything of the scene is changed.
        Returns the author's (file, line)."""
        self.scene, self.asset_id = scene, asset_id
        request = {"id": asset_id, "kind": kind, "tier": tier, "spec": spec}
        if conditioning:
            request["conditioning"] = conditioning
        if renditions:
            request["renditions"] = renditions
        if attempt_cap is not None:
            request["attempt_cap"] = attempt_cap
        file, line = call_site()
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
        from palladion_materializer.plates import declared_size, plate

        scene = self.scene
        lock_dir, store = scene._lock_sources()
        # The final rendition's declared output size, whatever the tier: a draft is the same
        # request rendered smaller, scaled to it, so nothing moves when an asset binds, when a
        # final replaces a bound draft, or when the author switches tier. Never the delivered
        # media's size.
        self.size = declared_size(self.request)
        # An entry of another kind at the id is C6's binding status's (LOCK_KIND_MISMATCH).
        entry, self.malformed = read_lock_entry(scene, self.asset_id, lock_dir)
        if self.malformed is not None:
            self.status, self.entry = Malformed(self.malformed), None
        else:
            self.status = _status(self.request, entry, lock_dir, store)
            self.entry = entry if self.status.bound else None
        self.plate = None if self.bound else plate(self.request, store)
        if self.status.status == "STALE_CONDITIONING":
            self._warn("STALE_CONDITIONING", f"bound to an asset made before {self.status.reason}; the build "
                       "keeps using it", file, line)
        if self.bound and self.status.draft_bound:
            self._warn("DRAFT_ASSET_BOUND", "the scene wants the final tier and the bound entry is a draft",
                       file, line)
        scene._lock_sources_read(lock_dir, store)
        scene.generated.append(self)
        scene._declared.append(self)

    def _warn(self, code: str, message: str, file: str, line: int) -> None:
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
    """A generated image declared by `Scene.image`: a handle, not a drawn node.

    Carries `.request`, `.status` (C6's binding status), `.bound`, `.size` (the final
    rendition's declared output size, whatever the tier and whether or not bound),
    `.entry`, `.blob` and `.media` when bound, and `.plate` (C6's placeholder) when not."""

    def __init__(self, scene, /, asset_id: str, prompt: str, *, model, aspect=None, background=None, seed=None,
                 references=(), tier="draft", quality=None, attempt_cap=None, **extra):
        scene._unique(asset_id)  # before anything else the call could refuse
        spec = {"provider": PROVIDER, "model": model, "prompt": prompt, "aspect": _aspect(scene, aspect)}
        if background is not None:
            spec["background"] = background
        if seed is not None:
            spec["seed"] = seed
        _extend(spec, extra)
        file, line = self._request(scene, asset_id, "image", spec, tier=tier,
                                   conditioning=_conditioning(scene, references, None),
                                   renditions={"final": {"quality": quality}} if quality is not None else None,
                                   attempt_cap=attempt_cap)
        self._bind(file, line)

    def __repr__(self) -> str:
        return f"GeneratedImage({self.asset_id!r}, {self.status.status})"


class GeneratedVideo(_Generated, Animation):
    """A generated video declared by `Scene.video`: a fixed leaf of the timeline, placed
    like any leaf (a parent, `.at`); an animation group or a wrapper that would absorb,
    retime or relabel it is refused at the compile. Its length is `duration_s`
    seconds rounded up to the scene's frame grid, from the declaration whether or not it is
    bound, so the solve is the same before and after; fitting the clip's own 30 fps frames
    to that slot is C7's.
    It draws nothing; on the timeline it writes its record (package.fbs GeneratedClip): its
    asset id, its leaf, its declared length, and its blob (role generated-video) when the lock
    binds it. A video declared and not placed writes none. Carries what a `GeneratedImage` does."""

    def __init__(self, scene, /, asset_id: str, prompt: str, *, duration_s, model=VIDEO_MODEL, aspect=None,
                 audio=False, seed=None, references=(), reference_video=None, tier="draft", resolution=None,
                 attempt_cap=None, **extra):
        scene._unique(asset_id)  # before anything else the call could refuse
        spec = {"provider": PROVIDER, "model": model, "prompt": prompt, "duration_s": duration_s,
                "aspect": _aspect(scene, aspect), "audio": audio}
        if seed is not None:
            spec["seed"] = seed
        _extend(spec, extra)
        conditioning = _conditioning(scene, references, reference_video)
        file, line = self._request(scene, asset_id, "video", spec, tier=tier, conditioning=conditioning,
                                   renditions={"final": {"resolution": resolution}} if resolution is not None
                                   else None, attempt_cap=attempt_cap)
        # the leaf's length, from a duration C6 accepted (whole seconds, 2 to 30)
        frame = scene.core.frame  # flicks per frame
        frames = math.ceil(Fraction(duration_s * FLICKS_PER_SECOND, frame))
        Animation.__init__(self, run_time=Fraction(frames * frame, FLICKS_PER_SECOND), rate_func=linear,
                           key=asset_id)
        self._declared_length = self.length
        self._bind(file, line)  # last: nothing of the scene changes before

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
        the author's line is known), its blob the bound entry's (role generated-video)."""
        e = self.entry
        compiler.core.generated_clip(self.asset_id, iv, duration_flicks=self.duration_flicks,
                                     sha256=None if e is None else e["blob"].removeprefix("sha256:"),
                                     size=0 if e is None else e["size"], site=self.site)

    @property
    def duration_flicks(self) -> int:
        """The declared clip's length, `duration_s` seconds in flicks (the leaf's is that
        rounded up to the frame grid)."""
        return self.request["spec"]["duration_s"] * FLICKS_PER_SECOND

    def __repr__(self) -> str:
        return f"GeneratedVideo({self.asset_id!r}, {self.status.status})"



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
