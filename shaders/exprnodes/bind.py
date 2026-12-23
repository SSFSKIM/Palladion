"""Build the expression pre-pass's interpreter and seam as modules of the GPU layer (C12 N4's 2D nodes, D17).

The arithmetic stays in shaders/expr, the oracle until N7: only the binding and the ids change. The ParameterBlock of
five storage buffers becomes one pushed block of 56 bytes: the five addresses (job, leaves, aux, uv, out), then D21's
three chunk bases (sample, step, group). Every entry's invocation id is rebased by the sample and step bases, and the
seam decision's group id by the group and step bases, so a chunk's dispatch reads and writes the words of the uncut
dispatch. Every replacement must match exactly once, so the port cannot drift from the oracle: a change there fails
this build.

  bind.py <shaders/expr> <out> [--perturb A|F|I|S]

It also writes the fused module (D17, D21; exprnodes_fused.slang), where one dispatch is one chunk of a pass: the
oracle's entries become functions whose bodies are unchanged (exprInterpret, exprFixup and exprFlags as interpretAt,
fixupAt and flagsAt; the seam's two inside namespace seam, as decideAt and copyAt, its own constants and helpers kept
there), and three entries derive each workgroup's unit uniformly from the pushed block (unit base, end, units a step,
main units a step): id = base + y * kFold + x; past the end it returns; else step = id / n, group = id % n, the main
body for group < g, the seam's at group - g. A workgroup is one unit throughout, so the decision's barrier stays in
control flow uniform across its workgroup.

--perturb writes the harness's negative controls (the plan's Acceptance), each one bounded perturbation made by the last
pass that writes its region, after every read of it inside the pre-pass, its product read by the comparison only:
  A  one sample's position bits: the low bit of P.x of sample (1, 1) of step 0, by the flags pass's own thread for that
     sample, on a grid of at least 3 x 3 (an interior sample the seam's copy neither reads nor writes);
  F  one flag bit: bit 4 (no flag of abi.h) of sample 0's flags of step 0, by the flags pass;
  I  two indices of one cell swapped: cell 0 of step 0's second and third, by the fix-up pass;
  S  one seam word: bit 4 (no seam bit of abi.h, so the copy decides as before) of step 0's first word, by the decision.
Each is test-only and never reaches a production library. None changes a loop bound, or an index or edge another pass
reads, so the hang rule is not reached.
"""
from pathlib import Path
import sys


def replace(text, old, new):
    if text.count(old) != 1:
        raise ValueError(f"expected exactly one expression binding: {old!r}")
    return text.replace(old, new)


BLOCK = """struct ExprParams {
    StructuredBuffer<uint> job;
    StructuredBuffer<float> leaves;
    StructuredBuffer<uint> aux;
    StructuredBuffer<float> uv;
    RWStructuredBuffer<uint> outw;
};
ParameterBlock<ExprParams> gExpr;"""

PUSH = """struct ExprParams {
    uint* job;
    float* leaves;
    uint* aux;
    float* uv;
    uint* outw;
    uint sampleBase;  // D21: the chunk's first sample, its first group times 64
    uint stepBase;    // its first step
    uint groupBase;   // its first group
};
[[vk::push_constant]] ConstantBuffer<ExprParams> gExpr;"""

PUSH_FUSED = """struct ExprParams {
    uint* job;
    float* leaves;
    uint* aux;
    float* uv;
    uint* outw;
    uint unitBase;    // D21: the chunk's first unit on its pass's step-major axis
    uint unitEnd;     // one past its last
    uint unitsAStep;  // n: a step's units (main groups, then for fix-up and flags the seam words)
    uint mainUnits;   // g: a step's main groups
};
[[vk::push_constant]] ConstantBuffer<ExprParams> gExpr;"""

# kernels.h kFold: the dispatch's width in workgroups past which a chunk folds into rows.
FOLD = 32768

