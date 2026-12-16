"""Test-only bindings on the director's b891c133a. No production output overwritten."""
from pathlib import Path
import sys

here = Path(__file__).resolve().parent
sys.path.insert(0, str(here.parent))
from bind import generate, replace, section


def fixture(view, out):
    # Reuse the actual graph, bump judgements and retries; append diagnostic
    # words to its readback and initialize them before the opaque draw too.
    cpp = (view / "src/view.cpp").read_text()
    cpp = '#include "mode.h"\n#include "palladion/shaders/pld_placement_shaders.h"\n' + cpp
    cpp = replace(cpp, "4> queues;", "4> queues;\n  U probes[16]{};")
    cpp = replace(cpp, "sizeof(Report) == 104", "sizeof(Report) == 168")
    cpp = replace(cpp, "Opaque, ClearHeads, InitCounters", "InitCounters, ClearHeads, Opaque")
    cpp = replace(cpp, "  if (nodes.front().ids) {", """  std::swap(f.passes[Opaque], f.passes[InitCounters]);
  f.passes[Opaque].uses.push_back(own(Counters, ReadWrite, fr));
  if (nodes.front().ids) {""")
    cpp = replace(cpp, "  auto* counts = regions::CounterScope::current();",
                  "  if (!build) push.counter = addr(5);\n  auto* counts = regions::CounterScope::current();")
    cpp = replace(cpp, "  const bool build = pass == Build;", """  const bool build = pass == Build;
  if (lane_replay() && (!v.glyphs.empty() || c.sizes.slots[Nodes] / 32 >= (1u << 28)))
    throw std::logic_error("lane replay requires mesh-only frame and 28-bit pool");""")
    cpp = replace(cpp, "    emit(build ? BuildMesh : OpaqueMesh, mesh.index_count);", """
    if (!build && lane_replay()) {
      if (mesh.index_count > UINT32_MAX / 4) throw std::overflow_error("lane replay");
      emit(OpaqueMesh, mesh.index_count * 4);
    } else emit(build ? BuildMesh : OpaqueMesh, mesh.index_count);""")
    cpp = replace(cpp, "  gpu::RenderPipelineDesc p;", """
  if (!metal && lane_replay()) {
    if (capture || paired || !requested) throw std::logic_error("fresh requested reference only");
    x.modules[0] = placement == Placement::Lane ? probe::lane_opaque() : probe::solved_opaque();
    x.modules[1] = placement == Placement::Lane ? probe::lane_build() : probe::solved_build();
    x.modules[3] = probe::lane_shallow();
    x.modules[5] = probe::lane_tail_32();
    x.modules[6] = probe::lane_tail_128();
    x.modules[7] = probe::lane_tail_512();
    x.modules[8] = probe::lane_tail_4096();
  }
  if (!metal && (placement == Placement::Raw || placement == Placement::Post)) {
    x.modules[0] = probe::raw_opaque();
    x.modules[1] = capture ? probe::raw_static() : !requested ? probe::raw_granted()
                 : placement == Placement::Post ? probe::post_build() : probe::raw_build();
  }
  if (!metal && (placement == Placement::Adaptive || placement == Placement::Separate || placement == Placement::Sparse)) {
    x.modules[0] = probe::adapt_opaque();
    if (placement == Placement::Separate)
      x.modules[1] = capture ? probe::split_static() : requested ? probe::split_build() : probe::split_granted();
    else if (placement == Placement::Sparse)
      x.modules[1] = capture ? probe::sparse_static() : requested ? probe::sparse_build() : probe::sparse_granted();
    else
      x.modules[1] = capture ? probe::adapt_static() : requested ? probe::adapt_build() : probe::adapt_granted();
  }
  gpu::RenderPipelineDesc p;""")
    (out / "producer.cpp").write_text(cpp)

    # Keep only harness functions, not unrelated test registrations.
    pixels = (view / "tests/pixels.cpp").read_text()
    cpp = '#include <cmath>\n#include "mode.h"\n' + pixels[:pixels.index("TEST(")]
    cpp += pixels[pixels.index("void exact("):pixels.index("// Never accept a partial")]
    cpp += pixels[pixels.index("void check_hidden("):pixels.index("void check_shared(")]
    cpp = replace(cpp, "struct Cycle {", "struct Cycle {\n  U tail128 = 512;")
    cpp = replace(cpp, '"tail128", resolved->key}, 512);', '"tail128", resolved->key}, cycle.tail128);')
    cpp = replace(cpp, "  Intervals gpu;", "  Intervals gpu;\n  std::array<A, 16> probes{};")
    cpp = replace(cpp, """        if (bytes.size() != sizeof(U) * 26) continue;
        U words[26];
        std::memcpy(words, bytes.data(), sizeof words);""", """        if (bytes.size() != sizeof(U) * 42) continue;
        U words[42];
        std::memcpy(words, bytes.data(), sizeof words);
        for (U i = 0; i < 16; ++i) result.probes[i] += words[26+i];""")
    cpp = replace(cpp, "      result.work += fallback.work;", """      result.work += fallback.work;
      for (U i = 0; i < 16; ++i) result.probes[i] += fallback.probes[i];""")
    cpp += '\n#include "cases.h"\n} }\n'
    (out / "fixture.cpp").write_text(cpp)


