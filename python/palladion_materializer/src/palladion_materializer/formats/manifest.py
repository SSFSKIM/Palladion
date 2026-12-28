"""Request manifest ``palladion.requests/1`` (C6-D6): validation and request identity."""

from __future__ import annotations

import hashlib
import os
from decimal import Decimal
from pathlib import Path
from typing import Any, Mapping

from ..codes import CONDITIONING_CYCLE, CONDITIONING_UNSUPPORTED, MANIFEST_INVALID, MaterializerError
from ..durable import write_atomic
from . import capabilities as caps
from ._check import Checker
from .jsonio import JsonFormatError, canonical_bytes, dump_bytes, dumps, loads
from . import made
from .recipes import DEFAULT as RECIPES
from .recipes import RecipeSpec

FORMAT = "palladion.requests/1"
CALLED = ("speech", "sound", "image", "video", *caps.SOLID_KINDS)  # one provider call each
KINDS = (*CALLED, "made")
APPROVE = ("by-name", "on-delivery")
MOST_TAKES = 16
DEFAULT_CAP = {"one": 10, "draft": 10, "final": 3}  # attempts of one asset at a tier (``one``: of a kind that has none), until its request says otherwise
TIERS = ("draft", "final")
SOURCE_KINDS = ("render", "blob", "asset")
TIMESTAMP_MODES = ("provider", "forced_alignment")
VIDEO_DURATION_S = (2, 30)

ModelKey = tuple[str, str]

_REQUEST_KEYS = ("id", "kind", "spec")
_REQUEST_OPTIONAL = ("tier", "origin", "attempt_cap", "renditions", "conditioning")
_CHAIN = ("for", "approve", "asked", "takes")  # what a request says of its place in a chain; outside identity
_ALONE = {"speech": (), "sound": ("takes",)}  # of kinds that are no step of anything


def sha256_id(data: bytes) -> str:
    return "sha256:" + hashlib.sha256(data).hexdigest()


def request_identity(request: Mapping[str, Any]) -> dict:
    """``{"kind", "spec", "conditioning": [{"role", "kind"} …]}`` of a manifest request.

    Tier, renditions, attempt cap, origin and the content of conditioning sources are
    outside identity (C6-D6), and so is a request's place in a chain. A made one's is its recipe,
    form and inputs.
    """
    if request["kind"] == made.KIND:
        return made.identity(request)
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


def _check_source(ck: Checker, src: Any, w: str) -> None:
    ck.open_obj(src, w)
    skind = ck.enum(src.get("kind"), f"{w}.kind", SOURCE_KINDS)
    if skind == "render":
        ck.obj(src, w, required=("kind", "frame"))
        ck.open_obj(src["frame"], f"{w}.frame")
    elif skind == "blob":
        ck.obj(src, w, required=("kind", "blob"))
        ck.blob_id(src["blob"], f"{w}.blob")
    else:
        ck.obj(src, w, required=("kind", "id"), optional=("scope",))
        ck.asset_id(src["id"], f"{w}.id")
        if "scope" in src:
            ck.enum(src["scope"], f"{w}.scope", ("project",))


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
        _check_source(ck, item["source"], f"{w}.source")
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
        if item["role"] == "mesh" and item["source"]["kind"] == "render":
            raise unsupported.fail(f"{where}[{j}]", "a mesh is a blob or an asset, not a rendered frame")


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
        elif kind.startswith("integer:"):
            lo, hi = map(int, kind.split(":")[1:])
            ck.integer(value, w, lo=lo, hi=hi)
        elif kind.startswith("decimal:"):
            lo, hi = kind.split(":")[1:]
            if not Decimal(lo) <= Decimal(ck.decimal(value, w)) <= Decimal(hi):
                raise ck.fail(w, f"{value} is not from {lo} to {hi}")
        elif kind.startswith("parts:"):  # what they are made of is ``_check_sound``'s
            lo, hi, most = map(int, kind.split(":")[1:])
            if len(value) > most:
                raise ck.fail(w, f"{len(value)} parts, and {spec.get('model')!r} takes {most} at most")
            for j, part in enumerate(value):
                ck.integer(part["duration_ms"], f"{w}[{j}].duration_ms", lo=lo, hi=hi)
        elif kind.startswith("one:"):
            ck.enum(value, w, tuple(kind[4:].split(",")))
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


