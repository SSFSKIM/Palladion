r"""Generate the published JSON Schemas in src/palladion_materializer/formats/schemas/.

usage: uv run python scripts/make_schemas.py

The schemas are the published contract; this script is how they are written, so
their patterns are the Python validators' grammars (``formats._check``) with ``$``
rewritten as ``(?![\s\S])``, an end-of-input assertion that means the same in
ECMA-262 and in Python's ``re`` (where ``$`` also matches before a final newline).
``tests/test_schemas.py`` checks the committed files equal this script's output.
"""

from __future__ import annotations

import sys
from pathlib import Path

from palladion_materializer.formats import _check, capabilities, form, manifest
from palladion_materializer.formats.jsonio import dump_bytes

OUT = Path(__file__).resolve().parent.parent / "src/palladion_materializer/formats/schemas"
D = "https://json-schema.org/draft/2020-12/schema"
NOFLOAT = ("JSON floats never appear: fractional values are decimal strings. A JSON Schema "
           "'integer' also admits 1.0; the library's reader rejects any float literal.")


def pattern(rx) -> str:
    p = rx.pattern
    assert p.startswith("^") and p.endswith("$") and p.count("$") == 1, p
    return p[:-1] + r"(?![\s\S])"


ID = pattern(_check.ID_RE)
BLOB = pattern(_check.BLOB_ID_RE)

common = {
    "name": {"type": "string", "pattern": pattern(_check.SEGMENT_RE), "maxLength": 200,
             "description": "One lowercase path segment (project, scene)."},
    "asset_id": {"type": "string", "pattern": ID, "maxLength": 200,
                 "not": {"pattern": _check.JSON_SEGMENT_RE.pattern},
                 "description": "Stable asset id; also a path in the lock directory, a CLI argument and a remote key. "
                                "No segment ends in .json."},
    "blob_id": {"type": "string", "pattern": BLOB},
    "utc_time": {"type": "string", "pattern": pattern(_check.UTC_TIME_RE)},
    "scalar": {"type": ["string", "integer", "boolean", "null"]},
    "params": {"type": "object", "additionalProperties": {"$ref": "#/$defs/scalar"}},
    "json": {"anyOf": [
        {"$ref": "#/$defs/scalar"},
        {"type": "array", "items": {"$ref": "#/$defs/json"}},
        {"type": "object", "additionalProperties": {"$ref": "#/$defs/json"}},
    ]},
    "role": {"enum": list(capabilities.ROLES)},
    "source_kind": {"enum": ["render", "blob", "asset"]},
    "number": {"type": "string", "pattern": pattern(form._ONE_FORM),
               "description": "A decimal string in its shortest form: 0.55, never .55 or 0.550."},
    "asked": {"type": "object", "additionalProperties": False, "required": ["way", "version", "words"],
              "description": "Which chain wrote this request, and the hash of all that the author said that reaches it.",
              "properties": {"way": {"$ref": "#/$defs/name"}, "version": {"type": "integer", "minimum": 1},
                             "words": {"$ref": "#/$defs/blob_id"}}},
}
TRIPLE = {"type": "array", "minItems": 3, "maxItems": 3, "items": {"$ref": "#/$defs/number"}}
LINE = {"type": "string", "minLength": 1}
COUNT = {"type": "integer", "minimum": 0}
common["recipe"] = {"type": "object", "additionalProperties": False, "required": ["name", "version", "parameters"],
                    "properties": {"name": {"$ref": "#/$defs/name"}, "version": {"type": "integer", "minimum": 1},
                                   "parameters": {"type": "object", "additionalProperties": {"$ref": "#/$defs/json"}}}}
