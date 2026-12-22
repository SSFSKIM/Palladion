"""The client's side of palladiond's protocol, without a daemon (the daemon's own tests,
which start one, are cpp/daemon/core/tests/py/)."""

import re
import shutil
import struct

import flatbuffers
import pytest

from palladion.client import Math, ProtocolError, Roots, TexParagraph, Text, measure_item, protocol, regen, verify
from palladion.client import wire_fb as w
from palladion.client import DaemonError, build_id_of
from palladion.client.client import _ITEM, _NODE, Item, Structure, SyntaxNode, decode_measure, encode_measure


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
    length, kind = protocol.check_header(frame[:8])
    assert kind == protocol.MESSAGE and length == len(frame) - 8
    return frame[8:]


def test_check_header_refuses_before_the_body():
    assert protocol.check_header(struct.pack("<IB3x", 5, 1)) == (5, 1)
    assert protocol.check_header(struct.pack("<IB3x", 9, 2), (protocol.RESOURCE, 9)) == (9, 2)
    bad = {
        "reserved": struct.pack("<IBBBB", 5, 1, 0, 1, 0),
        "type": struct.pack("<IB3x", 5, 7),
        "oversized message": struct.pack("<IB3x", protocol.MAX_MESSAGE + 1, 1),
        "unannounced resource": struct.pack("<IB3x", 5, 2),
    }
    for why, header in bad.items():
        with pytest.raises(ProtocolError):
            protocol.check_header(header)
    with pytest.raises(ProtocolError):  # a resource of another size than announced
        protocol.check_header(struct.pack("<IB3x", 8, 2), (protocol.RESOURCE, 9))
    with pytest.raises(ProtocolError):  # a message where the announced resource was due
        protocol.check_header(struct.pack("<IB3x", 9, 1), (protocol.RESOURCE, 9))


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


@pytest.mark.parametrize("payload, sizes", [(bytes(protocol.MAX_MESSAGE + 1), []),
                                            (b"", [protocol.MAX_RESOURCE + 1])])
def test_a_submission_over_the_limits_is_refused_before_it_is_encoded(monkeypatch, payload, sizes):
    def no_builder(*_args):
        raise AssertionError("the submission was encoded before its limits were checked")

    monkeypatch.setattr(protocol.flatbuffers, "Builder", no_builder)
    with pytest.raises(ProtocolError, match="over"):
        protocol.submit(1, "test.echo", {}, payload, sizes)


def test_parse_reads_a_result():
    assert protocol.parse(_result(b"xyz")) == protocol.Result(3, w.JobStatus.Failed, "why", b"xyz", (4,))


def _welcome() -> bytes:
    b = flatbuffers.Builder(256)
    jobs = [b.CreateString(n) for n in ("measure", "shutdown")]
    w.WelcomeStartJobsVector(b, len(jobs))
    for j in reversed(jobs):
        b.PrependUOffsetTRelative(j)
    jobs_vec = b.EndVector()
    one = b.CreateString("measure")
    w.WelcomeStartReplayableVector(b, 1)
    b.PrependUOffsetTRelative(one)
    replayable = b.EndVector()
    bid, proto = b.CreateString("a" * 64), b.CreateString("b" * 64)
    w.WelcomeStart(b)
    w.WelcomeAddBuildId(b, bid)
    w.WelcomeAddProtocol(b, proto)
    w.WelcomeAddPid(b, 42)
    w.WelcomeAddJobs(b, jobs_vec)
    w.WelcomeAddReplayable(b, replayable)
    return _body(protocol._message(b, w.Body.Welcome, w.WelcomeEnd(b)))


def test_parse_reads_a_welcome():
    assert protocol.parse(_welcome()) == protocol.Welcome("a" * 64, "b" * 64, 42, ("measure", "shutdown"),
                                                          ("measure",))


def _extent(body: bytes, root: str, identifier: bytes | None) -> int:
    return verify.verify(body, root, verify.daemon_schema(protocol.SCHEMA_DIR), identifier)


@pytest.mark.parametrize("make", [lambda: _result(b"xyz" * 40), _welcome], ids=["result", "welcome"])
def test_every_truncation_of_a_message_is_refused(make):
    body = make()
    end = _extent(body, "Message", protocol.IDENTIFIER)
    assert body[end:] == bytes(len(body) - end), "past the last object only padding"
    protocol.parse(body)
    for cut in range(end):
        with pytest.raises(ProtocolError):
            protocol.parse(body[:cut])
    with pytest.raises(ProtocolError):
        protocol.parse(b"\xff\xff\xff\x7fPLDD" + bytes(16))


