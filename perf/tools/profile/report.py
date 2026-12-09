"""Symbolizes sampler output (<prefix>.pcs: one stack per line, leaf first; <prefix>.maps)
for one binary: self time by function, and inclusive time by category."""
import collections, subprocess, sys
prefix, binary = sys.argv[1], sys.argv[2]
name = binary.split("/")[-1]
maps = []
for line in open(prefix + ".maps"):
    parts = line.split()
    if len(parts) >= 6 and parts[5].endswith(name):
        lo, hi = (int(x, 16) for x in parts[0].split("-"))
        maps.append((lo, hi, int(parts[2], 16)))
def rel(pc):
    for lo, hi, off in maps:
        if lo <= pc < hi:
            return pc - lo + off
    return None
stacks = [[int(x, 16) for x in l.split()] for l in open(prefix + ".pcs") if l.strip()]
addrs = sorted({r for st in stacks for pc in st if (r := rel(pc)) is not None})
# With its inlined frames (-i), innermost first: a function inlined into its caller
# still names the sample, so categories hold whatever the compiler inlined.
out = subprocess.run(["addr2line", "-a", "-i", "-f", "-C", "-e", binary] + [hex(a) for a in addrs],
                     capture_output=True, text=True).stdout.splitlines()
pairs = {}
k = 0
while k < len(out):
    a = int(out[k], 16)
    k += 1
    names = []
    while k < len(out) and not (out[k].startswith("0x") and all(ch in "0123456789abcdefx" for ch in out[k])):
        names.append(out[k])
        k += 2  # function, then file:line
    pairs[a] = names or ["?"]
fn = {a: pairs.get(a, ["?"])[0] for a in addrs}
# Categories by K1.e. A sample is classified by the first match walking up from its
# leaf, except that work done to compare the overlay's shutter steps is classified by
# its caller first: before K1.e that packed and canonically encoded each step (the same
# functions as the final serialization and the key), after it it is same_step.
OVERLAY = "overlay step comparison"
LOAD = "package load and evaluator creation"
CATS = [
    ("keys: canonical encoding and BLAKE3", ("frame_key", "Encoder::", "blake3", "canonical_hash", "section_hashes", "plan_hash", "plan_encode")),
    ("snapshot check", ("Checker::", "check_snapshot", "::Verify", "validate_snapshot")),
    ("serialization: FrameSnapshot::Pack", ("::Pack(", "FlatBufferBuilder", "::Create")),
    ("evaluation: Impl::evaluate (each step before; the first step after)", ("Impl::evaluate(",)),
    ("inheritance: later steps (scene copy, varying steps run again)", ("evaluate_steps", "varying_steps")),
    ("realize: draws, object tree freed", ("Realizer", "realize(", "FrameSnapshotT", "OverlayStepT", "Draw2DT")),
    (LOAD, ("parse_container", "SceneEvaluator::create", "Preparer", "read_file", "istreambuf")),
]


PACKING = ("::Pack(", "FlatBufferBuilder", "::Create", "plan_encode", "Encoder::", "canonical_encoding")


def overlay_comparison(names):
    """Packing, encoding or comparing done by Realizer::overlay to decide whether the
    steps collapse, by its caller: the package's hash at load and the frame's own
    Pack (under FrameSnapshot::Pack) are not. addr2line does not always report
    Realizer::overlay where it was inlined into snapshot(); a step packed outside the
    frame's Pack, or encoded under snapshot(), is then the overlay's."""
    has = lambda k: any(k in n for n in names)
    if has("validate_snapshot") or has("Checker::"):
        return False  # the self-check's encoding (PALLADION_SELF_CHECK=1) is the check's
    if has("same_step") or has("same_draw"):
        return True
    if has("Realizer::overlay") and any(has(k) for k in PACKING):
        return True
    if has("canonical_encoding") and has("SceneEvaluator::snapshot"):
        return True
    return has("OverlayStep::Pack") and not has("FrameSnapshot::Pack") and not has("OverlaySection::Pack")


# The frame loop: what `pld-ir keys` does per frame (the snapshot, its section hashes
# and key, the BLAKE3 of its bytes), not the package's load and verification.
FRAME = ("SceneEvaluator::snapshot", "section_hashes", "frame_key")
STARTUP = ("parse_container", "SceneEvaluator::create", "read_file", "istreambuf")


def in_frame_loop(names):
    if any(any(k in n for k in FRAME) for n in names):
        return True
    return any("blake3" in n for n in names) and not any(any(k in n for k in STARTUP) for n in names)


incl = collections.Counter(); loop = collections.Counter(); selfc = collections.Counter()
for st in stacks:
    names = [fn.get(rel(pc), "?") if rel(pc) is not None else "<lib>" for pc in st]
    selfc[names[0] if names[0] != "<lib>" else "<lib> (under " + next((n for n in names if n != "<lib>"), "?")[:60] + ")"] += 1
    names = [n for pc in st for n in (pairs.get(rel(pc), ["?"]) if rel(pc) is not None else ["<lib>"])]
    cat = OVERLAY if overlay_comparison(names) else None
    for n in names:
        if cat:
            break
        cat = next((c for c, keys in CATS if any(k in n for k in keys)), None)
    if cat is None:
        cat = "snapshot() itself and other" if any("SceneEvaluator::snapshot" in n for n in names) else "other"
    incl[cat] += 1
    if in_frame_loop(names):
        loop[cat] += 1
T = len(stacks)
print(f"samples {T}")
print("inclusive, by category (first match from the leaf up):")
for c, k in incl.most_common():
    print(f"  {100*k/T:6.2f}%  {c}")
# The frame loop alone, selected by phase (in_frame_loop): what a frame costs.
L = sum(loop.values())
print(f"frame loop, samples under the per-frame calls only ({L} samples):")
for c, k in loop.most_common():
    print(f"  {100*k/L:6.2f}%  {c}")
print("self, top functions:")
for f, k in selfc.most_common(int(sys.argv[3]) if len(sys.argv) > 3 else 25):
    print(f"  {100*k/T:6.2f}%  {f[:140]}")