common["form"] = {
    "type": "object", "additionalProperties": False, "required": ["extent", "exact", "origin", "front", "parts", "limits"],
    "description": "What the author states of a thing before it exists, in metres and the engine's axes. Layout reads extent.",
    "properties": {
        "extent": TRIPLE, "exact": {"enum": list(form.EXACT)}, "origin": LINE, "front": {"const": form.FRONT},
        "card": {"$ref": "#/$defs/name"}, "of": LINE,
        "lands": {"const": False, "description": "Only flies, with two wings; no legs to animate."},
        "wings": {"type": "integer", "minimum": 2, "description": "How many wings a creature has that open. Its extent is from tip to tip then."},
        "hooves": {"type": "boolean", "description": "Whether a four-legged creature goes on hooves, as no mesh says: it lies down otherwise than one on paws."},
        "parts": {"type": "array", "items": {
            "type": "object", "additionalProperties": False, "required": ["name"],
            "properties": {"name": {"type": "string", "pattern": r"^[^/#\x00-\x1f]+(?![\s\S])"}, "of": LINE,
                           "moves": {"const": True, "description": "A part that the author named, to be moved by itself: a node of the file. "
                                                                   "A row without it, and without a box, is the whole."},
                           "box": {"type": "array", "minItems": 2, "maxItems": 2, "items": TRIPLE}}}},
        "limits": {"type": "object", "additionalProperties": False, "required": list(form.LIMITS),
                   "properties": {k: {"type": "integer", "minimum": 1} for k in form.LIMITS}}}}
CHAIN = {
    "for": {"$ref": "#/$defs/asset_id", "description": "The thing that this is a step of: made or bought only while that has no entry."},
    "approve": {"enum": list(manifest.APPROVE)},
    "asked": {"$ref": "#/$defs/asked"},
    "takes": {"type": "integer", "minimum": 1, "maximum": manifest.MOST_TAKES, "description": "How many candidates to choose from."},
}


def tiers(schema):
    return {"type": "object", "additionalProperties": False,
            "properties": {"draft": schema, "final": schema}}


def schema(id_, title, description, root, defs):
    doc = {"$schema": D, "$id": id_, "title": title, "description": description}
    doc.update(root)
    doc["$defs"] = {**common, **defs}
    return doc