def test_a_vector_that_runs_past_the_end_raises():
    body = bytearray(_result(b"xyz"))
    i = body.index(b"xyz") - 4  # the payload's length prefix
    struct.pack_into("<I", body, i, 1 << 20)
    with pytest.raises(ProtocolError, match="runs past the end"):
        protocol.parse(bytes(body))


def test_malformed_structure_is_refused_before_it_is_read():
    good = _result(b"xyz")

    def broken(change) -> bytes:
        body = bytearray(good)
        change(body)
        return bytes(body)

    root = struct.unpack_from("<I", good)[0]
    cases = {
        "a string without its terminator": broken(lambda b: b.__setitem__(good.index(b"why") + 3, ord("!"))),
        "a root offset past the end": broken(lambda b: struct.pack_into("<I", b, 0, len(good) + 4)),
        "a misaligned root table": broken(lambda b: struct.pack_into("<I", b, 0, root + 1)),
        "a vtable before the buffer": broken(lambda b: struct.pack_into("<i", b, root, root + 64)),
        "an unknown union type": broken(lambda b: b.__setitem__(_union_type_at(good), 77)),
        "a backward offset": broken(lambda b: struct.pack_into("<I", b, _message_field_at(good), 0xFFFFFFF0)),
        "an offset to itself": broken(lambda b: struct.pack_into("<I", b, _message_field_at(good), 0)),
    }
    for what, body in cases.items():
        with pytest.raises(ProtocolError):
            protocol.parse(body)
            pytest.fail(f"{what} was read")


def _message_field_at(body: bytes) -> int:
    """The position of the Result's `message` offset."""
    t = w.Message.GetRootAs(body, 0).Body()
    return t.Pos + t.Offset(8)


def _union_type_at(body: bytes) -> int:
    """The position of the Message's body_type byte."""
    m = w.Message.GetRootAs(body, 0)
    return m._tab.Pos + m._tab.Offset(4)


def test_parse_refuses_a_foreign_identifier():
    body = bytearray(_result(b""))
    body[4:8] = b"XXXX"
    with pytest.raises(ProtocolError):
        protocol.parse(bytes(body))


def test_measure_request_encodes_math_and_text():
    payload = encode_measure([Math(r"\frac{a}{b}"), Text("Hi", font="Palladion Text", weight=700, italic=True,
                                                          wrap_width=12.5)])
    r = w.MeasureRequest.GetRootAs(payload, 0)
    assert r.ItemsLength() == 2
    a, b = r.Items(0), r.Items(1)
    assert (a.Kind(), a.Source()) == (w.MeasureKind.Math, rb"\frac{a}{b}")
    assert (b.Kind(), b.Source(), b.Font(), b.Weight(), b.Italic(), b.WrapWidth()) == \
        (w.MeasureKind.Text, b"Hi", b"Palladion Text", 700, True, 12.5)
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
    payload = bytes(b.Output())
    end = _extent(payload, "MeasureReply", None)
    for cut in range(end):
        with pytest.raises(ProtocolError):
            decode_measure(payload[:cut])
    with pytest.raises(ProtocolError):
        decode_measure(struct.pack("<I", 1 << 30) + bytes(8))


def test_the_verifier_reads_every_table_of_the_schema():
    text = "".join((protocol.SCHEMA_DIR / f).read_text() for f in ("daemon.fbs", "measure.fbs"))
    schema = verify.daemon_schema(protocol.SCHEMA_DIR)
    import re
    assert sorted(schema.tables) == sorted(re.findall(r"^table (\w+)", text, re.M))
    assert schema.structs == {"Ink": (16, 4), "SyntaxNode": (16, 4), "MeasuredItem": (76, 4),
                              "MeasuredBox": (56, 8), "LayoutInk": (40, 8)}
    assert [f for f, _t in schema.tables["Result"]] == ["request", "status", "message", "payload", "resources"]


