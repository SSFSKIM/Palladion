"""The compiled wire writer against flatbuffers' Python Builder: the same calls, the same bytes or the same refusal; and
which of the two a process gets (`palladion.ir.builder`)."""

import hashlib
import os
import random
import subprocess
import sys
from pathlib import Path

import flatbuffers
import numpy as np
import pytest

from palladion.ir import builder as W
from palladion.ir import schema_fb as fb


@pytest.fixture(scope="module")
def compiled():
    module, why = W._compiled(W.DIRECTORY)
    if module is None:
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":  # the gate's: a schema change lands with a table read from it
            pytest.fail(why)
        pytest.skip(why)
    module.install(fb)
    return module


def both(compiled, program, size=64):
    """What `program` leaves in either builder: its bytes, or the class and text of what it raised."""
    out = []
    for make in (flatbuffers.Builder, compiled.Builder):
        b = make(size)
        try:
            out.append(bytes(program(b)))
        except Exception as e:  # noqa: BLE001 - compared below
            out.append((type(e), str(e)))
    return out


def random_tables(b, seed):
    r = random.Random(seed)
    b.ForceDefaults(r.random() < .7)
    clips, tracks = [], []
    for i in range(r.randrange(1, 60)):
        file = b.CreateString(r.choice(["scene.py", "", "é∑ glyph", "x" * r.randrange(70)]))
        fb.ProvenanceStart(b)
        if r.random() < .8:
            fb.ProvenanceAddFile(b, file)
        fb.ProvenanceAddLine(b, r.choice([0, 1, r.randrange(1 << 32)]))
        site = fb.ProvenanceEnd(b)
        ref = b.CreateNumpyVector(np.asarray([r.randrange(1 << 32) for _ in range(r.randrange(5))], np.uint32))
        fb.ExprNodeStart(b)
        fb.ExprNodeAddOp(b, r.randrange(9))
        fb.ExprNodeAddValue(b, r.choice([0.0, -0.0, 1.5, float("inf"), 5e-324, r.random()]))
        if r.random() < .5:
            fb.ExprNodeAddArgs(b, ref)
        fb.ExprNodeEnd(b)
        fb.ClipStart(b)
        fb.ClipAddInterval(b, i)
        fb.ClipAddMode(b, r.randrange(2))
        fb.ClipAddProvenance(b, site)
        if r.random() < .3:
            fb.ClipAddRelease(b, r.random() < .5)
        clips.append(fb.ClipEnd(b))
        if r.random() < .2:
            fb.TrackStartClipsVector(b, len(clips))
            for off in reversed(clips):
                b.PrependUOffsetTRelative(off)
            vec = b.EndVector()
            fb.TrackStart(b)
            fb.TrackAddNode(b, np.uint32(i))
            fb.TrackAddClips(b, vec)
            tracks.append(fb.TrackEnd(b))
    fb.CompositionStart(b)
    fb.CompositionAddBackground(b, fb.CreateVec3(b, .1, -0.0, r.random()))
    fb.CompositionAddFrameSize(b, fb.CreateVec2(b, 16, 9))
    b.Finish(fb.CompositionEnd(b), file_identifier=b"PLIR" if r.random() < .5 else None)
    return b.Output()


def test_the_same_calls_leave_the_same_bytes(compiled):
    for seed in range(300):
        want, got = both(compiled, lambda b: random_tables(b, seed), size=[0, 1, 7, 64, 1 << 16][seed % 5])
        assert isinstance(want, bytes), want
        assert got == want, seed


ARRAYS = [np.arange(5).astype(t) for t in ("u1", "i2", "<u4", ">u4", "i8", ">f8", "f4", "f8", "f2", "?")] + [
    np.zeros(0), np.arange(12.).reshape(3, 4)[:, 1], np.arange(9)[::-2], np.arange(4.).reshape(2, 2), np.array(3.), np.float64(3.),
    np.array(["a"]), np.array([1j]), np.array([None])]


@pytest.mark.parametrize("a", ARRAYS, ids=lambda a: f"{type(a).__name__}-{a.dtype}-{a.shape}")
def test_arrays(compiled, a):
    def program(b):
        off = b.CreateNumpyVector(a)
        b.StartObject(1)
        b.PrependUOffsetTRelativeSlot(0, off, 0) if isinstance(b, flatbuffers.Builder) else fb.ProvenanceAddFile(b, off)
        b.Finish(b.EndObject())
        return b.Output()

    want, got = both(compiled, program)
    assert got == want if isinstance(want, bytes) else got[0] is want[0]


VALUES = [0, 1, -1, 2, 127, 128, 255, 256, -129, 32768, 1 << 31, (1 << 32) - 1, 1 << 32, 1 << 63, (1 << 64) - 1, 1 << 64, -(1 << 63),
          -(1 << 63) - 1, True, np.uint8(3), np.int64(-4), np.bool_(True), 0.0, -0.0, 1.5, 1e39, 1e-46, float("inf"), "7", None]
FIELDS = [("ClipAddRelease", "ClipStart"), ("ClipAddMode", "ClipStart"), ("TrackAddProperty", "TrackStart"), ("ClipAddInterval", "ClipStart"),
          ("ResourceEntryAddSize", "ResourceEntryStart"), ("ExprNodeAddValue", "ExprNodeStart"), ("NodeAddParent", "NodeStart"),
          ("IntervalAddMin", "IntervalStart")]


