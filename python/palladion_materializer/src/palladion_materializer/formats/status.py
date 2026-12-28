"""Binding status (C6-D10): one function the SDK and the CLI share; never stored.

Standard library only. The pixel step of the staleness check (render a frame,
compare it perceptually) needs the daemon and image libraries, so the caller
supplies it as ``input_fresh``; without it, conditioning inputs are reported
unchecked and only the request and rendition are compared.
"""

from __future__ import annotations

from dataclasses import dataclass
from typing import Any, Callable, Mapping

from ..codes import LOCK_BLOB_MISMATCH, LOCK_BLOB_MISSING, LOCK_KIND_MISMATCH, STALE_CONDITIONING, MaterializerError
from . import capabilities as caps
from .jsonio import canonical_bytes
from .lockfile import honour_entry
from .made import KIND as MADE
from .made import call_spec
from .manifest import request_hash
from .recipes import DEFAULT

PLACEHOLDER = "PLACEHOLDER"
ON_DELIVERY = "policy:on-delivery"  # who approves a step that is bound as it comes
UNBOUND = "UNBOUND"
LOCKED = "LOCKED"
STALE = STALE_CONDITIONING
REJECTED = (LOCK_BLOB_MISSING, LOCK_BLOB_MISMATCH, LOCK_KIND_MISMATCH)


def _a(kind: str) -> str:
    return f"{'an' if kind[:1] in 'aeiou' else 'a'} {kind}"


@dataclass(frozen=True)
class BindingStatus:
    asset: str
    status: str  # PLACEHOLDER, UNBOUND, LOCKED, STALE_CONDITIONING, or one of REJECTED
    entry: dict | None = None
    reason: str = ""
    draft_bound: bool = False  # DRAFT_ASSET_BOUND: a draft entry where the manifest wants final
    inputs_unchecked: bool = False  # conditioning inputs were not compared (no input_fresh given)
    newer: bool = False  # a newer recipe or a chain's newer wording is there; the entry stands until it is asked for again
    base: str | None = None  # digest of the entry bytes this status was computed from (C6-D9 snapshot)

    @property
    def bound(self) -> bool:
        """Whether the build uses the entry's blob (a stale entry is still bound)."""
        return self.status in (LOCKED, STALE)


def binding_status(
    request: Mapping[str, Any],
    entry: Mapping[str, Any] | None,
    store: Any,
    capabilities: Mapping[tuple[str, str], caps.ModelCapabilities] = caps.DEFAULT,
    *,
    input_fresh: Callable[[int, Mapping[str, Any]], bool] | None = None,
    digest: bool = False,
    here: bool = True,
) -> BindingStatus:
    """The status of one manifest request against this checkout's entry for its id. Without ``here`` the question is only
    whether the entry answers the request, wherever its blobs are."""
    rid, kind = request["id"], request["kind"]
    if entry is None:
        return BindingStatus(rid, UNBOUND if kind == "speech" else PLACEHOLDER)
    if entry.get("kind") != kind:  # never stale, never unbound: its blob is another kind's, and a new take would replace it
        return BindingStatus(
            rid, LOCK_KIND_MISMATCH, dict(entry),
            f"the lock holds {_a(str(entry.get('kind')))} entry at {rid!r} and the scene declares {_a(kind)} there: "
            f"remove assets/{rid}.json from the lock directory, or use another id",
        )
    try:
        if here:
            honour_entry(dict(entry), store, digest=digest)
    except MaterializerError as e:
        return BindingStatus(rid, e.code, dict(entry), e.message)
    rhash = request_hash(request)
    if kind == "speech":
        if entry["request_hash"] != rhash:
            return BindingStatus(rid, UNBOUND, dict(entry), "the entry was synthesized for another request")
        return BindingStatus(rid, LOCKED, dict(entry))
    if entry["approval"]["by"] == ON_DELIVERY and request.get("approve") != "on-delivery":
        return BindingStatus(rid, PLACEHOLDER, dict(entry), "it was bound as a step of another asset, approved by nobody by name")
    same = same_asking(request, entry)
    if kind == MADE:
        return _made_status(request, entry, input_fresh)
    spec = call_spec(request)
    model_caps = capabilities[(spec["provider"], spec["model"])]
    wanted = request.get("tier", "final")
    draft_bound = entry["tier"] == "draft" and wanted == "final"

    def stale(reason: str) -> BindingStatus:
        return BindingStatus(rid, STALE, dict(entry), reason, draft_bound)

    newer = entry["request_hash"] != rhash
    if newer and not same:
        return stale("the request (prompt, model or parameters) changed")
    if entry["tier"] == wanted and canonical_bytes(entry["rendition"]) != canonical_bytes(
        caps.effective_rendition(model_caps, request, wanted)
    ):
        return stale(f"the {wanted} rendition changed")
    pins = entry["conditioning"]
    if pins and input_fresh is None:
        return BindingStatus(rid, LOCKED, dict(entry), draft_bound=draft_bound, inputs_unchecked=True, newer=newer)
    for i, pin in _pairs(request.get("conditioning", ()), pins):
        if not input_fresh(i, pin):
            return stale(f"conditioning input {i} ({pin['role']}) changed visibly")
    return BindingStatus(rid, LOCKED, dict(entry), draft_bound=draft_bound, newer=newer)


