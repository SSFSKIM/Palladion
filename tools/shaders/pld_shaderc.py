#!/usr/bin/env python3
"""pld_shaderc — compile one Slang module for both backends and generate its C++ (C1 FD7).

  pld_shaderc.py compile --src <module.slang> --out-dir <dir> --namespace <ns> [-I <dir>]...
                 [--slangc PATH] [--spirv-val PATH] [--spirv-cross PATH] [--depfile PATH]
  pld_shaderc.py header --out <file.h> --namespace <ns> <module name>...
  pld_shaderc.py gpu --src <module.slang> --out-dir <dir> --namespace <ns> [-I <dir>]... [--no-contract | --as-written] ...
  pld_shaderc.py gpu-header --out <file.h> --namespace <ns> <module name>...

The gpu mode (pld_gpu_shader_library, the GPU layer's modules: cpp/gpu, C12 N2) is described at `compile_gpu_module`;
the default mode below is the RHI's and is untouched by it.

`compile` runs the pinned slangc on the whole module (every `[shader(...)]` entry point) twice:
  -target spirv -O2      the Vulkan payload, validated with spirv-val (Vulkan 1.3)
  -target metal -O2      Metal Shading Language, compiled at run time through MTL4Compiler
and, for a module with a Metal target, root I6's fallback route to Metal: -target spirv -O0 -preserve-params, through
SPIRV-Cross one entry point at a time (ShaderSource::mslSpirvCross)
and writes <out-dir>/<name>.spv, <name>.metal, <name>.json (reflection) and <name>.gen.cpp, which defines
`const palladion::rhi::ShaderSource& <ns>::<name>()` with both payloads, the entry points (stage, threads per group)
and one bind-group layout per ParameterBlock, all taken from Slang's reflection and the SPIR-V itself.

Rules the module must follow, checked here so a pass never meets them at run time (S3 section 6, Metal rule 6):
  * every global shader parameter is a ParameterBlock<S>; group g is the g-th block declared;
  * every field of S is a resource (ConstantBuffer<T>, [RW]StructuredBuffer<T>, [RW]ByteAddressBuffer,
    Texture2D<T>, Texture2DArray<T>, TextureCube<T>, Texture2DMS<T>, RWTexture2D<T>, RWTexture2DArray<T>,
    SamplerState, SamplerComparisonState) or a fixed-size array of read-only ones (a resource table): binding b is
    field b, and on Metal field b sits at byte 8 * (b + the extra elements of earlier arrays) of the block's
    argument buffer, which the Metal backend relies on;
  * entry points are vertex, fragment or compute.
A binding's visibility is the set of stages whose entry points in this module touch it (from the SPIR-V entry-point
interfaces).

Slang's Metal output gives every entry function all of its module's ParameterBlocks, used or not, and so does
SPIRV-Cross on the fallback route; Metal needs each one bound. Each entry point records the groups its Metal functions declare
(ShaderEntryPoint::declaredGroups, read from the entry functions of both routes), and pipeline creation refuses layouts
that leave one out. Groups an entry point declares but never touches are reported, not refused: that is correct code,
whose pipelines include those groups all the same.

A module that only one backend can run (it uses a capability the other lacks) says so with `//! targets spirv`; its
Metal payload is then empty and createShaderModule refuses it on Metal.

Patches: a line `//! patch <entry> <kind>` or `//! patch <block>.<field> <kind>` in the module applies what Slang
cannot express to the emitted code (the S3 patch step):
  post_depth_coverage        entry: SPIR-V PostDepthCoverage; MSL [[sample_mask, post_depth_coverage]]
  sample_interlock           entry: SPIR-V pixel interlock -> sample interlock (ordered)
  pixel_interlock_unordered  entry: SPIR-V ordered pixel interlock -> unordered
  coherent                   binding: SPIR-V Coherent decoration (globallycoherent)
  raster_order_group         binding: MSL [[raster_order_group(0)]] on the argument-buffer member
"""
from __future__ import annotations

import argparse
import contextlib
import json
import math
import os
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import shader_store  # noqa: E402


class ShaderError(Exception):
    pass


# ----------------------------------------------------------------------------------------------- SPIR-V

OP_NAME, OP_EXTENSION, OP_MEMORY_MODEL, OP_ENTRY_POINT, OP_EXECUTION_MODE, OP_CAPABILITY = 5, 10, 14, 15, 16, 17
OP_DECORATE = 71
OP_TYPE_INT, OP_CONSTANT, OP_FUNCTION, OP_PTR_ACCESS_CHAIN, OP_IN_BOUNDS_PTR_ACCESS_CHAIN = 21, 43, 54, 67, 70
OP_COPY_OBJECT, OP_SCONVERT, OP_BITCAST, OP_SNEGATE, OP_ISUB, OP_IMUL, OP_SDIV = 83, 114, 124, 126, 130, 132, 135
OP_IADD, OP_SHIFT_LEFT = 128, 196
OP_SPEC_CONSTANT, OP_UCONVERT, OP_CONVERT_PTR_TO_U = 50, 113, 117
OP_TYPE_ARRAY, OP_TYPE_STRUCT, OP_TYPE_POINTER, OP_MEMBER_DECORATE = 28, 30, 32, 72
OP_TYPE_BOOL, OP_TYPE_FLOAT, OP_TYPE_VECTOR, OP_TYPE_MATRIX, STORAGE_WORKGROUP = 20, 22, 23, 24, 4
OP_FUNCTION_PARAMETER, OP_FUNCTION_END, OP_FUNCTION_CALL, OP_VARIABLE = 55, 56, 57, 59
OP_EXT_INST = 12
OP_LOAD, OP_STORE, OP_COPY_MEMORY, OP_COPY_MEMORY_SIZED, OP_ACCESS_CHAIN, OP_IN_BOUNDS_ACCESS_CHAIN = 61, 62, 63, 64, 65, 66
OP_COMPOSITE_CONSTRUCT, OP_COMPOSITE_EXTRACT, OP_COMPOSITE_INSERT, OP_COPY_LOGICAL = 80, 81, 82, 400
OP_SELECT, OP_PHI, OP_RETURN_VALUE = 169, 245, 254
DEC_ARRAY_STRIDE, DEC_OFFSET, STORAGE_PUSH_CONSTANT = 6, 35, 9
DEC_COHERENT, DEC_BINDING, DEC_DESCRIPTOR_SET = 23, 33, 34
EXEC_MODEL_STAGE = {0: "vertex", 4: "fragment", 5: "compute"}
CAP_SAMPLE_MASK_POST_DEPTH_COVERAGE = 4447
CAP_FRAGMENT_SHADER_SAMPLE_INTERLOCK = 5363
MODE_POST_DEPTH_COVERAGE = 4446
MODE_PIXEL_INTERLOCK_ORDERED, MODE_PIXEL_INTERLOCK_UNORDERED, MODE_SAMPLE_INTERLOCK_ORDERED = 5366, 5367, 5368


def spirv_words(data: bytes) -> list[int]:
    if len(data) % 4 or len(data) < 20:
        raise ShaderError("not a SPIR-V module")
    words = list(struct.unpack(f"<{len(data) // 4}I", data))
    if words[0] != 0x07230203:
        raise ShaderError("not a little-endian SPIR-V module")
    return words


def spirv_instructions(words: list[int]):
    """(index of the first word, opcode, operands) for every instruction."""
    i = 5
    while i < len(words):
        n, op = words[i] >> 16, words[i] & 0xFFFF
        if n == 0:
            raise ShaderError("malformed SPIR-V")
        yield i, op, words[i + 1:i + n]
        i += n


def spirv_string(operands: list[int]) -> tuple[str, int]:
    """A literal string at the start of operands, and how many words it takes."""
    raw = b"".join(struct.pack("<I", w) for w in operands)
    end = raw.index(b"\0")
    return raw[:end].decode(), end // 4 + 1


def spirv_interface(words: list[int]) -> dict[str, dict]:
    """Entry point name -> {stage, id, bindings: {(set, binding)}} from OpEntryPoint interfaces and decorations."""
    sets, bindings, entries = {}, {}, {}
    for _, op, ops in spirv_instructions(words):
        if op == OP_DECORATE and len(ops) >= 3 and ops[1] == DEC_DESCRIPTOR_SET:
            sets[ops[0]] = ops[2]
        elif op == OP_DECORATE and len(ops) >= 3 and ops[1] == DEC_BINDING:
            bindings[ops[0]] = ops[2]
        elif op == OP_ENTRY_POINT:
            name, n = spirv_string(ops[2:])
            entries[name] = {"stage": EXEC_MODEL_STAGE.get(ops[0]), "id": ops[1], "interface": ops[2 + n:]}
    for e in entries.values():
        e["bindings"] = {(sets[v], bindings[v]) for v in e["interface"] if v in sets and v in bindings}
    return entries


def check_pointer_steps(module: str, words: list[int]) -> None:
    """Refuses a step back from a pointer, `p - 4` or `p - n`, which Slang writes as an access chain whose Element is a
    negative constant or a negated value: valid SPIR-V, for which NVIDIA's driver reaches other memory (kernels hung an L4
    by each). And a step by a signed number widened to 64 bits, which is written to go either way: the sign is the run's, and an
    L4 drew wrong pictures once it was negative. And an address that goes back by a number that only the run knows,
    `uint64_t(p) - 8 * n`: Metal's compiler reached other memory by it in a large kernel, and no smaller one showed it."""
    names = spirv_names(words)
    widths, negative, zeros, either, function = {}, {}, set(), set(), None
    fixed, addresses = set(), set()  # what doesn't depend on the run; pointers as numbers
    for _, op, ops in spirv_instructions(words):
        if op == OP_ENTRY_POINT:
            names[ops[1]] = spirv_string(ops[2:])[0]
        elif op == OP_TYPE_INT:
            widths[ops[0]] = ops[1]
        elif op == OP_CONVERT_PTR_TO_U:
            addresses.add(ops[1])
        arithmetic = op in (OP_IADD, OP_ISUB, OP_IMUL, OP_SHIFT_LEFT, OP_UCONVERT, OP_SCONVERT, OP_COPY_OBJECT, OP_BITCAST)
        if op in (OP_CONSTANT, OP_SPEC_CONSTANT) or (arithmetic and fixed.issuperset(ops[2:])):
            fixed.add(ops[1])
        elif arithmetic and not addresses.isdisjoint(ops[2:]) and not (op == OP_ISUB and ops[3] in addresses):
            addresses.add(ops[1])  # and one less another is a distance
            if (op == OP_ISUB and ops[3] not in fixed) or (op == OP_IADD and any(negative.get(x, 0) is None for x in ops[2:])):
                raise ShaderError(f"{module}: {function} works out an address back from a pointer by a value: Metal's compiler reads "
                                  f"other memory by one in some kernels; go back by a constant, then forward by an index: "
                                  f"((T*)(uint64_t(p) - uint64_t(kMost) * sizeof(T)))[kMost - n]")
        if op == OP_CONSTANT and ops[0] in widths:
            # Element is read as signed whatever its type's signedness; a narrow literal is in the low bits.
            bits = widths[ops[0]]
            value = sum(w << (32 * i) for i, w in enumerate(ops[2:])) & ((1 << bits) - 1)
            if value >> (bits - 1):
                negative[ops[1]] = value - (1 << bits)
            elif not value:
                zeros.add(ops[1])
        # What -O2 makes of a negation: -(n + 1) is -1 - n, -(n * 4) is n * -4, and of a signed n, -(n / 2) is n / -2.
        elif (op == OP_SNEGATE or (op == OP_ISUB and (ops[2] in zeros or ops[2] in negative))
              or (op in (OP_IMUL, OP_SDIV) and (ops[2] in negative or ops[3] in negative))
              or (op in (OP_COPY_OBJECT, OP_SCONVERT, OP_BITCAST) and ops[2] in negative)):
            negative[ops[1]] = None  # by a number that only the run knows
        elif ((op == OP_SCONVERT and widths.get(ops[0]) == 64)
              or (op in (OP_IADD, OP_IMUL, OP_SHIFT_LEFT, OP_COPY_OBJECT, OP_BITCAST) and not either.isdisjoint(ops[2:]))):
            either.add(ops[1])
        elif op == OP_FUNCTION:
            function = names.get(ops[1], f"%{ops[1]}")
        elif op in (OP_PTR_ACCESS_CHAIN, OP_IN_BOUNDS_PTR_ACCESS_CHAIN) and ops[3] in negative:
            by = "back by a value" if negative[ops[3]] is None else f"by {negative[ops[3]]} elements"
            raise ShaderError(f"{module}: {function} steps a pointer {by}: NVIDIA's driver reaches other memory for a "
                              f"negative step (p - n, p[-n]); subtract within one index that is not negative, p[m - n], or "
                              f"work the address out as a number, in bytes: (T*)(uint64_t(p) - 16ull)")
        elif op in (OP_PTR_ACCESS_CHAIN, OP_IN_BOUNDS_PTR_ACCESS_CHAIN) and ops[3] in either:
            raise ShaderError(f"{module}: {function} steps a pointer by a signed value: NVIDIA's driver reaches other memory "
                              f"where it is negative; work the address out as a number, in bytes: (T*)(uint64_t(p) + "
                              f"uint64_t(by)), or step by an unsigned one")


def instruction(op: int, operands: list[int]) -> list[int]:
    return [((len(operands) + 1) << 16) | op] + operands


def string_operands(s: str) -> list[int]:
    raw = s.encode() + b"\0"
    raw += b"\0" * (-len(raw) % 4)
    return list(struct.unpack(f"<{len(raw) // 4}I", raw))


