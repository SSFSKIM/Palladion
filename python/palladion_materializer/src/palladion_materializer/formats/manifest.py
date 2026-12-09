"""Request manifest ``palladion.requests/1`` (C6-D6): validation and request identity."""

from __future__ import annotations

import hashlib
import os
from pathlib import Path
from typing import Any, Mapping

from ..codes import CONDITIONING_CYCLE, CONDITIONING_UNSUPPORTED, MANIFEST_INVALID, MaterializerError
from ..durable import write_atomic
from . import capabilities as caps
from ._check import Checker
from .jsonio import JsonFormatError, canonical_bytes, dump_bytes, dumps, loads

FORMAT = "palladion.requests/1"
KINDS = ("speech", "image", "video")
TIERS = ("draft", "final")
SOURCE_KINDS = ("render", "blob", "asset")
TIMESTAMP_MODES = ("provider", "forced_alignment")
VIDEO_DURATION_S = (2, 30)

ModelKey = tuple[str, str]

_REQUEST_KEYS = ("id", "kind", "spec")
_REQUEST_OPTIONAL = ("tier", "origin", "attempt_cap", "renditions", "conditioning")


def sha256_id(data: bytes) -> str:
    return "sha256:" + hashlib.sha256(data).hexdigest()


def request_identity(request: Mapping[str, Any]) -> dict:
    """``{"kind", "spec", "conditioning": [{"role", "kind"} …]}`` of a manifest request.

    Tier, renditions, attempt cap, origin and the content of conditioning sources are
    outside identity (C6-D6).
    """
    return {
        "kind": request["kind"],
        "spec": request["spec"],
        "conditioning": [
            {"role": c["role"], "kind": c["source"]["kind"]} for c in request.get("conditioning", [])
        ],
    }


def identity_hash(identity: Mapping[str, Any]) -> str:
    """``sha256:`` of the canonical JSON of an identity object (as stored in a lock entry)."""
    return sha256_id(canonical_bytes(identity))


def request_hash(request: Mapping[str, Any]) -> str:
    return identity_hash(request_identity(request))


def submission_hash(request_hash: str, tier: str, rendition: Mapping[str, Any], inputs: list[str]) -> str:
    """Whether two provider calls are the same call: identity plus tier, effective rendition and sent inputs."""
    return sha256_id(
        canonical_bytes({"request_hash": request_hash, "tier": tier, "rendition": rendition, "inputs": inputs})
    )


def _check_conditioning(
    ck: Checker,
    where: str,
    kind: str,
    model: ModelKey,
    cond: list,
    model_caps: caps.ModelCapabilities,
) -> None:
    roles: list[str] = []
    for j, item in enumerate(cond):
        w = f"{where}[{j}]"
        ck.obj(item, w, required=("role", "source"))
        role = ck.enum(item["role"], f"{w}.role", caps.ROLES)
        src = ck.open_obj(item["source"], f"{w}.source")
        skind = ck.enum(src.get("kind"), f"{w}.source.kind", SOURCE_KINDS)
        if skind == "render":
            ck.obj(src, f"{w}.source", required=("kind", "frame"))
            ck.open_obj(src["frame"], f"{w}.source.frame")
        elif skind == "blob":
            ck.obj(src, f"{w}.source", required=("kind", "blob"))
            ck.blob_id(src["blob"], f"{w}.source.blob")
        else:
            ck.obj(src, f"{w}.source", required=("kind", "id"))
            ck.asset_id(src["id"], f"{w}.source.id")
        roles.append(role)

    unsupported = Checker(CONDITIONING_UNSUPPORTED, ck.file)
    label = f"{model[0]} {model[1]}"
    for role in sorted(set(roles), key=caps.ROLES.index):
        limit = model_caps.max_inputs.get(role, 0)
        if limit == 0:
            raise unsupported.fail(where, f"{label} ({kind}) accepts no {role} input")
        if roles.count(role) > limit:
            raise unsupported.fail(where, f"{label} accepts at most {limit} {role} input(s), got {roles.count(role)}")
    if "last_frame" in roles and "first_frame" not in roles:
        raise unsupported.fail(where, "last_frame requires a first_frame")
    if not model_caps.frames_with_references and caps.FRAME_ROLES & set(roles) and caps.REFERENCE_ROLES & set(roles):
        raise unsupported.fail(where, f"{label} does not accept reference inputs together with first/last frames")
    if not model_caps.images_with_reference_video and "reference" in roles and "reference_video" in roles:
        raise unsupported.fail(where, f"{label} does not accept reference images together with a reference video")
    for j, item in enumerate(cond):
        if item["role"] == "reference_video" and item["source"]["kind"] == "render":
            raise unsupported.fail(f"{where}[{j}]", "a reference_video needs a video (blob or asset), not a rendered frame")