def test_roots_must_be_absolute(tmp_path, monkeypatch):
    monkeypatch.delenv("PALLADION_CACHE_DIR", raising=False)
    roots = Roots.for_project(tmp_path)
    assert roots.wire() == {"project": str(tmp_path.resolve()), "cache": str(tmp_path.resolve() / ".palladion-cache")}
    monkeypatch.setenv("PALLADION_CACHE_DIR", str(tmp_path / "elsewhere"))
    assert Roots.for_project(tmp_path).cache == (tmp_path / "elsewhere").resolve()
    with pytest.raises(ValueError):
        Roots(cache="relative/cache").wire()


def test_the_schema_parser_fails_closed():
    for text in ('table T { a: int (required); }', 'table T { a: [B]; } union B { T }', 'rpc_service S { f(T):T; }',
                 'table T { a: Unknown; }', 'attribute "x";', 'enum E : float { A }'):
        with pytest.raises(verify.VerifyError):
            verify.parse_schema(text)


def test_scalar_vector_elements_must_be_aligned():
    schema = verify.parse_schema("table T { v: [ulong]; }")

    def buffer(vector_at: int) -> bytes:
        b = bytearray(vector_at + 12)
        struct.pack_into("<I", b, 0, 12)            # the root table at 12
        struct.pack_into("<HHH", b, 4, 6, 8, 4)     # its vtable at 4: field v at +4
        struct.pack_into("<i", b, 12, 8)            # the table's vtable offset
        struct.pack_into("<I", b, 16, vector_at - 16)
        struct.pack_into("<IQ", b, vector_at, 1, 7)  # length 1, then the element
        return bytes(b)

    verify.verify(buffer(20), "T", schema)
    with pytest.raises(verify.VerifyError, match="misaligned"):
        verify.verify(buffer(24), "T", schema)


def test_a_body_with_no_union_type_is_refused():
    b = flatbuffers.Builder(64)
    w.StartedStart(b)
    w.StartedAddRequest(b, 1)
    body = bytearray(_body(protocol._message(b, w.Body.Started, w.StartedEnd(b))))
    body[_union_type_at(bytes(body))] = 0  # NONE, with the body slot still set ...
    t = w.Message.GetRootAs(bytes(body), 0)._tab
    vtable = t.Pos - struct.unpack_from("<i", body, t.Pos)[0]
    struct.pack_into("<H", body, vtable + 4 + 2, 0x7FF0)  # ... at a field offset far past the table
    with pytest.raises(ProtocolError):
        protocol.parse(bytes(body))


@pytest.mark.parametrize("body, how, text", [("kill -KILL $$", "killed by signal 9 (SIGKILL)", ""),
                                              ("echo broken >&2; exit 3", "exit status 3", "broken"),
                                              ("echo not-an-id", "exit status 0, no build id", "not-an-id")])
def test_a_failed_build_id_says_how_the_binary_ended(tmp_path, body, how, text):
    exe = tmp_path / "palladiond"
    exe.write_text(f"#!/bin/sh\n{body}\n")
    exe.chmod(0o755)
    with pytest.raises(DaemonError) as e:
        build_id_of(exe)
    assert str(e.value) == f"{exe} --print-build-id failed ({how})" + (f": {text}" if text else "")


# ------------------------------------------------------------------- structure (K3.g)

NONE = 0xFFFFFFFF


def _structured_reply(nodes, items, kinds=("Root", "Char")) -> bytes:
    """A MeasureReply of one successful result whose structure holds `nodes` (parent,
    start, end, kind) and `items` (node, start, end, x, y, rule, rectangle, inked, ink, signature,
    and optionally line: none when left out)."""
    b = flatbuffers.Builder(256)
    names = [b.CreateString(k) for k in kinds]
    w.MeasureStructureStartKindsVector(b, len(names))
    for o in reversed(names):
        b.PrependUOffsetTRelative(o)
    kinds_off = b.EndVector()
    w.MeasureStructureStartNodesVector(b, len(nodes))
    for n in reversed(nodes):
        w.CreateSyntaxNode(b, *n)
    nodes_off = b.EndVector()
    w.MeasureStructureStartItemsVector(b, len(items))
    for node, start, end, x, y, rule, rectangle, inked, ink, sig, *line in reversed(items):
        w.CreateMeasuredItem(b, node, start, end, x, y, rule, rectangle, inked, *ink, list(sig), *(line or [NONE]))
    items_off = b.EndVector()
    w.MeasureStructureStart(b)
    w.MeasureStructureAddKinds(b, kinds_off)
    w.MeasureStructureAddNodes(b, nodes_off)
    w.MeasureStructureAddItems(b, items_off)
    st = w.MeasureStructureEnd(b)
    w.MeasureResultStart(b)
    w.MeasureResultAddWidth(b, 1.0)
    w.MeasureResultAddStructure(b, st)
    one = w.MeasureResultEnd(b)
    w.MeasureReplyStartResultsVector(b, 1)
    b.PrependUOffsetTRelative(one)
    results = b.EndVector()
    w.MeasureReplyStart(b)
    w.MeasureReplyAddResults(b, results)
    b.Finish(w.MeasureReplyEnd(b))
    return bytes(b.Output())


