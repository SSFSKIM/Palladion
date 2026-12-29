"""Lockfile ``palladion.lock/1`` (C6-D7): the directory ``<scene>.lock/`` beside ``<scene>.py``.

``lock.json`` names the format, project and scene; ``assets/<id>.json`` holds one
entry per asset id, ``imports/<name>.json`` one per imported file and
``tex/<64 hex of the key>.json`` one per externally typeset equation. A write
touches exactly one entry file, atomically, so parallel worktrees that lock
different assets merge in git with no conflict.
"""

from __future__ import annotations

import errno
import os
import re
import secrets
import shutil
import stat
from dataclasses import dataclass, field
from datetime import datetime, timezone
from pathlib import Path
from typing import Any, Mapping, Protocol

from ..codes import (
    APPROVAL_HASH_MISMATCH,
    LOCK_BLOB_MISMATCH,
    LOCK_INVALID,
    MaterializerError,
)
from ..durable import fsync_dir, make_dirs, write_atomic, write_new
from . import capabilities as caps
from . import files, made
from ._check import CLIENT_ID_RE, Checker
from .jsonio import JsonFormatError, canonical_bytes, dump_bytes, dumps, loads
from .manifest import KINDS, SOURCE_KINDS, TIERS, identity_hash, sha256_id
from .speech import WAV_HEADER_SIZE, samples_to_flicks, tokens
from .tex import KIND as TEX_KIND
from .tex import MEDIA_TYPE as TEX_MEDIA_TYPE
from .tex import tex_key, validate_tex

FORMAT = "palladion.lock/1"
TIMESTAMP_SOURCES = ("provider", "forced_alignment")
TRUST = ("cue", "caption")

_ENTRY_REQUIRED = (
    "kind", "tier", "rendition", "request_hash", "request", "blob", "size", "media",
    "approval", "go_ahead", "provenance",
)
_PROVENANCE_KEYS = (
    "provider", "account", "attempt", "client_request_id", "provider_ids", "cost",
    "delivered_at", "generated_request_hash", "generated_rendition",
)
_IMPORT_KEYS = ("blob", "size", "media_type", "by", "at", "source_name")
_LICENCE_KEYS = ("name", "text", "from")
_TEX_FILE_RE = re.compile(r"[0-9a-f]{64}\.json")


def lock_dir_for(scene_script: str | os.PathLike[str]) -> Path:
    """``riemann.py`` → ``riemann.lock`` beside it."""
    p = Path(scene_script)
    return p.with_name(p.stem + ".lock")


# --- validation ---------------------------------------------------------------------


def _no_floats(ck: Checker, doc: Any) -> None:
    try:
        dumps(doc)
    except JsonFormatError as e:
        raise ck.fail(e.where, e.message) from None


def validate_header(doc: Any, *, file: str | None = None) -> dict:
    ck = Checker(LOCK_INVALID, file)
    _no_floats(ck, doc)
    ck.obj(doc, "$", required=("format", "project", "scene"))
    if doc["format"] != FORMAT:
        raise ck.fail("$.format", f"expected {FORMAT!r}, got {doc['format']!r}")
    ck.segment(doc["project"], "$.project")
    ck.segment(doc["scene"], "$.scene")
    return doc


def _record(ck: Checker, rec: Any, where: str, binds: str) -> None:
    ck.obj(rec, where, required=("by", "at", binds))
    ck.string(rec["by"], f"{where}.by")
    ck.utc_time(rec["at"], f"{where}.at")
    ck.blob_id(rec[binds], f"{where}.{binds}")