def _check_spec_fields(ck: Checker, where: str, spec: Mapping[str, Any], model_caps: caps.ModelCapabilities) -> None:
    """The spec's fields against what the model's adapter sends, with their types."""
    fields = model_caps.spec_fields
    if fields is None:
        return
    for key, value in spec.items():
        w = f"{where}.{key}"
        kind = fields.get(key)
        if kind is None:
            raise ck.fail(w, f"{spec.get('model')!r} takes no spec field {key!r} (it takes {', '.join(sorted(fields))})")
        if kind == "string":
            ck.string(value, w)
        elif kind == "integer":
            ck.integer(value, w, lo=0)
        elif kind == "boolean":
            if not isinstance(value, bool):
                raise ck.fail(w, f"expected true or false, got {value!r}")
        elif kind == "aspect":
            items = ck.lst(value, w)
            if len(items) != 2:
                raise ck.fail(w, "expected [width, height]")
            for j, v in enumerate(items):
                ck.integer(v, f"{w}[{j}]", lo=1)
        elif kind == "background":
            ck.enum(value, w, caps.IMAGE_BACKGROUNDS)
        elif kind == "timestamps":
            ck.enum(value, w, TIMESTAMP_MODES)
        elif kind == "voice_settings":
            ck.open_obj(value, w)
            for name, v in value.items():
                if name in caps.VOICE_BOOL_SETTINGS:
                    if not isinstance(v, bool):
                        raise ck.fail(f"{w}.{name}", f"expected true or false, got {v!r}")
                elif name in caps.VOICE_DECIMAL_SETTINGS:
                    ck.decimal(v, f"{w}.{name}")
                else:
                    raise ck.fail(f"{w}.{name}", f"unknown voice setting {name!r}")
        else:  # pragma: no cover - a table entry this checker does not know
            raise AssertionError(kind)


def validate_manifest(
    doc: Any,
    capabilities: Mapping[ModelKey, caps.ModelCapabilities] = caps.DEFAULT,
    *,
    file: str | None = None,
) -> dict:
    """Check a manifest against ``palladion.requests/1``; returns it unchanged.

    Structural problems raise ``MANIFEST_INVALID``; a conditioning combination the
    model is known to reject raises ``CONDITIONING_UNSUPPORTED``.
    """
    ck = Checker(MANIFEST_INVALID, file)
    try:
        dumps(doc)
    except JsonFormatError as e:
        raise ck.fail(e.where, e.message) from None
    ck.obj(doc, "$", required=("format", "project", "scene", "requests"))
    if doc["format"] != FORMAT:
        raise ck.fail("$.format", f"expected {FORMAT!r}, got {doc['format']!r}")
    ck.segment(doc["project"], "$.project")
    ck.segment(doc["scene"], "$.scene")
    _check_requests(ck, doc["requests"], capabilities, file)
    return doc