requests = schema(
    "urn:palladion:schema:palladion.requests/1",
    "Palladion request manifest (palladion.requests/1)",
    "What a scene declares: one manifest per build, written by the builder, not committed. "
    "Every value is a constant. Shape: C6-D6. " + NOFLOAT + " This schema is structural: a document "
    "it refuses, the library refuses too. Per-model capability checks are the library's alone, since "
    "its model table is extended at run time: the spec fields and renditions a model takes, and "
    "conditioning combinations per model (CONDITIONING_UNSUPPORTED). The library also checks unique "
    "ids and asset sources naming a request of the right kind without cycles.",
    {"type": "object", "additionalProperties": False,
     "required": ["format", "project", "scene", "requests"],
     "properties": {
         "format": {"const": "palladion.requests/1"},
         "project": {"$ref": "#/$defs/name"},
         "scene": {"$ref": "#/$defs/name"},
         "requests": {"type": "array", "items": {"$ref": "#/$defs/request"}},
         "uses": {"type": "array", "items": {"$ref": "#/$defs/asset_id"},
                  "description": "Of a scene: the assets of the project that it shows."},
         "declared": {"type": "object", "additionalProperties": False, "required": ["script", "by"],
                      "description": "Of the project's own assets: the hash of the declaring script, and the scene that read it.",
                      "properties": {"script": {"$ref": "#/$defs/blob_id"}, "by": {"$ref": "#/$defs/name"}}},
     }},
    {
        "origin": {"type": "object", "additionalProperties": False, "required": ["file", "line"],
                   "properties": {"file": {"type": "string", "minLength": 1},
                                  "line": {"type": "integer", "minimum": 1}}},
        "source": {"oneOf": [
            {"type": "object", "additionalProperties": False, "required": ["kind", "frame"],
             "properties": {"kind": {"const": "render"},
                            "frame": {"type": "object", "additionalProperties": {"$ref": "#/$defs/json"},
                                      "description": "Frame descriptor owned by C1; opaque here beyond the no-float rule."}}},
            {"type": "object", "additionalProperties": False, "required": ["kind", "blob"],
             "properties": {"kind": {"const": "blob"}, "blob": {"$ref": "#/$defs/blob_id"}}},
            {"type": "object", "additionalProperties": False, "required": ["kind", "id"],
             "properties": {"kind": {"const": "asset"}, "id": {"$ref": "#/$defs/asset_id"},
                            "scope": {"const": "project", "description": "Bound in the lock of the project's own assets."}}},
        ]},
        "conditioning": {"type": "array", "items": {
            "type": "object", "additionalProperties": False, "required": ["role", "source"],
            "properties": {"role": {"$ref": "#/$defs/role"}, "source": {"$ref": "#/$defs/source"}}}},
        "spec_base": {"type": "object", "required": ["provider", "model"],
                      "properties": {"provider": {"type": "string", "minLength": 1},
                                     "model": {"type": "string", "minLength": 1}},
                      "additionalProperties": {"$ref": "#/$defs/json"}},
        "speech_request": {
            "type": "object", "additionalProperties": False, "required": ["id", "kind", "spec"],
            "properties": {
                "id": {"$ref": "#/$defs/asset_id"},
                "kind": {"const": "speech"},
                "origin": {"$ref": "#/$defs/origin"},
                "attempt_cap": {"type": "integer", "minimum": 1},
                "conditioning": {"type": "array", "maxItems": 0},
                "spec": {"allOf": [{"$ref": "#/$defs/spec_base"}, {
                    "required": ["voice", "text"],
                    "properties": {
                        "voice": {"type": "string", "minLength": 1},
                        "text": {"type": "string", "minLength": 1,
                                 "description": "The spoken text, cue markers stripped by the builder."},
                        "timestamps": {"enum": ["provider", "forced_alignment"],
                                       "description": "Where word timestamps come from; default provider. "
                                                      "Models whose timestamps are unusable (eleven_v3) require forced_alignment."},
                    }}]},
            }},
        "sound_request": {
            "type": "object", "additionalProperties": False, "required": ["id", "kind", "spec"],
            "description": "An effect, a room's sound or a piece of music, from words. The library also checks that parts are as long together "
                           "as duration_ms says.",
            "properties": {
                "id": {"$ref": "#/$defs/asset_id"},
                "kind": {"const": "sound"},
                "origin": {"$ref": "#/$defs/origin"},
                "attempt_cap": {"type": "integer", "minimum": 1},
                "takes": CHAIN["takes"],
                "conditioning": {"type": "array", "maxItems": 0},
                "spec": {"allOf": [{"$ref": "#/$defs/spec_base"}, {
                    "required": ["duration_ms"], "oneOf": [{"required": ["prompt"]}, {"required": ["parts"]}],
                    "properties": {
                        "prompt": LINE,
                        "duration_ms": {"type": "integer", "minimum": 1,
                                        "description": "How long it is to be: the scene is laid out by this, whatever comes."},
                        "parts": {"type": "array", "items": {
                            "type": "object", "additionalProperties": False, "required": ["words", "duration_ms"],
                            "properties": {"words": LINE, "duration_ms": {"type": "integer", "minimum": 1}, "lyrics": LINE}}},
                    }}]},
            }},
        "generation_request": {
            "type": "object", "additionalProperties": False, "required": ["id", "kind", "tier", "spec"],
            "properties": {
                "id": {"$ref": "#/$defs/asset_id"},
                "kind": {"enum": ["image", "video", *capabilities.SOLID_KINDS]},
                "tier": {"enum": ["draft", "final"], "description": "The tier the script wants bound now."},
                "origin": {"$ref": "#/$defs/origin"},
                "attempt_cap": tiers({"type": "integer", "minimum": 1}),
                "renditions": tiers({"$ref": "#/$defs/params"}),
                "conditioning": {"$ref": "#/$defs/conditioning"},
                "spec": {"allOf": [{"$ref": "#/$defs/spec_base"},
                                   {"properties": {"prompt": {"type": "string", "minLength": 1}}}]},
                **CHAIN,
            },
            "allOf": [
                {"if": {"properties": {"kind": {"const": "video"}}}, "then": {"properties": {"spec": {"required": ["prompt"]}}}},
                {"if": {"properties": {"kind": {"const": "video"}}},
                 "then": {"properties": {"spec": {"required": ["duration_s"], "properties": {
                     "duration_s": {"type": "integer", "minimum": 2, "maximum": 30}}}}}}],
        },
        "made_request": {
            "type": "object", "additionalProperties": False, "required": ["id", "kind", "recipe", "inputs"],
            "properties": {
                "id": {"$ref": "#/$defs/asset_id"}, "kind": {"const": "made"}, "origin": {"$ref": "#/$defs/origin"},
                "recipe": {"$ref": "#/$defs/recipe"}, "form": {"$ref": "#/$defs/form"},
                "inputs": {"type": "array", "items": {
                    "type": "object", "additionalProperties": False, "required": ["role", "source"],
                    "properties": {"role": {"$ref": "#/$defs/name"}, "source": {"$ref": "#/$defs/source"}}}},
                **CHAIN,
            }},
        "request": {"oneOf": [{"$ref": "#/$defs/speech_request"}, {"$ref": "#/$defs/sound_request"}, {"$ref": "#/$defs/generation_request"},
                              {"$ref": "#/$defs/made_request"}]},
    },
)

