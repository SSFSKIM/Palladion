#!/usr/bin/env python3
"""SPIR-V helpers for the tier0n spike's kernels (gpu/CMakeLists.txt, tier0n_kernels()).

  spv_tool.py nocontract IN.spv OUT.spv
      Decorates the result of every floating-point arithmetic instruction (OpFNegate, OpFAdd, OpFSub,
      OpFMul, OpFDiv, OpFRem, OpFMod, OpVectorTimesScalar, OpDot) NoContraction, so no driver fuses a
      multiply and an add: slangc emits no NoContraction (issue #261), and the kernels reproduce CPU
      float arithmetic compiled with -ffp-contract=off (root I3). Prints how many results it decorated.
  spv_tool.py embed OUT.cpp NAME IN.spv [MOD [MSL METAL.json SPIRV.json]]
      Writes `extern const uint32_t NAME[]; extern const size_t NAME_words;` definitions holding IN.spv; with MOD,
      `tier0n::gpu::Module MOD()`; with MSL, the module's Metal part too: the MSL text and per entry point its
      threadgroup size and the buffer index of its push constants (METAL.json, slangc's -reflection-json for the
      Metal target). SPIRV.json (the same for SPIR-V) is the check of the binding rule the Metal backend relies on:
      every buffer at [[vk::binding(i, 0)]] sits at Metal [[buffer(i)]] (Slang numbers Metal buffers in declaration
      order unless a buffer carries `register(u<i>)`, so a gap or another order breaks the rule: the build stops).
  spv_tool.py msl IN.metal OUT.metal   (msl-fast: fast math and contraction, for a measurement variant)
      Prepends `#pragma METAL fp math_mode(safe)` and `#pragma METAL fp contract(off)` to slangc's MSL: with
      MTLMathModeSafe (or -fno-fast-math) alone the Metal compiler still contracts a*b+c into llvm.fmuladd; only the
      two pragmas give plain fmul and fadd (checked with `xcrun metal -S -emit-llvm`).

`nocontract` also gives every entry point the float-controls execution modes DenormPreserve, RoundingModeRTE and
SignedZeroInfNanPreserve for 32- and 64-bit floats (SPIR-V 1.4 core; TIER0N_DENORM_PRESERVE=0 drops DenormPreserve):
without them the L4 flushes float32 subnormals and its float32 division is not correctly rounded (selftest).
"""
import json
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


MSL_PRAGMAS = "#pragma METAL fp math_mode(safe)\n#pragma METAL fp contract(off)\n"
# msl-fast: a measurement variant's MSL (G2_FLOAT), fast math and contraction allowed; the Metal backend sees the pragma
# and compiles that module with MTLMathModeFast and fast math functions
MSL_FAST_PRAGMAS = "#pragma METAL fp math_mode(fast)\n#pragma METAL fp contract(fast)\n"
METAL_BUFFERS = 31  # Metal buffer argument indices 0..30
NO_PUSH = 0xFFFFFFFF  # an entry without push constants


def msl(src, dst, fast=False):
    open(dst, "w").write((MSL_FAST_PRAGMAS if fast else MSL_PRAGMAS) + open(src).read())


def _binding(p, kind):
    """The index of `p`'s binding of `kind` in slangc's reflection JSON, or None."""
    for b in ([p["binding"]] if "binding" in p else p.get("bindings", [])):
        if b.get("kind") == kind:
            return b["index"], b.get("space", 0)
    return None