def _media(ck: Checker, entry: dict) -> None:
    media = ck.open_obj(entry["media"], "$.media")
    kind = entry["kind"]
    if kind == "speech":
        ck.obj(media, "$.media", required=("container", "codec", "sample_rate", "channels", "samples", "duration_flicks"))
        if media["container"] != "wav" or media["codec"] != "pcm_s16le":
            raise ck.fail("$.media", "a speech blob is pcm_s16le in a wav container")
        rate = ck.integer(media["sample_rate"], "$.media.sample_rate", lo=1)
        channels = ck.integer(media["channels"], "$.media.channels", lo=1)
        samples = ck.integer(media["samples"], "$.media.samples", lo=0)
        ck.integer(media["duration_flicks"], "$.media.duration_flicks", lo=0)
        if entry["size"] != WAV_HEADER_SIZE + 2 * channels * samples:
            raise ck.fail("$.size", f"size {entry['size']} disagrees with {samples} samples x {channels} channel(s)")
        if media["duration_flicks"] != samples_to_flicks(samples, rate):
            raise ck.fail("$.media.duration_flicks", "disagrees with samples / sample_rate")
    elif kind == "sound":  # the file as it came, and how long it is when it is played
        ck.obj(media, "$.media", required=("container", "codec", "sample_rate", "channels", "samples", "duration_flicks"))
        for key in ("container", "codec"):
            ck.string(media[key], f"$.media.{key}")
        for key in ("sample_rate", "channels", "samples"):
            ck.integer(media[key], f"$.media.{key}", lo=1)
        if ck.integer(media["duration_flicks"], "$.media.duration_flicks", lo=1) != samples_to_flicks(media["samples"], media["sample_rate"]):
            raise ck.fail("$.media.duration_flicks", "disagrees with samples / sample_rate")
    elif kind == "video":
        for key in ("container", "codec"):
            ck.string(media.get(key), f"$.media.{key}")
        for key in ("width", "height", "frames"):
            ck.integer(media.get(key), f"$.media.{key}", lo=1)
        ck.integer(media.get("duration_flicks"), "$.media.duration_flicks", lo=0)
        fr = ck.lst(media.get("frame_rate"), "$.media.frame_rate")
        if len(fr) != 2:
            raise ck.fail("$.media.frame_rate", "expected [numerator, denominator]")
        ck.integer(fr[0], "$.media.frame_rate[0]", lo=1)
        ck.integer(fr[1], "$.media.frame_rate[1]", lo=1)
    elif kind in caps.SOLID_KINDS:
        made.check_solid_media(ck, media)
    else:
        ck.string(media.get("container"), "$.media.container")
        for key in ("width", "height"):
            ck.integer(media.get(key), f"$.media.{key}", lo=1)


def _speech(ck: Checker, entry: dict) -> None:
    sp = ck.obj(entry["speech"], "$.speech", required=("timestamps", "alignment_blob", "words"))
    ts = ck.obj(sp["timestamps"], "$.speech.timestamps", required=("source", "trust", "aligner", "lexicon"))
    ck.enum(ts["source"], "$.speech.timestamps.source", TIMESTAMP_SOURCES)
    ck.enum(ts["trust"], "$.speech.timestamps.trust", TRUST)
    ck.opt_string(ts["aligner"], "$.speech.timestamps.aligner")
    ck.opt_string(ts["lexicon"], "$.speech.timestamps.lexicon")
    ck.blob_id(sp["alignment_blob"], "$.speech.alignment_blob")
    words = ck.lst(sp["words"], "$.speech.words")
    text = entry["request"]["spec"].get("text")
    ck.string(text, "$.request.spec.text")
    expected = tokens(text)
    if len(words) != len(expected):
        raise ck.fail("$.speech.words", f"{len(words)} words for {len(expected)} whitespace-delimited tokens of the text")
    end = entry["media"]["duration_flicks"]
    for i, (word, (c0, c1, tok)) in enumerate(zip(words, expected, strict=True)):
        w = f"$.speech.words[{i}]"
        ck.obj(word, w, required=("c0", "c1", "t0", "t1", "w"))
        ck.integer(word["c0"], f"{w}.c0", lo=0)
        ck.integer(word["c1"], f"{w}.c1", lo=1)
        ck.string(word["w"], f"{w}.w")
        if (word["c0"], word["c1"], word["w"]) != (c0, c1, tok):
            raise ck.fail(w, f"expected token {tok!r} at [{c0}, {c1})")
        t0 = ck.integer(word["t0"], f"{w}.t0", lo=0)
        ck.integer(word["t1"], f"{w}.t1", lo=t0, hi=end)