lock_header = schema(
    "urn:palladion:schema:palladion.lock/1:lock",
    "Palladion lockfile header (palladion.lock/1, lock.json)",
    "<scene>.lock/lock.json beside <scene>.py. Shape: C6-D7.",
    {"type": "object", "additionalProperties": False, "required": ["format", "project", "scene"],
     "properties": {"format": {"const": "palladion.lock/1"},
                    "project": {"$ref": "#/$defs/name"}, "scene": {"$ref": "#/$defs/name"}}},
    {},
)

record = lambda binds: {"type": "object", "additionalProperties": False, "required": ["by", "at", binds],
                        "properties": {"by": {"type": "string", "minLength": 1}, "at": {"$ref": "#/$defs/utc_time"},
                                       binds: {"$ref": "#/$defs/blob_id"}}}

_NULL = {"type": "null"}
_OUTCOME = {"type": ["boolean", "null"]}
_PIN = {"type": "object", "additionalProperties": False, "required": ["role", "kind", "id", "key", "blob"],
        "properties": {"role": {"$ref": "#/$defs/name"}, "kind": {"$ref": "#/$defs/source_kind"},
                       "id": {"oneOf": [_NULL, {"$ref": "#/$defs/asset_id"}]}, "key": LINE, "blob": {"$ref": "#/$defs/blob_id"},
                       "width": {"type": "integer", "minimum": 1}, "height": {"type": "integer", "minimum": 1},
                       "frame": {"type": "object"}, "index": COUNT, "container": {"const": "files"}}}
