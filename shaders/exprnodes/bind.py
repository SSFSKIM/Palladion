"""Build the expression pre-pass's interpreter and seam as a module of the GPU layer (C12 N4's 2D nodes, D17, D21, D23).

The arithmetic stays in shaders/expr: only the binding and the ids change. The ParameterBlock of
five storage buffers becomes one pushed block of 64 bytes (kernels.h ExprPush): the five addresses, that of the textures'
handles, which only an emitted kernel reads, then the units of the dispatch and the records they belong to. The source's entries become functions whose bodies are unchanged (exprInterpret,
exprFixup and exprFlags as interpretAt, fixupAt and flagsAt; the seam's two inside namespace seam, as decideAt and
copyAt, its own constants and helpers kept there; expr_folds.slang beside this file as it is, inside namespace folds), reading gExpr, which here is the surface a workgroup found. Three
entries derive each workgroup's unit uniformly, id = base + y * kFold + x, returning past the end, find the record of the
surface it belongs to by halving, and from the unit within it the step, id / n, and the group, id % n: the main body for a
group below g, the seam's at group - g. A fourth is the folds', over units of its own. A workgroup is one unit throughout, so the decision's barrier stays in control
flow uniform across its workgroup.

  bind.py <shaders/expr> <out> [--perturb A|F|I|S]

--perturb writes the harness's negative controls (the plan's Acceptance), each one bounded perturbation made by the last
pass that writes its region, after every read of it inside the pre-pass, its product read by the comparison only:
  A  one sample's position: P.x of sample (1, 1) of step 0 moved by 2^-6, by the flags pass's own thread for that sample,
     on a grid of at least 3 x 3 (an interior sample the seam's copy neither reads nor writes);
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
};
struct ExprChunk {
    ExprParams at;
    uint64_t textures;
    uint unitBase;  // the dispatch's first unit on its pass's axis
    uint unitEnd;   // one past its last
    uint first;     // the first of the records that they belong to
    uint count;
};
[[vk::push_constant]] ConstantBuffer<ExprChunk> gPush;
static ExprParams gExpr;  // the surface that the workgroup evaluates"""

# kernels.h kFold: the dispatch's width in workgroups past which a chunk folds into rows.
FOLD = 32768

WRAPPERS = """
// One dispatch of a chunk (bind.py): workgroup (x, y) is unit unitBase + y * kFold + x of the pass's axis.
static const uint kFold = %du;
// frame_data.h Record, in words: a surface's job, the places of its inputs, its first unit on the evaluate pass's axis and
// on the others', a step's main and seam units, its first texture, and its first unit on the folds' axis (its folds' own place
// after that is expr_folds.slang's kFolds).
static const uint kRecord = 26, kLeaves = 16, kAux = 17, kUv = 18, kFirst = 19, kMain = 21, kSeam = 22, kFirstFolds = 24;
struct ChunkUnit {
    bool live;
    uint step;
    uint group;
    uint main;
};
// `from`: which word of a record is its first unit; `seams`: whether a step has its seam's units after its main ones.
ChunkUnit chunkUnit(uint3 grp, uint from, uint seams) {
    ChunkUnit c = {};
    uint id = gPush.unitBase + grp.y * kFold + grp.x;
    c.live = id < gPush.unitEnd;
    if (!c.live) return c;
    uint* records = gPush.at.job;
    uint at = gPush.first;
    for (uint n = gPush.count; n > 1u;) {
        uint step = n / 2u;
        if (records[(at + step) * kRecord + from] <= id) {
            at += step;
            n -= step;
        } else {
            n = step;
        }
    }
    uint* record = records + at * kRecord;
    gExpr.job = record;
    gExpr.leaves = gPush.at.leaves + record[kLeaves];
    gExpr.aux = gPush.at.aux + record[kAux];
    gExpr.uv = gPush.at.uv + record[kUv];
    gExpr.outw = gPush.at.outw;
    c.main = record[kMain];
    uint units = c.main + seams * record[kSeam];
    id -= record[from];
    c.step = id / units;
    c.group = id %% units;
    return c;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void exprInterpretFused(uint3 grp : SV_GroupID, uint3 lt : SV_GroupThreadID) {
    ChunkUnit c = chunkUnit(grp, kFirst, 0u);
    if (!c.live) return;
    interpretAt(uint3(c.group * 64u + lt.x, c.step, 0u));
}

[shader("compute")]
[numthreads(64, 1, 1)]
void exprFixupFused(uint3 grp : SV_GroupID, uint3 lt : SV_GroupThreadID) {
    ChunkUnit c = chunkUnit(grp, kFirst + 1u, 1u);
    if (!c.live) return;
    if (c.group < c.main) {
        fixupAt(uint3(c.group * 64u + lt.x, c.step, 0u));
    } else {
        uint w = c.group - c.main;
        seam::decideAt(uint3(w * 64u + lt.x, c.step, 0u), uint3(w, c.step, 0u), lt);
    }
}

[shader("compute")]
[numthreads(64, 1, 1)]
void exprFlagsFused(uint3 grp : SV_GroupID, uint3 lt : SV_GroupThreadID) {
    ChunkUnit c = chunkUnit(grp, kFirst + 1u, 1u);
    if (!c.live) return;
    if (c.group < c.main) {
        flagsAt(uint3(c.group * 64u + lt.x, c.step, 0u));
    } else {
        uint w = c.group - c.main;
        seam::copyAt(uint3(w * 64u + lt.x, c.step, 0u));
    }
}

[shader("compute")]
[numthreads(64, 1, 1)]
void exprFoldsFused(uint3 grp : SV_GroupID, uint3 lt : SV_GroupThreadID) {
    ChunkUnit c = chunkUnit(grp, kFirstFolds, 0u);
    if (!c.live) return;
    folds::foldsAt(uint3(c.group * 64u + lt.x, c.step, 0u));
}
""" % FOLD

