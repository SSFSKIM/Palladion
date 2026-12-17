"""One script of builder turns for the session, the stage and pld-eval-query."""
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

from palladion.animation.selector import base, capture, end, read_record, sample, selector
from palladion.client import protocol
from palladion.ir.schema_fb import PropertyId as P, ReadChannel as C


# A frame emitted by protocol.turn before Query had a selector field.
assert protocol.turn(5, 3, 7, b"", (1, b"123456789012345", "capture")).hex() == (
    "900000000100000014000000504c44440000000008000a00090004000800000014000000000b0e0024001c0014000c"
    "00080004000e000000200000002c000000070000000000000003000000000000000500000000000000000000000000"
    "0a0010000c00080004000a0000000c00000014000000010000000700000063617074757265000f000000313233343536"
    "37383930313233343500")
wire_rows, tool_rows, wanted = [], [], []


def case(group, k, read, expected, cut=None, state="selected"):
    frame = protocol.turn(5, 3, 7, b"", (0, read, state), selector=cut)
    want = expected if isinstance(expected, str) else struct.pack(">d", expected).hex()
    wire_rows.append(f"{group} {k} {frame.hex()} {want}\n")
    suffix = "" if cut is None else " " + (cut.hex() or "-")
    tool_rows.append(f"{group * 10 + k} {k} {read.hex()} {state}{suffix}\n")
    wanted.append(want)


def tracker(node):
    return read_record(node, C.Property, P.Value, 0)


proxy = tracker(3)
a, b = (0, 0), (1, 0)
first, second = selector([a]), selector([b])
mixed_inputs = [sample(0, 0, 1), sample(1, 0, 0)]
ab = selector(bindings=mixed_inputs)
ba = selector(bindings=[sample(0, 0, 0), sample(1, 0, 1)])
ae = selector(bindings=[end(0, 0), sample(1, 0, 1)])
be = selector(bindings=[sample(0, 0, 1), end(1, 0)])
both = selector(bindings=[end(0, 0), end(1, 0)])
for group, rows in enumerate((
        [(0, first, 4), (0, second, 5), (1, ab, 5.5), (1, ba, 5), (2, ae, 5), (2, be, 5.5), (2, both, 6)],
        [(0, second, 5), (0, first, 4), (1, ba, 5), (1, ab, 5.5), (2, be, 5.5), (2, ae, 5), (2, both, 6)])):
    for k, cut, value in rows:
        case(group, k, proxy, value, cut)

for state, expected in (("left", 3), ("capture", 3), ("shown", 6)):
    case(2, 0, proxy, expected, state=state)
case(2, 1, proxy, 6, state="shown_before")
case(3, 0, proxy, 4, first)
case(3, 0, proxy, "STEP_REPLY_INVALID", first)
case(4, 0, proxy, 3, state="capture")
case(4, 0, proxy, "STEP_REPLY_INVALID", state="capture")
case(5, 0, proxy, 4, selector(bindings=[capture(0, 0, [a]), capture(1, None)]))
case(5, 0, tracker(4), -0.0, first)
for i, (k, cut) in enumerate((
        (0, b"\1" + first[1:]), (0, first[:-1]), (0, first + b"\0"),
        (0, struct.pack("<B6I", 2, 2, 1, 0, 0, 0, 0)), (0, struct.pack("<B6I", 2, 2, 0, 0, 0, 0, 0)),
        (0, selector([(99, 0)])), (1, first), (1, selector(bindings=[sample(0, 0, 0)])),
        (1, selector(bindings=[*mixed_inputs, base(3)])),
        (0, ab), (1, ae), (2, selector(bindings=[sample(0, 99, 0), end(1, 0)])),
        (0, selector(bindings=[capture(0, 0), base(1)])),
        (1, ab[:9] + ab[26:] + ab[9:26]), (0, b""), (1, ab[:26] + ab[9:26]))):
    case(10 + i, k, proxy, "BAKE_ANIMATED_READ", cut)