def shaders(out):
    generate(here.parent.parent / "tier1", out)

    def read(name):
        return (out / (name + ".slang")).read_text()

    def emit(name, src):
        (out / (name + ".slang")).write_text(src)

    emit("probe", (here / "probe.slang").read_text())
    include = '#include "tier1_geometry.slang"'
    common = include + '\n#include "probe.slang"'
    opaque = replace(read("view_opaque"), include, common)
    opaque = replace(opaque, "bool front : SV_IsFrontFace)", "bool front : SV_IsFrontFace, uint coverage : SV_Coverage)")
    opaque = replace(opaque, "opaque<NL>(i, front)", "opaque<NL>(i, front, coverage)")
    opaque = replace(opaque, "VSOut i, bool front) {", "VSOut i, bool front, uint coverage) {\n    Plane t = planeAt(i);")

    emit("raw_opaque", replace(opaque, "    OpaqueOut o;", """    OpaqueOut o;
    uint raw = coverage & 15u;
    i = placed(i, t, raw, raw, 0);"""))
    for name, base in (("raw_build", "requested"), ("raw_static", "static"),
                       ("raw_granted", "count"), ("post_build", "requested")):
        build = replace(read("view_" + base + "_build"), include, common)
        build = replace(build, "    if (culled", "    Plane t = planeAt(i);\n    if (culled")
        mask = "m" if name == "post_build" else "coverage & 15u"
        emit(name, replace(build, "    if (m == 0) return;", f"""    if (m == 0) {{ charge(15, 1); return; }}
    i = placed(i, t, {mask}, m, 8);"""))

    emit("adaptive", (here / "adaptive.slang").read_text())
    adapt = replace(opaque, common, common + '\n#include "adaptive.slang"')
    adapt = replace(adapt, "    OpaqueOut o;", "    if (!(coverage & 15u)) discard;\n    OpaqueOut o;")
    emit("adapt_opaque", replace(adapt, "sceneRadiance<NL>(d, i.world, i.nrm, front)",
                                 "opaqueLight<NL>(i, t, d, front, coverage & 15u)"))
    for name, base in (("build", "requested"), ("static", "static"), ("granted", "count")):
        build = replace(read("view_" + base + "_build"), include, common)
        build = replace(build, "    if (culled", "    Plane t = planeAt(i);\n    if (culled")
        abuf = '#include "tier1_abuf.slang"'
        build = replace(build, abuf, abuf + '\n#define ADAPT_BUILD\n#include "adaptive.slang"')
        build = section(build, "    if (m == 0) return;", "dp, m);", """    if (m == 0) { charge(15, 1); return; }
    writeLit<NL>(i, t, front, p, dp, coverage & 15u, m);""")
        emit("adapt_" + name, build)
        emit("split_" + name, "#define SEPARATE\n" + build)
        emit("sparse_" + name, "#define SPARSE_LINKS\n" + build)

    # One replay of each triangle per sample, in triangle order. The
    # coverage output limits colour AND depth to that replay's bit.
    geom = replace(read("tier1_geometry"), "uint draw : DRAWIDX;", "uint draw : DRAWIDX;\n    nointerpolation uint replay : REPLAY;")
    geom = replace(geom, "    uint draw = gScene.draw;", """    uint sid = (vid / 3u) & 3u;
    vid = (vid / 12u) * 3u + vid % 3u;
    uint draw = gScene.draw;""")
    emit("replay", replace(geom, "o.draw = draw;", "o.draw = draw; o.replay = sid;"))
    lane = replace(opaque, include, '#include "replay.slang"')
    lane = replace(lane, "uint draw : SV_Target1;", "uint mask : SV_Coverage; uint draw : SV_Target1;")
    emit("lane_opaque", replace(lane, "    OpaqueOut o;", """    OpaqueOut o;
    o.mask = coverage & (1u << i.replay);
    if (!o.mask) discard;
    charge(0, 1); observe(t, i, 0);
    i = sampleAt(i, t, i.replay, 0);"""))

    # Only the reference needs the second 32 bytes. Reserve with the same
    # guarded pool. Upper 28 bits of coverage identify the side payload;
    # its slot is never linked or included in the list length.
    build = replace(read("view_requested_build"), include, common)
    build = replace(build, "    if (culled", "    Plane t = planeAt(i);\n    if (culled")
    emit("lane_build", replace(build, "    buildWrite(p, i.draw << 16, shade<NL>(i, front), dp, m);", """    uint side = takeNode();
    if (!side) return;
    charge(8, 1); charge(9, countbits(m)); observe(t, i, 8);
    for (uint s = 0; s < 4; ++s) {
        float4 c = float4(0);
        if ((m & (1u << s)) != 0) c = shade<NL>(sampleAt(i,t,s,8), front);
        uint b = 8 * (side - 1) + 2 * s;
        gScene.nodes[b] = packHalf2(c.r, c.g);
        gScene.nodes[b + 1] = packHalf2(c.b, c.a);
    }
    buildWrite(p, i.draw << 16, float4(0), dp, m | (side << 4));"""))
    for name in ("opaque", "build"):
        emit("solved_" + name, "#define SOLVED_LANE\n" + read("lane_" + name))
    shallow = section(read("view_shallow"), "    f.rg = gRes.nodes", "f.ba = gRes.nodes[b + 6];", """    uint side = gRes.nodes[b + 7] >> 4;
    uint color = (side - 1) * 8 + 2*s;
    f.rg = gRes.nodes[color];
    f.ba = gRes.nodes[color + 1];""")
    emit("lane_shallow", shallow)
    emit("lane_order", section(read("tail_order"), "    f.rg = src[5];", "f.ba = src[6];", """    uint* side = nodeAt(src[7] >> 4);
    f.rg = side[2*s];
    f.ba = side[2*s+1];"""))
    for limit in (32, 128, 512, 4096):
        name = "tail_" + str(limit)
        emit("lane_" + name, replace(read("view_" + name), '"tail_order.slang"', '"lane_order.slang"'))


if __name__ == "__main__":
    view, out = map(Path, sys.argv[1:])
    shaders(out)
    fixture(view, out)
