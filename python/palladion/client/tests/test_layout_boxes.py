"""The layout answer is a complete, ordered vector; never read a partial reply."""

import json
import math

import flatbuffers
import pytest

from palladion.client import ProtocolError, protocol, wire_fb as w


def packet(boxes, diagnostics=(), inks=()):
    b = flatbuffers.Builder(0)
    messages = [b.CreateString(json.dumps(d)) for d in diagnostics]
    w.LayoutReplyStartDiagnosticsVector(b, len(messages))
    for m in reversed(messages):
        b.PrependUOffsetTRelative(m)
    ds = b.EndVector()
    w.LayoutReplyStartBoxesVector(b, len(boxes))
    for box in reversed(boxes):
        w.CreateMeasuredBox(b, *box)
    data = b.EndVector()
    w.LayoutReplyStartTextInkVector(b, len(inks))
    for ink in reversed(inks):
        w.CreateLayoutInk(b, *ink)
    text = b.EndVector()
    w.LayoutReplyStart(b)
    w.LayoutReplyAddTextInk(b, text)
    w.LayoutReplyAddBoxes(b, data)
    w.LayoutReplyAddDiagnostics(b, ds)
    b.Finish(w.LayoutReplyEnd(b))
    return bytes(b.Output())


ROOT = (-2., -1., 2., 1., 0., 0., -1.)
CHILD = (-2., -1., .123456789012345, .75, -.25, .5, .3)


def test_request_indices_and_parent_local_values_survive_round_trip():
    from palladion.client.layout import decode, encode

    buf = encode((1, 5, 2))
    protocol.verified(buf, "LayoutRequest")
    req = w.LayoutRequest.GetRootAs(buf)
    assert [req.Nodes(i) for i in range(req.NodesLength())] == [1, 5, 2]
    boxes, inks, errors = decode(packet([ROOT, CHILD]), (1, 5))
    assert tuple(boxes) == (ROOT, CHILD) and not inks and not errors


@pytest.mark.parametrize("data", [
    b"", packet([ROOT]), packet([ROOT, CHILD])[:-1],
    packet([ROOT, (*CHILD[:-1], math.nan)]),
    packet([ROOT, (1., -1., 0., 1., 0., 0., 0.)]),
    packet([ROOT, CHILD], [{"severity": "error", "code": "TYPESET_GLYPH", "message": "bad"}]),
])
def test_no_partial_or_corrupt_result_is_accepted(data):
    from palladion.client.layout import decode

    with pytest.raises(ProtocolError):
        decode(data, (1, 5))


def test_reflow_ink_is_local_and_identified_by_wire_node_not_vector_order():
    from palladion.client.layout import decode

    ink = (-.2, -.3, 1., .5)
    _, placed, _ = decode(packet([ROOT, CHILD, CHILD], inks=[(9, *ink)]), (1, 5, 9))
    assert placed == {2: ink}
    for invalid in [[(1, *ink)], [(3, *ink)], [(5, *ink)] * 2, [(9, -.2, -.3, math.inf, .5)],
                    [(9, -.2, .6, 1., .5)]]:
        with pytest.raises(ProtocolError, match="text ink"):
            decode(packet([ROOT, CHILD, CHILD], inks=invalid), (1, 5, 9))