def validate_requests(
    requests: Any,
    capabilities: Mapping[ModelKey, caps.ModelCapabilities] = caps.DEFAULT,
    *,
    file: str | None = None,
) -> list:
    """Check a bare list of requests as ``validate_manifest`` checks a manifest's; returns it unchanged.

    For a caller that holds requests before it has a manifest (the authoring SDK, which
    refuses a request where the author wrote it). The list is checked as a whole: ids are
    unique in it and an ``asset`` source names a request of it. Places in a message read
    ``$.requests[i]...``, as in a manifest.
    """
    ck = Checker(MANIFEST_INVALID, file)
    try:
        dumps(requests)
    except JsonFormatError as e:
        raise ck.fail("$.requests" + e.where[1:], e.message) from None
    _check_requests(ck, requests, capabilities, file)
    return requests


def _check_requests(
    ck: Checker, requests: Any, capabilities: Mapping[ModelKey, caps.ModelCapabilities], file: str | None
) -> None:
    requests = ck.lst(requests, "$.requests")

    kinds_by_id: dict[str, str] = {}
    for i, r in enumerate(requests):
        w = f"$.requests[{i}]"
        ck.obj(r, w, required=_REQUEST_KEYS, optional=_REQUEST_OPTIONAL)
        rid = ck.asset_id(r["id"], f"{w}.id")
        if rid in kinds_by_id:
            raise ck.fail(f"{w}.id", f"duplicate request id {rid!r}")
        kind = ck.enum(r["kind"], f"{w}.kind", KINDS)
        kinds_by_id[rid] = kind

    deps: dict[str, list[str]] = {}
    for i, r in enumerate(requests):
        w = f"$.requests[{i}]"
        kind = r["kind"]
        if "origin" in r:
            ck.obj(r["origin"], f"{w}.origin", required=("file", "line"))
            ck.string(r["origin"]["file"], f"{w}.origin.file")
            ck.integer(r["origin"]["line"], f"{w}.origin.line", lo=1)

        if kind == "speech":
            for key in ("tier", "renditions"):
                if key in r:
                    raise ck.fail(f"{w}.{key}", "speech is not tiered (C6-D1)")
            if "attempt_cap" in r:
                ck.integer(r["attempt_cap"], f"{w}.attempt_cap", lo=1)
        else:
            if "tier" not in r:
                raise ck.fail(w, f"missing key 'tier' ({kind} requests name the tier to bind)")
            ck.enum(r["tier"], f"{w}.tier", TIERS)
            if "renditions" in r:
                ck.obj(r["renditions"], f"{w}.renditions", optional=TIERS)
                for t, params in r["renditions"].items():
                    ck.scalars_obj(params, f"{w}.renditions.{t}")
            if "attempt_cap" in r:
                ck.obj(r["attempt_cap"], f"{w}.attempt_cap", optional=TIERS)
                for t, cap in r["attempt_cap"].items():
                    ck.integer(cap, f"{w}.attempt_cap.{t}", lo=1)

        spec = ck.open_obj(r["spec"], f"{w}.spec")
        provider = ck.string(spec.get("provider"), f"{w}.spec.provider")
        model = ck.string(spec.get("model"), f"{w}.spec.model")
        model_caps = capabilities.get((provider, model))
        if model_caps is None:
            raise ck.fail(f"{w}.spec.model", f"no adapter for {provider} model {model!r}")
        if model_caps.kind != kind:
            raise ck.fail(f"{w}.spec.model", f"{model!r} is a model for {model_caps.kind}, not {kind}")

        if kind == "speech":
            ck.string(spec.get("voice"), f"{w}.spec.voice")
            ck.string(spec.get("text"), f"{w}.spec.text")
            mode = spec.get("timestamps", "provider")
            ck.enum(mode, f"{w}.spec.timestamps", TIMESTAMP_MODES)
            if not model_caps.provider_timestamps and mode != "forced_alignment":
                raise ck.fail(
                    f"{w}.spec.timestamps",
                    f"{model!r} word timestamps are not usable; request \"timestamps\": \"forced_alignment\"",
                )
        else:
            ck.string(spec.get("prompt"), f"{w}.spec.prompt")
            if kind == "video":
                lo, hi = VIDEO_DURATION_S
                ck.integer(spec.get("duration_s"), f"{w}.spec.duration_s", lo=lo, hi=hi)

        _check_spec_fields(ck, f"{w}.spec", spec, model_caps)
        strict = model_caps.spec_fields is not None  # a model whose adapter's parameters are all known
        for t, params in r.get("renditions", {}).items() if kind != "speech" and strict else ():
            known = model_caps.allowed_renditions.get(t, {})
            for param in params:
                if param not in known:  # an adapter would drop it and spend on another request
                    raise ck.fail(f"{w}.renditions.{t}.{param}", f"{model} at {t} takes no rendition parameter {param!r}")

        for tier, allowed in model_caps.allowed_renditions.items():
            if kind == "speech" or tier not in TIERS:
                continue
            effective = caps.effective_rendition(model_caps, r, tier)
            for param, values in allowed.items():
                if effective.get(param) not in values:
                    raise ck.fail(
                        f"{w}.renditions.{tier}.{param}",
                        f"{model} at {tier} takes {param} in {', '.join(values)}, not {effective.get(param)!r}",
                    )

        cond = ck.lst(r.get("conditioning", []), f"{w}.conditioning")
        _check_conditioning(ck, f"{w}.conditioning", kind, (provider, model), cond, model_caps)

        deps[r["id"]] = []
        for j, item in enumerate(cond):
            src = item["source"]
            if src["kind"] != "asset":
                continue
            sw = f"{w}.conditioning[{j}].source.id"
            target = src["id"]
            if target not in kinds_by_id:
                raise ck.fail(sw, f"no request {target!r} in this manifest")
            want = "video" if item["role"] == "reference_video" else "image"
            if kinds_by_id[target] != want:
                raise Checker(CONDITIONING_UNSUPPORTED, file).fail(
                    sw, f"{item['role']} needs an asset of kind {want}; {target!r} is {kinds_by_id[target]}"
                )
            deps[r["id"]].append(target)

    _check_acyclic(ck, deps)


