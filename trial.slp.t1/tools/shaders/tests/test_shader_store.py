"""Tests of the shader store (tools/shaders/shader_store.py) through pld_shaderc's commands, with the pinned slangc: two
stand-ins for checkouts on one machine. Run through ctest (pld_shader_toolchain_test), inside tools/env."""
from __future__ import annotations

import importlib.util
import shutil
import sys
import zipfile
from pathlib import Path

import pytest

HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("pld_shaderc", HERE.parent / "pld_shaderc.py")
shaderc = importlib.util.module_from_spec(spec)
sys.modules["pld_shaderc"] = shaderc
spec.loader.exec_module(shaderc)
pytestmark = pytest.mark.skipif(not all(map(shutil.which, ("slangc", "spirv-val", "spirv-cross"))), reason="needs tools/env")

MODULE = """
import part;
struct Push { uint* out; };
[[vk::push_constant]] ConstantBuffer<Push> gPush;
[shader("compute")]
[numthreads(8, 8, 1)]
void csMain(uint3 t : SV_DispatchThreadID) { gPush.out[t.x] = scaled(t.x); }
"""
PART = "public uint scaled(uint x) { return x * %d; }\n"


@pytest.fixture
def machine(tmp_path, monkeypatch):
    """checkout(name, factor) lays one out; build(root) compiles its module and returns whether slangc ran."""
    monkeypatch.delenv("CI", raising=False)
    monkeypatch.delenv("PALLADION_NO_SHADER_STORE", raising=False)
    monkeypatch.setenv("PALLADION_SHADER_STORE", str(tmp_path / "store"))
    ran = []
    run = shaderc.run
    monkeypatch.setattr(shaderc, "run", lambda cmd, *a, **k: (ran.append(cmd[0]), run(cmd, *a, **k))[1])

    class Machine:
        store = tmp_path / "store"

        def checkout(self, name: str, factor: int = 3) -> Path:
            root = tmp_path / name
            for d in ("shaders/first", "shaders/common"):
                (root / d).mkdir(parents=True)
            (root / "shaders/mod.slang").write_text(MODULE)
            (root / "shaders/common/part.slang").write_text(PART % factor)
            return root

        def build(self, root: Path) -> bool:
            monkeypatch.setattr(shaderc, "ROOT", root)
            ran.clear()
            assert shaderc.main(["gpu", "--src", str(root / "shaders/mod.slang"), "--out-dir", str(root / "build/s"),
                                 "--namespace", "n", "-I", str(root / "shaders/first"), "-I", str(root / "shaders/common"),
                                 "--depfile", str(root / "build/s/mod.d"), "--pack", "cat"]) == 0
            return bool(ran)

    return Machine()


def outputs(root: Path) -> dict[str, bytes]:
    return {f.name: f.read_bytes() for f in (root / "build/s").iterdir() if f.suffix != ".d"}


def test_a_second_checkout_takes_what_the_first_compiled_and_records_its_own_files(machine):
    a, b = machine.checkout("a"), machine.checkout("b")
    assert machine.build(a) and not machine.build(b)
    assert outputs(a) == outputs(b) and {"mod.gen.cpp", "mod.spv", "mod.push.json"} <= outputs(b).keys()
    assert (b / "build/s/mod.d").read_text() == (a / "build/s/mod.d").read_text().replace(f"{a}/", f"{b}/")
    assert f"{b}/shaders/common/part.slang" in (b / "build/s/mod.d").read_text()


def test_a_changed_import_is_compiled_and_going_back_is_not(machine):
    a, b = machine.checkout("a"), machine.checkout("b", factor=5)
    assert machine.build(a) and machine.build(b)
    assert outputs(a)["mod.spv"] != outputs(b)["mod.spv"]
    (b / "shaders/common/part.slang").write_text(PART % 3)
    assert not machine.build(b) and outputs(a) == outputs(b)


def test_a_file_that_would_be_found_first_is_compiled(machine):
    a, b = machine.checkout("a"), machine.checkout("b")
    (b / "shaders/first/part.slang").write_text(PART % 7)
    assert machine.build(a) and machine.build(b)
    assert outputs(a)["mod.spv"] != outputs(b)["mod.spv"]


@pytest.mark.parametrize("part", ["whole", "contents"])
def test_a_spoiled_entry_is_compiled_again_and_replaced(machine, part):
    a, b = machine.checkout("a"), machine.checkout("b")
    machine.build(a)
    entry, = machine.store.glob("*/*.zip")
    data = bytearray(entry.read_bytes())
    with zipfile.ZipFile(entry) as z:
        info = z.getinfo("mod.gen.cpp")
    start, size = (0, len(data)) if part == "whole" else (info.header_offset + 30 + len(info.filename), info.compress_size)
    data[start:start + size] = bytes(size)  # as a machine that lost power may leave it
    entry.write_bytes(data)
    assert machine.build(b) and outputs(a) == outputs(b)
    assert not machine.build(a)


@pytest.mark.parametrize("place", ["common", "first"])  # the file it read, and one it would now find before that
def test_a_file_changed_during_the_compile_keeps_nothing(machine, monkeypatch, place):
    a = machine.checkout("a")
    whole = shaderc.compile_gpu_module

    def edited(*args):
        whole(*args)
        (a / f"shaders/{place}/part.slang").write_text(PART % 9)

    monkeypatch.setattr(shaderc, "compile_gpu_module", edited)
    assert machine.build(a) and not list(machine.store.glob("*/*.zip"))


def test_past_the_cap_the_least_recently_used_go(machine, monkeypatch):
    a = machine.checkout("a")
    machine.build(a)
    (a / "shaders/common/part.slang").write_text(PART % 11)
    monkeypatch.setenv("PALLADION_SHADER_STORE_GB", "0")
    (machine.store / "evicted").unlink()
    assert machine.build(a) and not list(machine.store.glob("*/*.zip"))
