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

from palladion_materializer.formats import _check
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
    "role": {"enum": ["first_frame", "last_frame", "reference", "reference_video"]},
    "source_kind": {"enum": ["render", "blob", "asset"]},
    "tiers_of": None,
}
del common["tiers_of"]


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
             "properties": {"kind": {"const": "asset"}, "id": {"$ref": "#/$defs/asset_id"}}},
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
        "generation_request": {
            "type": "object", "additionalProperties": False, "required": ["id", "kind", "tier", "spec"],
            "properties": {
                "id": {"$ref": "#/$defs/asset_id"},
                "kind": {"enum": ["image", "video"]},
                "tier": {"enum": ["draft", "final"], "description": "The tier the script wants bound now."},
                "origin": {"$ref": "#/$defs/origin"},
                "attempt_cap": tiers({"type": "integer", "minimum": 1}),
                "renditions": tiers({"$ref": "#/$defs/params"}),
                "conditioning": {"$ref": "#/$defs/conditioning"},
                "spec": {"allOf": [{"$ref": "#/$defs/spec_base"},
                                   {"required": ["prompt"], "properties": {"prompt": {"type": "string", "minLength": 1}}}]},
            },
            "if": {"properties": {"kind": {"const": "video"}}},
            "then": {"properties": {"spec": {"required": ["duration_s"], "properties": {
                "duration_s": {"type": "integer", "minimum": 2, "maximum": 30}}}}},
        },
        "request": {"oneOf": [{"$ref": "#/$defs/speech_request"}, {"$ref": "#/$defs/generation_request"}]},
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

asset = schema(
    "urn:palladion:schema:palladion.lock/1:asset",
    "Palladion lock entry (palladion.lock/1, assets/<id>.json)",
    "One entry per asset id; the id is the path under assets/. Honoured only if approval.blob == blob "
    "and the blob is in the store and matches (LOCK_BLOB_MISSING, LOCK_BLOB_MISMATCH). Shape: C6-D7. "
    + NOFLOAT + " The library also checks request_hash against request, words against the "
    "whitespace-delimited tokens of request.spec.text, and conditioning pins against request.conditioning.",
    {"type": "object",
     "required": ["kind", "tier", "rendition", "request_hash", "request", "blob", "size", "media",
                  "approval", "go_ahead", "provenance"],
     "properties": {
         "kind": {"enum": ["speech", "image", "video"]},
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
     },
     "oneOf": [
         {"properties": {"kind": {"const": "speech"}, "tier": {"const": "final"}, "go_ahead": {"type": "null"},
                         "media": {"$ref": "#/$defs/speech_media"},
                         "request": {"properties": {"conditioning": {"maxItems": 0}}}},
          "required": ["speech"],
          "propertyNames": {"enum": ["kind", "tier", "rendition", "request_hash", "request", "blob", "size",
                                     "media", "approval", "go_ahead", "provenance", "speech"]}},
         {"properties": {"kind": {"enum": ["image", "video"]}},
          "required": ["conditioning"],
          "if": {"properties": {"tier": {"const": "final"}}, "required": ["tier"]},
          "then": {"properties": {"go_ahead": {"type": "object"}},
                   "description": "A final-tier image or video carries the go-ahead it was generated under "
                                  "(the library also checks it names provenance.generated_request_hash)."},
          "propertyNames": {"enum": ["kind", "tier", "rendition", "request_hash", "request", "blob", "size",
                                     "media", "approval", "go_ahead", "provenance", "conditioning", "accepted"]}},
     ]},
    {
        "identity": {"type": "object", "additionalProperties": False, "required": ["kind", "spec", "conditioning"],
                     "description": "The request identity object, verbatim; request_hash is sha256 of its canonical JSON.",
                     "properties": {
                         "kind": {"enum": ["speech", "image", "video"]},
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
                    "at": {"$ref": "#/$defs/utc_time"}, "source_name": {"type": "string", "minLength": 1}}},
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

FILES = {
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
