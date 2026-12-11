#!/usr/bin/env python3
"""SPIR-V helpers for the tier0n spike's kernels (gpu/CMakeLists.txt, tier0n_kernels()).

  spv_tool.py nocontract IN.spv OUT.spv
      Decorates the result of every floating-point arithmetic instruction (OpFNegate, OpFAdd, OpFSub,
      OpFMul, OpFDiv, OpFRem, OpFMod, OpVectorTimesScalar, OpDot) NoContraction, so no driver fuses a
      multiply and an add: slangc emits no NoContraction (issue #261), and the kernels reproduce CPU
      float arithmetic compiled with -ffp-contract=off (root I3). Prints how many results it decorated.
  spv_tool.py embed OUT.cpp NAME IN.spv
      Writes `extern const uint32_t NAME[]; extern const size_t NAME_words;` definitions holding IN.spv.
"""
import struct
import sys

FLOAT_OPS = {127, 129, 131, 133, 136, 140, 141, 142, 148}  # FNegate FAdd FSub FMul FDiv FRem FMod VectorTimesScalar Dot
OP_DECORATE, NO_CONTRACTION = 71, 42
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
    out = head + [x for ins in insts[:at] + dec + insts[at:] for x in ins]
    open(dst, "wb").write(struct.pack(f"<{len(out)}I", *out))
    print(f"{dst}: {len(targets)} results NoContraction")


def embed(out, name, src):
    w = words(src)
    lines = [f"#include <cstddef>\n#include <cstdint>\nextern const uint32_t {name}[];\nextern const size_t {name}_words;\n",
             f"const uint32_t {name}[] = {{"]
    for k in range(0, len(w), 8):
        lines.append("  " + ", ".join(f"0x{x:08x}u" for x in w[k:k + 8]) + ",")
    lines.append(f"}};\nconst size_t {name}_words = {len(w)};\n")
    open(out, "w").write("\n".join(lines))


if __name__ == "__main__":
    cmd = sys.argv[1]
    if cmd == "nocontract":
        nocontract(sys.argv[2], sys.argv[3])
    elif cmd == "embed":
        embed(sys.argv[2], sys.argv[3], sys.argv[4])
    else:
        raise SystemExit(__doc__)
