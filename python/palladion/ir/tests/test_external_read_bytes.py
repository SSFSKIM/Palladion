"""A StepClip with external reads has one encoding (C3 AD13, package.fbs ExternalRead): the
Python builder's bytes equal the C++ object API's (cpp/eval/tests/external_step_test.cpp,
`kStepClipWithReads`), so the three padding bytes of each ExternalRead are zero in both, which
compares bytes by value rather than assuming it."""

from __future__ import annotations

import flatbuffers

from palladion.ir import schema_fb as fb

# The C++ test's golden: StepClip{order 7, source Marked, reads [(3, Shown), (5, ShownBefore)]}.
GOLDEN = bytes.fromhex(
    "100000000c0010000000080007000c000c0000000000000207000000040000000200000003000000020000000500000003000000"
)


def test_a_step_clip_with_reads_is_the_cpp_builders_bytes():
    b = flatbuffers.Builder(0)
    fb.StepClipStartReadsVector(b, 2)
    for read, state in reversed([(3, fb.ReadState.Shown), (5, fb.ReadState.ShownBefore)]):
        fb.CreateExternalRead(b, read, state)
    reads = b.EndVector()
    # The fields in the order the C++ generated CreateStepClip adds them: largest first.
    fb.StepClipStart(b)
    fb.StepClipAddReads(b, reads)
    fb.StepClipAddOrder(b, 7)
    fb.StepClipAddSource(b, fb.StepSource.Marked)
    b.Finish(fb.StepClipEnd(b))
    out = bytes(b.Output())
    assert out == GOLDEN, out.hex()
    # Each ExternalRead is (read u32, state u8, three zero bytes) in the vector.
    clip = fb.StepClip.GetRootAs(out, 0)
    assert clip.ReadsLength() == 2
    start = clip._tab.Vector(clip._tab.Offset(10))
    for i in range(2):
        assert out[start + 8 * i + 5 : start + 8 * i + 8] == b"\0\0\0"