case(30, 2, tracker(5), "BAKE_ANIMATED_READ", selector(bindings=[end(2, 0)]))
case(31, 0, tracker(6), "BAKE_ANIMATED_READ", selector([(3, 0), (4, 0)]))
case(32, 0, tracker(6), 7, selector([(3, 0)]))

# Property, world (also framed), and both box channels; the box's translation
# has an additive start beside its absolute one.
for channel, prop, component, frame, expected in (
        (C.Property, P.Translation, 0, 0xffffffff, 3), (C.World, 0, 12, 0xffffffff, 3),
        (C.World, 0, 12, 0, 3), (C.AnchorBox, 0, 0, 0, 2), (C.PointsBox, 0, 3, 0xffffffff, 4)):
    case(33, 0, read_record(8, channel, prop, component, frame), expected, selector([(5, 0), (5, 1)]))
box = read_record(8, C.PointsBox, 0, 3)
for group, cuts in enumerate(([(False, 2), (True, 3)], [(True, 3), (False, 2)]), 34):
    for include_a, expected in cuts:
        case(group, 0, box, expected, selector([(7, 0)] + ([a] if include_a else [])))
    case(group, 0, box, 5, state="shown")
for i, read in enumerate((proxy[:14], proxy + b"x", struct.pack(">IBHII", 3, C.Property, P.Value, 0, 0xffffffff),
                          read_record(3, C.World, P.Value, 0), read_record(3, 255, 0, 0),
                          read_record(3, C.Property, 65535, 0))):
    case(40 + i, 0, read, "STEP_READ_INVALID", selector())
# A restore at the boundary is not a write before the boundary.
for i, producer in enumerate((sample(0, 0, 1), end(0, 0))):
    case(50 + i, 3, tracker(1), 1.5 if i == 0 else 2, selector(bindings=[producer]))
    case(50 + i, 4, tracker(1), "BAKE_ANIMATED_READ", selector(bindings=[producer]))

for i, state in enumerate(("capture", "shown", "left", "shown_before")):
    case(60 + i, 1, proxy, "BAKE_ANIMATED_READ", first, state)
    case(70 + i, 1, proxy, "BAKE_ANIMATED_READ", b"", state)
case(80, 0, proxy, "BAKE_ANIMATED_READ")
case(81, 0, proxy, "BAKE_ANIMATED_READ", selector())
# Identical values, distinct identities in one call, even with every start admitted.
all_starts = [(i, 0) for i in range(10)] + [(5, 1)]
case(82, 0, proxy, 6, state="shown")
case(82, 0, proxy, 6, selector(all_starts))
case(82, 0, proxy, 6, selector([a, b], [base(0), base(1)]))
case(83, 1, tracker(10), 6, selector(bindings=[sample(8, 0, 0)]))
case(83, 1, tracker(11), 5.6, ab)
case(84, 1, tracker(11), "BAKE_ANIMATED_READ", selector(bindings=[base(0)]))
case(85, 1, tracker(12), 2, selector(bindings=[sample(0, 0, 0)]))
case(86, 0, read_record(13, C.Property, P.Opacity), 1, selector([a, (9, 0)]))
case(87, 2, tracker(2), 2, selector(bindings=[end(1, 0)]))
case(87, 3, tracker(2), "BAKE_ANIMATED_READ", selector(bindings=[end(1, 0)]))

# One track ledger serves property, placement, and point expressions.
for channel, component, expected in ((C.World, 12, 5.5), (C.AnchorBox, 0, 5.5),
                                     (C.PointsBox, 3, 7), (C.PointsBox, 4, 2)):
    case(88, 1, read_record(13, channel, 0, component), expected, ab)
case(89, 1, read_record(13, C.World, 0, 12), "BAKE_ANIMATED_READ", selector(bindings=[sample(0, 0, 0)]))


def recorded(track, clip, frame, starts=(), bindings=()):
    encoded = capture(track, clip, starts, frame=frame, bindings=bindings)
    assert encoded == (track, struct.pack("<BIQ", 4, clip, frame) + selector(starts, bindings)[1:])
    return encoded


