"""Request manifest and lockfile formats (C6-D6, C6-D7), canonical hashing, the serializer.

Standard library only: the authoring SDK imports this at build time. JSON Schemas of
both formats ship in ``schemas/`` (``schema_path(name)``); this module's validators
check everything the schemas do, plus what a schema cannot say (request hashes,
word tokens against the text, conditioning combinations per model).
"""

from __future__ import annotations

from pathlib import Path

from .drift import check_speech_drift, speech_requests
from .jsonio import canonical_bytes, dump_bytes, dumps, loads
from .lockfile import (
    Lock,
    LockDirectory,
    honour_entry,
    lock_dir_for,
    read_lock,
    read_tex,
    validate_entry,
    validate_header,
    validate_import,
    write_tex,
)
from .tex import tex_key, validate_tex
from .project import PROJECT_FILE, PROJECT_FORMAT, Project, assets_script, find_project, project_of_directory, refuse_shadowed
from .files import dump_files, lay_out, main_file, read_files, validate_files, whole
from .made import made_key
from .status import BindingStatus, binding_status
from .manifest import (
    dump_manifest,
    identity_hash,
    load_manifest,
    parse_manifest,
    request_hash,
    request_identity,
    sha256_id,
    submission_hash,
    validate_manifest,
    validate_requests,
    write_manifest,
)

SCHEMAS = {
    "requests": "palladion.requests-1.schema.json",
    "lock": "palladion.lock-1.lock.schema.json",
    "asset": "palladion.lock-1.asset.schema.json",
    "import": "palladion.lock-1.import.schema.json",
    "tex": "palladion.lock-1.tex.schema.json",
    "files": "palladion.files-1.schema.json",
}


def schema_path(name: str) -> Path:
    """Path of a published JSON Schema: ``requests``, ``lock``, ``asset``, ``import`` or ``tex``."""
    return Path(__file__).with_name("schemas") / SCHEMAS[name]


__all__ = [
    "BindingStatus",
    "Lock",
    "LockDirectory",
    "PROJECT_FILE",
    "PROJECT_FORMAT",
    "Project",
    "assets_script",
    "dump_files",
    "lay_out",
    "made_key",
    "main_file",
    "read_files",
    "refuse_shadowed",
    "validate_files",
    "whole",
    "SCHEMAS",
    "binding_status",
    "canonical_bytes",
    "check_speech_drift",
    "dump_bytes",
    "dump_manifest",
    "dumps",
    "find_project",
    "honour_entry",
    "identity_hash",
    "load_manifest",
    "loads",
    "lock_dir_for",
    "parse_manifest",
    "project_of_directory",
    "read_lock",
    "read_tex",
    "request_hash",
    "request_identity",
    "schema_path",
    "sha256_id",
    "speech_requests",
    "submission_hash",
    "tex_key",
    "validate_entry",
    "validate_header",
    "validate_import",
    "validate_manifest",
    "validate_requests",
    "validate_tex",
    "write_manifest",
    "write_tex",
]