@pytest.mark.parametrize("force", [False, True])
@pytest.mark.parametrize("add,start", FIELDS)
def test_numbers(compiled, add, start, force):
    """A number a field takes is written alike; one it does not take is refused by both (struct.error and TypeError are
    both the Python writer's words for it)."""
    for v in VALUES:
        def program(b):
            b.ForceDefaults(force)
            getattr(fb, start)(b)
            getattr(fb, add)(b, v)
            b.Finish(b.EndObject())
            return b.Output()

        want, got = both(compiled, program)
        assert isinstance(want, bytes) == isinstance(got, bytes), (v, want, got)
        if isinstance(want, bytes):
            assert got == want, v


def test_misuse_is_refused_with_the_same_class(compiled):
    programs = [lambda b: b.EndObject(), lambda b: b.Output(), lambda b: b.PrependUOffsetTRelative(99),
                lambda b: (b.StartObject(1), b.StartObject(1)), lambda b: (b.StartObject(1), b.CreateString("x")),
                lambda b: b.CreateString(3), lambda b: b.CreateByteVector("x"), lambda b: b.CreateString("\ud800"),
                lambda b: (fb.TrackStart(b), fb.TrackAddClips(b, 77)),
                lambda b: (fb.CompositionStart(b), b.PrependUint8(1), fb.CompositionAddBackground(b, 77))]
    for i, p in enumerate(programs):
        want, got = both(compiled, p)
        assert isinstance(want, tuple) and got[0] is want[0], (i, want, got)


def test_a_replaced_function_still_serves_a_python_builder(compiled):
    assert "compiled" in repr(fb.ClipStart) and fb.ClipAddInterval.__name__ == "ClipAddInterval"
    with pytest.raises(TypeError, match="ClipAddInterval"):
        fb.ClipAddInterval(compiled.Builder())


def test_a_scene_of_numbers_that_look_alike(compiled, monkeypatch):
    """Properties of numbers are written once for equal bits (the compiled writer does it itself)."""
    from palladion.core import Path as Shape
    from palladion.core import Scene

    s, nan = Scene(fps=30), float(np.array(0x7FF8000000000123, "u8").view("f8"))
    s.timeline = s.beat(1.)
    values = [0., -0., 0, np.float64(0.), True, nan, float("nan"), np.float32(.1), 1e300]
    for i, x in enumerate(values * 2):
        n = Shape([0, 1], [(0., 0.), (1., 1.)], key=f"n{i}")
        n.translation, n.scale, n.opacity = (x, values[i // 2], 0.), (x, 1., 1.), 0.
        s.add(n)
    wires = []
    for make in (flatbuffers.Builder, compiled.Builder):
        monkeypatch.setattr(W, "_make", make)
        wires.append(s.to_wire())
    assert wires[0] == wires[1]


# ------------------------------------------------------------------ the choice


@pytest.fixture
def unchosen(monkeypatch):
    monkeypatch.setattr(W, "_make", None)
    monkeypatch.setattr(W, "_report", None)
    monkeypatch.delenv("PALLADION_WIRE_WRITER", raising=False)
    return monkeypatch


def test_the_compiled_writer_is_chosen_and_reported(compiled, unchosen):
    assert W.report() is None
    assert isinstance(W.builder(8), compiled.Builder)
    assert W.report() == {"writer": "compiled"}


def test_none_built(unchosen, tmp_path, capfd):
    assert W._choose(tmp_path) is flatbuffers.Builder
    assert W.report()["writer"] == "python" and "no compiled writer at" in W.report()["reason"]
    assert capfd.readouterr() == ("", "")  # the run's report says it; the author's terminal does not


def test_one_built_from_another_schema(compiled, unchosen):
    unchosen.setattr(W, "SCHEMA", hashlib.sha256(Path(fb.__file__).read_bytes() + b"\n").hexdigest())
    assert W._choose() is flatbuffers.Builder
    assert "built from another schema_fb.py" in W.report()["reason"]


def test_a_schema_regenerated_under_a_running_process(compiled, tmp_path):
    """The fields a process writes are the ones it loaded, so the file as it is by its first wire decides nothing."""
    code = f"""
from pathlib import Path
from palladion.ir import builder as W, schema_fb
new = Path({str(tmp_path)!r}) / "schema_fb.py"
new.write_text("# regenerated")
schema_fb.__file__ = str(new)
W._choose()
assert W.report() == {{"writer": "compiled"}}, W.report()
"""
    env = {k: v for k, v in os.environ.items() if k != "PALLADION_WIRE_WRITER"}
    subprocess.run([sys.executable, "-c", code], check=True, env=env)


def test_an_impossible_size(compiled):
    for size in (-1, 2**31 + 1, 2**62):
        with pytest.raises(flatbuffers.builder.BuilderSizeError):
            compiled.Builder(size)


def test_one_that_does_not_load(unchosen, tmp_path):
    import sysconfig

    (tmp_path / (W.NAME + sysconfig.get_config_var("EXT_SUFFIX"))).write_bytes(b"not a library")
    assert W._choose(tmp_path) is flatbuffers.Builder
    assert "does not load" in W.report()["reason"]


def test_the_override(compiled, unchosen, tmp_path):
    unchosen.setenv("PALLADION_WIRE_WRITER", "python")
    assert W._choose() is flatbuffers.Builder and W.report()["reason"] == "PALLADION_WIRE_WRITER=python"
    unchosen.setattr(W, "_make", None)
    unchosen.setenv("PALLADION_WIRE_WRITER", "compiled")
    with pytest.raises(W.WireWriterUnavailable, match="no compiled writer"):
        W._choose(tmp_path)
    unchosen.setenv("PALLADION_WIRE_WRITER", "native")
    with pytest.raises(W.WireWriterUnavailable, match="native"):
        W._choose()


def test_importing_the_sdk_chooses_nothing():
    code = "import palladion, sys; from palladion.ir import builder as W; assert W.report() is None and W.NAME not in sys.modules"
    subprocess.run([sys.executable, "-c", code], check=True)
