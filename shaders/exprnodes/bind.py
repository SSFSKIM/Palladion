"""Build the expression pre-pass's interpreter and seam as modules of the GPU layer (C12 N4's 2D nodes, D17).

The arithmetic stays in shaders/expr, the oracle until N7: only the binding and the ids change. The ParameterBlock of
five storage buffers becomes one pushed block of 56 bytes: the five addresses (job, leaves, aux, uv, out), then D21's
three chunk bases (sample, step, group). Every entry's invocation id is rebased by the sample and step bases, and the
seam decision's group id by the group and step bases, so a chunk's dispatch reads and writes the words of the uncut
dispatch. Every replacement must match exactly once, so the port cannot drift from the oracle: a change there fails
this build.

  bind.py <shaders/expr> <out> [--perturb A|F|I|S]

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

    interp = replace((old / "expr_interp.slang").read_text(), BLOCK, PUSH)
    for name in ("exprInterpret", "exprFixup", "exprFlags"):
        interp = entry(interp, name)
    seam = replace((old / "expr_seam.slang").read_text(), BLOCK, PUSH)
    seam = entry(seam, "exprSeamCopy")
    seam = replace(seam,
                   "void exprSeamDecide(uint3 gid : SV_DispatchThreadID, uint3 grp : SV_GroupID, uint3 lt : SV_GroupThreadID) {\n",
                   "void exprSeamDecide(uint3 gidChunk : SV_DispatchThreadID, uint3 grpChunk : SV_GroupID, "
                   "uint3 lt : SV_GroupThreadID) {\n" + REBASE +
                   "    uint3 grp = uint3(grpChunk.x + gExpr.groupBase, grpChunk.y + gExpr.stepBase, grpChunk.z);\n")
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
    prefix = "exprnodes_" if perturb is None else f"exprnodes_{perturb.lower()}_"
    emit(prefix + "interp.slang", interp)
    emit(prefix + "seam.slang", seam)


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