WRAPPERS = """
// D21's chunk, one dispatch (bind.py): workgroup (x, y) is unit unitBase + y * kFold + x of the pass's step-major axis.
static const uint kFold = %du;
struct ChunkUnit {
    bool live;
    uint step;
    uint group;
};
ChunkUnit chunkUnit(uint3 grp) {
    ChunkUnit c;
    uint id = gExpr.unitBase + grp.y * kFold + grp.x;
    c.live = id < gExpr.unitEnd;
    c.step = id / gExpr.unitsAStep;
    c.group = id %% gExpr.unitsAStep;
    return c;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void exprInterpretFused(uint3 grp : SV_GroupID, uint3 lt : SV_GroupThreadID) {
    ChunkUnit c = chunkUnit(grp);
    if (!c.live) return;
    interpretAt(uint3(c.group * 64u + lt.x, c.step, 0u));
}

[shader("compute")]
[numthreads(64, 1, 1)]
void exprFixupFused(uint3 grp : SV_GroupID, uint3 lt : SV_GroupThreadID) {
    ChunkUnit c = chunkUnit(grp);
    if (!c.live) return;
    if (c.group < gExpr.mainUnits) {
        fixupAt(uint3(c.group * 64u + lt.x, c.step, 0u));
    } else {
        uint w = c.group - gExpr.mainUnits;
        seam::decideAt(uint3(w * 64u + lt.x, c.step, 0u), uint3(w, c.step, 0u), lt);
    }
}

[shader("compute")]
[numthreads(64, 1, 1)]
void exprFlagsFused(uint3 grp : SV_GroupID, uint3 lt : SV_GroupThreadID) {
    ChunkUnit c = chunkUnit(grp);
    if (!c.live) return;
    if (c.group < gExpr.mainUnits) {
        flagsAt(uint3(c.group * 64u + lt.x, c.step, 0u));
    } else {
        uint w = c.group - gExpr.mainUnits;
        seam::copyAt(uint3(w * 64u + lt.x, c.step, 0u));
    }
}
""" % FOLD

ENTRY_HEAD = '[shader("compute")]\n[numthreads(64, 1, 1)]\n'


def as_function(text, entry, signature, function, parameters):
    """An oracle entry as a plain function of the same body."""
    return replace(text, ENTRY_HEAD + f"void {entry}({signature}) {{\n", f"void {function}({parameters}) {{\n")


def fused(interp_old, seam_old):
    """The fused module from the oracle's two texts (each already perturbed where a control asks)."""
    interp = replace(interp_old, BLOCK, PUSH_FUSED)
    for entry, function in (("exprInterpret", "interpretAt"), ("exprFixup", "fixupAt"), ("exprFlags", "flagsAt")):
        interp = as_function(interp, entry, "uint3 gid : SV_DispatchThreadID", function, "uint3 gid")
    seam = replace(seam_old, BLOCK + "\n", "")
    seam = as_function(seam, "exprSeamDecide",
                       "uint3 gid : SV_DispatchThreadID, uint3 grp : SV_GroupID, uint3 lt : SV_GroupThreadID", "decideAt",
                       "uint3 gid, uint3 grp, uint3 lt")
    seam = as_function(seam, "exprSeamCopy", "uint3 gid : SV_DispatchThreadID", "copyAt", "uint3 gid")
    return (interp + "\n// The seam (expr_seam.slang), its own constants and helpers in a namespace of their own.\n"
            "namespace seam {\n" + seam + "}  // namespace seam\n" + WRAPPERS)


