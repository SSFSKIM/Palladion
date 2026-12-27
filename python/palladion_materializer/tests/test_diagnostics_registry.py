"""The package's codes in the engine's diagnostics registry (``cpp/ir/diagnostics/c6.toml``, C1 FD5).

Read by path, without the SDK: the registry file and ``codes.ALL`` name the same
codes, each with a severity, a summary and a fix, and no other child's file
defines one of them (a duplicate fails the engine's build).
"""

from __future__ import annotations

import re
import sys

from palladion_materializer import codes

from conftest import PACKAGE

if sys.version_info >= (3, 11):
    import tomllib
else:  # the L4's Python 3.10
    import tomli as tomllib

REGISTRY = PACKAGE.parents[1] / "cpp" / "ir" / "diagnostics"


def _load(path):
    return tomllib.loads(path.read_text(encoding="utf-8"))


def test_the_registry_file_and_the_package_name_the_same_codes():
    table = _load(REGISTRY / "c6.toml")
    assert set(table) == set(codes.ALL)
    for code, entry in table.items():
        assert re.fullmatch(r"[A-Z][A-Z0-9_]*", code), code
        assert set(entry) == {"severity", "summary", "fix"}, code
        assert entry["severity"] in ("error", "warning", "info"), code
        assert entry["summary"].strip() and entry["fix"].strip(), code


def test_a_missing_blob_is_mended_by_the_configuration_that_is_read(monkeypatch, tmp_path):
    from palladion_materializer.config import load_config

    fix = _load(REGISTRY / "c6.toml")["LOCK_BLOB_MISSING"]["fix"]
    monkeypatch.setenv("HOME", str(tmp_path))
    assert "$PALLADION_HOME/config.json" in fix and f"~/{load_config(env={}).home.relative_to(tmp_path)}/config.json" in fix


def test_no_other_registry_file_defines_a_package_code():
    for path in sorted(REGISTRY.glob("*.toml")):
        if path.name != "c6.toml":
            assert not set(_load(path)) & set(codes.ALL), path.name