_FORM = {"oneOf": [_NULL, {"$ref": "#/$defs/form"}]}
MADE = {
    "machine": {"type": "object", "additionalProperties": False, "required": ["seconds", "per_hour", "unit"],
                "description": "A machine that was rented for it; the cost is seconds x per_hour / 3600.",
                "properties": {"seconds": {"type": "string", "pattern": pattern(_check.DECIMAL_RE)},
                               "per_hour": {"type": "string", "pattern": pattern(_check.DECIMAL_RE)}, "unit": LINE}},
    "solid_media": {
        "type": "object", "additionalProperties": False,
        "required": ["container", "gives", "extent", "triangles", "parts", "pictures", "joints", "shapes", "unread"],
        "description": "Measured on arrival, in metres and the engine's axes; null where the file couldn't be read, and why in unread.",
        "properties": {
            "container": LINE, "gives": {"const": "solid"}, "extent": {"oneOf": [_NULL, TRIPLE]},
            "triangles": {"oneOf": [_NULL, COUNT]}, "joints": {"oneOf": [_NULL, COUNT]}, "unread": {"oneOf": [_NULL, LINE]},
            "shapes": {"type": "array", "items": LINE},
            "signs": {"type": "array", "items": {"type": "object", "additionalProperties": LINE}},
            "parts": {"type": "array", "items": {
                "type": "object", "additionalProperties": False, "required": ["name", "triangles", "closed", "crosses_itself"],
                "properties": {"name": LINE, "triangles": COUNT, "closed": _OUTCOME, "crosses_itself": _OUTCOME}}},
            "pictures": {"type": "array", "items": {
                "type": "object", "additionalProperties": False, "required": ["name", "width", "height", "colour_space", "per_metre"],
                "properties": {"name": LINE, "width": {"type": "integer", "minimum": 1}, "height": {"type": "integer", "minimum": 1},
                               "colour_space": LINE, "per_metre": {"oneOf": [_NULL, COUNT]}}}}}},
    "made": {
        "type": "object", "additionalProperties": False,
        "required": ["kind", "recipe", "form", "inputs", "key", "blob", "size", "media", "sheet", "approval", "provenance"],
        "description": "What a recipe did here to things that were bought or brought. The library also checks that key is the "
                       "hash of the recipe, the form and the inputs' roles and blobs.",
        "properties": {
            "kind": {"const": "made"}, "recipe": {"$ref": "#/$defs/recipe"}, "form": _FORM,
            "inputs": {"type": "array", "items": _PIN}, "key": {"$ref": "#/$defs/blob_id"},
            "blob": {"$ref": "#/$defs/blob_id"}, "size": COUNT,
            "media": {"type": "object", "required": ["gives"], "if": {"properties": {"gives": {"const": "solid"}}},
                      "then": {"$ref": "#/$defs/solid_media"}, "else": {
                          "required": ["container", "width", "height"], "properties": {
                              "gives": {"const": "picture"}, "container": LINE,
                              "width": {"type": "integer", "minimum": 1}, "height": {"type": "integer", "minimum": 1}}}},
            "sheet": {"oneOf": [_NULL, {"$ref": "#/$defs/blob_id"}]}, "approval": record("blob"), "asked": {"$ref": "#/$defs/asked"},
            "accepted": {"type": "array", "items": {
                "type": "object", "additionalProperties": False, "required": ["by", "at", "recipe", "form", "inputs"],
                "properties": {"by": LINE, "at": {"$ref": "#/$defs/utc_time"}, "recipe": {"$ref": "#/$defs/recipe"}, "form": _FORM,
                               "inputs": {"type": "array", "items": _PIN}, "asked": {"$ref": "#/$defs/asked"}}}},
            "provenance": {
                "type": "object", "additionalProperties": False,
                "required": ["attempt", "client_request_id", "made_at", "tools", "machine", "cost"],
                "properties": {
                    "attempt": {"type": "integer", "minimum": 1},
                    "client_request_id": {"type": "string", "pattern": pattern(_check.CLIENT_ID_RE)},
                    "made_at": {"$ref": "#/$defs/utc_time"}, "tools": {"type": "object", "additionalProperties": LINE},
                    "machine": {"oneOf": [_NULL, {"$ref": "#/$defs/machine"}]},
                    "cost": {"type": "object", "additionalProperties": False, "required": ["amount", "unit"],
                             "properties": {"amount": {"type": "string", "pattern": pattern(_check.DECIMAL_RE)}, "unit": LINE}}}},
        }},
}