def _conditioning(ck: Checker, entry: dict) -> None:
    pins = ck.lst(entry["conditioning"], "$.conditioning")
    wanted = entry["request"]["conditioning"]
    if len(pins) != len(wanted):
        raise ck.fail("$.conditioning", f"{len(pins)} pins for {len(wanted)} conditioning inputs of the request")
    for i, (pin, want) in enumerate(zip(pins, wanted, strict=True)):
        w = f"$.conditioning[{i}]"
        # A picture that went as it was (to a mesh, a skeleton, a texture, a drawer of our own) has no size of its own here.
        image = want["role"] in caps.IMAGE_ROLES and (entry["kind"] not in caps.SOLID_KINDS or want["kind"] == "render")
        image = image and not (entry["kind"] == "image" and want["kind"] != "render" and isinstance(pin, dict) and not {"width", "height"} & pin.keys())
        ck.obj(pin, w, required=("role", "kind", "key", "blob") + (("width", "height") if image else ()),
               optional=("frame", "index") if want["kind"] == "render" else ("container",) if not image else ())
        if "container" in pin:
            ck.enum(pin["container"], f"{w}.container", (files.CONTAINER,))
        if (pin["role"], pin["kind"]) != (want["role"], want["kind"]):
            raise ck.fail(w, f"pin is {pin['role']}/{pin['kind']}, request has {want['role']}/{want['kind']}")
        ck.string(pin["key"], f"{w}.key")
        ck.blob_id(pin["blob"], f"{w}.blob")
        if not image and want["kind"] != "render" and pin["key"] != pin["blob"]:
            raise ck.fail(f"{w}.blob", "went as it was, so it is the input's own; a picture that was scaled says its width and height")
        # A render pin's record of its frame (C6-D7): the descriptor as given and the index it
        # resolved to. No check compares them; neither is part of request identity.
        if "frame" in pin:
            ck.open_obj(pin["frame"], f"{w}.frame")
        if "index" in pin:
            ck.integer(pin["index"], f"{w}.index", lo=0)
        if image:
            ck.integer(pin["width"], f"{w}.width", lo=1)
            ck.integer(pin["height"], f"{w}.height", lo=1)


