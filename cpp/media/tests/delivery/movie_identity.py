"""Private offline comparison. Never opens a cache or publishes a result.

Approval and Request must be trusted *independent* inputs. A file plus its
neighbouring JSON cannot mint either one. Equality is for an explicitly
approved, complete, silent video rendition, not replay of daemon encode.
"""
from contextlib import contextmanager
from dataclasses import dataclass
from hashlib import sha256
import json
from pathlib import Path
import re
import stat
from tempfile import TemporaryDirectory


@dataclass(frozen=True)
class Approval:
    manifest_sha256: str  # bytes of the actual encode/0 sidecar at approval
    movie_sha256: str     # same successful, checked production
    size: int
    profile: str          # full external delivery-policy fingerprint


@dataclass(frozen=True)
class Request:
    keys_sha256: str      # complete current keys response, bound to this package
    profile: str
    sink: str
    width: int
    height: int
    rate: str
    count: int
    intent: str
    owner: str
    effects: tuple        # cache fills, required reporting, new audio, etc.


class Refusal(ValueError):
    pass


def require(ok, reason):
    if not ok:
        raise Refusal(reason)


def hex64(v):
    return isinstance(v,str) and re.fullmatch("[0-9a-f]{64}",v) is not None


def object_only(pairs):
    obj = dict(pairs)
    require(len(obj)==len(pairs), "duplicate JSON field")
    return obj


def admit(approved, manifest, request, transcript):
    """Check metadata only; do not infer artifact validity or return an output."""
    require(request.intent == "approved-silent-video", "intent")
    require(request.owner == "detached-copy", "ownership")
    require(request.effects == (), "effects")
    require(hex64(approved.profile) and approved.profile == request.profile, "profile")
    require(sha256(manifest).hexdigest() == approved.manifest_sha256
            and hex64(approved.movie_sha256) and type(approved.size) is int and approved.size>0, "approval")
    require(sha256(transcript).hexdigest() == request.keys_sha256, "transcript")
    old = json.loads(manifest, object_pairs_hook=object_only)
    new = json.loads(transcript, object_pairs_hook=object_only)
    require(isinstance(old,dict) and isinstance(new,dict), "shape")
    require(old.get("format") == "palladion.encode/0" and request.sink in ("readback","hardware")
            and request.sink == old.get("sink"), "format")
    for field in ("width","height"):
        value = old.get(field)
        want = getattr(request,field)
        require(type(value) is int and type(want) is int and value==want and value>0, "format")
    for field in ("render_epoch","preset_key"):
        require(hex64(old.get(field)) and old[field] == new.get(field), "domain")
    a,b = old.get("frames"),new.get("frames")
    require(type(request.count) is int and request.count>0
            and isinstance(request.rate,str) and re.fullmatch("[1-9][0-9]*/[1-9][0-9]*", request.rate)
            and request.rate == old.get("rate") and isinstance(a,list) and isinstance(b,list)
            and len(a)==len(b)==request.count, "timing")
    for i,(donor,current) in enumerate(zip(a,b,strict=True)):
        # Scope: whole movie in order; no crops, anchors, rate conversion or remapping.
        require(isinstance(donor,dict) and isinstance(current,dict), "shape")
        desc = current.get("frame")
        require(isinstance(desc,dict) and type(desc.get("v")) is int and desc["v"]==1
                and set(desc)=={"v","frame"} and all(type(x) is int and x==i for x in
                (desc["frame"],current.get("index"),donor.get("frame"))), "positions")
        key = donor.get("render_key")
        require(hex64(key) and current.get("render_key")==key, "ordered keys")


@contextmanager
def copied(approved, manifest, request, transcript, movie, scratch):
    """Yield a verified independent scratch copy, never a path to the donor."""
    admit(approved, manifest, request, transcript)
    info = movie.lstat()
    require(stat.S_ISREG(info.st_mode) and info.st_size==approved.size, "artifact")
    with TemporaryDirectory(prefix="copy-",dir=scratch) as tmp:
        path = Path(tmp) / ("own.mp4" if request.sink=="hardware" else "own.mkv")
        with movie.open("rb") as src, path.open("xb") as dst:
            left = approved.size
            while left:
                block = src.read(min(left,1<<20))
                require(block, "artifact")
                require(dst.write(block)==len(block), "short write")
                left -= len(block)
            require(not src.read(1), "artifact")
        # Hash the closed copy, not a prior lookup of its mutable source.
        h = sha256()
        with path.open("rb") as saved:
            for block in iter(lambda: saved.read(1<<20), b""):
                h.update(block)
        require(h.hexdigest()==approved.movie_sha256, "artifact")
        yield path


def stretches(differs, starts):
    """Price aligned reset units. This does not prove the resets are closed."""
    require(differs and all(type(d) is bool for d in differs), "difference map")
    require(starts and starts[0]==0 and all(type(i) is int and 0<=i<len(differs) for i in starts)
            and starts==sorted(set(starts)), "boundaries")
    spans = []
    for lo, hi in zip(starts, starts[1:]+[len(differs)], strict=True):
        keep = not any(differs[lo:hi])
        if spans and spans[-1][2]==keep:
            lo = spans.pop()[0]
        spans.append((lo,hi,keep))
    return spans