def patch_spirv(words: list[int], entry_patches: dict[str, list[str]], binding_patches: dict[tuple, list[str]]) -> list[int]:
    entries = spirv_interface(words)
    insts = list(spirv_instructions(words))
    caps = {ops[0] for _, op, ops in insts if op == OP_CAPABILITY}
    exts = set()
    for _, op, ops in insts:
        if op == OP_EXTENSION:
            exts.add(spirv_string(ops)[0])
    add_caps, add_exts, add_modes, add_decorations, replace_modes = [], [], [], [], {}
    for entry, kinds in entry_patches.items():
        if entry not in entries:
            raise ShaderError(f"patch names entry point {entry!r}, which the module does not have")
        eid = entries[entry]["id"]
        for kind in kinds:
            if kind == "post_depth_coverage":
                add_caps.append(CAP_SAMPLE_MASK_POST_DEPTH_COVERAGE)
                add_exts.append("SPV_KHR_post_depth_coverage")
                add_modes.append((eid, MODE_POST_DEPTH_COVERAGE))
            elif kind == "sample_interlock":
                add_caps.append(CAP_FRAGMENT_SHADER_SAMPLE_INTERLOCK)
                replace_modes[(eid, MODE_PIXEL_INTERLOCK_ORDERED)] = MODE_SAMPLE_INTERLOCK_ORDERED
            elif kind == "pixel_interlock_unordered":
                replace_modes[(eid, MODE_PIXEL_INTERLOCK_ORDERED)] = MODE_PIXEL_INTERLOCK_UNORDERED
            elif kind in ("coherent", "raster_order_group"):
                raise ShaderError(f"patch {kind} names a binding (<block>.<field>), not an entry point")
            else:
                raise ShaderError(f"unknown patch {kind!r}")
    var_of = {}
    sets, binds = {}, {}
    for _, op, ops in insts:
        if op == OP_DECORATE and ops[1] == DEC_DESCRIPTOR_SET:
            sets[ops[0]] = ops[2]
        elif op == OP_DECORATE and ops[1] == DEC_BINDING:
            binds[ops[0]] = ops[2]
    for v in sets:
        if v in binds:
            var_of[(sets[v], binds[v])] = v
    for key, kinds in binding_patches.items():
        for kind in kinds:
            if kind == "coherent":
                if key not in var_of:
                    raise ShaderError(f"patch coherent: no SPIR-V variable at set {key[0]} binding {key[1]} (unused?)")
                add_decorations.append(instruction(OP_DECORATE, [var_of[key], DEC_COHERENT]))
            elif kind != "raster_order_group":
                raise ShaderError(f"unknown binding patch {kind!r}")

    seen_modes = set()
    out = words[:5]
    last_cap = max(i for i, (_, op, _) in enumerate(insts) if op == OP_CAPABILITY)
    modes_after = {}
    for i, (_, op, ops) in enumerate(insts):
        if op == OP_EXECUTION_MODE:
            modes_after[ops[0]] = i
    first_decorate = next((i for i, (_, op, _) in enumerate(insts) if op == OP_DECORATE), None)
    last_entry = max(i for i, (_, op, _) in enumerate(insts) if op == OP_ENTRY_POINT)
    for i, (start, op, ops) in enumerate(insts):
        n = words[start] >> 16
        inst = words[start:start + n]
        if i == first_decorate:
            for d in add_decorations:
                out += d
        if op == OP_EXECUTION_MODE and (ops[0], ops[1]) in replace_modes:
            inst = instruction(OP_EXECUTION_MODE, [ops[0], replace_modes[(ops[0], ops[1])]] + list(ops[2:]))
            seen_modes.add((ops[0], ops[1]))
        out += inst
        if i == last_cap:
            for c in dict.fromkeys(add_caps):
                if c not in caps:
                    out += instruction(OP_CAPABILITY, [c])
            for e in dict.fromkeys(add_exts):
                if e not in exts:
                    out += instruction(OP_EXTENSION, string_operands(e))
        for eid, mode in add_modes:
            if modes_after.get(eid, last_entry) == i:
                out += instruction(OP_EXECUTION_MODE, [eid, mode])
    for key in replace_modes:
        if key not in seen_modes:
            raise ShaderError("patch: the entry point has no ordered pixel interlock to change")
    return out


# ----------------------------------------------------------------------------------------------- reflection

BINDING_TYPE = {
    "UniformBuffer": "UniformBuffer", "StorageBufferReadOnly": "StorageBufferReadOnly",
    "StorageBuffer": "StorageBuffer", "Texture": "Texture", "StorageTexture": "StorageTexture", "Sampler": "Sampler",
}


def binding_of_type(where: str, t: dict) -> dict:
    """{type, multisampled, dimension} of one resource (an element of an array binding included)."""
    kind = t.get("kind")
    if kind == "constantBuffer":
        return {"type": "UniformBuffer", "multisampled": False, "dimension": "D2"}
    if kind == "samplerState":  # a comparison sampler too: comparison is a property of the Sampler bound
        return {"type": "Sampler", "multisampled": False, "dimension": "D2"}
    if kind == "resource":
        shape, access = t.get("baseShape"), t.get("access", "read")
        writable = access != "read"  # readWrite, write, rasterOrdered, append, consume
        if shape in ("structuredBuffer", "byteAddressBuffer"):
            return {"type": "StorageBuffer" if writable else "StorageBufferReadOnly", "multisampled": False,
                    "dimension": "D2"}
        ms = bool(t.get("multisample"))
        if shape == "texture2D":
            dim = "D2Array" if t.get("array") else "D2"
            if ms and (writable or dim != "D2"):
                raise ShaderError(f"{where}: a multisampled texture is a single-layer Texture2DMS")
            return {"type": "StorageTexture" if writable else "Texture", "multisampled": ms, "dimension": dim}
        if shape == "textureCube" and not t.get("array") and not writable:
            return {"type": "Texture", "multisampled": False, "dimension": "Cube"}
        raise ShaderError(f"{where}: resource shape {shape!r}{' array' if t.get('array') else ''}"
                          f"{' (writable)' if writable else ''} is not supported (Texture2D, Texture2DArray, "
                          f"TextureCube, Texture2DMS, RWTexture2D, RWTexture2DArray and buffers are)")
    raise ShaderError(f"{where}: a ParameterBlock field must be a resource; put uniform data in a ConstantBuffer<T> "
                      f"field (found {kind!r})")


def field_binding(module: str, block: str, field: dict) -> dict:
    """{type, multisampled, dimension, count} of a ParameterBlock field; count > 0 for an array binding (a resource
    table of Texture, StorageBufferReadOnly or Sampler elements, C1 FD7 rule 1)."""
    t = field["type"]
    where = f"{module}: {block}.{field['name']}"
    if t.get("kind") != "array":
        return binding_of_type(where, t) | {"count": 0}
    n = t.get("elementCount", 0)
    if not n:
        raise ShaderError(f"{where}: an array binding has a fixed element count")
    b = binding_of_type(where, t["elementType"])
    if b["type"] not in ("Texture", "StorageBufferReadOnly", "Sampler") or b["multisampled"]:
        raise ShaderError(f"{where}: an array binding holds read-only resources (single-sample textures, read-only "
                          f"structured buffers or samplers), not {b['type']}")
    return b | {"count": n}


def payload_type(t: dict) -> dict | None:
    """The element type of a buffer binding whose bytes the CPU writes (ConstantBuffer<T>, [RW]StructuredBuffer<T>)."""
    if t.get("kind") == "constantBuffer":
        return t.get("elementType")
    if t.get("kind") == "resource" and t.get("baseShape") == "structuredBuffer":
        return t.get("resultType")
    return None


def payload_layout(t: dict, path: str, out: list) -> None:
    """Every offset, size and stride of a payload type, in a fixed order, as (path, what, bytes)."""
    size = next((x.get("value") for x in t.get("sizes", []) if x.get("kind") == "uniform"), None)
    kind = t.get("kind")
    if kind == "struct":  # fields first, so the first difference names the field that moved
        for f in t.get("fields", []):
            b, fp = f.get("binding", {}), f"{path}.{f['name']}"
            out.append((fp, "offset", b.get("offset")))  # a field's own size may differ harmlessly (a final float3)
            payload_layout(f["type"], fp, out)
        out.append((path, "size", size))
    elif kind == "array":
        out.append((path, "array stride", t.get("uniformStride")))
        payload_layout(t["elementType"], path + "[]", out)
    elif kind == "matrix":
        out.append((path, "size", size))