def validate_entry(entry: Any, *, file: str | None = None) -> dict:
    """Check an asset entry's structure and internal consistency; returns it unchanged.

    Whether it is honoured (approval names the blob; the blob is present and matches)
    is ``honour_entry``'s question, since it needs the blob store.
    """
    ck = Checker(LOCK_INVALID, file)
    _no_floats(ck, entry)
    ck.open_obj(entry, "$")
    kind = ck.enum(entry.get("kind"), "$.kind", KINDS)
    if kind == made.KIND:
        return made.check_entry(ck, entry, _record)
    if kind == "speech":
        ck.obj(entry, "$", required=_ENTRY_REQUIRED + ("speech",))
    else:
        ck.obj(entry, "$", required=_ENTRY_REQUIRED + ("conditioning",), optional=("accepted", "asked"))
        if "asked" in entry:
            made.check_asked(ck, entry["asked"], "$.asked")

    tier = ck.enum(entry["tier"], "$.tier", TIERS)
    if kind not in caps.TIERED and tier != "final":
        raise ck.fail("$.tier", f"{kind} is not tiered and is locked as final (C6-D1)")
    ck.scalars_obj(entry["rendition"], "$.rendition")

    req = ck.obj(entry["request"], "$.request", required=("kind", "spec", "conditioning"))
    if req["kind"] != kind:
        raise ck.fail("$.request.kind", f"request is {req['kind']!r}, entry is {kind!r}")
    spec = ck.open_obj(req["spec"], "$.request.spec")
    ck.string(spec.get("provider"), "$.request.spec.provider")
    ck.string(spec.get("model"), "$.request.spec.model")
    for i, c in enumerate(ck.lst(req["conditioning"], "$.request.conditioning")):
        ck.obj(c, f"$.request.conditioning[{i}]", required=("role", "kind"))
        ck.enum(c["role"], f"$.request.conditioning[{i}].role", caps.ROLES)
        ck.enum(c["kind"], f"$.request.conditioning[{i}].kind", SOURCE_KINDS)
    if kind in ("speech", "sound") and req["conditioning"]:
        raise ck.fail("$.request.conditioning", f"{kind} takes no conditioning")
    ck.blob_id(entry["request_hash"], "$.request_hash")
    if entry["request_hash"] != identity_hash(req):
        raise ck.fail("$.request_hash", "does not match the hash of $.request")

    ck.blob_id(entry["blob"], "$.blob")
    ck.integer(entry["size"], "$.size", lo=0)
    _media(ck, entry)
    if kind == "speech":
        _speech(ck, entry)
    else:
        _conditioning(ck, entry)
        for i, acc in enumerate(ck.lst(entry.get("accepted", []), "$.accepted")):
            _record(ck, acc, f"$.accepted[{i}]", "from_request_hash")

    _record(ck, entry["approval"], "$.approval", "blob")
    if entry["go_ahead"] is not None:
        if kind not in caps.TIERED:
            raise ck.fail("$.go_ahead", f"{kind} needs no go-ahead")
        _record(ck, entry["go_ahead"], "$.go_ahead", "request_hash")

    prov = ck.obj(entry["provenance"], "$.provenance", required=_PROVENANCE_KEYS, optional=("machine", "attempts"))
    if "attempts" in prov:  # how many there had been at this tier when this one was picked, where it wasn't the last
        ck.integer(prov["attempts"], "$.provenance.attempts", lo=prov["attempt"])
    if "machine" in prov:
        made.check_machine(ck, prov["machine"], "$.provenance.machine")
    ck.string(prov["provider"], "$.provenance.provider")
    ck.opt_string(prov["account"], "$.provenance.account")
    ck.integer(prov["attempt"], "$.provenance.attempt", lo=1)
    if prov["client_request_id"] is not None:
        ck.match(prov["client_request_id"], "$.provenance.client_request_id", CLIENT_ID_RE, "pldn-<32 hex>")
    for key, value in ck.open_obj(prov["provider_ids"], "$.provenance.provider_ids").items():
        ck.string(value, f"$.provenance.provider_ids.{key}")
    if prov["cost"] is not None:
        ck.obj(prov["cost"], "$.provenance.cost", required=("amount", "unit"))
        ck.decimal(prov["cost"]["amount"], "$.provenance.cost.amount")
        ck.string(prov["cost"]["unit"], "$.provenance.cost.unit")
    ck.utc_time(prov["delivered_at"], "$.provenance.delivered_at")
    ck.blob_id(prov["generated_request_hash"], "$.provenance.generated_request_hash")
    ck.scalars_obj(prov["generated_rendition"], "$.provenance.generated_rendition")
    _pin_against_provenance(ck, entry)
    return entry


def _pin_against_provenance(ck: Checker, entry: dict) -> None:
    """The pin equals what the provider was asked, except after an accept (C6-D10).

    Speech is never accepted, so its pin always equals its provenance. A final-tier
    image or video was paid for under a go-ahead for the request it generated.
    """
    prov = entry["provenance"]
    accepted = entry["kind"] != "speech" and bool(entry.get("accepted"))
    if not accepted:
        if entry["request_hash"] != prov["generated_request_hash"]:
            raise ck.fail("$.request_hash", "differs from provenance.generated_request_hash with no accept recorded")
        if canonical_bytes(entry["rendition"]) != canonical_bytes(prov["generated_rendition"]):
            raise ck.fail("$.rendition", "differs from provenance.generated_rendition with no accept recorded")
    if entry["kind"] in caps.TIERED and entry["tier"] == "final":
        if entry["go_ahead"] is None:
            raise ck.fail("$.go_ahead", "a final-tier image or video needs the go-ahead it was generated under")
        if entry["go_ahead"]["request_hash"] != prov["generated_request_hash"]:
            raise ck.fail("$.go_ahead.request_hash", "differs from provenance.generated_request_hash")


def validate_import(entry: Any, *, file: str | None = None) -> dict:
    ck = Checker(LOCK_INVALID, file)
    _no_floats(ck, entry)
    ck.obj(entry, "$", required=_IMPORT_KEYS, optional=("licence",))
    if "licence" in entry:
        lic = ck.obj(entry["licence"], "$.licence", required=_LICENCE_KEYS)
        ck.string(lic["name"], "$.licence.name")
        ck.blob_id(lic["text"], "$.licence.text")
        ck.string(lic["from"], "$.licence.from")
    ck.blob_id(entry["blob"], "$.blob")
    ck.integer(entry["size"], "$.size", lo=0)
    ck.string(entry["media_type"], "$.media_type")
    ck.string(entry["by"], "$.by")
    ck.utc_time(entry["at"], "$.at")
    ck.string(entry["source_name"], "$.source_name")
    return entry