asset = schema(
    "urn:palladion:schema:palladion.lock/1:asset",
    "Palladion lock entry (palladion.lock/1, assets/<id>.json)",
    "One entry per asset id; the id is the path under assets/. Honoured only if approval.blob == blob "
    "and the blob is in the store and matches (LOCK_BLOB_MISSING, LOCK_BLOB_MISMATCH). Shape: C6-D7. "
    + NOFLOAT + " The library also checks request_hash against request, words against the "
    "whitespace-delimited tokens of request.spec.text, and conditioning pins against request.conditioning.",
    {"if": {"type": "object", "required": ["kind"], "properties": {"kind": {"const": "made"}}},
     "then": {"$ref": "#/$defs/made"}, "else": {"$ref": "#/$defs/called"}},
    {"called": {"type": "object",
     "required": ["kind", "tier", "rendition", "request_hash", "request", "blob", "size", "media",
                  "approval", "go_ahead", "provenance"],
     "properties": {
         "kind": {"enum": list(manifest.CALLED)},
         "tier": {"enum": ["draft", "final"]},
         "rendition": {"$ref": "#/$defs/params"},
         "request_hash": {"$ref": "#/$defs/blob_id"},
         "request": {"$ref": "#/$defs/identity"},
         "blob": {"$ref": "#/$defs/blob_id"},
         "size": {"type": "integer", "minimum": 0},
         "media": {"type": "object", "additionalProperties": {"$ref": "#/$defs/json"}},
         "approval": record("blob"),
         "go_ahead": {"oneOf": [{"type": "null"}, record("request_hash")]},
         "provenance": {"$ref": "#/$defs/provenance"},
         "speech": {"$ref": "#/$defs/speech"},
         "conditioning": {"type": "array", "items": {"$ref": "#/$defs/pin"}},
         "accepted": {"type": "array", "items": record("from_request_hash")},
         "asked": {"$ref": "#/$defs/asked"},
     },
     "oneOf": [
         {"properties": {"kind": {"const": "speech"}, "tier": {"const": "final"}, "go_ahead": {"type": "null"},
                         "media": {"$ref": "#/$defs/speech_media"},
                         "request": {"properties": {"conditioning": {"maxItems": 0}}}},
          "required": ["speech"],
          "propertyNames": {"enum": ["kind", "tier", "rendition", "request_hash", "request", "blob", "size",
                                     "media", "approval", "go_ahead", "provenance", "speech"]}},
         {"properties": {"kind": {"const": "sound"}, "tier": {"const": "final"}, "go_ahead": {"type": "null"},
                         "media": {"$ref": "#/$defs/sound_media"},
                         "request": {"properties": {"conditioning": {"maxItems": 0}}}},
          "required": ["conditioning"],
          "propertyNames": {"enum": ["kind", "tier", "rendition", "request_hash", "request", "blob", "size",
                                     "media", "approval", "go_ahead", "provenance", "conditioning", "accepted", "asked"]}},
         {"properties": {"kind": {"enum": ["image", "video", *capabilities.SOLID_KINDS]}},
          "required": ["conditioning"],
          "if": {"properties": {"tier": {"const": "final"}}, "required": ["tier"]},
          "then": {"properties": {"go_ahead": {"type": "object"}},
                   "description": "A final-tier image or video carries the go-ahead it was generated under "
                                  "(the library also checks it names provenance.generated_request_hash)."},
          "propertyNames": {"enum": ["kind", "tier", "rendition", "request_hash", "request", "blob", "size",
                                     "media", "approval", "go_ahead", "provenance", "conditioning", "accepted", "asked"]}},
     ],
     "if": {"properties": {"kind": {"enum": list(capabilities.SOLID_KINDS)}}},
     "then": {"properties": {"media": {"$ref": "#/$defs/solid_media"}}}},
     **MADE,
        "identity": {"type": "object", "additionalProperties": False, "required": ["kind", "spec", "conditioning"],
                     "description": "The request identity object, verbatim; request_hash is sha256 of its canonical JSON.",
                     "properties": {
                         "kind": {"enum": list(manifest.CALLED)},
                         "spec": {"type": "object", "required": ["provider", "model"],
                                  "additionalProperties": {"$ref": "#/$defs/json"}},
                         "conditioning": {"type": "array", "items": {
                             "type": "object", "additionalProperties": False, "required": ["role", "kind"],
                             "properties": {"role": {"$ref": "#/$defs/role"}, "kind": {"$ref": "#/$defs/source_kind"}}}},
                     }},
        "speech_media": {"type": "object", "additionalProperties": False,
                         "required": ["container", "codec", "sample_rate", "channels", "samples", "duration_flicks"],
                         "properties": {"container": {"const": "wav"}, "codec": {"const": "pcm_s16le"},
                                        "sample_rate": {"type": "integer", "minimum": 1},
                                        "channels": {"type": "integer", "minimum": 1},
                                        "samples": {"type": "integer", "minimum": 0},
                                        "duration_flicks": {"type": "integer", "minimum": 0}}},
        "sound_media": {"type": "object", "additionalProperties": False,
                        "required": ["container", "codec", "sample_rate", "channels", "samples", "duration_flicks"],
                        "description": "The file as it came; samples are counted by decoding it.",
                        "properties": {"container": LINE, "codec": LINE,
                                       **{k: {"type": "integer", "minimum": 1} for k in ("sample_rate", "channels", "samples", "duration_flicks")}}},
        "speech": {"type": "object", "additionalProperties": False,
                   "required": ["timestamps", "alignment_blob", "words"],
                   "properties": {
                       "timestamps": {"type": "object", "additionalProperties": False,
                                      "required": ["source", "trust", "aligner", "lexicon"],
                                      "properties": {"source": {"enum": ["provider", "forced_alignment"]},
                                                     "trust": {"enum": ["cue", "caption"],
                                                               "description": "Only cue may schedule visual events."},
                                                     "aligner": {"type": ["string", "null"]},
                                                     "lexicon": {"type": ["string", "null"]}}},
                       "alignment_blob": {"$ref": "#/$defs/blob_id"},
                       "words": {"type": "array", "items": {
                           "type": "object", "additionalProperties": False, "required": ["c0", "c1", "t0", "t1", "w"],
                           "description": "c0, c1: half-open code-point range of the token in request.spec.text; "
                                          "t0, t1: start of its first letter or digit and end of its last, in Flicks "
                                          "(1/705600000 s) from the first sample of blob.",
                           "properties": {"c0": {"type": "integer", "minimum": 0}, "c1": {"type": "integer", "minimum": 1},
                                          "t0": {"type": "integer", "minimum": 0}, "t1": {"type": "integer", "minimum": 0},
                                          "w": {"type": "string", "minLength": 1}}}},
                   }},
        "pin": {"type": "object", "additionalProperties": False, "required": ["role", "kind", "key", "blob"],
                "properties": {"role": {"$ref": "#/$defs/role"}, "kind": {"$ref": "#/$defs/source_kind"},
                               "key": {"type": "string", "minLength": 1,
                                       "description": "Fast key: render key of a render source, blob id of a blob or asset source."},
                               "blob": {"$ref": "#/$defs/blob_id"},
                               "container": {"const": "files", "description": "The input is a list of several files."},
                               "width": {"type": "integer", "minimum": 1},
                               "height": {"type": "integer", "minimum": 1},
                               "frame": {"type": "object",
                                         "description": "A render pin's descriptor, as the request gave it (a record)."},
                               "index": {"type": "integer", "minimum": 0,
                                         "description": "The frame index a render pin's descriptor resolved to (a record)."}}},
        "provenance": {"type": "object", "additionalProperties": False,
                       "required": ["provider", "account", "attempt", "client_request_id", "provider_ids", "cost",
                                    "delivered_at", "generated_request_hash", "generated_rendition"],
                       "properties": {
                           "provider": {"type": "string", "minLength": 1},
                           "account": {"type": ["string", "null"]},
                           "attempt": {"type": "integer", "minimum": 1},
                           "client_request_id": {"oneOf": [{"type": "null"},
                                                           {"type": "string", "pattern": pattern(_check.CLIENT_ID_RE)}]},
                           "provider_ids": {"type": "object", "additionalProperties": {"type": "string", "minLength": 1}},
                           "cost": {"oneOf": [{"type": "null"}, {
                               "type": "object", "additionalProperties": False, "required": ["amount", "unit"],
                               "properties": {"amount": {"type": "string", "pattern": pattern(_check.DECIMAL_RE)},
                                              "unit": {"type": "string", "minLength": 1}}}]},
                           "delivered_at": {"$ref": "#/$defs/utc_time"},
                           "generated_request_hash": {"$ref": "#/$defs/blob_id"},
                           "generated_rendition": {"$ref": "#/$defs/params"},
                           "attempts": {"type": "integer", "minimum": 1, "description": "How many there had been at this "
                                        "tier when this one was picked, where it wasn't the last."},
                           "machine": {"$ref": "#/$defs/machine"},
                       }},
    },
)