def test_a_measure_request_asks_for_structure_only_when_flagged():
    plain = encode_measure([Math("x"), Text("y")])
    # Without the flag the request is the bytes it was before the flag existed: no field.
    for i in range(2):
        assert w.MeasureRequest.GetRootAs(plain, 0).Items(i)._tab.Offset(16) == 0
    assert encode_measure([Math("x", structure=False), Text("y", structure=False)]) == plain
    flagged = w.MeasureRequest.GetRootAs(encode_measure([Math("x", structure=True), Text("y", structure=True)]), 0)
    assert flagged.Items(0).Structure() and flagged.Items(1).Structure()


def test_a_tex_paragraph_request_carries_its_source_environment_and_markers():
    source = "o\u00ef f i"  # markers are byte offsets in its UTF-8
    item = w.MeasureRequest.GetRootAs(encode_measure([TexParagraph(source, "minipage}{4cm", (0, 4, 6, 7))]), 0).Items(0)
    assert item.Kind() == w.MeasureKind.TexParagraph == 3
    assert (item.Source().decode(), item.Environment().decode()) == (source, "minipage}{4cm")
    assert [item.Markers(k) for k in range(item.MarkersLength())] == [0, 4, 6, 7]
    assert not item.Structure()
    # "" (Manim's tex_environment=None) and no markers write no field: the reader's defaults.
    bare = w.MeasureRequest.GetRootAs(encode_measure([TexParagraph("x", "", (), structure=True)]), 0).Items(0)
    assert (bare.Environment(), bare.MarkersLength(), bare.Structure()) == (None, 0, True)
    # The other kinds write neither field.
    for other in (Math("x"), Text("y")):
        it = w.MeasureRequest.GetRootAs(encode_measure([other]), 0).Items(0)
        assert (it.Environment(), it.MarkersLength()) == (None, 0)
    with pytest.raises(ValueError):
        encode_measure([TexParagraph("x", "center", (-1,))])


def test_a_typeset_request_of_kind_tex_asks_as_a_tex_paragraph():
    from palladion.mobject.typeset import TypesetRequest
    req = TypesetRequest("tex", "fi", environment="center", markers=(1,))
    assert measure_item(req, structure=True) == TexParagraph("fi", "center", (1,), structure=True)
    assert measure_item(TypesetRequest("math", "fi")) == Math("fi")
    with pytest.raises(ValueError):
        measure_item(TypesetRequest("layout", "x"))


def test_the_client_reads_structs_as_the_schema_lays_them_out():
    schema = verify.daemon_schema(protocol.SCHEMA_DIR)
    assert (_NODE.size, _ITEM.size) == (schema.structs["SyntaxNode"][0], schema.structs["MeasuredItem"][0])


def test_a_structure_decodes_as_the_wire_holds_it():
    sig = bytes(range(32))
    reply = _structured_reply(
        [(NONE, 0, 5, 0), (0, 0, 1, 1), (0, NONE, NONE, 1)],
        [(1, 0, 1, 0.5, -0.25, False, False, True, (0.125, -0.5, 0.75, 0.625), sig),
         (NONE, NONE, NONE, 1.0, 0.0, True, True, False, (0.0, 0.0, 0.0, 0.0), bytes(32)),
         (1, 0, 1, 0.0, 0.0, False, True, True, (0.0, 0.0, 1.0, 1.0), sig, 3)])
    [m] = decode_measure(reply)
    assert m.structure == Structure(
        (SyntaxNode(None, (0, 5), "Root"), SyntaxNode(0, (0, 1), "Char"), SyntaxNode(0, None, "Char")),
        (Item(1, (0, 1), (0.5, -0.25), (0.125, -0.5, 0.75, 0.625), False, sig, False),
         Item(None, None, (1.0, 0.0), None, True, bytes(32), True),
         # each flag is read from its own byte (rule, rectangle, inked); a paragraph's item, its line
         Item(1, (0, 1), (0.0, 0.0), (0.0, 0.0, 1.0, 1.0), False, sig, True, 3)))
    # A float goes through as the wire's float32: nothing is rounded again.
    [m] = decode_measure(_structured_reply([], [(NONE, 0, 1, 0.1, 0.0, False, False, False, (0.0,) * 4, bytes(32))]))
    assert m.structure.items[0].origin[0] == struct.unpack("<f", struct.pack("<f", 0.1))[0]
    # A result without the field has no structure.
    assert decode_measure(_result_reply_without_structure())[0].structure is None


