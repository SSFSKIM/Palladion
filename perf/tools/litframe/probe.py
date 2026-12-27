"""Instrument a private builder's control tree; not a change to the engine.
Run only after restoring the control shaders and cpp/render/view3d; see study 18.
"""
from pathlib import Path


def edit(file, *edits):
    p = Path(file)
    code = p.read_text()
    for before, after, n in edits:
        assert code.count(before) == n, (before, code.count(before))
        code = code.replace(before, after)
    p.write_text(code)


edit("cpp/render/sky/src/mirror.cpp",
     ("kOwnHead = 64;", "kOwnHead = 1024;", 1),
     ("case Share: of(Tiles", "case Share: of(Own, ReadWrite), of(Tiles", 1),
     ("f.room = makes_record(n)", """if (!makes_record(n) && std::getenv("PLD_EMPTY")) f.seen = -1.0f;
  f.room = makes_record(n)""", 1))
edit("cpp/render/sky/tests/world.h",
     ("// mirror.slang: additional", """if (bytes.size() == 1024) {
              std::fprintf(stderr, "stat %s %d %u", kind.c_str(), work.nodes.back()->frame, work.node);
              for (U i = 16; i < 192; ++i) std::fprintf(stderr, " %u", words[i]);
              std::fprintf(stderr, "\\n");
            }
            // mirror.slang: additional""", 1))
edit("cpp/render/sky/tests/film_main.cpp",
     ("if (std::getenv(\"PLD_COUNTS\")) std::fprintf", "if (true) std::fprintf", 1),
     ("if (again) continue;", """if (again) { std::fprintf(stderr, "again\\n"); continue; }""", 1))

