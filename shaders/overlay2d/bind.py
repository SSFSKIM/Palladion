"""Build Tier 0's resolve as two modules of the GPU layer (C12 N4, the 2D nodes' D5).

The arithmetic stays in shaders/tier0, which is the oracle until N7: only the binding changes. The
parameter block becomes one pushed block of 96 bytes (the 64-byte step uniforms inline, then the
addresses of the words, the paints and the records, then the ids texture's handle), and the entity
sink stores to the ids texture at (pixel mod width, pixel div width). Every replacement must match
exactly once, so the port cannot drift from the oracle: a change there fails this build.

  bind.py <shaders/tier0> <out> [--perturb colour|bs|ids|ids0]

--perturb writes the harness's negative controls (the plan's Acceptance): one simple-tile pixel's
colour or one sample alpha moved by one half-float step, or the entity store moved by one pixel.
Each is test-only and never reaches a production library.
"""
from pathlib import Path
import sys


def replace(text, old, new):
    if text.count(old) != 1:
        raise ValueError(f"expected exactly one Tier 0 binding: {old!r}")
    return text.replace(old, new)


def section(text, start, end, body=""):
    a = text.index(start)
    b = text.index(end, a) + len(end)
    return replace(text, text[a:b], body)


PUSH = """struct Resolve {
    Uniforms u;     // inline: one step; out_base 0
    uint* words;    // tiles, commands, data and the two lists of the step
    Paint* paints;
    uint4* overlay; // the node's main product: motion.overlay.v1, a 16-byte record per pixel
    DescriptorHandle<WTexture2D<uint>> ids;  // the node's ids product (ids.v1), when demanded
};
[[vk::push_constant]] ConstantBuffer<Resolve> gR;"""

ENTITY_BLOCK = """struct EntityOut {
    RWStructuredBuffer<uint> entity;
};
ParameterBlock<EntityOut> gE;"""



def generate(old, out, perturb=None):
    out.mkdir(parents=True, exist_ok=True)

    def read(name):
        return (old / name).read_text()

    def emit(name, text):
        path = out / name
        if not path.exists() or path.read_text() != text:
            path.write_text(text)

    emit("half.slang", read("half.slang"))
    common = section(read("tier0_resolve_common.slang"), "struct Resolve {", "ParameterBlock<Resolve> gR;", PUSH)
    if perturb in ("colour", "bs"):
        # store<E> learns whether its tile is simple, so that the control moves one simple-tile pixel only.
        common = replace(common, "void store<E : IEntitySink>(Site s, float4 c, Points p) {",
                         "void store<E : IEntitySink>(Site s, float4 c, Points p, bool simple) {")
        common = replace(common, "    store<E>(s, px.frag ? px.F.mean() : px.fc, px.P);",
                         "    store<E>(s, px.frag ? px.F.mean() : px.fc, px.P, !COMPLEX);")
        word = "x" if perturb == "colour" else "z"
        common = replace(common, "    gR.overlay[U.out_base + i] = uint4(",
                         "    uint4 rec = uint4(")
        common = replace(common, "                                       f2h(b.x) | (f2h(b.y) << 16), f2h(b.z) | (f2h(b.w) << 16));\n",
                         "                                       f2h(b.x) | (f2h(b.y) << 16), f2h(b.z) | (f2h(b.w) << 16));\n"
                         "    if (simple && s.lx == 0u && s.ly == 0u && s.tile == gR.words[U.simple_base])\n"
                         f"        rec.{word} = (rec.{word} & 0xFFFF0000u) | ((rec.{word} + 1u) & 0xFFFFu);\n"
                         "    gR.overlay[U.out_base + i] = rec;\n")
    emit("overlay2d_common.slang", common)

    plain = replace(read("tier0_resolve.slang"), '#include "tier0_resolve_common.slang"', '#include "overlay2d_common.slang"')
    entity = replace(read("tier0_resolve_entity.slang"), '#include "tier0_resolve_common.slang"',
                     '#include "overlay2d_common.slang"')
    entity = replace(entity, ENTITY_BLOCK, "")
    store = "gR.ids.Store(uint2(pixel % gR.u.width, pixel / gR.u.width), entity);"
    if perturb == "ids":
        store = "gR.ids.Store(uint2((pixel + 1u) % gR.u.width, ((pixel + 1u) / gR.u.width) % gR.u.height), entity);"
    if perturb == "ids0":  # a zero id is never stored: only the poison test's prefill shows it
        store = "if (entity != 0u) gR.ids.Store(uint2(pixel % gR.u.width, pixel / gR.u.width), entity);"
    entity = replace(entity, "static void write(uint pixel, uint entity) { gE.entity[pixel] = entity; }",
                     "static void write(uint pixel, uint entity) { " + store + " }")
    prefix = "overlay2d_" if perturb is None else f"overlay2d_{perturb}_"
    emit(prefix + "resolve.slang", plain)
    emit(prefix + "resolve_ids.slang", entity)


if __name__ == "__main__":
    args = sys.argv[1:]
    perturb = None
    if "--perturb" in args:
        k = args.index("--perturb")
        perturb = args[k + 1]
        del args[k:k + 2]
        if perturb not in ("colour", "bs", "ids", "ids0"):
            raise SystemExit(f"bind.py: unknown perturbation {perturb!r}")
    generate(Path(args[0]), Path(args[1]), perturb)