# Track 8's expression is proxy + time. Its input time is its own frame.
past = recorded(8, 0, 0, [a, (8, 0)])
case(90, 1, tracker(10), 4, selector(bindings=[past]))
case(91, 2, tracker(10), 4, selector(bindings=[recorded(8, 0, 0, [(8, 0), a])]))
assert wire_rows[-2].split()[2] == wire_rows[-1].split()[2]
assert recorded(8, 0, 1, [a, b], mixed_inputs) == recorded(8, 0, 1, [b, a], mixed_inputs[::-1])
case(93, 2, tracker(10), 5.6, selector(bindings=[recorded(8, 0, 1, bindings=mixed_inputs)]))
case(94, 2, tracker(10), 5.6, selector(bindings=[
    recorded(8, 0, 1, bindings=[base(0), recorded(1, 0, 0, [b])])]))
case(95, 2, proxy, 5, ae)
case(96, 1, tracker(1), 1.5, selector(bindings=[recorded(0, 0, 1)]))
case(97, 1, tracker(1), "BAKE_ANIMATED_READ", selector(bindings=[recorded(0, 0, 2)]))
case(98, 2, tracker(2), 2, selector(bindings=[recorded(1, 0, 0, [b])]))
case(98, 3, tracker(2), "BAKE_ANIMATED_READ", selector(bindings=[recorded(1, 0, 0, [b])]))
nested = base(1)
for _ in range(40):
    nested = recorded(1, 0, 0, bindings=[nested])
case(99, 1, proxy, "BAKE_ANIMATED_READ", selector(bindings=[base(0), nested]))


def bad_recorded(frame, inner):
    return selector(bindings=[(8, struct.pack("<BIQ", 4, 0, frame) + inner)])


case(100, 1, tracker(10), "BAKE_ANIMATED_READ", bad_recorded(0, struct.pack("<6I", 2, 1, 0, 0, 0, 0)))
case(101, 2, tracker(10), "BAKE_ANIMATED_READ", bad_recorded(1, ab[1:9] + ab[26:] + ab[9:26]))
case(102, 2, tracker(10), "BAKE_ANIMATED_READ", selector(bindings=[recorded(8, 0, 1, bindings=mixed_inputs[:1])]))

# The framed box wants the point expression, not the placement. An
# unrelated declaration and a new translation tween change neither.
self_box = read_record(13, C.PointsBox, 0, 3, 13)
case(103, 1, self_box, 1.5, ab)
# Warp captured a's start at 0 while the live translation is now 3.
captured_a = recorded(0, 0, 0, [a])
case(104, 0, box, 4, selector(bindings=[capture(5, 0, [(5, 0), (5, 1)]), capture(7)]))
case(104, 1, box, 6, selector(bindings=[captured_a, base(5), base(7)]))
case(105, 1, box, "BAKE_ANIMATED_READ", selector(bindings=[base(5), base(7)]))
case(106, 1, box, "BAKE_ANIMATED_READ", selector(bindings=[captured_a, sample(5, 0, 1), base(7)]))
case(107, 1, box, 6, selector(bindings=[
    sample(5, 0, 1), recorded(7, 0, 1, bindings=[captured_a, base(5)])]))
# A warp's same-frame capture can see selected starts that shown omits.
square_starts = [a, (5, 0), (5, 1), (7, 0)]
case(109, 0, box, 5, state="shown")
case(109, 0, box, 6, selector(square_starts))
case(109, 0, box, 6, selector(square_starts, [base(0), base(5), base(7)]))
case(109, 0, box, 6, selector(all_starts))
case(114, 2, proxy, 6, selector(bindings=[base(0), end(1, 0)]))
case(115, 2, tracker(10), 4.6, selector(bindings=[
    recorded(8, 0, 1, bindings=[base(0), base(1)])]))