imp = schema(
    "urn:palladion:schema:palladion.lock/1:import",
    "Palladion lock import entry (palladion.lock/1, imports/<name>.json)",
    "One entry per imported file, keyed by its logical name. Shape: C6-D7, C6-D8.",
    {"type": "object", "additionalProperties": False,
     "required": ["blob", "size", "media_type", "by", "at", "source_name"],
     "properties": {"blob": {"$ref": "#/$defs/blob_id"}, "size": {"type": "integer", "minimum": 0},
                    "media_type": {"type": "string", "minLength": 1}, "by": {"type": "string", "minLength": 1},
                    "at": {"$ref": "#/$defs/utc_time"}, "source_name": {"type": "string", "minLength": 1},
                    "licence": {"type": "object", "additionalProperties": False, "required": ["name", "text", "from"],
                                "properties": {"name": LINE, "text": {"$ref": "#/$defs/blob_id"}, "from": LINE}}}},
    {},
)

tex = schema(
    "urn:palladion:schema:palladion.lock/1:tex",
    "Palladion lock tex entry (palladion.lock/1, tex/<64 hex of the key>.json)",
    "The output of external TeX for one equation, keyed by the identity hash of its whole request; "
    "the file name is the key's hex. Create-only: only a deliberate re-materialization replaces it. "
    "Honoured when blob is in the store at size (LOCK_BLOB_MISSING, LOCK_BLOB_MISMATCH). Shape: C6-D7. "
    + NOFLOAT + " The library also checks that key is the hash of request and that the file name is key.",
    {"type": "object", "additionalProperties": False,
     "required": ["kind", "key", "request", "blob", "size", "media_type", "toolchain", "by", "at"],
     "properties": {
         "kind": {"const": "tex"},
         "key": {"$ref": "#/$defs/blob_id"},
         "request": {"$ref": "#/$defs/tex_request"},
         "blob": {"$ref": "#/$defs/blob_id"},
         "size": {"type": "integer", "minimum": 0},
         "media_type": {"type": "string", "minLength": 1},
         "toolchain": {"type": "object", "additionalProperties": {"type": "string"},
                       "description": "Which tool versions ran; recorded, compared by no reader, outside the key."},
         "by": {"type": "string", "minLength": 1},
         "at": {"$ref": "#/$defs/utc_time"},
     }},
    {
        "tex_request": {
            "type": "object", "additionalProperties": False,
            "required": ["source", "preamble", "template", "arguments"],
            "description": "Everything asked of the tools; key is sha256 of its canonical JSON.",
            "properties": {
                "source": {"type": "string", "minLength": 1,
                           "description": "The body exactly as TeX is given it for this one equation."},
                "preamble": {"type": "string"},
                "template": {"type": "string", "description": "The TeX wrapper, environment included."},
                "arguments": {
                    "type": "object", "additionalProperties": False, "required": ["compiler", "dvisvgm"],
                    "description": "Arguments in the order passed; no file name, path or anything of the host.",
                    "properties": {
                        "compiler": {"type": "array", "minItems": 1,
                                     "prefixItems": [{"type": "string", "minLength": 1, "pattern": r"^[^/\\]+$",
                                                      "description": "The program's name, never a path to it."}],
                                     "items": {"type": "string"}},
                        "dvisvgm": {"type": "array", "items": {"type": "string"}},
                    }},
            }},
    },
)