def same_asking(request: Mapping[str, Any], entry: Mapping[str, Any]) -> bool:
    """Whether the author said the same to the same chain, so that any difference left is the chain's own."""
    a, b = request.get("asked"), entry.get("asked")
    return bool(a and b) and (a["way"], a["words"]) == (b["way"], b["words"])


def _pairs(items, pins) -> list[tuple[int, Mapping[str, Any]]]:
    """Each frozen input with the request's input that it answers: the first of a role with the first of it, and so on,
    wherever either comes from; what only one of the two has is left out."""
    left: dict[str, list[int]] = {}
    for k, i in enumerate(items):
        left.setdefault(i["role"], []).append(k)
    return [(left[p["role"]].pop(0), p) for p in pins if left.get(p["role"])]


def _met(form: Mapping[str, Any]) -> Any:
    """What of its room a thing is scaled to: where one length is met exactly the others are the stand-in's, and often a guess."""
    extent, exact = form.get("extent"), form.get("exact")
    return extent["xyz".index(exact)] if extent and exact in ("x", "y", "z") else extent


def _made_status(request, entry, input_fresh) -> BindingStatus:
    """A made entry stands until somebody asks for it to be made again: a newer version of its recipe is reported
    (``newer``) and changes nothing. What the author says, or an input that is another now, makes it stale. It is
    compared with what it was made of, or with what was asked when somebody last kept it (``accepted``)."""
    rid, entry = request["id"], dict(entry)
    told = (entry.get("accepted") or [entry])[-1]
    same = same_asking(request, told)
    now, then, form, was = request["recipe"], told["recipe"], request.get("form") or {}, told["form"] or {}

    def differ(a, b) -> bool:
        return canonical_bytes(a) != canonical_bytes(b)

    def stale(reason: str) -> BindingStatus:
        return BindingStatus(rid, STALE, entry, reason)

    # One that took a poor input in the end (``RecipeSpec.yields``) answers for that input: it is judged anew when that is another.
    yields = DEFAULT[now["name"]].yields if now["name"] in DEFAULT else None
    if yields is not None and yields in then["parameters"] and yields not in now["parameters"]:
        then = {**then, "parameters": {k: v for k, v in then["parameters"].items() if k != yields}}
    newer = now["version"] != then["version"]
    if any(differ(form.get(k), was.get(k)) for k in ("exact", "origin", "front")) or differ(_met(form), _met(was)):  # layout reads them
        return stale("what the thing is fitted to changed")
    if not same and (now["name"] != then["name"] or differ(now["parameters"], then["parameters"])):
        return stale("what its recipe is told changed")
    if same:  # the other sides are the stand-in's
        form, was = {**form, "extent": _met(form)}, {**was, "extent": _met(was)}
    if differ([now["name"], now["parameters"], form], [then["name"], then["parameters"], was]):
        if not same:
            return stale("what the author states of it changed")
        newer = True
    items, pins = request["inputs"], told["inputs"]
    if [(i["role"], i["source"]["kind"]) for i in items] != [(p["role"], p["kind"]) for p in pins]:
        if not same:
            return stale("what it is made from changed")
        newer = True  # the chain gives its recipe other inputs now
    if input_fresh is None:
        return BindingStatus(rid, LOCKED, entry, inputs_unchecked=bool(pins), newer=newer)
    for i, pin in _pairs(items, pins):
        if not input_fresh(i, pin):
            return stale(f"its {pin['role']} is another now")
    return BindingStatus(rid, LOCKED, entry, newer=newer)
