"""The client's side of palladiond's protocol, without a daemon (the daemon's own tests,
which start one, are cpp/daemon/core/tests/py/)."""

import shutil
import struct

import flatbuffers
import pytest

from palladion.client import Math, ProtocolError, Roots, Text, protocol, regen
from palladion.client import wire_fb as w
from palladion.client.client import decode_measure, encode_measure


def test_generated_module_matches_the_schema():
    flatc = shutil.which("flatc")
    assert flatc, "flatc is on PATH inside tools/env"
    assert regen.generate(flatc) == regen.TARGET.read_text(), \
        "python/palladion/client/wire_fb.py is stale: run python3 python/palladion/client/regen.py"


def test_frame_header_layout():
    assert protocol.frame(protocol.MESSAGE, b"abc") == b"\x03\x00\x00\x00\x01\x00\x00\x00abc"
    assert protocol.frame(protocol.RESOURCE, b"") == b"\x00\x00\x00\x00\x02\x00\x00\x00"
    with pytest.raises(ProtocolError):
        protocol.frame(protocol.MESSAGE, bytes(protocol.MAX_MESSAGE + 1))


def _body(frame: bytes) -> bytes:
    length, kind = protocol.HEADER.unpack_from(frame)
    assert kind == protocol.MESSAGE and length == len(frame) - 8
    return frame[8:]


def test_submit_carries_roots_payload_and_resource_sizes():
    frame = protocol.submit(7, "measure", {"cache": "/c", "project": "/p"}, b"\x00\x01\x02", [5, 0, 9])
    body = _body(frame)
    assert body[4:8] == b"PLDD"
    m = w.Message.GetRootAs(body, 0)
    assert m.BodyType() == w.Body.Submit
    s = w.Submit()
    s.Init(m.Body().Bytes, m.Body().Pos)
    assert (s.Request(), s.Job()) == (7, b"measure")
    assert (s.Roots().Cache(), s.Roots().Project(), s.Roots().Blobs()) == (b"/c", b"/p", None)
    assert protocol._ubytes(s._tab, 10) == b"\x00\x01\x02"
    assert [s.Resources(i) for i in range(s.ResourcesLength())] == [5, 0, 9]


def _result(payload: bytes) -> bytes:
    b = flatbuffers.Builder(64)
    msg, pay = b.CreateString("why"), b.CreateByteVector(payload)
    w.ResultStartResourcesVector(b, 1)
    b.PrependUint64(4)
    res = b.EndVector()
    w.ResultStart(b)
    w.ResultAddRequest(b, 3)
    w.ResultAddStatus(b, w.JobStatus.Failed)
    w.ResultAddMessage(b, msg)
    w.ResultAddPayload(b, pay)
    w.ResultAddResources(b, res)
    return _body(protocol._message(b, w.Body.Result, w.ResultEnd(b)))


def test_parse_reads_a_result():
    assert protocol.parse(_result(b"xyz")) == protocol.Result(3, w.JobStatus.Failed, "why", b"xyz", (4,))


@pytest.mark.parametrize("cut", [0, 4, 8, 12, 20])
def test_parse_turns_unreadable_bytes_into_protocol_errors(cut):
    body = _result(b"xyz")
    with pytest.raises(ProtocolError):
        protocol.parse(body[:cut])
    with pytest.raises(ProtocolError):
        protocol.parse(b"\xff\xff\xff\x7fPLDD" + bytes(16))


def test_parse_refuses_a_foreign_identifier():
    body = bytearray(_result(b""))
    body[4:8] = b"XXXX"
    with pytest.raises(ProtocolError):
        protocol.parse(bytes(body))


def test_measure_request_encodes_math_and_text():
    payload = encode_measure([Math(r"\frac{a}{b}"), Text("Hi", font="Latin Modern Roman", weight=700, italic=True,
                                                          wrap_width=12.5)])
    r = w.MeasureRequest.GetRootAs(payload, 0)
    assert r.ItemsLength() == 2
    a, b = r.Items(0), r.Items(1)
    assert (a.Kind(), a.Source()) == (w.MeasureKind.Math, rb"\frac{a}{b}")
    assert (b.Kind(), b.Source(), b.Font(), b.Weight(), b.Italic(), b.WrapWidth()) == \
        (w.MeasureKind.Text, b"Hi", b"Latin Modern Roman", 700, True, 12.5)
    with pytest.raises(TypeError):
        encode_measure(["x^2"])


def test_measure_reply_decodes_and_rejects_garbage():
    b = flatbuffers.Builder(64)
    msg = b.CreateString("")
    w.MeasureResultStart(b)
    w.MeasureResultAddStatus(b, 0)
    w.MeasureResultAddMessage(b, msg)
    w.MeasureResultAddWidth(b, 1.5)
    w.MeasureResultAddHeight(b, 0.5)
    w.MeasureResultAddDepth(b, 0.25)
    w.MeasureResultAddInk(b, w.CreateInk(b, 0.0, -0.25, 1.5, 0.5))
    one = w.MeasureResultEnd(b)
    w.MeasureReplyStartResultsVector(b, 1)
    b.PrependUOffsetTRelative(one)
    results = b.EndVector()
    w.MeasureReplyStart(b)
    w.MeasureReplyAddResults(b, results)
    b.Finish(w.MeasureReplyEnd(b))
    [m] = decode_measure(bytes(b.Output()))
    assert m.ok and (m.width, m.height, m.depth, m.ink) == (1.5, 0.5, 0.25, (0.0, -0.25, 1.5, 0.5))
    with pytest.raises(ProtocolError):
        decode_measure(struct.pack("<I", 1 << 30) + bytes(8))


def test_roots_must_be_absolute(tmp_path, monkeypatch):
    monkeypatch.delenv("PALLADION_CACHE_DIR", raising=False)
    roots = Roots.for_project(tmp_path)
    assert roots.wire() == {"project": str(tmp_path.resolve()), "cache": str(tmp_path.resolve() / ".palladion-cache")}
    monkeypatch.setenv("PALLADION_CACHE_DIR", str(tmp_path / "elsewhere"))
    assert Roots.for_project(tmp_path).cache == (tmp_path / "elsewhere").resolve()
    with pytest.raises(ValueError):
        Roots(cache="relative/cache").wire()
