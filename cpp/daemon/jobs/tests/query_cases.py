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
ab = selector(bindings=[base(0), sample(1, a, 1), sample(2, b, 0)])
ba = selector(bindings=[base(0), sample(1, a, 0), sample(2, b, 1)])
ae = selector(bindings=[base(0), end(1, a), sample(2, b, 1)])
be = selector(bindings=[base(0), sample(1, a, 1), end(2, b)])
both = selector(bindings=[base(0), end(1, a), end(2, b)])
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
case(5, 0, proxy, 4, selector(bindings=[base(0), capture(1, a, [a]), capture(2, None)]))
case(5, 0, tracker(4), -0.0, selector(bindings=[base(0)]))
for i, (k, cut) in enumerate((
        (0, b"\2" + first[1:]), (0, first[:-1]), (0, first + b"\0"),
        (0, struct.pack("<B6I", 1, 2, 1, 0, 0, 0, 0)), (0, struct.pack("<B6I", 1, 2, 0, 0, 0, 0, 0)),
        (0, selector([(99, 0)])), (1, first), (0, selector(bindings=[base(0), base(1)])),
        (0, selector(bindings=[base(0), base(1), base(2), base(3)])),
        (0, ab), (1, ae), (2, selector(bindings=[base(0), sample(1, b, 0), end(2, b)])),
        (0, selector(bindings=[base(0), capture(1, a), base(2)])),
        (0, ab[:9] + ab[14:] + ab[9:14]), (0, b""))):
    case(10 + i, k, proxy, "BAKE_ANIMATED_READ", cut)
case(30, 2, tracker(5), "BAKE_ANIMATED_READ", selector(bindings=[end(0, (2, 0))]))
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
for i, producer in enumerate((sample(0, a, 1), end(0, a))):
    case(50 + i, 3, tracker(1), 1.5 if i == 0 else 2, selector(bindings=[producer]))
    case(50 + i, 4, tracker(1), "BAKE_ANIMATED_READ", selector(bindings=[producer]))

for i, state in enumerate(("capture", "shown", "left", "shown_before")):
    case(60 + i, 1, proxy, "BAKE_ANIMATED_READ", first, state)
    case(70 + i, 1, proxy, "BAKE_ANIMATED_READ", b"", state)
case(80, 0, proxy, "BAKE_ANIMATED_READ")
case(81, 0, proxy, "BAKE_ANIMATED_READ", selector())
case(82, 0, proxy, "BAKE_ANIMATED_READ", selector([(i, 0) for i in range(10)] + [(5, 1)]))
case(83, 1, tracker(10), 6, selector(bindings=[sample(0, (8, 0), 0)]))
case(83, 1, tracker(11), 5.6, selector(bindings=[base(0), base(6), sample(1, a, 1), sample(2, b, 0)]))
case(84, 1, tracker(11), "BAKE_ANIMATED_READ", selector(bindings=[base(0), base(6)]))
case(85, 1, tracker(12), 1.5, selector(bindings=[base(0), sample(1, a, 1), sample(7, a, 1)]))
case(85, 1, tracker(12), "BAKE_ANIMATED_READ", selector(bindings=[base(0), sample(1, a, 1), sample(7, a, 0)]))

# Before the unmarked step publishes j=0, its seed is ordinary AD7.
case(86, 0, read_record(13, C.Property, P.Opacity), 1, selector([a, (9, 0)]))

# b is restored at the very instant its positive clip ends.
case(87, 2, tracker(2), 2, selector(bindings=[end(0, b)]))
case(87, 3, tracker(2), "BAKE_ANIMATED_READ", selector(bindings=[end(0, b)]))

# The world transform waits for the live translation proxy. The box
# additionally consumes geometry driven directly by a and b.
line = selector(bindings=[base(0), base(6), sample(1, a, 1), sample(2, b, 0)])
for channel, component, expected in ((C.World, 12, 5.5), (C.AnchorBox, 0, 5.5),
                                     (C.PointsBox, 3, 7), (C.PointsBox, 4, 2)):
    case(88, 1, read_record(13, channel, 0, component), expected, line)