def _check_acyclic(ck: Checker, deps: dict[str, list[str]]) -> None:
    state: dict[str, int] = {}

    def visit(node: str, trail: list[str]) -> None:
        state[node] = 1
        for nxt in deps.get(node, ()):
            if state.get(nxt) == 1:
                cycle = trail[trail.index(nxt):] + [nxt]
                # The ring diagnostic of C6-D10, whichever edges make it (here asset sources alone).
                raise MaterializerError(CONDITIONING_CYCLE, "conditioning assets form a cycle: " + " -> ".join(cycle),
                                        f"{ck.file}:$.requests" if ck.file else "$.requests",
                                        ids=tuple(sorted(set(cycle))))
            if state.get(nxt) is None:
                visit(nxt, trail + [nxt])
        state[node] = 2

    for node in deps:
        if state.get(node) is None:
            visit(node, [node])


def parse_manifest(
    data: bytes | str,
    capabilities: Mapping[ModelKey, caps.ModelCapabilities] = caps.DEFAULT,
    *,
    file: str | None = None,
) -> dict:
    return validate_manifest(loads(data, MANIFEST_INVALID, file), capabilities, file=file)


def load_manifest(
    path: str | os.PathLike[str], capabilities: Mapping[ModelKey, caps.ModelCapabilities] = caps.DEFAULT
) -> dict:
    path = Path(path)
    return parse_manifest(path.read_bytes(), capabilities, file=str(path))


def dump_manifest(doc: dict, capabilities: Mapping[ModelKey, caps.ModelCapabilities] = caps.DEFAULT) -> bytes:
    return dump_bytes(validate_manifest(doc, capabilities))


def write_manifest(
    path: str | os.PathLike[str], doc: dict, capabilities: Mapping[ModelKey, caps.ModelCapabilities] = caps.DEFAULT
) -> None:
    write_atomic(path, dump_manifest(doc, capabilities))


__all__ = [
    "FORMAT",
    "dump_manifest",
    "identity_hash",
    "load_manifest",
    "parse_manifest",
    "request_hash",
    "request_identity",
    "sha256_id",
    "submission_hash",
    "validate_manifest",
    "write_manifest",
]