def element_stride(t: dict) -> int | None:
    """The distance between consecutive records of a structured buffer: the element's size rounded to its alignment
    (a float3 record is 16 bytes apart in SPIR-V and 12 in MSL, where it is a packed_float3)."""
    size = next((x for x in t.get("sizes", []) if x.get("kind") == "uniform"), None)
    if size is None:
        return None
    align = size.get("alignment", 1)
    return -(-size["value"] // align) * align


def check_payload_abi(module: str, where: str, spv_binding: dict, msl_binding: dict) -> None:
    """Uniform and storage payloads are written once by the CPU for both backends: their byte layouts must agree."""
    a, b = [], []
    for binding, out in ((spv_binding, a), (msl_binding, b)):
        t = payload_type(binding) or {}
        payload_layout(t, where, out)
        if binding.get("baseShape") == "structuredBuffer":
            out.append((where, "record stride", element_stride(t)))
    for x, y in zip(a, b):
        if x != y:
            raise ShaderError(f"{module}: {x[0]}: {x[1]} {x[2]} in SPIR-V but {y[2]} in MSL; a payload must have one "
                              f"byte layout on both backends (a float3 takes 16 bytes in a Metal constant buffer and "
                              f"12 in SPIR-V, a structured buffer of float3 has a 16-byte record stride in SPIR-V and 12 "
                              f"in MSL, and uniform arrays have a 16-byte stride in SPIR-V only): use 4-component "
                              f"vectors, explicit padding or arrays of 16-byte elements")
    if len(a) != len(b):
        raise ShaderError(f"{module}: {where}: the payload's SPIR-V and MSL layouts differ in shape")


def build_layout(module: str, spv_refl: dict, msl_refl: dict | None, interface: dict[str, dict]) -> tuple[list, list]:
    """(groups, entries) from the SPIR-V and Metal reflection (None: no Metal target) and the SPIR-V interfaces."""
    groups = []
    msl_params = {p["name"]: p for p in msl_refl.get("parameters", [])} if msl_refl is not None else None
    for g, p in enumerate(spv_refl.get("parameters", [])):
        name = p["name"]
        if p["type"].get("kind") != "parameterBlock":
            raise ShaderError(f"{module}: global parameter {name!r} is not a ParameterBlock; declare every resource in "
                              f"a ParameterBlock (S3 Metal rule 6)")
        b = p["binding"]
        if b.get("kind") != "subElementRegisterSpace" or b.get("index") != g:
            raise ShaderError(f"{module}: ParameterBlock {name!r} has SPIR-V binding {b}, expected descriptor set {g}")
        elem = p["type"]["elementType"]
        mfields = None
        if msl_params is not None:
            mb = msl_params.get(name, {}).get("binding", {})
            if mb.get("kind") != "constantBuffer" or mb.get("index") != g:
                raise ShaderError(f"{module}: ParameterBlock {name!r} is not at Metal buffer {g} ({mb})")
            mfields = {f["name"]: f for f in msl_params[name]["type"]["elementType"]["fields"]}
        entries = []
        slot = 0  # the field's Metal argument-buffer slot: an array of n takes n
        for i, f in enumerate(elem.get("fields", [])):
            fbind = field_binding(module, name, f)
            fb = f.get("binding", {})
            if fb.get("kind") != "descriptorTableSlot" or fb.get("index") != i:
                raise ShaderError(f"{module}: {name}.{f['name']} has SPIR-V binding {fb}, expected {i}")
            # An array binding's payload is its element's (StructuredBuffer<T> b[n]).
            st, mt = f["type"], mfields[f["name"]]["type"] if mfields is not None else None
            while st.get("kind") == "array" and mt is not None and mt.get("kind") == "array":
                st, mt = st["elementType"], mt["elementType"]
            if mt is not None and payload_type(st) is not None:
                check_payload_abi(module, f"{name}.{f['name']}", st, mt)
            size = 8 * max(fbind["count"], 1)
            mfb = mfields.get(f["name"], {}).get("binding", {}) if mfields is not None else {"offset": 8 * slot,
                                                                                            "size": size}
            if mfb.get("offset") != 8 * slot or mfb.get("size") != size:
                raise ShaderError(f"{module}: {name}.{f['name']} sits at Metal argument-buffer offset "
                                  f"{mfb.get('offset')} (size {mfb.get('size')}), expected {8 * slot} ({size})")
            used = {e["stage"] for e in interface.values() if (g, i) in e["bindings"]}
            vis = [s for s in ("vertex", "fragment", "compute") if s in used]
            entries.append({"binding": i, "name": f["name"], "type": fbind["type"],
                            "multisampled": fbind["multisampled"], "dimension": fbind["dimension"],
                            "count": fbind["count"], "slot": slot, "visibility": vis})
            slot += max(fbind["count"], 1)
        if not entries:
            raise ShaderError(f"{module}: ParameterBlock {name!r} has no fields")
        groups.append({"block": name, "type": elem.get("name", ""), "entries": entries})
    if len(groups) > 4:
        raise ShaderError(f"{module}: {len(groups)} ParameterBlocks; a pipeline takes at most 4 bind groups")
    entries = []
    for e in spv_refl.get("entryPoints", []):
        stage = e["stage"]
        if stage not in ("vertex", "fragment", "compute"):
            raise ShaderError(f"{module}: entry point {e['name']!r} has stage {stage!r}")
        if e["name"] not in interface:
            raise ShaderError(f"{module}: entry point {e['name']!r} missing from the SPIR-V")
        for prm in e.get("parameters", []):
            if prm.get("binding", {}).get("kind") not in (None, "varyingInput", "varyingOutput"):
                raise ShaderError(f"{module}: entry point {e['name']!r} takes uniform parameter {prm['name']!r}; "
                                  f"declare it in a ParameterBlock")
        tpg = e.get("threadGroupSize", [1, 1, 1]) if stage == "compute" else [1, 1, 1]
        uses = []
        for g, b in sorted(interface[e["name"]]["bindings"]):
            le = groups[g]["entries"][b] if g < len(groups) and b < len(groups[g]["entries"]) else None
            if le is None:
                raise ShaderError(f"{module}: entry point {e['name']!r} uses set {g} binding {b}, which no "
                                  f"ParameterBlock field declares")
            uses.append({"group": g, "binding": b, "type": le["type"], "multisampled": le["multisampled"],
                         "dimension": le["dimension"], "count": le["count"]})
        entries.append({"name": e["name"], "stage": stage, "threads": [int(x) for x in tpg], "uses": uses})
    if not entries:
        raise ShaderError(f"{module}: no [shader(...)] entry points")
    return groups, entries


# ----------------------------------------------------------------------------------------------- MSL patches

def asks_rays(words: list[int]) -> bool:
    """Whether a module's SPIR-V has ray queries (OpCapability RayQueryKHR)."""
    return any(op == 17 and args[0] == 4472 for _, op, args in spirv_instructions(words))


RAY_FLAGS = "raytracing::intersection_params _slang_ray_flags_to_intersection_params(uint flags){"
RAY_PARAMS = "raytracing::intersection_params params;\n"


def patch_ray_flags(text: str, module: str) -> str:
    """Slang 2026.23.1's helper that turns RAY_FLAG_* into Metal's intersection_params passes over
    RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH (0x04): a query that asks only whether anything is hit then looks for the
    nearest hit, the same answer later. The line it lacks is added, and another: every structure of the engine is of
    triangles, which Metal looks through faster once it is told."""
    start = text.find(RAY_FLAGS)
    if start < 0:
        return text
    end = text.find("return params;", start)
    if end >= 0 and "accept_any_intersection" in text[start:end]:
        return text
    at = text.find(RAY_PARAMS, start)
    if at < 0 or end < at:
        raise ShaderError(f"{module}: Slang's helper for the flags of a ray query has another form: see patch_ray_flags")
    at += len(RAY_PARAMS)
    return (text[:at] + "                if (flags & 0x04) /* RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH */\n"
            "                    params.accept_any_intersection(true);\n"
            "                params.assume_geometry_type(raytracing::geometry_type::triangle);\n" + text[at:])


def patch_msl(text: str, module: str, entry_patches: dict, binding_patches: dict, groups: list,
              cross: bool = False) -> str:
    """The MSL patches, on Slang's MSL. On SPIRV-Cross's MSL of one entry point (cross), they are checked instead:
    SPIRV-Cross writes post_depth_coverage from the patched SPIR-V's execution mode, and a raster order group on
    every resource an interlock section touches."""
    if cross:
        for entry, kinds in entry_patches.items():
            if "post_depth_coverage" in kinds and "[[sample_mask, post_depth_coverage]]" not in text:
                raise ShaderError(f"{module}: SPIRV-Cross's {entry} has no post_depth_coverage sample mask")
        for (g, b), kinds in binding_patches.items():
            member = f"{groups[g]['block']}_{groups[g]['entries'][b]['name']}"
            if "raster_order_group" in kinds and member in text and not re.search(
                    re.escape(member) + r" \[\[id\(\d+\), raster_order_group\(0\)\]\]", text):
                raise ShaderError(f"{module}: SPIRV-Cross put {member} in no raster order group")
        return text
    for entry, kinds in entry_patches.items():
        for kind in kinds:
            if kind != "post_depth_coverage":
                continue
            # The signature is on the `[[fragment]]` line or the one after it (other attributes come first).
            lines = text.split("\n")
            sig = next((k for j, l in enumerate(lines) if l.startswith("[[fragment]]")
                        for k in (j, j + 1) if k < len(lines) and re.search(r"\b" + re.escape(entry) + r"\(", lines[k])),
                       None)
            if sig is None or "[[sample_mask]]" not in lines[sig]:
                raise ShaderError(f"{module}: patch post_depth_coverage: {entry} has no [[sample_mask]] input")
            lines[sig] = lines[sig].replace("[[sample_mask]]", "[[sample_mask, post_depth_coverage]]")
            text = "\n".join(lines)
    for (g, b), kinds in binding_patches.items():
        if "raster_order_group" not in kinds:
            continue
        struct_name, field = groups[g]["type"], groups[g]["entries"][b]["name"]
        s = re.search(r"\nstruct " + re.escape(struct_name) + r"_\w+\n\{\n(.*?)\n\};", text, re.S)
        if not s:
            raise ShaderError(f"{module}: patch raster_order_group: argument-buffer struct of {struct_name} not found")
        body, n = re.subn(r"(\b" + re.escape(field) + r"_\d+)\s*;", r"\1 [[raster_order_group(0)]];", s.group(1), count=1)
        if n != 1:
            raise ShaderError(f"{module}: patch raster_order_group: member {field} not found in {struct_name}")
        text = text[:s.start(1)] + body + text[s.end(1):]
    return text


PATCH_RE = re.compile(r"^//! patch ([\w.]+) (\w+)\s*$", re.M)
TARGETS_RE = re.compile(r"^//! targets ([\w,]+)\s*$", re.M)


def read_targets(module: str, source: str) -> set[str]:
    found = TARGETS_RE.findall(source)
    if not found:
        return {"spirv", "metal"}
    targets = set(found[-1].split(","))
    if targets - {"spirv", "metal"} or "spirv" not in targets:
        raise ShaderError(f"{module}: //! targets takes spirv or spirv,metal (layouts come from the SPIR-V)")
    return targets


def read_patches(source: str) -> tuple[dict, dict]:
    entry, binding = {}, {}
    for target, kind in PATCH_RE.findall(source):
        if "." in target:
            binding.setdefault(target, []).append(kind)
        else:
            entry.setdefault(target, []).append(kind)
    return entry, binding


def resolve_binding_patches(module: str, named: dict, groups: list) -> dict:
    out = {}
    for target, kinds in named.items():
        block, field = target.split(".", 1)
        for g, grp in enumerate(groups):
            if grp["block"] != block:
                continue
            for e in grp["entries"]:
                if e["name"] == field:
                    out[(g, e["binding"])] = kinds
                    break
            else:
                raise ShaderError(f"{module}: patch names {target}, which has no such field")
            break
        else:
            raise ShaderError(f"{module}: patch names {target}, which has no such ParameterBlock")
    return out


# ----------------------------------------------------------------------------------------------- C++

STAGE_BIT = {"vertex": "kStageVertex", "fragment": "kStageFragment", "compute": "kStageCompute"}


def cpp_bytes(data: bytes) -> str:
    lines = []
    for i in range(0, len(data), 24):
        lines.append("    " + ",".join(f"0x{b:02x}" for b in data[i:i + 24]) + ",")
    return "\n".join(lines)


def cpp_msl(text: str) -> str:
    # Adjacent raw literals, each well below every compiler's limit for one literal.
    delim = "pldmsl"
    while f"){delim}\"" in text:
        delim += "x"
    chunks = [text[i:i + 8192] for i in range(0, len(text), 8192)] or [""]
    return "\n".join(f'    R"{delim}({c}){delim}"' for c in chunks)


def emit_cpp(name: str, namespace: str, spirv: bytes, msl: str, groups: list, entries: list, version: str,
             cross: list[str] | None = None) -> str:
    ns = namespace.replace(".", "::")
    out = [f"// Generated by tools/shaders/pld_shaderc.py from {name}.slang (Slang {version}). Do not edit.",
           '#include "palladion/rhi/shader.h"', "", "namespace {", "using namespace palladion::rhi;", ""]
    out.append(f"alignas(4) const uint8_t kSpirv[] = {{\n{cpp_bytes(spirv)}\n}};")
    out.append(f"const char kMsl[] =\n{cpp_msl(msl)};")
    cross = cross or []
    for i, t in enumerate(cross):
        out.append(f"const char kCross{i}[] =\n{cpp_msl(t)};")
    out.append("const std::string_view kCross[] = {")
    out += [f"    std::string_view(kCross{i}, sizeof kCross{i} - 1)," for i in range(len(cross))] or ["    {}"]
    out.append("};")
    for i, e in enumerate(entries):
        out.append(f"const ShaderBindingUse kUses{i}[] = {{")
        for u in e["uses"]:
            ms = "true" if u["multisampled"] else "false"
            out.append(f"    {{{u['group']}, {u['binding']}, BindingType::{u['type']}, {ms}, "
                       f"TextureDimension::{u['dimension']}, {u['count']}}},")
        if not e["uses"]:
            out.append("    {}")
        out.append("};")
    out.append("const ShaderEntryPoint kEntries[] = {")
    for i, e in enumerate(entries):
        t = e["threads"]
        declared = sum(1 << g for g in e.get("declared", []))
        out.append(f'    {{"{e["name"]}", {STAGE_BIT[e["stage"]]}, {{{t[0]}, {t[1]}, {t[2]}}}, '
                   f'std::span<const ShaderBindingUse>(kUses{i}, {len(e["uses"])}), 0x{declared:x}u}},')
    out.append("};")
    for g, grp in enumerate(groups):
        out.append(f"const BindGroupLayoutEntry kGroup{g}[] = {{")
        for e in grp["entries"]:
            vis = " | ".join(STAGE_BIT[s] for s in e["visibility"]) or "0"
            ms = "true" if e["multisampled"] else "false"
            out.append(f"    {{{e['binding']}, uint32_t({vis}), BindingType::{e['type']}, {ms}, "
                       f"TextureDimension::{e['dimension']}, {e['count']}}},  // {e['name']}")
        out.append("};")
    out.append("const ShaderGroupLayout kGroups[] = {")
    for g, grp in enumerate(groups):
        out.append(f'    {{"{grp["block"]}", "{grp["type"]}", kGroup{g}}},')
    if not groups:
        out.append("    {}")
    out.append("};")
    out += ["}  // namespace", "", f"namespace {ns} {{", f"const ShaderSource& {name}() {{",
            "    static const ShaderSource source{",
            f'        "{name}", kSpirv, std::string_view(kMsl, sizeof kMsl - 1), kEntries,',
            f"        std::span<const ShaderGroupLayout>(kGroups, {len(groups)}), \"{version}\",",
            f"        std::span<const std::string_view>(kCross, {len(cross)})}};",
            "    return source;", "}", f"}}  // namespace {ns}", ""]
    return "\n".join(out)


def emit_header(namespace: str, names: list[str]) -> str:
    ns = namespace.replace(".", "::")
    out = ["// Generated by tools/shaders/pld_shaderc.py. Do not edit.", "#pragma once",
           '#include "palladion/rhi/shader.h"', "", f"namespace {ns} {{"]
    out += [f"const palladion::rhi::ShaderSource& {n}();" for n in names]
    out += [f"}}  // namespace {ns}", ""]
    return "\n".join(out)


# ----------------------------------------------------------------------------------------------- driver

ROOT = Path(__file__).resolve().parents[2]


def local(text: str, base: Path) -> str:
    """Text with the absolute directories of the run and of this checkout made relative: diagnostics and generated
    code must not carry a local path (the repository is public)."""
    for d in dict.fromkeys((str(base), str(ROOT))):
        text = text.replace(d + os.sep, "").replace(d, ".")
    return text


def run(cmd: list[str], cwd: Path = ROOT) -> str:
    p = subprocess.run(cmd, capture_output=True, text=True, cwd=cwd)
    if p.returncode != 0:
        raise ShaderError(f"{Path(cmd[0]).name} failed ({p.returncode}):\n{local((p.stdout + p.stderr).strip(), cwd)}")
    return p.stdout + p.stderr


def metal_entry_groups(common: list[str], base: Path, out_dir: Path, entry: dict) -> set[int]:
    """The ParameterBlock groups one entry point touches on Metal. A whole-module MSL compile hands every block to
    every entry function, so this compiles the entry point alone and reads which blocks its reflection marks used."""
    # A scratch directory of its own: the build compiles modules concurrently into one output directory, and entry
    # names repeat across modules.
    with tempfile.TemporaryDirectory(prefix="entry.", dir=out_dir) as scratch:
        stem = Path(scratch) / entry["name"]
        run(common + ["-target", "metal", "-entry", entry["name"], "-stage", entry["stage"], "-o", f"{stem}.metal",
                      "-reflection-json", f"{stem}.json"], base)
        refl = json.loads(Path(f"{stem}.json").read_text())
    return {b["binding"]["index"] for b in refl["entryPoints"][0].get("bindings", [])
            if b["binding"].get("kind") == "constantBuffer" and b["binding"].get("used")}


def check_target_uses(module: str, entries: list, metal_groups: dict[str, set[int]]) -> None:
    """Refuse an entry point whose ParameterBlock use differs by target (a __target_switch reaching another block):
    the generated uses come from SPIR-V, and the RHI checks a draw or dispatch against them on both backends."""
    for e in entries:
        spv = {u["group"] for u in e["uses"]}
        mtl = metal_groups[e["name"]]
        if spv != mtl:
            raise ShaderError(f"{module}: entry point {e['name']!r} touches ParameterBlock group(s) "
                              f"{sorted(spv)} on SPIR-V but {sorted(mtl)} on Metal; an entry point's resource use "
                              "must not differ by target")


# The start of an entry function's signature, up to the opening parenthesis of its parameter list: a stage, then
# attributes (`[[early_fragment_tests]]`, possibly with arguments) and type words, none of them a parenthesis, then the
# function's name. Slang writes the stage as an attribute (`[[fragment]] pixelOutput_0 fsMain(`), SPIRV-Cross as a
# keyword after other attributes (`[[ early_fragment_tests ]] fragment fsMain_out fsMain(`).
SLANG_ENTRY_RE = re.compile(r"^\[\[(?:vertex|fragment|kernel)\]\](?:\s*\[\[[^\]\n]*\]\]|[^()\[\]{};])*?\b(\w+)\(", re.M)
CROSS_ENTRY_RE = re.compile(r"^(?:\[\[[^\]\n]*\]\]\s*)*(?:vertex|fragment|kernel)\s"
                            r"(?:\s*\[\[[^\]\n]*\]\]|[^()\[\]{};])*?\b(\w+)\(", re.M)


def parameter_list(text: str, open_paren: int) -> str:
    """The text between the parenthesis at `open_paren` and the one that closes it."""
    depth = 0
    for i in range(open_paren, len(text)):
        depth += {"(": 1, ")": -1}.get(text[i], 0)
        if depth == 0:
            return text[open_paren + 1:i]
    raise ShaderError("unbalanced parentheses in MSL")


def metal_declared_groups(module: str, text: str, entry: str, groups: list, cross: bool = False) -> set[int]:
    """The ParameterBlock groups entry function `entry` of Metal text `text` takes: its `[[buffer(g)]]` parameters on
    Slang's route, its `spvDescriptorSetBuffer<g>` parameters on SPIRV-Cross's (cross). Group g is Metal buffer g on
    both; a buffer parameter that is no ParameterBlock's is refused, since nothing would bind it.

    Slang keeps the entry point's name. SPIRV-Cross's text holds one entry function, which must bear the entry point's
    name: SPIRV-Cross renames one MSL reserves (`buffer` to `_buffer`), which is refused."""
    route = "SPIRV-Cross" if cross else "Slang"
    sigs = list((CROSS_ENTRY_RE if cross else SLANG_ENTRY_RE).finditer(text))
    if cross:
        if len(sigs) != 1:
            raise ShaderError(f"{module}: SPIRV-Cross's MSL of {entry!r} has no entry function, or several")
        if sigs[0].group(1) != entry:  # `buffer` becomes `_buffer`, a name MSL reserves
            raise ShaderError(f"{module}: SPIRV-Cross named entry point {entry!r}'s function {sigs[0].group(1)!r}, and "
                              f"the Metal backend looks a function up by its entry point's name: rename the entry point")
        sig = sigs[0]
    else:
        sig = next((m for m in sigs if m.group(1) == entry), None)
        if sig is None:
            raise ShaderError(f"{module}: Slang's MSL has no entry function {entry!r}")
    params = parameter_list(text, sig.end() - 1)
    declared = set()
    for m in re.finditer(r"\[\[buffer\((\d+)\)\]\]", params):
        b = int(m.group(1))
        arg = params[params.rfind(",", 0, m.start()) + 1:m.start()]
        block = re.search(r"\bspvDescriptorSetBuffer(\d+)\s*&", arg) if cross else True
        if b >= len(groups) or not block or (cross and int(block.group(1)) != b):
            raise ShaderError(f"{module}: {entry}'s Metal code ({route}) takes Metal "
                              f"buffer {b} ({arg.strip()}), which is no ParameterBlock's argument buffer")
        declared.add(b)
    return declared


def report_unused(module: str, entries: list, groups: list) -> None:
    """Report the groups an entry point's Metal code declares but the entry point never touches (correct code: its
    pipelines include them all the same), one line per module, without failing the build."""
    unused = []
    for e in entries:
        idle = sorted(set(e["declared"]) - {u["group"] for u in e["uses"]})
        if idle:
            unused.append(f"{e['name']}: " + ", ".join(f"group {g} ({groups[g]['block']})" for g in idle))
    if unused:
        print(f"pld_shaderc: {module}: declared on Metal but unused, so in every pipeline's layouts all the same: "
              + "; ".join(unused), file=sys.stderr)


CROSS_STAGE = {"vertex": "vert", "fragment": "frag", "compute": "comp"}
CROSS_FLAGS = ["--msl", "--msl-version", "30200", "--msl-argument-buffers", "--msl-argument-buffer-tier", "1",
               "--msl-force-active-argument-buffer-resources", "--msl-decoration-binding"]


def cross_msl(module: str, spv: Path, entries: list, groups: list, spirv_cross: str, out_dir: Path) -> list[str]:
    """Root I6's fallback route to Metal: SPIRV-Cross on the module's unoptimised SPIR-V, one MSL text per entry point.
    Each ParameterBlock is the argument buffer of its group, as on the direct route (S3's flags); member ids are the
    SPIR-V bindings (--msl-decoration-binding), rewritten here to the argument-buffer slots the backend writes (an
    array binding of n takes n slots, so later fields move)."""
    texts = []
    with tempfile.TemporaryDirectory(prefix="cross.", dir=out_dir) as scratch:
        for e in entries:
            o = Path(scratch) / f"{e['name']}.metal"
            run([spirv_cross, str(spv), *CROSS_FLAGS, "--entry", e["name"], "--stage", CROSS_STAGE[e["stage"]],
                 "--output", str(o)], out_dir)
            text = o.read_text()
            for g, grp in enumerate(groups):
                st = re.search(r"\nstruct spvDescriptorSetBuffer" + str(g) + r"\n\{\n(.*?)\n\};", text, re.S)
                if not st:
                    raise ShaderError(f"{module}: SPIRV-Cross wrote no argument buffer for group {g} ({e['name']})")
                slots = {x["binding"]: x["slot"] for x in grp["entries"]}
                body, n = re.subn(r"\[\[id\((\d+)\)", lambda m: f"[[id({slots[int(m.group(1))]})", st.group(1))
                if n != len(slots):
                    raise ShaderError(f"{module}: SPIRV-Cross's argument buffer of group {g} has {n} members, "
                                      f"expected {len(slots)} ({e['name']})")
                text = text[:st.start(1)] + body + text[st.end(1):]
            texts.append(text)
    return texts


def compile_module(src: Path, out_dir: Path, namespace: str, includes: list[str], slangc: str, spirv_val: str,
                   depfile: str | None, spirv_cross: str = "spirv-cross") -> None:
    name = src.stem
    if not re.match(r"^[a-z_][a-z0-9_]*$", name):
        raise ShaderError(f"{src.name}: a module's file stem is a C++ identifier in lower case")
    out_dir = out_dir.resolve()  # the tools below run from other directories
    out_dir.mkdir(parents=True, exist_ok=True)
    spv, msl, refl, mrefl = (out_dir / f"{name}{s}" for s in (".spv", ".metal", ".json", ".metal.json"))
    # slangc runs from the checkout root on relative paths (from the module's directory for a module outside it), so
    # its diagnostics and the MSL's #line directives name no local directory.
    src = src.resolve()
    base = ROOT if src.is_relative_to(ROOT) else src.parent
    common = [slangc, os.path.relpath(src, base), "-O2", "-matrix-layout-column-major", "-fvk-use-entrypoint-name"]
    for inc in includes:
        common += ["-I", os.path.relpath(Path(inc).resolve(), base)]
    dep = out_dir / f"{name}.slang.d"
    source = src.read_text()
    targets = read_targets(name, source)
    run(common + ["-target", "spirv", "-o", str(spv), "-reflection-json", str(refl), "-depfile", str(dep)], base)
    if "metal" in targets:
        run(common + ["-target", "metal", "-o", str(msl), "-reflection-json", str(mrefl)], base)
    else:
        msl.write_text("")
    version = run([slangc, "-version"]).strip()
    entry_patches, named_binding_patches = read_patches(source)
    spv_refl = json.loads(refl.read_text())
    msl_refl = json.loads(mrefl.read_text()) if "metal" in targets else None
    words = spirv_words(spv.read_bytes())
    check_pointer_steps(name, words)
    groups, entries = build_layout(name, spv_refl, msl_refl, spirv_interface(words))
    if "metal" in targets:
        check_target_uses(name, entries, {e["name"]: metal_entry_groups(common, base, out_dir, e) for e in entries})
    binding_patches = resolve_binding_patches(name, named_binding_patches, groups)
    if entry_patches or binding_patches:
        words = patch_spirv(words, entry_patches, binding_patches)
        spv.write_bytes(struct.pack(f"<{len(words)}I", *words))
    run([spirv_val, "--target-env", "vulkan1.3", str(spv)], out_dir)
    msl_text = patch_msl(msl.read_text(), name, entry_patches, binding_patches, groups) if "metal" in targets else ""
    msl.write_text(msl_text)
    for e in entries:
        e["declared"] = sorted(metal_declared_groups(name, msl_text, e["name"], groups)) if "metal" in targets else []
    cross = []
    if "metal" in targets:
        xspv = out_dir / f"{name}.cross.spv"
        run([c for c in common if c != "-O2"] + ["-O0", "-preserve-params", "-target", "spirv", "-o", str(xspv)], base)
        if entry_patches or binding_patches:
            xw = patch_spirv(spirv_words(xspv.read_bytes()), entry_patches, binding_patches)
            xspv.write_bytes(struct.pack(f"<{len(xw)}I", *xw))
        cross = [patch_msl(t, name, {e: k for e, k in entry_patches.items() if e == entry["name"]}, binding_patches,
                           groups, cross=True)
                 for entry, t in zip(entries, cross_msl(name, xspv, entries, groups, spirv_cross, out_dir))]
        # A pipeline is created without knowing the route: an entry point declares what either route's code takes.
        for e, t in zip(entries, cross):
            e["declared"] = sorted(set(e["declared"]) | metal_declared_groups(name, t, e["name"], groups, cross=True))
        report_unused(name, entries, groups)
    gen = out_dir / f"{name}.gen.cpp"
    text = emit_cpp(name, namespace, spv.read_bytes(), msl_text, groups, entries, version, cross)
    if not gen.exists() or gen.read_text() != text:
        gen.write_text(text)
    if depfile:
        write_depfile(depfile, gen, [(base / d).resolve() for d in make_prerequisites(dep.read_text())])


# ----------------------------------------------------------------------------------------------- the GPU layer's mode
#
# pld_gpu_shader_library (C12 N2; the plan's request 2): a module of the GPU layer (cpp/gpu, palladion/gpu/gpu.h) has no
# bind groups. A kernel takes one pushed block ([[vk::push_constant]] ConstantBuffer<P>, at most 128 bytes) whose fields
# are values, pointers and DescriptorHandle<T> table handles, and reaches memory through pointers only. The mode emits,
# per module, a function returning a palladion::gpu::ShaderModule value: SPIR-V and Metal text from the pinned slangc,
# and per entry point its stage, threads per group and, for Metal, the buffer indices of its pushed blocks.
#
# Checked here, so that a pipeline never meets them at run time:
#  * every global parameter is a pushed block; no ParameterBlock, buffer, texture or sampler is declared, and an entry
#    point takes no uniform parameter (it would be a binding);
#  * the only descriptors the SPIR-V declares are Slang's DescriptorHandle heaps (`__slang_resource_heap`, set 0:
#    samplers at binding 0, sampled and storage images at binding 2), which the Vulkan backend's global table provides;
#  * every struct reachable from a pushed block, directly or through pointers, has the same offsets, sizes and strides
#    on both targets (the existing refusal, applied to pointers: Slang lays pointed-to data out with scalar alignment in
#    SPIR-V and naturally packed in Metal, so a float3 field agrees, while a float3 in a pushed block does not); a
#    DescriptorHandle field is 8 bytes on both (a uint2 in SPIR-V, a resource id in Metal);
#  * an entry function's Metal parameters are pushed blocks (`[[buffer(i)]]`) and stage inputs only;
#  * each pushed block has one size, alignment and top-level field offsets on both targets, handles included (Metal's
#    reflection gives a handle no offset and leaves it out of the size: it is placed as Metal places a resource id, 8
#    bytes at the next 8-aligned offset), refused naming the block and the field otherwise. The size is the padded
#    size, a multiple of the alignment: the bytes a caller pushes. It goes into each entry's value as `pushBytes` (the
#    one block the entry's code reads, by its SPIR-V interface; 0 when it reads none), which the layer checks at every
#    dispatch and draw, and into <name>.push.json, from which the library's header gives each block's `size`,
#    `alignment` and `offset::<field>` (push::<module>::<block>) for a C++ mirror to assert;
#  * each entry records the pointers of its pushed block that its code reads (spirv_read_pointers), without those marked
#    `[MayBeNull]`, or `[MayBeNullIn]` for that entry (palladion/gpu/push.slang): the layer refuses a dispatch or draw that pushes one of them null.
# Carried from the default mode: the `//! patch <entry> <kind>` directives that name an entry point, and `//! targets`.
# A binding patch names a binding, and a module of this mode has none: refused.
# New directive: `//! mutation-safe`, the author's declaration that no loop bound, index, address or table index in the
# module depends on memory the GPU wrote (the hang rule: gpu.h, Mutation). Carried into the module value as
# `mutationSafe`; a device made with a mutation on an Apple GPU refuses a module without it.
# `//! metal <file>` appends a file written in the Metal Shading Language (beside the module, by its relative path) to
# Slang's Metal text: what Slang cannot express, a tile kernel or a fragment that reads the sample it draws into. It calls
# the module's `export`ed functions by the names Slang gives them (`<name>_0`). Each entry of it is declared by a line
# `//! metal-entry <fragment|tile> <function> <block>`, <block> being the Slang pushed block the function takes (at that
# block's Metal buffer index) or `-`, so a caller's push is checked as every entry's is. A tile entry's function is a
# `kernel`. It takes no texture, sampler or other buffer (as every module: it reaches them through its block), and no
# threadgroup memory, which would share the tile's with the attachments (DeviceFacts::tile counts none). The SPIR-V has
# no such entry: ShaderEntry::metalOnly, by which a Vulkan device refuses a pipeline of it. Its pointers are those whose
# fields the text of the functions it reaches names (metal_read_fields). Nothing else checks the two texts against each
# other but Metal's compiler, when the pipeline is made.
# NO_CONTRACT (--no-contract): contraction pinned off. In SPIR-V every result of the core floating-point arithmetic
# opcodes in NO_CONTRACT_OPS (negate, add, subtract, multiply, divide, remainder, modulo, the vector and matrix products,
# the dot product) is decorated NoContraction, which is what Slang's `precise` emits, applied to the whole module.
# Extended instructions (GLSL.std.450: Fma, mix, length and the like) are kept in place and left undecorated. Whether a
# device rounds an Fma once is its driver's (SPIR-V does not constrain it without NoContraction, Vulkan gives fma the
# precision of a*b+c, and a driver may lower it to a multiply and an add), and is measured per device by whoever relies
# on it. They are left undecorated because SPIR-V's NoContraction applies only to its arithmetic instructions, and the
# extended-instruction call is not one of them; the sentence people remember is GLSL's, about `precise`. Measured, it
# is the driver's (N3's graph check): on KosmicKrisp an explicit Fma gives two roundings in a module built with
# NO_CONTRACT and one in an unmarked one, and on Metal one in both. In the Metal text, the first line is
# `#pragma METAL fp contract(off)` (MSL 4.1 section 1.6.3: MTLMathModeSafe still fuses a*b+c within a statement, and
# Slang drops `precise` on Metal). The module value's `noContract` is set when, and only when, the library was built so.
# The marks are set on what Slang's optimizer left, and it merges constants before that: 1 - (1 - x) is x by then, and
# c - (x + d) is (c - d) - x. That rounds otherwise than the source says, though alike on every device.
# AS_WRITTEN (--as-written): NO_CONTRACT, and the SPIR-V's optimizer keeps to every operation of the source too (Slang's
# precise mode), for a kernel whose numbers have to be those of a C++ text of the same operations.
# RELAXED MATH (`[RelaxedMath]` on an entry point; palladion/gpu/push.slang says what it allows and what to check first):
# Metal alone, and nothing in the SPIR-V changes. A library is compiled with MTLMathModeSafe (device_mtl.mm), and the text
# itself switches the mode round the functions that only such entries reach (relax_msl), so one library holds both kinds,
# no text is compiled twice, and a module's text names its modes wherever text names a pipeline (Metal's archive, a cache).
# Safe stay: an entry without the mark, every function that one reaches, a hand-written `//! metal` file and what it calls,
# and every function that has a `precise` in it, its own or a [ForceInline] helper's, with what it calls. [RelaxedMathWhere] names
# functions of the second kind that are relaxed all the same (their `precise` holds bits equal between Vulkan's kernels, not a
# rounding error), and others that stay safe. The mode is
# followed by contract(off) and reassociate(off) whatever the library says, which leaves of it Apple's compiler's flags nsz,
# arcp and afn: sums and products keep their order and round one by one in both modes.

MUTATION_SAFE_RE = re.compile(r"^//! mutation-safe\s*$", re.M)
METAL_FILE_RE = re.compile(r"^//! metal (\S+)\s*$", re.M)
METAL_ENTRY_RE = re.compile(r"^//! metal-entry (fragment|tile) (\w+) (\w+|-)\s*$", re.M)
OP_FNEGATE, OP_FADD, OP_FSUB, OP_FMUL, OP_FDIV, OP_FREM, OP_FMOD = 127, 129, 131, 133, 136, 140, 141
OP_VECTOR_TIMES_SCALAR, OP_MATRIX_TIMES_SCALAR, OP_VECTOR_TIMES_MATRIX = 142, 143, 144
OP_MATRIX_TIMES_VECTOR, OP_MATRIX_TIMES_MATRIX, OP_OUTER_PRODUCT, OP_DOT = 145, 146, 147, 148
NO_CONTRACT_OPS = {OP_FNEGATE, OP_FADD, OP_FSUB, OP_FMUL, OP_FDIV, OP_FREM, OP_FMOD, OP_VECTOR_TIMES_SCALAR,
                   OP_MATRIX_TIMES_SCALAR, OP_VECTOR_TIMES_MATRIX, OP_MATRIX_TIMES_VECTOR, OP_MATRIX_TIMES_MATRIX,
                   OP_OUTER_PRODUCT, OP_DOT}
DEC_NO_CONTRACTION = 42
# Instructions that come before the annotations (SPIR-V 2.4, logical layout): capabilities, extensions, imports, the
# memory model, entry points, execution modes, debug strings, names and module-processed lines.
OP_EXT_INST_IMPORT, OP_SOURCE, OP_SOURCE_CONTINUED, OP_SOURCE_EXTENSION, OP_STRING, OP_MEMBER_NAME = 11, 3, 2, 4, 7, 6
OP_EXECUTION_MODE_ID, OP_MODULE_PROCESSED, OP_LINE, OP_NO_LINE = 331, 330, 8, 317
ANNOTATION_OPS = {71, 72, 73, 74, 75, 332, 5632, 5633}
PREAMBLE_OPS = {OP_CAPABILITY, OP_EXTENSION, OP_EXT_INST_IMPORT, OP_MEMORY_MODEL, OP_ENTRY_POINT, OP_EXECUTION_MODE,
                OP_EXECUTION_MODE_ID, OP_SOURCE, OP_SOURCE_CONTINUED, OP_SOURCE_EXTENSION, OP_STRING, OP_NAME,
                OP_MEMBER_NAME, OP_MODULE_PROCESSED, OP_LINE, OP_NO_LINE}
GPU_HEAP_NAME = "__slang_resource_heap"
GPU_HEAP_BINDINGS = {(0, 0), (0, 2)}  # samplers; sampled and storage images (the VkMutable preset)
METAL_CONTRACT_OFF = "#pragma METAL fp contract(off)\n"
# A mode sets contraction and reordering anew, so each is followed by what it is to have of them. These hold for what comes
# after them in the file.
METAL_RELAXED = "#pragma METAL fp math_mode(relaxed)\n" + METAL_CONTRACT_OFF + "#pragma clang fp reassociate(off)\n"
METAL_SAFE = "#pragma METAL fp math_mode(safe)\n"
RELAXED_MATH = ("RelaxedMath", "RelaxedMathWhere")  # the attributes of palladion/gpu/push.slang, as the reflection names them
# A function's definition in Slang's Metal text: its head on one line (an entry's attributes, or `template<typename T>`, may
# stand on lines before), and its body from a brace that begins a line to the next one that does.
SLANG_FUNCTION_RE = re.compile(r"^(?:template<[^\n]*>\n)?(?:\[\[(?P<stage>vertex|fragment|kernel)\]\]\s*)?(?:\[\[[^\]\n]*\]\]\s*)*"
                               r"(?:[\w:<>, *&]|\[\[[^\]\n]*\]\])*?\b(?P<name>\w+)\([^\n]*\)\n\{\n", re.M)


def no_contraction(words: list[int]) -> tuple[list[int], int]:
    """Decorates NoContraction on every result of NO_CONTRACT_OPS that lacks it; returns the words and how many."""
    insts = list(spirv_instructions(words))
    have, results, insert_at = set(), [], None
    for i, op, ops in insts:
        if op == OP_DECORATE and len(ops) >= 2 and ops[1] == DEC_NO_CONTRACTION:
            have.add(ops[0])
        if op in ANNOTATION_OPS:
            insert_at = i + len(ops) + 1
        elif insert_at is None and op not in PREAMBLE_OPS:
            insert_at = i
        if op in NO_CONTRACT_OPS and len(ops) >= 2:
            results.append(ops[1])
    added = []
    for r in dict.fromkeys(results):
        if r not in have:
            added += instruction(OP_DECORATE, [r, DEC_NO_CONTRACTION])
    if insert_at is None:
        insert_at = len(words)
    return words[:insert_at] + added + words[insert_at:], len(added) // 3


def spirv_names(words: list[int]) -> dict[int, str]:
    out = {}
    for _, op, ops in spirv_instructions(words):
        if op == OP_NAME:
            out[ops[0]] = spirv_string(ops[1:])[0]
    return out


def slang_functions(text: str) -> list[tuple[str, bool, int, int]]:
    """The functions that Slang's Metal text defines, in order: name, whether an entry point, and where each begins and ends."""
    out, at = [], 0
    while m := SLANG_FUNCTION_RE.search(text, at):
        at = text.index("\n}\n", m.end() - 1) + 3
        out.append((m["name"], bool(m["stage"]), m.start(), at))
    return out


def relaxed_entries(refl: dict | None) -> dict[str, tuple[set[str], set[str]]]:
    """The entries marked [RelaxedMath] or [RelaxedMathWhere], each with the functions that its mark names: relaxed in spite of
    a `precise`, and safe."""
    return {e["name"]: tuple(set(x.split()) for x in a.get("arguments") or ("", ""))
            for e in (refl or {}).get("entryPoints", []) for a in e.get("userAttribs", []) if a.get("name") in RELAXED_MATH}


def precise_functions(words: list[int]) -> set[str]:
    """The functions of unoptimised SPIR-V with a `precise` in them, by the names Slang's Metal text gives them, but for the
    number at their end (Two.quotient is Two_quotient_0 there)."""
    names = spirv_names(words)
    exact = {ops[0] for _, op, ops in spirv_instructions(words) if op == OP_DECORATE and ops[1] == DEC_NO_CONTRACTION}
    entries = {e["id"]: name for name, e in spirv_interface(words).items()}
    out, function = set(), None
    for _, op, ops in spirv_instructions(words):
        if op == OP_FUNCTION:
            function = ops[1]
        elif op in NO_CONTRACT_OPS or op == OP_EXT_INST:
            if ops[1] in exact:
                out.add(entries.get(function) or names.get(function, "").replace(".", "_"))
    return out


def relax_msl(module: str, text: str, relaxed: dict[str, tuple[set[str], set[str]]], exact: set[str], also: str, contract_off: bool) -> str:
    """Slang's Metal text with relaxed math round the functions that only the entries `relaxed` reach. `exact`: functions that
    stay safe with what they call (precise_functions). `also`: other Metal text that calls functions of this one, all safe."""
    functions = slang_functions(text)
    names = {name for name, *_ in functions}
    named, kept = (set().union(*(x[i] for x in relaxed.values())) for i in (0, 1))
    if stale := named - exact:
        raise ShaderError(f"{module}: [RelaxedMathWhere] names {sorted(stale)[0]!r}, and no function of that name has a `precise` in it")
    if stale := kept - {re.sub(r"_\d+$", "", name) for name in names}:
        raise ShaderError(f"{module}: [RelaxedMathWhere] keeps {sorted(stale)[0]!r} safe, and the module's MSL has no function of that "
                          f"name (one that is [ForceInline] has gone into its callers)")
    exact = exact - named | kept
    if missing := relaxed.keys() - {name for name, entry, *_ in functions if entry}:
        raise ShaderError(f"{module}: Slang's MSL has no function for the relaxed entry {sorted(missing)[0]!r} in the form that "
                          f"slang_functions reads")
    if len([1 for f in functions if f[1]]) != len(SLANG_ENTRY_RE.findall(text)):
        raise ShaderError(f"{module}: slang_functions reads other entry points in Slang's MSL than there are")
    calls = {name: names.intersection(re.findall(r"\w+", text[a:b])) for name, _, a, b in functions}

    def reach(roots) -> set[str]:
        got, todo = set(), list(roots)
        while todo:
            if (name := todo.pop()) not in got:
                got.add(name)
                todo += calls[name]
        return got

    safe = reach([name for name, entry, *_ in functions if entry and name not in relaxed]
                 + [name for name in names if name in exact or re.sub(r"_\d+$", "", name) in exact]
                 + list(names.intersection(re.findall(r"\w+", also))))
    if held := safe.intersection(relaxed):
        raise ShaderError(f"{module}: entry {sorted(held)[0]!r} is marked [RelaxedMath] and has a `precise` in its own code, so all of "
                          f"that would stay safe: put the exact part in a function of its own that isn't [ForceInline], or name the "
                          f"entry in [RelaxedMathWhere] if the `precise` is no matter on Metal")
    loose = reach(relaxed) - safe
    back = METAL_SAFE + (METAL_CONTRACT_OFF if contract_off else "")
    out, at, on = [], 0, False
    for name, _, begin, _ in functions:
        if (name in loose) != on:
            on = not on
            out += [text[at:begin], METAL_RELAXED if on else back]
            at = begin
    return "".join(out) + text[at:] + (back if on else "")


def gpu_check_descriptors(module: str, words: list[int]) -> None:
    """Refuses any descriptor binding but Slang's DescriptorHandle heaps (set 0, bindings 0 and 2)."""
    names = spirv_names(words)
    sets, binds = {}, {}
    for _, op, ops in spirv_instructions(words):
        if op == OP_DECORATE and len(ops) >= 3 and ops[1] == DEC_DESCRIPTOR_SET:
            sets[ops[0]] = ops[2]
        elif op == OP_DECORATE and len(ops) >= 3 and ops[1] == DEC_BINDING:
            binds[ops[0]] = ops[2]
    for v in sorted(set(sets) | set(binds)):
        key = (sets.get(v), binds.get(v))
        if names.get(v) != GPU_HEAP_NAME or key not in GPU_HEAP_BINDINGS:
            raise ShaderError(f"{module}: the SPIR-V declares descriptor {names.get(v, '%' + str(v))!r} at set {key[0]} "
                              f"binding {key[1]}; a module of the GPU layer reaches memory through pointers and textures "
                              f"through DescriptorHandle<T> fields of its pushed block, and declares no binding")


def gpu_struct_layout(t, path: str, out: list, seen: set, handles: list) -> None:
    """Every offset, size and stride reachable from type t (pointers followed once per struct name), as (path, what,
    value); fields a target reports without an offset (Metal's resource ids) are listed in `handles`."""
    if isinstance(t, str):
        return  # a pointer to a struct already walked, named
    kind = t.get("kind")
    size = next((x.get("value") for x in t.get("sizes", []) if x.get("kind") == "uniform"), None)
    if kind == "struct":
        name = t.get("name", "")
        if name in seen:
            return
        seen.add(name)
        after = None  # the first field with no offset (a handle, in Metal's reflection)
        for f in t.get("fields", []):
            fp = f"{path}.{f['name']}"
            b = f.get("binding", {})
            if b.get("kind") != "uniform":
                handles.append((fp, f["type"]))
                after = after or fp
                continue
            if after:
                # Metal's reflection lays a struct out without its resource ids, so the offsets it gives the fields
                # after one are not where the fields are: they could not be checked.
                raise ShaderError(f"{fp} follows the handle {after}: a DescriptorHandle field comes after every other "
                                  f"field of its struct (Metal's reflection gives the fields after one no true offset)")
            out.append((fp, "offset", b.get("offset")))
            out.append((fp, "size", b.get("size")))
            gpu_struct_layout(f["type"], fp, out, seen, handles)
        out.append((path, "size", size))
    elif kind == "array":
        out.append((path, "array stride", t.get("uniformStride")))
        gpu_struct_layout(t["elementType"], path + "[]", out, seen, handles)
    elif kind == "pointer":
        gpu_struct_layout(t.get("valueType"), path + "->", out, seen, handles)


CONSTANT_TYPE = {"bool": "Bool", "uint32": "Uint", "int32": "Int", "float32": "Float"}


def gpu_take_constants(module: str, refl: dict) -> list[dict]:
    """Takes the module's specialisation constants from its parameters, which hold only pushed blocks then: name, id, type."""
    is_constant = lambda p: (p.get("binding") or {}).get("kind") == "specializationConstant"
    taken = [p for p in refl.get("parameters", []) if is_constant(p)]
    refl["parameters"] = [p for p in refl.get("parameters", []) if not is_constant(p)]
    for p in taken:
        if p["type"].get("scalarType") not in CONSTANT_TYPE:
            raise ShaderError(f"{module}: constant {p['name']!r} is no bool, int, uint or float of 32 bits")
    return [{"name": p["name"], "id": p["binding"]["index"], "type": CONSTANT_TYPE[p["type"]["scalarType"]]} for p in taken]


def gpu_push_blocks(module: str, refl: dict, target: str) -> list[dict]:
    """The module's pushed blocks, in declaration order (Metal buffer i is the i-th), refusing any other global."""
    blocks = []
    for p in refl.get("parameters", []):
        kind = p["type"].get("kind")
        b = p.get("binding") or {}
        if kind != "constantBuffer" or (target == "spirv" and b.get("kind") != "pushConstantBuffer"):
            raise ShaderError(f"{module}: global parameter {p['name']!r} is not a pushed block "
                              f"([[vk::push_constant]] ConstantBuffer<P>): a module of the GPU layer has no bindings; "
                              f"pass memory as pointers and textures as DescriptorHandle<T> fields of the pushed block")
        blocks.append(p)
    return blocks


def gpu_check_layouts(module: str, spv_refl: dict, msl_refl: dict | None) -> None:
    spv_blocks = gpu_push_blocks(module, spv_refl, "spirv")
    for p in spv_blocks:
        size = next((x.get("value") for x in p["type"]["elementType"].get("sizes", []) if x.get("kind") == "uniform"), 0)
        if size and size > 128:
            raise ShaderError(f"{module}: pushed block {p['name']!r} is {size} bytes; a draw or dispatch takes at most 128")
    if msl_refl is None:
        return
    msl_blocks = {p["name"]: p for p in gpu_push_blocks(module, msl_refl, "metal")}
    for p in spv_blocks:
        m = msl_blocks.get(p["name"])
        if m is None:
            raise ShaderError(f"{module}: pushed block {p['name']!r} is missing from the Metal reflection")
        a, b, ha, hb = [], [], [], []
        gpu_struct_layout(p["type"]["elementType"], p["name"], a, set(), ha)
        try:
            gpu_struct_layout(m["type"]["elementType"], p["name"], b, set(), hb)
        except ShaderError as e:
            raise ShaderError(f"{module}: {e}") from None
        # A DescriptorHandle is a uint2 in SPIR-V and a resource id (no offset reported) in Metal: 8 bytes on both.
        handle_paths = {h[0] for h in hb if h[1].get("kind") in ("resource", "samplerState")}
        # Metal's reflection leaves its resource ids out of a struct's size: a struct that holds a handle is compared
        # by its fields' offsets and sizes, each handle being 8 bytes at an 8-aligned offset in SPIR-V
        # (gpu_check_handle_sizes), which is a resource id's size and alignment in Metal.
        holders = {hp.rsplit(".", 1)[0] for hp in handle_paths}
        a = [x for x in a if x[0] not in handle_paths and not (x[0] in holders and x[1] == "size")]
        b = [y for y in b if not (y[0] in holders and y[1] == "size")]
        for x, y in zip(a, b):
            if x != y:
                raise ShaderError(f"{module}: {x[0]}: {x[1]} {x[2]} in SPIR-V but {y[2]} in MSL; memory a kernel reaches "
                                  f"from its pushed block has one byte layout on both targets (a float3 in a pushed block "
                                  f"takes 16 bytes in Metal and 12 in SPIR-V: use a float4, or put it behind a pointer)")
        if len(a) != len(b):
            raise ShaderError(f"{module}: {p['name']}: the SPIR-V and MSL layouts differ in shape")
        for hp, ht in hb:
            if ht.get("kind") not in ("resource", "samplerState"):
                raise ShaderError(f"{module}: {hp} has no byte offset in the Metal reflection and is not a texture or "
                                  f"sampler handle")


def gpu_check_handle_sizes(module: str, spv_refl: dict, msl_refl: dict | None) -> None:
    """A field Metal reports as a texture or sampler is, in SPIR-V, an 8-byte value aligned to 8 (DescriptorHandle)."""
    if msl_refl is None:
        return
    msl_blocks = {p["name"]: p for p in msl_refl.get("parameters", [])}
    for p in spv_refl.get("parameters", []):
        m = msl_blocks.get(p["name"])
        if m is None:
            continue
        hb = []
        gpu_struct_layout(m["type"]["elementType"], p["name"], [], set(), hb)
        spv_fields = {}
        def collect(t, path, seen):
            if isinstance(t, str) or t.get("kind") != "struct" or t.get("name", "") in seen:
                if isinstance(t, dict) and t.get("kind") == "pointer":
                    collect(t.get("valueType"), path + "->", seen)
                return
            seen.add(t.get("name", ""))
            for f in t.get("fields", []):
                spv_fields[f"{path}.{f['name']}"] = f
                collect(f["type"], f"{path}.{f['name']}", seen)
        collect(p["type"]["elementType"], p["name"], set())
        for hp, _ in hb:
            f = spv_fields.get(hp)
            b = (f or {}).get("binding", {})
            if f is None or b.get("size") != 8 or b.get("offset", 1) % 8:
                raise ShaderError(f"{module}: {hp} is a texture or sampler in Metal but not an 8-byte, 8-aligned value in "
                                  f"SPIR-V ({b})")


def uniform_size(t: dict) -> tuple[int, int]:
    """A type's uniform size and alignment, as the reflection gives them."""
    u = next((x for x in t.get("sizes", []) if x.get("kind") == "uniform"), {})
    return u.get("value", 0), u.get("alignment", 1)


def align_up(n: int, a: int) -> int:
    return (n + a - 1) // a * a


def gpu_block_layouts(module: str, spv_refl: dict, msl_refl: dict | None) -> list[dict]:
    """Each pushed block as a caller pushes it: its size (padded to its alignment, handles included), its alignment and
    each top-level field's offset, one meaning on both targets. Metal's reflection gives a DescriptorHandle no offset
    and leaves it out of the block's size; in Metal it is a resource id, 8 bytes at the next 8-aligned offset after the
    fields before it (handles come last), and the block is then padded to its alignment. A block whose size, alignment
    or any field's offset differs between the targets is refused, naming the block and the field: one C++ struct mirrors
    a block on both backends."""
    msl = {p["name"]: p for p in gpu_push_blocks(module, msl_refl, "metal")} if msl_refl is not None else {}
    out = []
    for p in gpu_push_blocks(module, spv_refl, "spirv"):
        t = p["type"]["elementType"]
        size, align = uniform_size(t)
        fields = [(f["name"], f.get("binding", {}).get("offset")) for f in t.get("fields", [])]
        if any(o is None for _, o in fields):
            raise ShaderError(f"{module}: pushed block {p['name']}: a field has no offset in SPIR-V")
        if align_up(size, align) != size:
            raise ShaderError(f"{module}: pushed block {p['name']}: size {size} is not a multiple of its alignment {align}")
        if p["name"] in msl:
            mt = msl[p["name"]]["type"]["elementType"]
            msize, malign = uniform_size(mt)
            end, handles, moffsets = 0, False, []
            for f in mt.get("fields", []):
                b = f.get("binding", {})
                if b.get("kind") == "uniform":
                    off, end = b.get("offset"), b.get("offset", 0) + b.get("size", 0)
                else:
                    off = align_up(end, 8)
                    end, handles, malign = off + 8, True, max(malign, 8)
                moffsets.append((f["name"], off))
            if handles:
                msize = align_up(end, malign)
            if [n for n, _ in moffsets] != [n for n, _ in fields]:
                raise ShaderError(f"{module}: pushed block {p['name']}: its fields differ between SPIR-V and Metal")
            for (n, a), (_, b) in zip(fields, moffsets):
                if a != b:
                    raise ShaderError(f"{module}: pushed block {p['name']}, field {n}: offset {a} in SPIR-V but {b} in "
                                      f"Metal; one C++ struct mirrors a block on both backends")
            if (msize, malign) != (size, align):
                raise ShaderError(f"{module}: pushed block {p['name']}: {size} bytes aligned to {align} in SPIR-V but "
                                  f"{msize} aligned to {malign} in Metal (handles included); one C++ struct mirrors a "
                                  f"block on both backends")
        out.append({"name": p["name"], "size": size, "alignment": align, "fields": fields})
    return out


# palladion/gpu/push.slang's MayBeNullAttribute and MayBeNullInAttribute, as the reflection names them.
MAY_BE_NULL, MAY_BE_NULL_IN = "MayBeNull", "MayBeNullIn"
EVERY_ENTRY = frozenset({"*"})


def gpu_block_pointers(t: dict, path: str = "", at: int = 0, may: frozenset = frozenset()) -> list[dict]:
    """Every pointer a pushed block holds: its byte offset, its name from the block on (`steps[2].overlay`) and the entry
    points for which it may be null: EVERY_ENTRY by `[MayBeNull]` on the field, or on the struct or array it lies in, and
    those that `[MayBeNullIn("csA csB")]` there names. What a pointer points to is memory, and none of the block."""
    kind = t.get("kind")
    if kind == "pointer":
        return [{"offset": at, "name": path, "may_be_null": may}]
    if kind == "array":
        stride = t.get("uniformStride", 0)
        return [p for i in range(t.get("elementCount", 0))
                for p in gpu_block_pointers(t["elementType"], f"{path}[{i}]", at + i * stride, may)]
    if kind != "struct":
        return []
    out = []
    for f in t.get("fields", []):
        marks = f.get("userAttribs", [])
        marked = may.union(EVERY_ENTRY if any(a.get("name") == MAY_BE_NULL for a in marks) else (),
                           *(a["arguments"][0].split() for a in marks if a.get("name") == MAY_BE_NULL_IN))
        out += gpu_block_pointers(f["type"], f"{path}.{f['name']}" if path else f["name"],
                                  at + f.get("binding", {}).get("offset", 0), marked)
    return out


def spirv_read_pointers(words: list[int]) -> dict[str, set[int]]:
    """Entry point name -> the byte offsets, in the pushed block it reads, of the pointers its code loads: in the functions
    it reaches, by the access chains into the push-constant variable. Slang writes nothing else at -O2. Where something else
    takes a struct of the block, or the place of one, every pointer inside counts as read, as does each element of an array
    whose index only the run knows."""
    types, constants, offsets, strides, variables, functions = {}, {}, {}, {}, {}, {}
    parameters = code = None
    for _, op, ops in spirv_instructions(words):
        if op == OP_MEMBER_DECORATE and ops[2] == DEC_OFFSET:
            offsets[ops[0], ops[1]] = ops[3]
        elif op == OP_DECORATE and ops[1] == DEC_ARRAY_STRIDE:
            strides[ops[0]] = ops[2]
        elif op == OP_CONSTANT:
            constants[ops[1]] = ops[2]
        elif op in (OP_TYPE_ARRAY, OP_TYPE_STRUCT, OP_TYPE_POINTER):
            types[ops[0]] = (op, ops[1:])
        elif op == OP_FUNCTION:
            functions[ops[1]] = parameters, code = [], []
        elif op == OP_FUNCTION_PARAMETER:
            parameters.append(ops[1])
        elif op == OP_FUNCTION_END:
            code = None
        elif code is not None:
            code.append((op, ops))
        elif op == OP_VARIABLE and ops[2] == STORAGE_PUSH_CONSTANT:
            variables[ops[1]] = types[ops[0]][1][1]

    def parts(t: int, at: int) -> list[tuple]:
        """The (type, offset) of each member or element, in order; none of a type that has none."""
        op, ops = types.get(t, (None, ()))
        if op == OP_TYPE_STRUCT:
            return [(m, at + offsets.get((t, i), 0)) for i, m in enumerate(ops)]
        if op == OP_TYPE_ARRAY:
            return [(ops[0], at + i * strides.get(t, 0)) for i in range(constants[ops[1]])]
        return []

    def inside(t: int, at: int) -> set[int]:
        if types.get(t, (None,))[0] == OP_TYPE_POINTER:
            return {at}
        return {x for part in parts(t, at) for x in inside(*part)}

    def step(places: set, indices: list) -> set:
        """Where the indices lead from each (type, offset); None: only the run knows it."""
        for i in indices:
            places = {p for place in places for p in (parts(*place) if i is None else parts(*place)[i:i + 1])}
        return places

    def visit(function: int, arguments: list, got: set) -> None:
        names, body = functions[function]
        # Id -> the (type, offset)s of the block that it is the value of, or points to: the same reads follow from either.
        held = {v: {(t, 0)} for v, t in variables.items()} | {p: a for p, a in zip(names, arguments) if a}

        def take(result: int, places: set) -> None:
            for t, at in places:
                if types.get(t, (None,))[0] == OP_TYPE_POINTER:
                    got.add(at)
                elif inside(t, at):
                    held.setdefault(result, set()).add((t, at))

        # Twice: the head of a loop may name, in an OpPhi, what the loop holds further down.
        for op, ops in body + body:
            if op in (OP_ACCESS_CHAIN, OP_IN_BOUNDS_ACCESS_CHAIN) and ops[2] in held:
                held[ops[1]] = step(held[ops[2]], [constants.get(i) for i in ops[3:]])
            elif op == OP_LOAD and ops[2] in held:
                take(ops[1], held[ops[2]])
            elif op == OP_COMPOSITE_EXTRACT and ops[2] in held:
                take(ops[1], step(held[ops[2]], ops[3:]))
            elif op in (OP_COPY_OBJECT, OP_COPY_LOGICAL) and ops[2] in held:
                held[ops[1]] = held[ops[2]]
            elif op == OP_FUNCTION_CALL:
                visit(ops[2], [held.get(a) for a in ops[3:]], got)
            else:
                taken = {OP_STORE: ops[:2], OP_COPY_MEMORY: ops[:2], OP_COPY_MEMORY_SIZED: ops[:2], OP_RETURN_VALUE: ops[:1],
                         OP_COMPOSITE_INSERT: ops[2:4], OP_COMPOSITE_CONSTRUCT: ops[2:], OP_SELECT: ops[2:], OP_PHI: ops[2:],
                         OP_PTR_ACCESS_CHAIN: ops[2:3], OP_IN_BOUNDS_PTR_ACCESS_CHAIN: ops[2:3]}.get(op, ())
                got.update(x for i in taken for place in held.get(i, ()) for x in inside(*place))

    out = {}
    for name, entry in spirv_interface(words).items():
        visit(entry["id"], [], out.setdefault(name, set()))
    return out


def gpu_entry_buffers(module: str, text: str, entry: str) -> list[int]:
    """The Metal buffer indices entry function `entry` takes; anything but pushed blocks and stage inputs is refused."""
    sig = next((m for m in SLANG_ENTRY_RE.finditer(text) if m.group(1) == entry), None)
    if sig is None:
        raise ShaderError(f"{module}: Slang's MSL has no entry function {entry!r}")
    params = parameter_list(text, sig.end() - 1)
    for bad in ("texture(", "sampler("):
        if f"[[{bad}" in params:
            raise ShaderError(f"{module}: {entry}'s Metal function takes a {bad[:-1]} argument; a module of the GPU "
                              f"layer has no bindings")
    out = []
    for m in re.finditer(r"\[\[buffer\((\d+)\)\]\]", params):
        arg = params[params.rfind(",", 0, m.start()) + 1:m.start()]
        if " constant* " not in arg + " ":
            raise ShaderError(f"{module}: {entry}'s Metal function takes buffer {m.group(1)} ({arg.strip()}), which is "
                              f"no pushed block")
        out.append(int(m.group(1)))
    return sorted(out)


def gpu_entries(module: str, spv_refl: dict, words: list[int], msl_text: str | None,
                sizes: list[int] | None = None, msl_refl: dict | None = None) -> list[dict]:
    """Entry points: name, stage, threads per group, (Metal) the pushed block it reads and every one it takes, and the
    bytes a caller pushes to it (`sizes`: each block's, in declaration order; 0 when it reads none). "pointers": those of
    its block that its code reads and that may not be null, (offset, name) by offset. "block" is the
    block's place in declaration order and "push" its Metal buffer, which differ after a block that holds an
    acceleration structure's handle: Slang counts that handle as a buffer of its own."""
    interface = spirv_interface(words)
    names = spirv_names(words)
    read = spirv_read_pointers(words)
    blocks = [p["name"] for p in spv_refl.get("parameters", [])]
    held = [{x["offset"]: x for x in gpu_block_pointers(p["type"]["elementType"])} for p in spv_refl.get("parameters", [])]
    buffers = {p["name"]: b["index"] for p in (msl_refl or {}).get("parameters", [])
               for b in p.get("bindings", [p.get("binding", {})]) if b.get("kind") == "constantBuffer"}
    entries = []
    for e in spv_refl.get("entryPoints", []):
        stage = e["stage"]
        if stage not in ("vertex", "fragment", "compute"):
            raise ShaderError(f"{module}: entry point {e['name']!r} has stage {stage!r}")
        if e["name"] not in interface:
            raise ShaderError(f"{module}: entry point {e['name']!r} missing from the SPIR-V")
        for prm in e.get("parameters", []):
            if prm.get("binding", {}).get("kind") not in (None, "varyingInput", "varyingOutput"):
                raise ShaderError(f"{module}: entry point {e['name']!r} takes uniform parameter {prm['name']!r}; put "
                                  f"it in the module's pushed block")
        tpg = e.get("threadGroupSize", [1, 1, 1]) if stage == "compute" else [1, 1, 1]
        # The pushed block the entry reads: the push-constant variable in its SPIR-V interface (SPIR-V 1.4 lists every
        # global an entry point uses), by name, at its place in declaration order.
        used = sorted({blocks.index(names[v]) for v in interface[e["name"]]["interface"] if names.get(v) in blocks})
        if len(used) > 1:
            raise ShaderError(f"{module}: entry point {e['name']!r} reads pushed blocks {[blocks[i] for i in used]}; a "
                              f"draw or dispatch takes one")
        mask, block = 0, used[0] if used else 0
        index = buffers.get(blocks[block], block) if used else 0
        if msl_text:
            takes = gpu_entry_buffers(module, msl_text, e["name"])
            mask = sum(1 << i for i in takes)
            if used and not mask & (1 << index):
                raise ShaderError(f"{module}: {e['name']}'s Metal function does not take buffer {index}, its pushed block")
        known = held[block] if used else {}
        if stray := read[e["name"]] - known.keys():
            raise ShaderError(f"{module}: {e['name']} reads pointers at bytes {sorted(stray)} of its pushed block, where the "
                              f"reflection has none")
        pointers = [(at, known[at]["name"]) for at in sorted(read[e["name"]]) 
                    if not known[at]["may_be_null"] & {"*", e["name"]}]
        entries.append({"name": e["name"], "stage": stage, "threads": [int(x) for x in tpg], "push": index, "pointers": pointers,
                        "block": block, "mask": mask, "bytes": (sizes[block] if used else 0) if sizes is not None else None})
    if not entries:
        raise ShaderError(f"{module}: no [shader(...)] entry points")
    return entries


# What every Mac takes, whatever the kernel: a pipeline may be given fewer threads a group than the GPU's 1,024, by the registers of
# its kernel and by who checks it (an M2 Pro gave three kernels 384 and 448 under shader validation), and one that asks for more is
# refused there, and with it every frame of the frame loop. So a kernel states no more than the least that Apple gives any.
METAL_GROUP_THREADS, METAL_GROUP_BYTES = 256, 32768


def spirv_group_bytes(words: list[int]) -> dict[str, int]:
    """Entry -> the bytes of its groupshared memory as Metal lays it out, where a vector of three takes the room of four."""
    sizes: dict[int, tuple[int, int]] = {}  # a type's size and alignment
    values, held, group = {}, {}, {}
    for _, op, ops in spirv_instructions(words):
        if op == OP_TYPE_BOOL:
            sizes[ops[0]] = 1, 1
        elif op in (OP_TYPE_INT, OP_TYPE_FLOAT):
            sizes[ops[0]] = ops[1] // 8, ops[1] // 8
        elif op in (OP_TYPE_VECTOR, OP_TYPE_MATRIX) and ops[1] in sizes:
            n = sizes[ops[1]][0] * (ops[2] if op == OP_TYPE_MATRIX or ops[2] != 3 else 4)
            sizes[ops[0]] = n, sizes[ops[1]][1] if op == OP_TYPE_MATRIX else n
        elif op == OP_CONSTANT:
            values[ops[1]] = ops[2]
        elif op == OP_TYPE_ARRAY and ops[1] in sizes:
            sizes[ops[0]] = sizes[ops[1]][0] * values.get(ops[2], 1), sizes[ops[1]][1]
        elif op == OP_TYPE_STRUCT and all(m in sizes for m in ops[1:]):
            at = most = 0
            for m in ops[1:]:
                at, most = align_up(at, max(sizes[m][1], 1)) + sizes[m][0], max(most, sizes[m][1])
            sizes[ops[0]] = align_up(at, max(most, 1)), max(most, 1)
        elif op == OP_TYPE_POINTER:
            held[ops[0]] = ops[2]
            if ops[1] != STORAGE_WORKGROUP:
                sizes[ops[0]] = 8, 8
        elif op == OP_VARIABLE and ops[2] == STORAGE_WORKGROUP:
            group[ops[1]] = sizes.get(held[ops[0]], (0, 1))[0]
    return {name: sum(group.get(v, 0) for v in e["interface"]) for name, e in spirv_interface(words).items()}


def check_metal_groups(module: str, entries: list[dict], words: list[int]) -> None:
    """Refuses a kernel whose groups some Mac would not take, on whatever machine it is compiled."""
    held = spirv_group_bytes(words)
    for e in entries:
        threads = math.prod(e["threads"])
        if threads > METAL_GROUP_THREADS:
            raise ShaderError(f"{module}: {e['name']} has groups of {threads} threads, and a Mac may give a kernel no more than "
                              f"{METAL_GROUP_THREADS}: state fewer, each with more of the work")
        if held.get(e["name"], 0) > METAL_GROUP_BYTES:
            raise ShaderError(f"{module}: {e['name']} has {held[e['name']]} bytes of groupshared memory in Metal, where a vector of "
                              f"three takes the room of four, and a Mac gives a kernel {METAL_GROUP_BYTES}")


def metal_functions(code: str) -> dict[str, str]:
    """The functions that Metal text without comments defines, by name: their bodies, those of one name together."""
    out, end = {}, 0
    for m in re.finditer(r"\b(\w+)\s*\(", code):
        if m.start() < end:
            continue
        head = re.compile(r"\)\s*(?:const\s*)?\{").match(code, m.end() + len(parameter_list(code, m.end() - 1)))
        if head is None:
            continue
        depth, end = 1, head.end()
        while depth:
            end += 1
            depth += {"{": 1, "}": -1}.get(code[end - 1], 0)
        out[m.group(1)] = out.get(m.group(1), "") + code[head.end():end]
    return out


def metal_read_fields(module: str, functions: dict[str, str], code: str, entry: str, block: str) -> set[str] | None:
    """The fields of its pushed block, of Slang's type `block`, that the code of a Metal entry names in the functions it
    reaches, or None where it takes the block as a whole. Slang writes a field that is read, and no other."""
    kind = rf"(?:\b{block}(?:_\d+)?\s+constant|\bconstant\s+{block}(?:_\d+)?)\s*[*&]\s*"
    names = "|".join(sorted(set(re.findall(kind + r"(\w+)", code))))
    reached, todo, fields = set(), [entry], set()
    while todo:
        name = todo.pop()
        if name in reached:
            continue
        reached.add(name)
        body = re.sub(kind + r"\w+", " ", functions[name])
        todo += [x for x in set(re.findall(r"\w+", body)) if x in functions]
        if re.search(rf"\*\s*(?:\w+\s*(?:->|\.)\s*)*(?:{names})\b(?!\s*(?:->|\.))", body):
            return None
        fields.update(re.sub(r"_\d+$", "", f) for f in re.findall(rf"\b(?:{names})\s*(?:->|\.)\s*(\w+)", body))
    return fields


def gpu_metal_entries(module: str, source: str, text: str, blocks: list[str], sizes: list[int],
                      msl_refl: dict, slang_text: str) -> list[dict]:
    """The entries declared by `//! metal-entry`, whose functions are in `text`, the hand-written file (gpu_entries'
    form, with "metal_only"). `slang_text`: the Metal text of the functions that they call."""
    buffers = {p["name"]: b["index"] for p in msl_refl.get("parameters", [])
               for b in p.get("bindings", [p.get("binding", {})]) if b.get("kind") == "constantBuffer"}
    code = re.sub(r"//[^\n]*|/\*.*?\*/", " ", text, flags=re.S)
    if re.search(r"\bthreadgroup\b", code):
        raise ShaderError(f"{module}: its Metal file names threadgroup memory, which shares the tile's with the "
                          f"attachments and is counted nowhere")
    functions = {m.group(1): m for m in CROSS_ENTRY_RE.finditer(code)}
    whole = re.sub(r"//[^\n]*|/\*.*?\*/", " ", slang_text, flags=re.S) + code
    bodies = metal_functions(whole)
    types = {p["name"]: p["type"]["elementType"] for p in msl_refl.get("parameters", [])}
    entries = []
    for stage, name, block in METAL_ENTRY_RE.findall(source):
        sig = functions.pop(name, None)
        qualifier = "kernel" if stage == "tile" else "fragment"
        if sig is None or not re.search(rf"\b{qualifier}\b", sig.group(0)):
            raise ShaderError(f"{module}: its Metal file has no {qualifier} function {name!r}")
        if block != "-" and block not in buffers:
            raise ShaderError(f"{module}: Metal entry {name!r} takes {block!r}, which is no pushed block of the module")
        params = parameter_list(code, sig.end() - 1)
        for bad in ("texture(", "sampler("):
            if f"[[{bad}" in params:
                raise ShaderError(f"{module}: Metal entry {name!r} takes a {bad[:-1]} argument; a module of the GPU "
                                  f"layer has no bindings")
        takes = sorted(int(n) for n in re.findall(r"\[\[\s*buffer\((\d+)\)\s*\]\]", params))
        want = [] if block == "-" else [buffers[block]]
        if takes != want:
            raise ShaderError(f"{module}: Metal entry {name!r} takes buffers {takes}, and its pushed block {block} is "
                              f"at {want}")
        at = 0 if block == "-" else blocks.index(block)
        pointers = []
        if want:
            held = types[block]
            read = metal_read_fields(module, bodies, whole, name, held["name"])
            if stray := (read or set()) - {f["name"] for f in held.get("fields", [])}:
                raise ShaderError(f"{module}: Metal entry {name!r} reads {sorted(stray)} of its pushed block, which has no such field")
            pointers = [(p["offset"], p["name"]) for p in gpu_block_pointers(held)
                        if (read is None or re.split(r"[.\[]", p["name"])[0] in read) and not p["may_be_null"] & {"*", name}]
        entries.append({"name": name, "stage": stage, "threads": [1, 1, 1], "push": want[0] if want else 0, "block": at,
                        "pointers": sorted(pointers),
                        "mask": 1 << want[0] if want else 0, "bytes": sizes[at] if want else 0, "metal_only": True})
    if functions:
        raise ShaderError(f"{module}: its Metal file's function {sorted(functions)[0]!r} is declared by no "
                          f"`//! metal-entry` line")
    return entries


def packed(pack: str, data: bytes) -> bytes:
    """As packed_module.h's unpackedModule reads it."""
    r = subprocess.run([pack], input=data, capture_output=True)
    if r.returncode:
        raise ShaderError(f"{pack}: exit {r.returncode}: {r.stderr.decode(errors='replace').strip()}")
    return r.stdout


GPU_STAGE = {"vertex": "Vertex", "fragment": "Fragment", "compute": "Compute", "tile": "Tile"}


def emit_gpu_cpp(name: str, namespace: str, spirv: bytes, msl: str, entries: list, constants: list, version: str, no_contract: bool,
                 mutation_safe: bool, pack: str) -> str:
    ns = namespace.replace(".", "::")
    out = [f"// Generated by tools/shaders/pld_shaderc.py (gpu) from {name}.slang (Slang {version}). Do not edit.",
           '#include "palladion/gpu/packed_module.h"', "", "#include <memory>", "", "namespace {", ""]
    for what, data in (("kSpirv", spirv), ("kMsl", msl.encode())):
        out.append(f"const uint8_t {what}[] = {{  // {len(data)} bytes unpacked\n{cpp_bytes(packed(pack, data))}\n}};")
    out += ["}  // namespace", "", f"namespace {ns} {{",
            f"std::shared_ptr<const palladion::gpu::ShaderModule> {name}() {{",
            "    using namespace palladion::gpu;",
            "    static const std::shared_ptr<const ShaderModule> module = [] {",
            f'        auto m = unpackedModule("{ns}::{name}", kSpirv, kMsl);',
            "        m->entries = {"]
    for e in entries:
        t = e["threads"]
        out.append(f'            {{"{e["name"]}", EntryStage::{GPU_STAGE[e["stage"]]}, {{{t[0]}, {t[1]}, {t[2]}}}, '
                   f'{e["push"]}, 0x{e["mask"]:x}u, {e["bytes"]}u, PushPointers{{'
                   + ", ".join(f'{{{at}, "{field}"}}' for at, field in e["pointers"])
                   + f'}}{", true" if e.get("metal_only") else ", false, true" if e.get("relaxed") else ""}}},')
    out += ["        };",
            f"        m->noContract = {'true' if no_contract else 'false'};",
            f"        m->mutationSafe = {'true' if mutation_safe else 'false'};",
            *[f'        m->constants.push_back({{"{c["name"]}", {c["id"]}u, ShaderConstant::Type::{c["type"]}}});' for c in constants],
            "        return m;", "    }();", "    return module;", "}", f"}}  // namespace {ns}", ""]
    return "\n".join(out)


CPP_KEYWORDS = {"alignas", "alignof", "and", "auto", "bool", "break", "case", "catch", "char", "class", "const",
                "continue", "default", "delete", "do", "double", "else", "enum", "explicit", "extern", "false", "float",
                "for", "friend", "goto", "if", "inline", "int", "long", "namespace", "new", "not", "operator", "or",
                "private", "protected", "public", "register", "return", "short", "signed", "sizeof", "static",
                "struct", "switch", "template", "this", "throw", "true", "try", "typedef", "union", "unsigned", "using",
                "virtual", "void", "volatile", "while", "size", "alignment", "offset"}


def emit_gpu_header(namespace: str, names: list[str], layouts: dict[str, dict] | None = None) -> str:
    """The library's header: each module's function and, from its layout (<name>.push.json), each pushed block's
    constants, for a C++ mirror of the block to assert."""
    ns = namespace.replace(".", "::")
    out = ["// Generated by tools/shaders/pld_shaderc.py (gpu). Do not edit.", "#pragma once",
           '#include "palladion/gpu/gpu.h"', "", "#include <cstdint>", "#include <memory>", "", f"namespace {ns} {{"]
    out += [f"std::shared_ptr<const palladion::gpu::ShaderModule> {n}();" for n in names]
    for n in names:
        layout = (layouts or {}).get(n)
        if not layout or not layout["blocks"]:
            continue
        out += ["", f"// {n}.slang's pushed blocks as a caller pushes them: `size` is the block's padded size (a multiple of",
                "// its alignment, DescriptorHandle fields included), the bytes a dispatch or draw passes; `offset` gives",
                "// each top-level field's byte offset. SPIR-V lays the block out by std430 (Slang's push-constant layout)",
                "// and Metal by its constant address space; the tool refuses a module whose two differ, so one C++",
                "// struct mirrors a block on both backends: static_assert(sizeof(P) == size) and each offsetof.",
                f"namespace push::{n} {{"]
        for b in layout["blocks"]:
            out.append(f"struct {b['name']} {{  // read by {', '.join(b['entries']) or 'no entry'}")
            out.append(f"    static constexpr uint32_t size = {b['size']}, alignment = {b['alignment']};")
            fields = ", ".join(f"{f}{'_' if f in CPP_KEYWORDS else ''} = {o}" for f, o in b["fields"])
            out.append(f"    struct offset {{ static constexpr uint32_t {fields}; }};")
            out.append("};")
        out.append(f"}}  // namespace push::{n}")
    out += [f"}}  // namespace {ns}", ""]
    return "\n".join(out)


def compile_gpu_module(src: Path, out_dir: Path, namespace: str, includes: list[str], slangc: str, spirv_val: str,
                       depfile: str | None, no_contract: bool, pack: str, as_written: bool = False) -> None:
    """The gpu mode: one module of the GPU layer to <out-dir>/<name>.gen.cpp (see the section's head), its code packed by
    the program `pack` (pack.cpp)."""
    name = src.stem
    if not re.match(r"^[a-z_][a-z0-9_]*$", name):
        raise ShaderError(f"{src.name}: a module's file stem is a C++ identifier in lower case")
    out_dir = out_dir.resolve()
    out_dir.mkdir(parents=True, exist_ok=True)
    spv, msl, refl, mrefl = (out_dir / f"{name}{s}" for s in (".spv", ".metal", ".json", ".metal.json"))
    src = src.resolve()
    base = ROOT if src.is_relative_to(ROOT) else src.parent
    common = [slangc, os.path.relpath(src, base), "-O2", "-matrix-layout-column-major", "-fvk-use-entrypoint-name"]
    for inc in includes:
        common += ["-I", os.path.relpath(Path(inc).resolve(), base)]
    dep = out_dir / f"{name}.slang.d"
    source = src.read_text()
    targets = read_targets(name, source)
    entry_patches, binding_patches = read_patches(source)
    if binding_patches:
        raise ShaderError(f"{name}: patch names {sorted(binding_patches)[0]}, a binding; a module of the GPU layer has "
                          f"none (only patches that name an entry point apply)")
    no_contract = no_contract or as_written
    precise = ["-fp-mode", "precise"] if as_written else []
    run(common + precise + ["-target", "spirv", "-o", str(spv), "-reflection-json", str(refl), "-depfile", str(dep)], base)
    if "metal" in targets:
        # With no capability named, Slang 2026.23.1 takes RayDesc for a type Metal has, and defines none.
        named = ["-capability", "metal"] if asks_rays(spirv_words(spv.read_bytes())) else []
        run(common + named + ["-target", "metal", "-o", str(msl), "-reflection-json", str(mrefl)], base)
    else:
        msl.write_text("")
    version = run([slangc, "-version"]).strip()
    spv_refl = json.loads(refl.read_text())
    msl_refl = json.loads(mrefl.read_text()) if "metal" in targets else None
    constants = gpu_take_constants(name, spv_refl)
    if msl_refl is not None and gpu_take_constants(name, msl_refl) != constants:
        raise ShaderError(f"{name}: its constants differ between SPIR-V and Metal")
    words = spirv_words(spv.read_bytes())
    check_pointer_steps(name, words)
    gpu_check_descriptors(name, words)
    gpu_check_layouts(name, spv_refl, msl_refl)
    gpu_check_handle_sizes(name, spv_refl, msl_refl)
    if entry_patches:
        words = patch_spirv(words, entry_patches, {})
    if no_contract:
        words, _ = no_contraction(words)
    spv.write_bytes(struct.pack(f"<{len(words)}I", *words))
    run([spirv_val, "--target-env", "vulkan1.3", str(spv)], out_dir)
    msl_text = metal = ""
    relaxed = relaxed_entries(msl_refl)
    if relaxed and as_written:
        raise ShaderError(f"{name}: entry {sorted(relaxed)[0]!r} is marked [RelaxedMath] in a library built AS_WRITTEN, whose numbers "
                          f"are those of its text")
    files = [src.parent / f for f in METAL_FILE_RE.findall(source)]
    if files and "metal" not in targets:
        raise ShaderError(f"{name}: a Metal file, in a module without a Metal target")
    if METAL_ENTRY_RE.search(source) and not files:
        raise ShaderError(f"{name}: a Metal entry, and no `//! metal <file>`")
    if "metal" in targets:
        msl_text = patch_ray_flags(patch_msl(msl.read_text(), name, entry_patches, {}, []), name)
        for f in files:
            if not f.is_file():
                raise ShaderError(f"{name}: no Metal file {f.name}")
            metal += f'\n#line 1 "{f.name}"\n' + f.read_text()
        if relaxed:
            plain = out_dir / f"{name}.plain.spv"  # before the optimizer, which leaves no function but the entries
            run(common + ["-O0", "-target", "spirv", "-o", str(plain)], base)
            exact = precise_functions(spirv_words(plain.read_bytes()))
            plain.unlink()
            msl_text = relax_msl(name, msl_text, relaxed, exact, metal, no_contract)
        if no_contract:
            msl_text = METAL_CONTRACT_OFF + msl_text
        msl.write_text(msl_text + metal)
    blocks = gpu_block_layouts(name, spv_refl, msl_refl)
    entries = gpu_entries(name, spv_refl, words, msl_text or None, [b["size"] for b in blocks], msl_refl)
    if msl_text:
        check_metal_groups(name, entries, words)
    if metal:
        entries += gpu_metal_entries(name, source, metal, [b["name"] for b in blocks], [b["size"] for b in blocks], msl_refl,
                                     msl_text)
        if len({e["name"] for e in entries}) != len(entries):
            raise ShaderError(f"{name}: two entries of one name")
        msl_text += metal
    for e in entries:
        e["relaxed"] = e["name"] in relaxed
    for b in blocks:
        b["entries"] = [e["name"] for e in entries if e["bytes"] and e["block"] == blocks.index(b)]
    layout = json.dumps({"blocks": blocks, "entries": {e["name"]: e["bytes"] for e in entries}}, indent=1) + "\n"
    push = out_dir / f"{name}.push.json"
    if not push.exists() or push.read_text() != layout:
        push.write_text(layout)
    gen = out_dir / f"{name}.gen.cpp"
    text = emit_gpu_cpp(name, namespace, spv.read_bytes(), msl_text, entries, constants, version, no_contract,
                        bool(MUTATION_SAFE_RE.search(source)), pack)
    if not gen.exists() or gen.read_text() != text:
        gen.write_text(text)
    if depfile:
        write_depfile(depfile, gen, [(base / d).resolve() for d in make_prerequisites(dep.read_text())] + files)


def make_prerequisites(text: str) -> list[str]:
    """The prerequisites of every rule in a Makefile-style dependency file, unescaped, each once."""
    out: list[str] = []
    for raw in re.findall(r"(?:\\.|[^\s\\])+", text.replace("\\\n", " ")):
        if raw.endswith(":") and not raw.endswith("\\:"):  # a rule's target
            continue
        word = re.sub(r"\\([ #:\\])", r"\1", raw).replace("$$", "$")
        if word not in out:
            out.append(word)
    return out


def make_escape(path: str) -> str:
    """A path as one word of a Makefile rule."""
    return path.replace(" ", "\\ ").replace("#", "\\#").replace("$", "$$")


def write_depfile(depfile: str, gen: Path, files: list) -> None:
    # slangc names its own output; the build tracks the generated source.
    Path(depfile).write_text(f"{make_escape(str(gen))}: " + " ".join(make_escape(str(f)) for f in files) + "\n")


OUTPUTS = (".gen.cpp", ".push.json", ".spv", ".metal", ".json", ".metal.json")


def stored(a: argparse.Namespace, tools: list[str], command: list, compile_it) -> None:
    """compile_it(), or what an earlier compile of the same content on this machine wrote (shader_store.py)."""
    where, out, store = shader_store.store_dir(), a.out_dir.resolve(), None
    gen = out / f"{a.src.stem}.gen.cpp"
    if where and a.depfile:  # the build's own calls: the dependency file says what a compile read
        with contextlib.suppress(OSError, ValueError):  # a file outside the checkout, a tool that is not there
            store = shader_store.Store(where, ROOT, a.src, a.includes, tools,
                                       [Path(__file__), Path(shader_store.__file__), Path(__file__).with_name("pack.cpp")], command)
    if store:
        out.mkdir(parents=True, exist_ok=True)
        files = store.fetch(out)
        if files is not None:
            write_depfile(a.depfile, gen, files)
            return
    compile_it()
    if store:
        store.keep([Path(f) for f in make_prerequisites(Path(a.depfile).read_text())],
                   [o for x in OUTPUTS if (o := out / f"{a.src.stem}{x}").exists()])


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(prog="pld_shaderc")
    sub = ap.add_subparsers(dest="cmd", required=True)
    c = sub.add_parser("compile")
    c.add_argument("--src", required=True, type=Path)
    c.add_argument("--out-dir", required=True, type=Path)
    c.add_argument("--namespace", required=True)
    c.add_argument("-I", dest="includes", action="append", default=[])
    c.add_argument("--slangc", default=os.environ.get("SLANGC", "slangc"))
    c.add_argument("--spirv-val", default=os.environ.get("SPIRV_VAL", "spirv-val"))
    c.add_argument("--spirv-cross", default=os.environ.get("SPIRV_CROSS", "spirv-cross"))
    c.add_argument("--depfile")
    h = sub.add_parser("header")
    h.add_argument("--out", required=True, type=Path)
    h.add_argument("--namespace", required=True)
    h.add_argument("names", nargs="*")
    g = sub.add_parser("gpu")
    g.add_argument("--src", required=True, type=Path)
    g.add_argument("--out-dir", required=True, type=Path)
    g.add_argument("--namespace", required=True)
    g.add_argument("-I", dest="includes", action="append", default=[])
    g.add_argument("--slangc", default=os.environ.get("SLANGC", "slangc"))
    g.add_argument("--spirv-val", default=os.environ.get("SPIRV_VAL", "spirv-val"))
    g.add_argument("--depfile")
    g.add_argument("--no-contract", action="store_true")
    g.add_argument("--pack", required=True, help="the build's pld-pack (pack.cpp)")
    g.add_argument("--as-written", action="store_true")
    gh = sub.add_parser("gpu-header")
    gh.add_argument("--out", required=True, type=Path)
    gh.add_argument("--namespace", required=True)
    gh.add_argument("--layouts", type=Path, help="the directory holding each module's <name>.push.json")
    gh.add_argument("names", nargs="*")
    a = ap.parse_args(argv)
    try:
        if a.cmd == "gpu":
            stored(a, [a.slangc, a.spirv_val], ["gpu", a.namespace, a.no_contract, a.as_written],
                   lambda: compile_gpu_module(a.src, a.out_dir, a.namespace, a.includes, a.slangc, a.spirv_val,
                                              a.depfile, a.no_contract, a.pack, a.as_written))
        elif a.cmd == "gpu-header":
            layouts = {n: json.loads((a.layouts / f"{n}.push.json").read_text()) for n in a.names} if a.layouts else None
            text = emit_gpu_header(a.namespace, a.names, layouts)
            if not a.out.exists() or a.out.read_text() != text:
                a.out.parent.mkdir(parents=True, exist_ok=True)
                a.out.write_text(text)
        elif a.cmd == "compile":
            stored(a, [a.slangc, a.spirv_val, a.spirv_cross], ["compile", a.namespace],
                   lambda: compile_module(a.src, a.out_dir, a.namespace, a.includes, a.slangc, a.spirv_val, a.depfile,
                                          a.spirv_cross))
        else:
            text = emit_header(a.namespace, a.names)
            if not a.out.exists() or a.out.read_text() != text:
                a.out.parent.mkdir(parents=True, exist_ok=True)
                a.out.write_text(text)
    except ShaderError as e:
        print(f"pld_shaderc: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