ENTRY_HEAD = '[shader("compute")]\n[numthreads(64, 1, 1)]\n'


def as_function(text, entry, signature, function, parameters):
    """A source entry as a plain function of the same body."""
    return replace(text, ENTRY_HEAD + f"void {entry}({signature}) {{\n", f"void {function}({parameters}) {{\n")


def fused(interp_old, seam_old, folds):
    """The fused module from the source texts (the first two already perturbed where a control asks)."""
    interp = replace(interp_old, BLOCK, PUSH)
    for entry, function in (("exprInterpret", "interpretAt"), ("exprFixup", "fixupAt"), ("exprFlags", "flagsAt")):
        interp = as_function(interp, entry, "uint3 gid : SV_DispatchThreadID", function, "uint3 gid")
    seam = replace(seam_old, BLOCK + "\n", "")
    seam = as_function(seam, "exprSeamDecide",
                       "uint3 gid : SV_DispatchThreadID, uint3 grp : SV_GroupID, uint3 lt : SV_GroupThreadID", "decideAt",
                       "uint3 gid, uint3 grp, uint3 lt")
    seam = as_function(seam, "exprSeamCopy", "uint3 gid : SV_DispatchThreadID", "copyAt", "uint3 gid")
    return (interp + "\n// The seam (expr_seam.slang), its own constants and helpers in a namespace of their own.\n"
            "namespace seam {\n" + seam + "}  // namespace seam\nnamespace folds {\n" + folds + "}  // namespace folds\n" + WRAPPERS)


def perturbed(interp, seam, perturb):
    """The source texts with the control's one perturbation (none for production)."""
    if perturb == "A":
        interp = replace(interp, "        flags |= kFlagNormalUndetermined;\n    gExpr.outw[f + i] = flags;\n",
                         "        flags |= kFlagNormalUndetermined;\n    gExpr.outw[f + i] = flags;\n"
                         "    uint pgu = gExpr.job[kJobGridU];\n"
                         "    if (step == 0u && pgu >= 3u && gExpr.job[kJobGridV] >= 3u && i == pgu + 1u)\n"
                         "        gExpr.outw[o] = asuint(asfloat(gExpr.outw[o]) + 0.015625);\n")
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


def generate(old, out, perturb=None):
    out.mkdir(parents=True, exist_ok=True)
    interp, seam = perturbed((old / "expr_interp.slang").read_text(), (old / "expr_seam.slang").read_text(), perturb)
    path = out / ("exprnodes_fused.slang" if perturb is None else f"exprnodes_{perturb.lower()}_fused.slang")
    text = fused(interp, seam, Path(__file__).with_name("expr_folds.slang").read_text())
    if not path.exists() or path.read_text() != text:
        path.write_text(text)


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