def perturbed(interp, seam, perturb):
    """The oracle's texts with the control's one perturbation (none for production); bodies only, so both forms carry it."""
    if perturb == "A":
        interp = replace(interp, "        flags |= kFlagNormalUndetermined;\n    gExpr.outw[f + i] = flags;\n",
                         "        flags |= kFlagNormalUndetermined;\n    gExpr.outw[f + i] = flags;\n"
                         "    uint pgu = gExpr.job[kJobGridU];\n"
                         "    if (step == 0u && pgu >= 3u && gExpr.job[kJobGridV] >= 3u && i == pgu + 1u)\n"
                         "        gExpr.outw[o] = gExpr.outw[o] ^ 1u;\n")
    if perturb == "F":
        interp = replace(interp, "        flags |= kFlagNormalUndetermined;\n    gExpr.outw[f + i] = flags;\n",
                         "        flags |= kFlagNormalUndetermined;\n"
                         "    if (step == 0u && i == 0u) flags ^= 16u;\n"
                         "    gExpr.outw[f + i] = flags;\n")
    if perturb == "I":
        interp = replace(interp,
                         "        gExpr.outw[ob + 1u] = drop0 ? i00 : (flip ? i11 : i10);\n"
                         "        gExpr.outw[ob + 2u] = drop0 ? i00 : (flip ? i10 : i11);\n",
                         "        uint w1 = drop0 ? i00 : (flip ? i11 : i10), w2 = drop0 ? i00 : (flip ? i10 : i11);\n"
                         "        bool swap = c == 0u && step == 0u;\n"
                         "        gExpr.outw[ob + 1u] = swap ? w2 : w1;\n"
                         "        gExpr.outw[ob + 2u] = swap ? w1 : w2;\n")
    if perturb == "S":
        seam = replace(seam, "    gExpr.outw[gExpr.job[kJobOutS] + step * words + grp.x] = word;\n",
                       "    gExpr.outw[gExpr.job[kJobOutS] + step * words + grp.x] = (step == 0u && grp.x == 0u) ? (word | 16u) : word;\n")
    return interp, seam


REBASE = "    uint3 gid = uint3(gidChunk.x + gExpr.sampleBase, gidChunk.y + gExpr.stepBase, gidChunk.z);\n"


def entry(text, name):
    return replace(text, f"void {name}(uint3 gid : SV_DispatchThreadID) {{\n",
                   f"void {name}(uint3 gidChunk : SV_DispatchThreadID) {{\n" + REBASE)


def generate(old, out, perturb=None):
    out.mkdir(parents=True, exist_ok=True)

    def emit(name, text):
        path = out / name
        if not path.exists() or path.read_text() != text:
            path.write_text(text)

    interp_old, seam_old = perturbed((old / "expr_interp.slang").read_text(), (old / "expr_seam.slang").read_text(), perturb)
    # The separate form (today's four fix-up and flags pipelines, the comparison arm): each entry rebased by the bases.
    interp = replace(interp_old, BLOCK, PUSH)
    for name in ("exprInterpret", "exprFixup", "exprFlags"):
        interp = entry(interp, name)
    seam = replace(seam_old, BLOCK, PUSH)
    seam = entry(seam, "exprSeamCopy")
    seam = replace(seam,
                   "void exprSeamDecide(uint3 gid : SV_DispatchThreadID, uint3 grp : SV_GroupID, uint3 lt : SV_GroupThreadID) {\n",
                   "void exprSeamDecide(uint3 gidChunk : SV_DispatchThreadID, uint3 grpChunk : SV_GroupID, "
                   "uint3 lt : SV_GroupThreadID) {\n" + REBASE +
                   "    uint3 grp = uint3(grpChunk.x + gExpr.groupBase, grpChunk.y + gExpr.stepBase, grpChunk.z);\n")
    prefix = "exprnodes_" if perturb is None else f"exprnodes_{perturb.lower()}_"
    emit(prefix + "interp.slang", interp)
    emit(prefix + "seam.slang", seam)
    emit(prefix + "fused.slang", fused(interp_old, seam_old))


if __name__ == "__main__":
    args = sys.argv[1:]
    perturb = None
    if "--perturb" in args:
        k = args.index("--perturb")
        perturb = args[k + 1]
        del args[k:k + 2]
        if perturb not in ("A", "F", "I", "S"):
            raise SystemExit(f"bind.py: unknown perturbation {perturb!r}")
    generate(Path(args[0]), Path(args[1]), perturb)