def metal_entries(module, metal_json, spirv_json):
    """[(entry, x, y, z, push)] from the Metal reflection, after checking the binding rule against SPIR-V's."""
    mt, vk = json.load(open(metal_json)), json.load(open(spirv_json))
    errors, push_names, table = [], set(), {}
    for p in vk["parameters"]:
        if _binding(p, "pushConstantBuffer"):
            push_names.add(p["name"])
        elif (b := _binding(p, "descriptorTableSlot")) is not None:
            if b[1] != 0:
                errors.append(f"{p['name']} is in descriptor set {b[1]} (the table is set 0)")
            table[p["name"]] = b[0]
        else:
            errors.append(f"{p['name']} is neither a table buffer nor the push constants: {p.get('binding', p.get('bindings'))}")
    for p in mt["parameters"]:
        b = _binding(p, "constantBuffer")
        if b is None:
            errors.append(f"{p['name']} has no Metal buffer index")
            continue
        if b[0] >= METAL_BUFFERS:
            errors.append(f"{p['name']} at Metal [[buffer({b[0]})]] (Metal has {METAL_BUFFERS})")
        if p["name"] in push_names:
            continue
        if p["name"] not in table:
            errors.append(f"{p['name']} at Metal [[buffer({b[0]})]] has no Vulkan table binding")
        elif table[p["name"]] != b[0]:
            errors.append(f"{p['name']} is [[vk::binding({table[p['name']]}, 0)]] but Metal [[buffer({b[0]})]]")
    vk_entries = {e["name"]: e.get("threadGroupSize") for e in vk["entryPoints"]}
    entries = []
    for e in mt["entryPoints"]:
        x, y, z = e["threadGroupSize"]
        if vk_entries.get(e["name"]) != [x, y, z]:
            errors.append(f"entry {e['name']}: threadgroup size {[x, y, z]} on Metal, {vk_entries.get(e['name'])} on SPIR-V")
        push = NO_PUSH
        for p in e.get("bindings") or mt["parameters"]:
            if p["name"] in push_names and (b := _binding(p, "constantBuffer")) is not None:
                push = b[0]
        entries.append((e["name"], x, y, z, push))
    if errors:
        raise SystemExit(f"{module}: the Metal build breaks the binding rule (table slot i = Metal buffer i; declare the "
                         "buffers in binding order from 0, or give each `register(u<i>)`):\n  " + "\n  ".join(errors))
    return entries


def embed(out, name, src, mod=None, msl_path=None, metal_json=None, spirv_json=None):
    """The SPIR-V words as `name[]` / `name_words`; with `mod`, also `tier0n::gpu::Module mod()`, whose Metal part
    (MSL and entry table) is set when `msl_path` is given."""
    w = words(src)
    lines = [f"#include <cstddef>\n#include <cstdint>\nextern const uint32_t {name}[];\nextern const size_t {name}_words;\n",
             f"const uint32_t {name}[] = {{"]
    for k in range(0, len(w), 8):
        lines.append("  " + ", ".join(f"0x{x:08x}u" for x in w[k:k + 8]) + ",")
    lines.append(f"}};\nconst size_t {name}_words = {len(w)};\n")
    if mod:
        lines.append('#include "tier0n/gpu.h"')
        if msl_path:
            text = open(msl_path).read()
            delim = "TIER0N_MSL"
            if f"){delim}\"" in text:
                raise SystemExit(f"{msl_path}: contains the raw string's delimiter")
            entries = metal_entries(msl_path, metal_json, spirv_json)
            lines.append(f'static const char {name}_msl[] = R"{delim}({text}){delim}";')
            lines.append(f"static const tier0n::gpu::Entry {name}_entries[] = {{")
            for e, x, y, z, push in entries:
                lines.append(f'  {{"{e}", {x}u, {y}u, {z}u, {push}u}},')
            lines.append("};")
            lines.append(f"tier0n::gpu::Module {mod}() {{\n  return tier0n::gpu::Module{{{{{name}, {name}_words}}, {name}_msl, "
                         f"{name}_entries}};\n}}\n")
        else:
            lines.append(f"tier0n::gpu::Module {mod}() {{ return tier0n::gpu::Module{{{{{name}, {name}_words}}}}; }}\n")
    open(out, "w").write("\n".join(lines))


if __name__ == "__main__":
    cmd = sys.argv[1]
    if cmd == "nocontract":
        nocontract(sys.argv[2], sys.argv[3])
    elif cmd == "embed":
        embed(*sys.argv[2:])
    elif cmd == "msl":
        msl(sys.argv[2], sys.argv[3])
    elif cmd == "msl-fast":
        msl(sys.argv[2], sys.argv[3], fast=True)
    else:
        raise SystemExit(__doc__)