case(89, 1, read_record(13, C.World, 0, 12), "BAKE_ANIMATED_READ", ab)

# A recorded expression keeps the cut at which it was consumed.
def recorded(leaf, producer, frame, starts=(), bindings=()):
    pair = producer if producer is not None else (0xffffffff, 0xffffffff)
    encoded = capture(leaf, producer, starts, frame=frame, bindings=bindings)
    assert encoded == (leaf, struct.pack("<BIIQ", 4, *pair, frame) + selector(starts, bindings)[1:])
    return encoded


past = recorded(0, None, 0, [a])
case(90, 1, proxy, 4, selector(bindings=[past]))
case(91, 2, proxy, 4, selector(bindings=[recorded(0, None, 0, [a])]))
assert wire_rows[-2].split()[2] == wire_rows[-1].split()[2]  # one stored cut, two consumers
case(92, 1, tracker(11), 4.1, selector(bindings=[base(0), recorded(6, None, 0, [a])]))
mixed_inputs = [sample(1, a, 1), sample(2, b, 0)]
assert recorded(6, None, 0, [a, b], mixed_inputs) == recorded(6, None, 0, [b, a], mixed_inputs[::-1])
case(93, 2, tracker(10), 5.6, selector(bindings=[
    recorded(0, (8, 0), 1, bindings=[recorded(6, None, 1, bindings=mixed_inputs)])]))
case(94, 2, tracker(11), 5.7, selector(bindings=[
    base(0), recorded(6, None, 1, bindings=mixed_inputs)]))
case(95, 3, tracker(11), 5.3, selector(bindings=[
    base(0), recorded(6, None, 2, bindings=[end(1, a), sample(2, b, 1)])]))
case(96, 1, proxy, "BAKE_ANIMATED_READ", selector(bindings=[recorded(0, None, 1)]))
case(97, 1, proxy, "BAKE_ANIMATED_READ", selector(bindings=[recorded(0, None, 2)]))
case(98, 2, tracker(2), 2, selector(bindings=[recorded(0, b, 0, [b])]))
case(98, 3, tracker(2), "BAKE_ANIMATED_READ", selector(bindings=[recorded(0, b, 0, [b])]))
nested = base(1)
for _ in range(40):
    nested = recorded(1, None, 0, bindings=[nested])
case(99, 1, proxy, "BAKE_ANIMATED_READ", selector(bindings=[base(0), nested, base(2)]))

# Bad order is refused inside a Recorded too, not normalised by the receiver.
def bad_recorded(frame, inner):
    return selector(bindings=[(0, struct.pack("<BIIQ", 4, 0xffffffff, 0xffffffff, frame) + inner)])


case(100, 1, proxy, "BAKE_ANIMATED_READ", bad_recorded(0, struct.pack("<6I", 2, 1, 0, 0, 0, 0)))
case(101, 2, proxy, "BAKE_ANIMATED_READ", bad_recorded(1, selector(bindings=mixed_inputs)[1:9] +
                                                      b"".join(struct.pack("<I", i) + v
                                                               for i, v in mixed_inputs[::-1])))
case(102, 2, proxy, "BAKE_ANIMATED_READ", selector(bindings=[recorded(0, None, 1, bindings=mixed_inputs[:1])]))
case(103, 2, read_record(13, C.PointsBox, 0, 3), 7, selector(bindings=[
    recorded(0, None, 1, bindings=[base(6), *mixed_inputs])]))

if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as tmp:
        package = Path(tmp) / "witness.pldn"
        subprocess.run([sys.argv[1], "--gtest_filter=Session.InjectedSourceThroughTheSession"],
                       input="".join(wire_rows), text=True, check=True,
                       env=dict(os.environ, PLD_QUERY_PACKAGE=str(package)))
        replies = subprocess.run([sys.argv[2], package], input="".join(tool_rows),
                                 text=True, capture_output=True, check=True).stdout.splitlines()
        for query, reply, want in zip(tool_rows, replies, wanted, strict=True):
            assert reply.split()[:2] == ["error" if "_" in want else "ok", want], (query, reply, want)
