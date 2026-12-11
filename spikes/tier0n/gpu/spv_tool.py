#!/usr/bin/env python3
"""SPIR-V helpers for the tier0n spike's kernels (gpu/CMakeLists.txt, tier0n_kernels()).

  spv_tool.py nocontract IN.spv OUT.spv
      Decorates the result of every floating-point arithmetic instruction (OpFNegate, OpFAdd, OpFSub,
      OpFMul, OpFDiv, OpFRem, OpFMod, OpVectorTimesScalar, OpDot) NoContraction, so no driver fuses a
      multiply and an add: slangc emits no NoContraction (issue #261), and the kernels reproduce CPU
      float arithmetic compiled with -ffp-contract=off (root I3). Prints how many results it decorated.
  spv_tool.py embed OUT.cpp NAME IN.spv
      Writes `extern const uint32_t NAME[]; extern const size_t NAME_words;` definitions holding IN.spv.

`nocontract` also gives every entry point the float-controls execution modes DenormPreserve, RoundingModeRTE and
SignedZeroInfNanPreserve for 32- and 64-bit floats (SPIR-V 1.4 core; TIER0N_DENORM_PRESERVE=0 drops DenormPreserve):
without them the L4 flushes float32 subnormals and its float32 division is not correctly rounded (selftest).
"""
import os
import struct
import sys

FLOAT_OPS = {127, 129, 131, 133, 136, 140, 141, 142, 148}  # FNegate FAdd FSub FMul FDiv FRem FMod VectorTimesScalar Dot
OP_DECORATE, NO_CONTRACTION = 71, 42
# float controls requested: RoundingModeRTE, SignedZeroInfNanPreserve and DenormPreserve; TIER0N_DENORM_PRESERVE=0
# drops DenormPreserve. The L4 does not advertise DenormPreserve (shaderDenormPreserveFloat32 = 0) yet honours it, and
# without it flushes float32 subnormals (selftest fails); the selftest is the evidence on each device.
_DEN = os.environ.get("TIER0N_DENORM_PRESERVE", "1") != "0"
CAPS = (4467, 4466) + ((4464,) if _DEN else ())
MODES = (4462, 4461) + ((4459,) if _DEN else ())
PREAMBLE = {17, 10, 11, 14, 15, 16, 331, 7, 4, 3, 2, 5, 6, 330, 71, 72, 73, 74, 75, 332, 5632, 5633, 8, 317}


def words(path):
    data = open(path, "rb").read()
    w = list(struct.unpack(f"<{len(data) // 4}I", data))
    if w[0] != 0x07230203:
        raise SystemExit(f"{path}: not SPIR-V")
    return w


def nocontract(src, dst):
    w = words(src)
    head, i = w[:5], 5
    insts = []
    while i < len(w):
        n = w[i] >> 16
        insts.append(w[i:i + n])
        i += n
    have = {ins[1] for ins in insts if ins[0] & 0xFFFF == OP_DECORATE and len(ins) >= 3 and ins[2] == NO_CONTRACTION}
    targets = []
    for ins in insts:
        if ins[0] & 0xFFFF in FLOAT_OPS and ins[2] not in have:  # result type, result id
            targets.append(ins[2])
    at = next(k for k, ins in enumerate(insts) if ins[0] & 0xFFFF not in PREAMBLE)
    dec = [[(3 << 16) | OP_DECORATE, rid, NO_CONTRACTION] for rid in targets]
    insts = insts[:at] + dec + insts[at:]
    # float controls: capabilities after the first capability, execution modes after the last entry point / mode
    caps = {ins[1] for ins in insts if ins[0] & 0xFFFF == 17}
    newcaps = [[(2 << 16) | 17, c] for c in CAPS if c not in caps]
    first_cap = next(k for k, ins in enumerate(insts) if ins[0] & 0xFFFF == 17)
    insts = insts[:first_cap + 1] + newcaps + insts[first_cap + 1:]
    entries = [ins[2] for ins in insts if ins[0] & 0xFFFF == 15]
    last = max(k for k, ins in enumerate(insts) if ins[0] & 0xFFFF in (15, 16, 331))
    modes = [[(4 << 16) | 16, e, m, w] for e in entries for m in MODES for w in (32, 64)]
    insts = insts[:last + 1] + modes + insts[last + 1:]
    out = head + [x for ins in insts for x in ins]
    open(dst, "wb").write(struct.pack(f"<{len(out)}I", *out))
    print(f"{dst}: {len(targets)} results NoContraction")


def embed(out, name, src, mod=None):
    """The SPIR-V words as `name[]` / `name_words`; with `mod`, also `tier0n::gpu::Module mod()` (no Metal part)."""
    w = words(src)
    lines = [f"#include <cstddef>\n#include <cstdint>\nextern const uint32_t {name}[];\nextern const size_t {name}_words;\n",
             f"const uint32_t {name}[] = {{"]
    for k in range(0, len(w), 8):
        lines.append("  " + ", ".join(f"0x{x:08x}u" for x in w[k:k + 8]) + ",")
    lines.append(f"}};\nconst size_t {name}_words = {len(w)};\n")
    if mod:
        lines.append('#include "tier0n/gpu.h"')
        lines.append(f"tier0n::gpu::Module {mod}() {{ return tier0n::gpu::Module{{{{{name}, {name}_words}}}}; }}\n")
    open(out, "w").write("\n".join(lines))


if __name__ == "__main__":
    cmd = sys.argv[1]
    if cmd == "nocontract":
        nocontract(sys.argv[2], sys.argv[3])
    elif cmd == "embed":
        embed(sys.argv[2], sys.argv[3], sys.argv[4], sys.argv[5] if len(sys.argv) > 5 else None)
    else:
        raise SystemExit(__doc__)