def _check_sound(ck: Checker, spec: Mapping[str, Any], w: str) -> None:
    """A sound says how long it is, and is made from words or from the parts of a piece of music, which are as long together."""
    ms = ck.integer(spec.get("duration_ms"), f"{w}.duration_ms", lo=1)
    if ("prompt" in spec) == ("parts" in spec):
        raise ck.fail(w, "a sound is made from words (prompt) or from parts, one of the two")
    if "prompt" in spec:
        ck.string(spec["prompt"], f"{w}.prompt")
        return
    parts = ck.lst(spec["parts"], f"{w}.parts")
    for j, part in enumerate(parts):
        ck.obj(part, f"{w}.parts[{j}]", required=("words", "duration_ms"), optional=("lyrics",))
        ck.string(part["words"], f"{w}.parts[{j}].words")
        ck.integer(part["duration_ms"], f"{w}.parts[{j}].duration_ms", lo=1)
        if "lyrics" in part:
            ck.string(part["lyrics"], f"{w}.parts[{j}].lyrics")
            if spec.get("instrumental"):
                raise ck.fail(f"{w}.parts[{j}].lyrics", "a piece that is instrumental has nothing sung in it")
    if (whole := sum(p["duration_ms"] for p in parts)) != ms:
        raise ck.fail(f"{w}.duration_ms", f"its parts are {whole} ms long together, not {ms}")