class _Store(Protocol):
    def check(self, blob_id: str, *, size: int | None = None, digest: bool = False) -> Path: ...


def honour_entry(entry: dict, store: _Store, *, digest: bool = False) -> Path:
    """The path of the entry's blob if the entry is honoured (C6-D7).

    Honoured means: the approval names this blob, and the blob is in the local store
    with the recorded size (and, with ``digest``, hashes to its id). Of an entry whose
    blob is a list of files, each file too. Otherwise ``LOCK_BLOB_MISMATCH`` or ``LOCK_BLOB_MISSING``.
    """
    if entry["approval"]["blob"] != entry["blob"]:
        raise MaterializerError(
            LOCK_BLOB_MISMATCH, f"approval names {entry['approval']['blob']}, entry binds {entry['blob']}"
        )
    path = store.check(entry["blob"], size=entry["size"], digest=digest)
    if files.is_list(entry["media"]):
        for row in files.read_files(entry["blob"], store)["files"]:
            store.check(row["blob"], size=row["size"], digest=digest)
    return path


def read_blobs(entry: Mapping[str, Any]) -> list[str]:
    """The blobs that a build reads of an asset entry: its own, first, and when each letter of a narration is said, which lips go by.
    The files of a list are ``files.whole``'s."""
    return [entry["blob"], *([entry["speech"]["alignment_blob"]] if entry.get("speech") else [])]


def named_blobs(entry: Mapping[str, Any]) -> set[str]:
    """Every blob an asset entry names itself: its own, and what it was made from, so that it can be made again
    (alignment, inputs, sheet). The files of a list are ``files.whole``'s."""
    ids = set(read_blobs(entry))
    if entry.get("sheet") is not None:
        ids.add(entry["sheet"])
    return ids | {pin["blob"] for pin in pins_of(entry)}


def pins_of(entry: Mapping[str, Any]) -> list[dict]:
    """The frozen inputs that an entry names: what it was made from, and what it was kept for (``accepted``)."""
    if entry["kind"] == made.KIND:
        return [i for held in (entry, *entry.get("accepted", ())) for i in held["inputs"]]
    return list(entry.get("conditioning", ()))


# --- the directory ------------------------------------------------------------------


@dataclass
class Lock:
    """A lock directory read whole."""

    path: Path
    project: str
    scene: str
    assets: dict[str, dict] = field(default_factory=dict)
    imports: dict[str, dict] = field(default_factory=dict)
    tex: dict[str, dict] = field(default_factory=dict)  # by key