def _result_reply_without_structure() -> bytes:
    b = flatbuffers.Builder(64)
    w.MeasureResultStart(b)
    one = w.MeasureResultEnd(b)
    w.MeasureReplyStartResultsVector(b, 1)
    b.PrependUOffsetTRelative(one)
    results = b.EndVector()
    w.MeasureReplyStart(b)
    w.MeasureReplyAddResults(b, results)
    b.Finish(w.MeasureReplyEnd(b))
    return bytes(b.Output())


@pytest.mark.parametrize("nodes, items, says", [
    ([(NONE, 0, 1, 7)], [], "names kind 7"),
    ([(NONE, NONE, 1, 0)], [], "unknown at one end only"),
    ([], [(NONE, 0, NONE, 0.0, 0.0, False, False, False, (0.0,) * 4, bytes(32))], "unknown at one end only"),
    ([(0, 0, 1, 0)], [], "node 0 does not name an earlier node"),
    ([(NONE, 0, 1, 0), (1, 0, 1, 0)], [], "node 1 does not name an earlier node"),
    ([(NONE, 0, 1, 0)], [(1, 0, 1, 0.0, 0.0, False, False, False, (0.0,) * 4, bytes(32))], "names syntax node 1 of 1"),
])
def test_a_structure_the_daemon_never_writes_is_refused(nodes, items, says):
    with pytest.raises(ProtocolError, match=says):
        decode_measure(_structured_reply(nodes, items))


def test_kind_names_that_share_their_bytes_are_refused_before_they_are_copied():
    b = flatbuffers.Builder(64)
    name = b.CreateString("x" * 64)
    w.MeasureStructureStartKindsVector(b, 1000)
    for _ in range(1000):
        b.PrependUOffsetTRelative(name)
    kinds = b.EndVector()
    w.MeasureStructureStart(b)
    w.MeasureStructureAddKinds(b, kinds)
    st = w.MeasureStructureEnd(b)
    w.MeasureResultStart(b)
    w.MeasureResultAddStructure(b, st)
    one = w.MeasureResultEnd(b)
    w.MeasureReplyStartResultsVector(b, 1)
    b.PrependUOffsetTRelative(one)
    results = b.EndVector()
    w.MeasureReplyStart(b)
    w.MeasureReplyAddResults(b, results)
    b.Finish(w.MeasureReplyEnd(b))
    with pytest.raises(ProtocolError, match="share their bytes"):
        decode_measure(bytes(b.Output()))


def test_every_truncation_of_a_structured_reply_is_refused():
    payload = _structured_reply([(NONE, 0, 1, 0)], [(0, 0, 1, 0.0, 0.0, False, False, True, (0.0, 0.0, 1.0, 1.0), bytes(32))])
    end = _extent(payload, "MeasureReply", None)
    for cut in range(end):
        with pytest.raises(ProtocolError):
            decode_measure(payload[:cut])


def test_the_verifier_knows_fixed_arrays_in_structs_only():
    schema = verify.parse_schema("struct S { a: uint; b: [ubyte:3]; c: [uint:2]; }")
    assert schema.structs["S"] == (16, 4)  # 4, then 3 bytes, padded to 8, then 8
    for bad in ("table T { a: [ubyte:3]; }", "struct S { a: [S:2]; }", "struct S { a: [ubyte:0]; }",
                "struct S { a: [ubyte]; }"):
        with pytest.raises(verify.VerifyError):
            verify.parse_schema(bad)
