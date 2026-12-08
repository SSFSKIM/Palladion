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
out = subprocess.run(["addr2line", "-f", "-C", "-e", binary] + [hex(a) for a in addrs], capture_output=True, text=True).stdout.splitlines()
fn = {a: out[2 * i] for i, a in enumerate(addrs)}
# Categories by K1.e: the first match walking up from the leaf decides, so the steps
# of evaluation count where they were asked for (the first shutter step, or the later
# ones the static path runs again), not as one "evaluation".
CATS = [  # first match walking up from the leaf decides
    ("keys: canonical encoding and BLAKE3", ("frame_key", "Encoder::", "blake3", "canonical_hash", "section_hashes", "plan_hash", "plan_encode")),
    ("snapshot check", ("Checker::", "check_snapshot", "::Verify", "validate_snapshot")),
    ("serialization: FrameSnapshot::Pack", ("::Pack(", "FlatBufferBuilder", "::Create")),
    ("evaluation: Impl::evaluate (each step before; the first step after)", ("Impl::evaluate(",)),
    ("inheritance: later steps (scene copy, varying steps run again)", ("evaluate_steps", "varying_steps")),
    ("realize: draws, comparison, object tree freed", ("Realizer", "same_step", "same_draw", "realize(", "FrameSnapshotT", "OverlayStepT", "Draw2DT")),
    ("package load and evaluator creation", ("parse_container", "SceneEvaluator::create", "Preparer", "read_file", "istreambuf")),
]
incl = collections.Counter(); selfc = collections.Counter()
for st in stacks:
    names = [fn.get(rel(pc), "?") if rel(pc) is not None else "<lib>" for pc in st]
    selfc[names[0] if names[0] != "<lib>" else "<lib> (under " + next((n for n in names if n != "<lib>"), "?")[:60] + ")"] += 1
    cat = None
    for n in names:
        cat = next((c for c, keys in CATS if any(k in n for k in keys)), None)
        if cat:
            break
    if cat is None:
        cat = "snapshot() itself and other" if any("SceneEvaluator::snapshot" in n for n in names) else "other"
    incl[cat] += 1
T = len(stacks)
print(f"samples {T}")
print("inclusive, by category (first match from the leaf up):")
for c, k in incl.most_common():
    print(f"  {100*k/T:6.2f}%  {c}")
print("self, top functions:")
for f, k in selfc.most_common(int(sys.argv[3]) if len(sys.argv) > 3 else 25):
    print(f"  {100*k/T:6.2f}%  {f[:140]}")