class LockDirectory:
    def __init__(self, path: str | os.PathLike[str]):
        self.path = Path(path)

    @property
    def header_path(self) -> Path:
        return self.path / "lock.json"

    @classmethod
    def create(cls, path: str | os.PathLike[str], project: str, scene: str) -> "LockDirectory":
        """Open the lock directory, writing ``lock.json`` if absent; an existing one must name the same scene.

        A directory that does not exist yet appears with its ``lock.json`` already in it, so a
        process that starts beside the one creating it never reads a lock directory without
        its header (which every reader refuses as ``LOCK_INVALID``). An existing directory
        with no header is adopted when it holds nothing (dot files apart: a hand-made
        directory, or one an interrupted creation of an earlier build left) and refused when
        it holds entries, whose project and scene nothing states.
        """
        lock = cls(path)
        data = dump_bytes(validate_header({"format": FORMAT, "project": project, "scene": scene}))
        if not _present(lock.path):
            lock._appear(data)
        if not _present(lock.header_path):
            lock.refuse_headerless()
            # Exclusive, as the rename is: of two adopters one writes the header and the other
            # compares it below; a header is never replaced (entry writers lock its file).
            write_new(lock.header_path, data, durable_from=lock.path)
        current = lock.header()
        if (current["project"], current["scene"]) != (project, scene):
            raise MaterializerError(
                LOCK_INVALID,
                f"lock directory is for {current['project']}/{current['scene']}, not {project}/{scene}",
                str(lock.header_path),
            )
        return lock

    def refuse_headerless(self) -> None:
        """Refuse (``LOCK_INVALID``) what stands at the path with no ``lock.json`` unless it is a
        directory holding nothing, dot files apart; absent or with a header, nothing happens.

        A creation never shows such a directory (``_appear``), so it is one whose header was
        deleted or never committed, and nothing states the project and scene of its entries.
        """
        if not _present(self.path) or self.header_path.is_file():
            return
        if self.path.is_symlink():
            raise MaterializerError(LOCK_INVALID, "a symbolic link, and what it names has no lock.json", str(self.path))
        if not self.path.is_dir():
            raise MaterializerError(LOCK_INVALID, "not a directory", str(self.path))
        try:
            names = os.listdir(self.path)
        except OSError as e:
            raise MaterializerError(LOCK_INVALID, f"has no lock.json and cannot be listed: {e.strerror}", str(self.path)) from None
        if self.header_path.is_file():  # a creator adopted it between the two looks
            return
        if "lock.json" in names:
            raise MaterializerError(LOCK_INVALID, "not a regular file", str(self.header_path))
        held = sorted(n for n in names if not n.startswith("."))
        if held:
            raise MaterializerError(
                LOCK_INVALID,
                f"this lock directory holds {', '.join(held)} and no lock.json, so nothing states its project and "
                "scene: restore lock.json from git, or move the directory aside to start the scene's lock again",
                str(self.path),
            )

    def _appear(self, header: bytes) -> None:
        """Make the directory by renaming in one built beside it, ``lock.json`` included.

        Another creator may get there first: its directory is not empty, the rename is
        refused, and its header stands for the caller to compare. An empty directory that
        appeared meanwhile is replaced, which is the adoption ``create`` would have made."""
        parent = self.path.parent
        make_dirs(parent)
        tmp = parent / f".{self.path.name}.{secrets.token_hex(8)}.tmp"  # a name no other creator has
        try:
            os.mkdir(tmp)  # with the process's umask, as any directory of the checkout
            write_atomic(tmp / "lock.json", header)
            try:
                os.rename(tmp, self.path)
            except OSError as e:
                if e.errno not in (errno.ENOTEMPTY, errno.EEXIST):
                    raise
                shutil.rmtree(tmp)
                return
        except BaseException:
            shutil.rmtree(tmp, ignore_errors=True)
            raise
        fsync_dir(parent)

    def header(self) -> dict:
        return validate_header(self._read(self.header_path), file=str(self.header_path))

    def asset_path(self, asset_id: str) -> Path:
        Checker(LOCK_INVALID).asset_id(asset_id, "asset id")
        return self.path / "assets" / (asset_id + ".json")

    def import_path(self, name: str) -> Path:
        Checker(LOCK_INVALID).asset_id(name, "import name")
        return self.path / "imports" / (name + ".json")

    def tex_path(self, key: str) -> Path:
        Checker(LOCK_INVALID).blob_id(key, "tex key")
        return self.path / "tex" / (key.removeprefix("sha256:") + ".json")

    def _tex_dir(self) -> Path | None:
        """``tex/``, or ``None`` when absent; a symbolic link or a file in its place is refused,
        so no read or write lands in another scene's entries."""
        base = self.path / "tex"
        if not _present(base):
            return None
        if base.is_symlink() or not base.is_dir():
            raise MaterializerError(LOCK_INVALID, "not a directory", str(base))
        return base

    def tex_keys(self) -> list[str]:
        """Keys of the entries under ``tex/``, a flat directory of ``<64 hex>.json`` files."""
        base = self._tex_dir()
        if base is None:
            return []
        keys = []
        for name in os.listdir(base):
            if name.startswith("."):
                continue  # temporaries of an interrupted write, .DS_Store
            p = base / name
            if not _TEX_FILE_RE.fullmatch(name):
                raise MaterializerError(LOCK_INVALID, "not a tex entry file (<64 lowercase hex>.json)", str(p))
            if not stat.S_ISREG(os.lstat(p).st_mode):
                raise MaterializerError(LOCK_INVALID, "entry is not a regular file", str(p))
            keys.append("sha256:" + name[: -len(".json")])
        return sorted(keys)

    def read_tex_entry(self, key: str, *, _listed: bool = False) -> dict | None:
        """The entry for ``key``, or ``None`` only when no file of that name exists.

        The entry must be valid and its ``key`` must be its file's name, which (the key
        being its request's hash) also makes its request the one ``key`` names.
        """
        p = self.tex_path(key)
        if self._tex_dir() is None or not _present(p):
            return None
        # Found only by a case-folding filesystem: another host misses it. ``load`` took the name from a listing.
        if not _listed and p.name not in os.listdir(p.parent):
            raise MaterializerError(LOCK_INVALID, "file name is not the key in lowercase hex", str(p))
        entry = validate_tex(self._read(p), file=str(p))
        if entry["key"] != key:
            raise MaterializerError(LOCK_INVALID, f"entry for {entry['key']} under the file name of {key}", str(p))
        return entry

    def write_tex_entry(self, entry: dict, *, replace: bool = False) -> dict:
        """Write a tex entry; create-only unless ``replace``. Returns the entry that stands.

        Without ``replace`` an existing valid entry for the key stands and is returned,
        whatever its blob; an invalid one is refused (``LOCK_INVALID``).
        """
        p = self.tex_path(entry["key"])
        data = dump_bytes(validate_tex(entry, file=str(p)))
        self._tex_dir()
        if replace:
            write_atomic(p, data, durable_from=self.path)
        elif not write_new(p, data, durable_from=self.path):
            return self.read_tex_entry(entry["key"])
        return entry

    def asset_ids(self) -> list[str]:
        return self._names(self.path / "assets")

    def import_names(self) -> list[str]:
        return self._names(self.path / "imports")

    def read_asset(self, asset_id: str) -> dict | None:
        """The entry, or ``None`` only when no file of that name exists."""
        return self.snapshot_asset(asset_id)[0]

    def snapshot_asset(self, asset_id: str) -> tuple[dict | None, str | None]:
        """The entry and the digest of exactly the bytes it was parsed from; ``(None, None)`` when absent.

        A decision made on the entry conditions its write on that digest (C6-D9).
        """
        p = self.asset_path(asset_id)
        if not _present(p):
            return None, None
        data = self._read_bytes(p)
        return validate_entry(loads(data, LOCK_INVALID, str(p)), file=str(p)), sha256_id(data)

    def read_import(self, name: str) -> dict | None:
        p = self.import_path(name)
        return validate_import(self._read(p), file=str(p)) if _present(p) else None

    def write_asset(self, asset_id: str, entry: dict) -> Path:
        """Write one asset entry atomically. Refuses an approval that names another blob."""
        p = self.asset_path(asset_id)
        validate_entry(entry, file=str(p))
        if entry["approval"]["blob"] != entry["blob"]:
            raise MaterializerError(
                APPROVAL_HASH_MISMATCH,
                f"approval names {entry['approval']['blob']}, entry binds {entry['blob']}",
                str(p),
            )
        write_atomic(p, dump_bytes(entry), durable_from=self.path)
        return p

    def write_import(self, name: str, entry: dict) -> Path:
        p = self.import_path(name)
        write_atomic(p, dump_bytes(validate_import(entry, file=str(p))), durable_from=self.path)
        return p

    def load(self) -> Lock:
        """Read the whole directory; every enumerated entry must be readable (no ``None``)."""
        header = self.header()
        lock = Lock(path=self.path, project=header["project"], scene=header["scene"])
        for i in self.asset_ids():
            p = self.asset_path(i)
            lock.assets[i] = validate_entry(self._read(p), file=str(p))
        for n in self.import_names():
            p = self.import_path(n)
            lock.imports[n] = validate_import(self._read(p), file=str(p))
        for k in self.tex_keys():
            entry = self.read_tex_entry(k, _listed=True)
            if entry is None:
                raise MaterializerError(LOCK_INVALID, "missing", str(self.tex_path(k)))
            lock.tex[k] = entry
        return lock

    def _read(self, p: Path) -> Any:
        """Parse an entry file that must exist and be a regular file (not a symlink)."""
        return loads(self._read_bytes(p), LOCK_INVALID, str(p))

    def _read_bytes(self, p: Path) -> bytes:
        try:
            if not stat.S_ISREG(os.lstat(p).st_mode):
                raise MaterializerError(LOCK_INVALID, "not a regular file", str(p))
            return p.read_bytes()
        except FileNotFoundError:
            raise MaterializerError(LOCK_INVALID, "missing", str(p)) from None

    def _names(self, base: Path) -> list[str]:
        """Entry names under ``assets/`` or ``imports/``; only an absent directory means none.

        Scan errors propagate. Symbolic links to directories are refused rather than
        skipped, so no entry is silently left out.
        """
        if not base.exists() and not base.is_symlink():
            return []
        if base.is_symlink() or not base.is_dir():
            raise MaterializerError(LOCK_INVALID, "not a directory", str(base))

        def fail(err: OSError) -> None:
            raise err

        names = []
        for dirpath, dirnames, filenames in os.walk(base, onerror=fail):
            for d in dirnames:
                if Path(dirpath, d).is_symlink():
                    raise MaterializerError(LOCK_INVALID, "symbolic link to a directory", str(Path(dirpath, d)))
                if d.endswith(".json"):
                    raise MaterializerError(LOCK_INVALID, "a directory named like an entry file", str(Path(dirpath, d)))
            dirnames[:] = [d for d in dirnames if not d.startswith(".")]
            for fn in filenames:
                if fn.startswith("."):
                    continue  # temporaries of an interrupted atomic write, .DS_Store
                path = Path(dirpath, fn)
                rel = path.relative_to(base).as_posix()
                if not rel.endswith(".json"):
                    raise MaterializerError(LOCK_INVALID, "not an entry file", str(path))
                if not stat.S_ISREG(os.lstat(path).st_mode):
                    raise MaterializerError(LOCK_INVALID, "entry is not a regular file", str(path))
                name = rel[: -len(".json")]
                Checker(LOCK_INVALID, str(Path(dirpath, fn))).asset_id(name, "name from path")
                names.append(name)
        return sorted(names)