edit("shaders/view3d/mirror.slang",
     ("kOwnHead = 16u;", """kOwnHead = 256u;
uint band18(float a) { return a < .1 ? 0u : a < .25 ? 1u : a < .5 ? 2u : 3u; }
void count18(uint at) { InterlockedAdd(g.own[16u + at], 1u); }
// An order-independent checksum, keyed by pixel, not by arrival in an atomic list.
void mark18(uint pass, uint2 p, uint a) {
    uint x = (p.x | (p.y << 16u)) * 0x1f123bb5u + a;
    x = (x ^ (x >> 16u)) * 0x7feb352du;
    x = (x ^ (x >> 15u)) * 0x846ca68bu;
    InterlockedAdd(g.own[16u + pass], x ^ (x >> 16u));
}
uint ray18(Ray r) { return r.sent ^ (r.far * 73u) ^ r.way ^ asuint(r.density); }
uint kept18(Kept k) { return k.other.x ^ k.other.y ^ k.off ^ k.open ^ k.near; }
""", 1),
     ("    Hit hit = hitOf(from, way, moment, v.s.width);", """    count18(8u + band18(v.s.width));
    Hit hit = hitOf(from, way, moment, v.s.width);
    mark18(i < first ? 110u : 111u, p, asuint(hit.far) ^ asuint(hit.through));""", 1),
     ("    const GlintLight c = *(GlintLight*)sky(), seen = *glints();", """    const uint source18 = band18(width);
    const GlintLight c = *(GlintLight*)sky(), seen = *glints();""", 1),
     ("                const Met m = metAt(h, from, way, h.far * width);", """                count18(12u + 4u * min(step-1u,7u) + source18);
                const Met m = metAt(h, from, way, h.far * width);""", 1),
     ("                    light += part * gives * lampOpens(", """                    InterlockedAdd(g.own[16u + 44u + 4u * min(step-1u,7u) + source18], sharp ? max(probes * 8u / max(count, 8u), 1u) : 1u);
                    light += part * gives * lampOpens(""", 1),
     ("            const Hit next = hitOf(o.m.from, to, moment, o.m.s.width);", """            count18(76u + 4u * min(step-1u,7u) + source18);
            const Hit next = hitOf(o.m.from, to, moment, o.m.s.width);""", 1),
     ("                g.sides[here] = sideOf(f, v);", """                mark18(108u, p, asuint(v.s.width) ^ asuint(v.weight) ^ f.triangle ^ asuint(f.depth));
                g.sides[here] = sideOf(f, v);""", 1),
     ("g.rays[to + i] = rayFor(v, m, p, i);", """{
                    const Ray r = rayFor(v, m, p, i);
                    mark18(109u, p, ray18(r));
                    g.rays[to+i] = r;
                }""", 1),
     ("    g.kept[p.y * places().x + p.x] = keptOf(gather(p, f, v, mirrorsOf(v.s, v.flat)), 4.0);", """    const Kept k = keptOf(gather(p, f, v, mirrorsOf(v.s, v.flat)), 4.0);
    mark18(112u, p, kept18(k));
    g.kept[p.y * places().x + p.x] = k;""", 1),
     ("    InterlockedAdd(g.own[kCount], times, o);", """    mark18(113u, p, k * 123456789u + times);
    InterlockedAdd(g.own[kCount], times, o);""", 1),
     ("    g.more[id.x] = rayFor(", "    const Ray own18 = rayFor(", 1),
     (" + id.x % g.frame->own);", """ + id.x % g.frame->own);
    mark18(114u, p, ray18(own18));
    g.more[id.x] = own18;""", 1),
     ("    if (h.weight <= 0.0) return;\n    if (g.frame->records != 0u)", """    if (h.weight <= 0.0) {
        count18(115u);
        mark18(116u, p, f.triangle);
        if (g.frame->records != 0u && g.frame->seen < 0.0) {
            keep(p, f.index, 0.0);
            if (f.index == kFirstSurface) table()->near.Store(int2(p), 0.0);
        }
        return;
    }
    if (g.frame->records != 0u)""", 1),
     ("    g.kept[here] = o;\n}\n[shader", """    mark18(117u, p, kept18(o));
    g.kept[here] = o;
}
[shader""", 1),
     ("                    g.kept[here] = its,", """                    mark18(118u, id.xy, kept18(its));
                    g.kept[here] = its,""", 1),
     ("            if (v.weight <= 0.0) {", """            if (k == 0u) count18(band18(v.s.width));
            if (v.weight > 0.0 && k == 0u) count18(4u + band18(v.s.width));
            if (v.weight <= 0.0) {""", 1),
     ("    if (index == kFirstSurface) table()->light.Store", """    mark18(119u, p, asuint(v.x)^asuint(v.y)^asuint(v.z)^asuint(v.w));
    if (index == kFirstSurface) table()->light.Store""", 1))

# The dispatch argument is read-only even if the counters next to it are written.
# Split it out before the two indirect passes, keeping both the exact launch size and
# a declared read/write dependency on the counters.
edit("cpp/render/sky/src/mirror.cpp",
     ("Meshes, Tiles };", "Meshes, Tiles, Args18 };", 1),
     ('{"meshes", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"tiles"}};', '{"meshes", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"tiles"}, {"args18"}};', 1),
     ("((A(grid.height) + 7) / 8)};", "((A(grid.height) + 7) / 8), 16};", 1),
     ("{OwnRays, Join}", "{U(100), U(OwnRays), U(Join)}", 1),
     ("    if (pass < First || pass == Copy) continue;", '''    if (pass == 100) {
      f.passes.push_back({"mirror.indirect", gpu::PassKind::Copy, 0, Axis::None, {{SlotRef::own(Own), Read, copy}, {SlotRef::own(Args18), Write, copy}}, {}, {}});
      continue;
    }
    if (pass < First || pass == Copy) continue;''', 1),
     ("case Copy: c.list.copy", "case 100: c.list.copy(c.pass, 0, 0, 16); return;\n    case Copy: c.list.copy", 1),
     ("of(Own, Read, indirect)", "of(Own, ReadWrite), of(Args18, Read, indirect)", 2),
     ("c.uses[find(SlotRef::own(Own))].at(0), 0);", "c.uses[find(SlotRef::own(Args18))].at(0), 0);", 1))