files = schema(
    "urn:palladion:schema:palladion.files/1",
    "Palladion list of files (palladion.files/1)",
    "The blob of an entry whose result is several files (media.container is files), in canonical JSON. The library also "
    "checks that the rows are in the order of their paths, that no two paths are one by letter case, and that main is one of them.",
    {"type": "object", "additionalProperties": False, "required": ["format", "main", "files"],
     "properties": {"format": {"const": "palladion.files/1"}, "main": LINE, "files": {"type": "array", "minItems": 1, "items": {
         "type": "object", "additionalProperties": False, "required": ["blob", "media_type", "path", "role", "size"],
         "properties": {"blob": {"$ref": "#/$defs/blob_id"}, "media_type": LINE, "path": {"type": "string", "minLength": 1, "maxLength": 400},
                        "role": {"$ref": "#/$defs/name"}, "size": COUNT,
                        "map": {"type": "object", "additionalProperties": False, "required": ["name", "means", "colour_space"],
                                "properties": {"name": LINE, "means": LINE, "colour_space": LINE, "part": LINE}}}}}}},
    {},
)

FILES = {
    "palladion.files-1.schema.json": files,
    "palladion.requests-1.schema.json": requests,
    "palladion.lock-1.lock.schema.json": lock_header,
    "palladion.lock-1.asset.schema.json": asset,
    "palladion.lock-1.import.schema.json": imp,
    "palladion.lock-1.tex.schema.json": tex,
}


def main() -> int:
    for name, doc in FILES.items():
        (OUT / name).write_bytes(dump_bytes(doc))
        print("wrote", name)
    return 0


if __name__ == "__main__":
    sys.exit(main())