def validate_manifest(
    doc: Any,
    capabilities: Mapping[ModelKey, caps.ModelCapabilities] = caps.DEFAULT,
    *,
    file: str | None = None,
    recipes: Mapping[str, RecipeSpec] = RECIPES,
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
    ck.obj(doc, "$", required=("format", "project", "scene", "requests"), optional=("uses", "declared"))
    for i, rid in enumerate(ck.lst(doc.get("uses", []), "$.uses")):  # of a scene: the project's assets that it shows
        ck.asset_id(rid, f"$.uses[{i}]")
    if "declared" in doc:  # of the project: the declaring script, by its bytes, and the scene that read it
        ck.obj(doc["declared"], "$.declared", required=("script", "by"))
        ck.blob_id(doc["declared"]["script"], "$.declared.script")
        ck.segment(doc["declared"]["by"], "$.declared.by")
    if doc["format"] != FORMAT:
        raise ck.fail("$.format", f"expected {FORMAT!r}, got {doc['format']!r}")
    ck.segment(doc["project"], "$.project")
    ck.segment(doc["scene"], "$.scene")
    _check_requests(ck, doc["requests"], capabilities, file, recipes)
    return doc


def validate_requests(
    requests: Any,
    capabilities: Mapping[ModelKey, caps.ModelCapabilities] = caps.DEFAULT,
    *,
    file: str | None = None,
    recipes: Mapping[str, RecipeSpec] = RECIPES,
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
    _check_requests(ck, requests, capabilities, file, recipes)
    return requests


def _check_requests(
    ck: Checker, requests: Any, capabilities: Mapping[ModelKey, caps.ModelCapabilities], file: str | None,
    recipes: Mapping[str, RecipeSpec],
) -> None:
    requests = ck.lst(requests, "$.requests")

    kinds_by_id: dict[str, str] = {}
    given_by_id: dict[str, str] = {}  # what each gives: a picture, a film, a solid, speech
    for i, r in enumerate(requests):
        w = f"$.requests[{i}]"
        if isinstance(r, dict) and r.get("kind") == made.KIND:
            ck.obj(r, w, required=("id", "kind", "recipe", "inputs"), optional=("form", "origin", *_CHAIN))
        else:
            ck.obj(r, w, required=_REQUEST_KEYS, optional=(*_REQUEST_OPTIONAL, *_ALONE.get(r.get("kind") if isinstance(r, dict) else None, _CHAIN)))
        rid = ck.asset_id(r["id"], f"{w}.id")
        if rid in kinds_by_id:
            raise ck.fail(f"{w}.id", f"duplicate request id {rid!r}")
        kind = ck.enum(r["kind"], f"{w}.kind", KINDS)
        kinds_by_id[rid] = kind
        given_by_id[rid] = (made.check_request(ck, r, w, recipes).gives if kind == made.KIND else caps.GIVES[kind])

    deps: dict[str, list[str]] = {}
    for i, r in enumerate(requests):
        w = f"$.requests[{i}]"
        kind = r["kind"]
        if "origin" in r:
            ck.obj(r["origin"], f"{w}.origin", required=("file", "line"))
            ck.string(r["origin"]["file"], f"{w}.origin.file")
            ck.integer(r["origin"]["line"], f"{w}.origin.line", lo=1)
        _check_chain(ck, r, w)
        if kind == made.KIND:
            takes = recipes[r["recipe"]["name"]].inputs
            deps[r["id"]] = _check_inputs(ck, r["inputs"], f"{w}.inputs", given_by_id, lambda role: takes[role][0], file)
            continue

        if kind not in caps.TIERED:
            for key in ("tier", "renditions"):
                if key in r:
                    raise ck.fail(f"{w}.{key}", f"{kind} is not tiered (C6-D1)")
            cap = ck.integer(r.get("attempt_cap", DEFAULT_CAP["one"]), f"{w}.attempt_cap", lo=1)
            if r.get("takes", 1) > cap:
                raise ck.fail(f"{w}.takes", f"{r['takes']} takes, and there are {cap} attempts at most (attempt_cap)")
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
            if r.get("takes", 1) > (cap := r.get("attempt_cap", {}).get(r["tier"], DEFAULT_CAP[r["tier"]])):
                raise ck.fail(f"{w}.takes", f"{r['takes']} takes, and at the {r['tier']} tier there are {cap} attempts at most (attempt_cap)")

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
        elif kind == "sound":
            _check_sound(ck, spec, f"{w}.spec")
        else:
            cond = ck.lst(r.get("conditioning", []), f"{w}.conditioning")
            wordless = kind in caps.SOLID_KINDS or kind == "image" and model_caps.spec_fields is not None and "prompt" not in model_caps.spec_fields
            if not wordless or "prompt" in spec:
                ck.string(spec.get("prompt"), f"{w}.spec.prompt")
            elif "name" not in spec and not [c for c in cond if isinstance(c, dict) and (c.get("role") != "mesh" or kind != "texture")]:
                raise ck.fail(f"{w}.spec.prompt", f"a {kind} is made from words or an input: give a prompt or an input")
            if kind in ("skeleton", "texture") and [c.get("role") for c in cond if isinstance(c, dict)].count("mesh") != 1:
                raise ck.fail(f"{w}.conditioning", f"a {kind} is made for one mesh: give it as the input of that role")
            if kind == "video":
                lo, hi = VIDEO_DURATION_S
                ck.integer(spec.get("duration_s"), f"{w}.spec.duration_s", lo=lo, hi=hi)

        _check_spec_fields(ck, f"{w}.spec", spec, model_caps)
        if model_caps.priced_by and model_caps.priced_by not in spec:
            raise ck.fail(f"{w}.spec", f"{model} costs by its {model_caps.priced_by}: say which ({', '.join(f'{k} {v} USD' for k, v in model_caps.prices.items())})")
        if lacking := [n for n in model_caps.needs if n not in spec]:
            raise ck.fail(f"{w}.spec", f"{model} can't be asked without {' and '.join(f'{n} ({model_caps.spec_fields[n]})' for n in lacking)}")
        strict = model_caps.spec_fields is not None  # a model whose adapter's parameters are all known
        for t, params in r.get("renditions", {}).items() if strict else ():
            known = model_caps.allowed_renditions.get(t, {})
            for param in params:
                if param not in known:  # an adapter would drop it and spend on another request
                    raise ck.fail(f"{w}.renditions.{t}.{param}", f"{model} at {t} takes no rendition parameter {param!r}")

        for tier, allowed in model_caps.allowed_renditions.items():
            if kind not in caps.TIERED or tier not in TIERS:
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

        deps[r["id"]] = _check_inputs(ck, cond, f"{w}.conditioning", given_by_id, caps.role_takes, file)

    _check_acyclic(ck, deps)
    _check_steps(ck, requests, deps)


def _check_inputs(ck: Checker, items: list, where: str, given: Mapping[str, str], takes: Any, file: str | None) -> list[str]:
    """The ids of this manifest that a request's inputs name, each checked to be there and to give what its role takes.
    An asset of the project (``scope``) is in another manifest: its lock is read when the input is needed."""
    out = []
    for j, item in enumerate(items):
        src = item["source"]
        _check_source(ck, src, f"{where}[{j}].source")
        if src["kind"] != "asset" or "scope" in src:
            continue
        w, target = f"{where}[{j}].source.id", src["id"]
        if target not in given:
            raise ck.fail(w, f"no request {target!r} in this manifest")
        want = takes(item["role"])
        if given[target] != want:
            raise Checker(CONDITIONING_UNSUPPORTED, file).fail(
                w, f"{item['role']} needs {caps.WORD[want]}, and {target!r} gives {caps.WORD[given[target]]}")
        out.append(target)
    return out


def _check_chain(ck: Checker, r: Mapping[str, Any], w: str) -> None:
    """What a request says of its place in a chain: whose step it is, how it is approved, how many takes, who asked."""
    if "asked" in r:
        made.check_asked(ck, r["asked"], f"{w}.asked")
    if "for" in r:
        ck.asset_id(r["for"], f"{w}.for")
    if "approve" in r and ck.enum(r["approve"], f"{w}.approve", APPROVE) == "on-delivery" and "for" not in r:
        raise ck.fail(f"{w}.approve", "only a step of a thing (`for`) is bound on delivery; what a film shows is approved by name")
    if "takes" in r:
        ck.integer(r["takes"], f"{w}.takes", lo=1, hi=MOST_TAKES)
        if r["takes"] > 1 and (r["kind"] == made.KIND or r.get("approve") == "on-delivery"):
            raise ck.fail(f"{w}.takes", "several takes are for a person to choose from: not of a made step, nor of one bound on delivery")


def _check_steps(ck: Checker, requests: list, deps: Mapping[str, list[str]]) -> None:
    """A step (`for`) lies under its thing, which is a made request and no step itself."""
    by_id = {r["id"]: r for r in requests}
    for i, r in enumerate(requests):
        if "for" not in r:
            continue
        w, thing = f"$.requests[{i}].for", by_id.get(r["for"])
        if thing is None or thing["kind"] != made.KIND or "for" in thing:
            raise ck.fail(w, f"{r['for']!r} is no made request of this manifest that is a thing of its own")
        if r["id"] not in under(thing["id"], deps):
            raise ck.fail(w, f"{r['id']!r} is no input of {r['for']!r}, nor of one of its steps")


def under(thing: str, deps: Mapping[str, list[str]]) -> set[str]:
    """Every request that ``thing`` is made from, through all its steps."""
    seen: set[str] = set()
    todo = list(deps.get(thing, ()))
    while todo:
        x = todo.pop()
        if x not in seen:
            seen.add(x)
            todo.extend(deps.get(x, ()))
    return seen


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