# The timed expression consumes b at its End: before b's frame-2 cleanup.
case(116, 2, tracker(10), "BAKE_ANIMATED_READ", selector(bindings=[end(0, 0), end(1, 1), base(8)]))
case(117, 2, tracker(10), 6.2, selector(bindings=[end(0, 0), end(1, 0), base(8)]))

if __name__ == "__main__":
    def run(variant):
        with tempfile.TemporaryDirectory() as tmp:
            package = Path(tmp) / "witness.pldn"
            subprocess.run([sys.argv[1], "--gtest_filter=Session.InjectedSourceThroughTheSession"],
                           input="".join(wire_rows), text=True, check=True,
                           env=dict(os.environ, PLD_QUERY_PACKAGE=str(package), PLD_QUERY_VARIANT=variant))
            replies = subprocess.run([sys.argv[2], package], input="".join(tool_rows),
                                     text=True, capture_output=True, check=True).stdout.splitlines()
            for query, reply, want in zip(tool_rows, replies, wanted, strict=True):
                assert reply.split()[:2] == ["error" if "_" in want else "ok", want], (query, reply, want)
        wire_rows.clear()
        tool_rows.clear()
        wanted.clear()

    run("")
    case(103, 1, self_box, 1.5, ab)
    case(104, 1, self_box, "BAKE_ANIMATED_READ", selector(bindings=[*mixed_inputs, base(9)]))
    # The tween's from_current seed reads a=2 and b=1 at its own
    # capture, not the ordinary start 3 and not the current proxy.
    case(105, 1, read_record(13, C.World, 0, 12), 67, selector(bindings=[captured_a, base(1), base(9)]))
    # A shown sample's from_current seed uses ordinary AD7. Admitting
    # the same starts sends a's start into the tween's private capture.
    world_box = read_record(13, C.PointsBox, 0, 3)
    starts = [a, (9, 0)]
    case(118, 0, world_box, 5, selector(starts, [base(0), base(1), sample(9, 0, 0)]))
    case(118, 0, world_box, 6, selector(starts))
    run("perturb")
    # Two direct tweens, no Read nodes. Missing either input or explicitly
    # binding the scale whose clip has not begun is not a complete cut.
    case(1, 1, read_record(2, C.World, 0, 12), 7, ab)
    case(1, 1, read_record(2, C.PointsBox, 0, 3), 8, ab)
    case(2, 1, read_record(2, C.World, 0, 12), "BAKE_ANIMATED_READ", selector(bindings=[base(0)]))
    case(3, 1, read_record(2, C.World, 0, 12), "BAKE_ANIMATED_READ", selector(bindings=[*mixed_inputs, base(2)]))
    run("direct")
    # A self-framed square needs no placement, even before the marked
    # translation publishes. An unused declaration must not change the cut.
    for variant in ("local-declared", "local"):
        case(1, 0, read_record(2, C.PointsBox, 0, 3, 2), 1, selector([b]))
        run(variant)
    for variant in ("warp-declared", "warp"):
        # Both translations matter to the frame-0 warp capture but not
        # to a self-framed box at 1, before the child's sample publishes.
        case(1, 1, read_record(2, C.PointsBox, 0, 3, 2), 2, selector(bindings=[base(0), base(1), base(3)]))
        # TrimEnd = 3/8, halfway up the right edge after the y+2 warp.
        trimmed = read_record(3, C.PointsBox, 0, 4)
        case(2, 1, trimmed, 2, state="shown")
        case(2, 1, trimmed, 2, selector(bindings=[base(4), sample(5, 0, 1)]))
        run(variant)
    # For the expression path y = TrimEnd, the warp captures the pre-start
    # value 3/4 at frame 0. The frame-1 sample is too late for those points.
    line = read_record(3, C.PointsBox, 0, 4)
    case(119, 1, line, 2.75, selector(bindings=[base(4), base(5)]))
    case(119, 1, line, "BAKE_ANIMATED_READ", selector(bindings=[base(4), sample(5, 0, 1)]))
    run("warp-expr")