def _present(p: Path) -> bool:
    """Whether a directory entry exists at ``p`` (a dangling symlink counts: it is then refused)."""
    try:
        os.lstat(p)
    except FileNotFoundError:
        return False
    return True


def read_lock(path: str | os.PathLike[str]) -> Lock:
    return LockDirectory(path).load()


# --- tex entries ----------------------------------------------------------------------


def read_tex(lock_dir: str | os.PathLike[str], request: dict, store: _Store) -> dict | None:
    """The honoured tex entry for ``request``, or ``None`` when the lock directory has none.

    A lock directory without a valid ``lock.json``, a malformed entry, or one whose key is
    not its request's hash or not its file's name, is ``LOCK_INVALID``; a blob not in ``store`` at the recorded size is ``LOCK_BLOB_MISSING``
    or ``LOCK_BLOB_MISMATCH``.
    """
    key = tex_key(request)
    lock = LockDirectory(lock_dir)
    if not _present(lock.path):
        return None
    lock.header()  # a lock directory with no valid lock.json binds nothing (C6-D6)
    entry = lock.read_tex_entry(key)
    if entry is not None:
        store.check(entry["blob"], size=entry["size"])
    return entry


def write_tex(
    lock_dir: str | os.PathLike[str],
    project: str,
    scene: str,
    request: dict,
    blob: str,
    size: int,
    toolchain: dict,
    by: str,
    *,
    replace: bool = False,
    at: str | None = None,
) -> dict:
    """Bind ``request`` to ``blob`` in ``tex/``, creating the lock directory if absent; returns the standing entry.

    Create-only: an existing valid entry for the key stands, even with other bytes (another
    TeX version sets other outlines, and the lock is the truth); only ``replace`` moves a
    binding. Nothing is spent, so there is no ledger row, approval or remote in the write.
    """
    entry = {
        "kind": TEX_KIND,
        "key": tex_key(request),
        "request": request,
        "blob": blob,
        "size": size,
        "media_type": TEX_MEDIA_TYPE,
        "toolchain": toolchain,
        "by": by,
        "at": at if at is not None else datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
    }
    validate_tex(entry)
    return LockDirectory.create(lock_dir, project, scene).write_tex_entry(entry, replace=replace)
