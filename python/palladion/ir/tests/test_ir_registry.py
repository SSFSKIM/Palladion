"""The diagnostics registry and the generated schema module (palladion.ir)."""

from __future__ import annotations

import shutil
import struct
import subprocess
import sys
from pathlib import Path

import pytest

from palladion.ir import diagnostics, regen
from palladion.ir import container

G2_CODES = ["RUNTIME_INPUT_IN_BAKED_SINK", "GRID_INFEASIBLE", "AMBIGUOUS_PREDECESSOR", "PROPERTY_CONFLICT"]


def test_registry_holds_the_codes_of_g2() -> None:
    reg = diagnostics.registry()
    for code in G2_CODES:
        assert reg[code].severity == "error" and reg[code].source == "k1.toml" and reg[code].fix
    assert list(reg) == sorted(reg)
    assert diagnostics.REGISTRY is reg


def write(d: Path, name: str, text: str) -> None:
    (d / name).write_text(text, encoding="utf-8")


ENTRY = 'severity = "warning"\nsummary = "s"\nfix = "f"\n'


def test_a_child_adds_codes_with_one_file(tmp_path: Path) -> None:
    write(tmp_path, "k1.toml", "[A_CODE]\n" + ENTRY)
    write(tmp_path, "c6.toml", "[ANOTHER_CODE]\n" + ENTRY)
    reg = diagnostics.load(tmp_path)
    assert {c: reg[c].source for c in reg} == {"A_CODE": "k1.toml", "ANOTHER_CODE": "c6.toml"}


def test_a_code_in_two_files_names_both(tmp_path: Path) -> None:
    write(tmp_path, "k1.toml", "[SAME]\n" + ENTRY)
    write(tmp_path, "c6.toml", "[SAME]\n" + ENTRY)
    with pytest.raises(diagnostics.RegistryError, match=r"SAME is defined in both c6\.toml and k1\.toml"):
        diagnostics.load(tmp_path)
    # The C++ generator, which the build runs, fails the same way.
    p = subprocess.run([sys.executable, diagnostics.__file__, "--dir", str(tmp_path), "--emit-cpp",
                        str(tmp_path / "out.h")], capture_output=True, text=True)
    assert p.returncode == 1 and "c6.toml and k1.toml" in p.stderr
    assert not (tmp_path / "out.h").exists()


@pytest.mark.parametrize("text, match", [
    ("[lower]\n" + ENTRY, "UPPER_SNAKE_CASE"),
    ('[X]\nseverity = "fatal"\nsummary = "s"\nfix = "f"\n', "severity"),
    ('[X]\nseverity = "error"\nsummary = "s"\n', "keys"),
    ('[X]\nseverity = "error"\nsummary = ""\nfix = "f"\n', "summary"),
])
def test_malformed_entries_are_refused(tmp_path: Path, text: str, match: str) -> None:
    write(tmp_path, "k1.toml", text)
    with pytest.raises(diagnostics.RegistryError, match=match):
        diagnostics.load(tmp_path)


def test_cpp_table_escapes_strings(tmp_path: Path) -> None:
    write(tmp_path, "k1.toml", '[X]\nseverity = "info"\nsummary = "a \\"q\\" \\\\ π?"\nfix = "f"\n')
    out = diagnostics.emit_cpp(diagnostics.load(tmp_path))
    assert r'{"X", Severity::Info, "a \"q\" \\ \317\200\077", "f", "k1.toml"},' in out


def test_diagnostic_error_names_code_place_and_fix() -> None:
    e = diagnostics.DiagnosticError("PROPERTY_CONFLICT", "two clips overlap.", "scene.py", 12)
    assert e.code == "PROPERTY_CONFLICT" and e.severity == "error"
    assert str(e).startswith("scene.py:12: PROPERTY_CONFLICT: two clips overlap. Fix: Separate")


def test_generated_schema_module_is_current() -> None:
    flatc = shutil.which("flatc")
    assert flatc, "flatc is on PATH inside tools/env"
    assert regen.generate(flatc) == regen.TARGET.read_text(), \
        "python/palladion/ir/schema_fb.py is stale: run python3 python/palladion/ir/regen.py"


def test_wire_container_layout() -> None:
    data = container.write_wire(b"IR" * 3, [b"abc", b"defg"])
    magic, version, flags, count, ir_offset, ir_size, table_offset, size = struct.unpack_from("<4sIIIQQQQ", data)
    assert (magic, version, flags, count) == (b"PLDN", 1, 0, 2)
    assert table_offset == container.HEADER_SIZE and size == len(data)
    assert ir_offset == 256 and ir_size == 6  # 128 + 2 * 48 = 224, aligned up to 64
    offsets = [struct.unpack_from("<QQ", data, table_offset + i * container.ENTRY_SIZE + 32) for i in range(2)]
    assert offsets == [(320, 3), (384, 4)]
    assert data[80:128] == bytes(48) and data[48:80] == bytes(32)
    c = container.read(data)
    assert not c.built and c.ir == b"IR" * 3
    assert c.resources == [(bytes(32), b"abc"), (bytes(32), b"defg")]
    with pytest.raises(ValueError, match="wrong size"):
        container.read(data[:-1])


def test_container_read_checks_bounds() -> None:
    data = bytearray(container.write_wire(b"IR", [b"abc"]))
    struct.pack_into("<Q", data, container.HEADER_SIZE + 32, (len(data) // 64 + 1) * 64)  # an aligned offset past the end
    with pytest.raises(ValueError, match="resource 0 is out of bounds"):
        container.read(bytes(data))
    data = bytearray(container.write_wire(b"IR", []))
    struct.pack_into("<Q", data, 24, 10**6)  # IR size
    with pytest.raises(ValueError, match="IR is out of bounds"):
        container.read(bytes(data))
