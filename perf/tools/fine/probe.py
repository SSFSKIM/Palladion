"""Run once in an expendable pool copy before building pld-lit-film.

Vulkan only. One device, one in-flight submission, no failed frames included.
The side allocation is outside the graph and is not in any pass's result.
Do not run timed tests from this checkout.
"""
from pathlib import Path


def edit(file, *changes):
    path = Path(file)
    text = path.read_text()
    for before, after, *count in changes:
        assert text.count(before) == (count or [1])[0], (file, before, text.count(before))
        text = text.replace(before, after)
    path.write_text(text)


# No address, entry point, push block, product or binding is added to the graph.
# Frame tables and LitMirror have spare words. The motion table gets a prefix.
header = """#pragma once
#include <cstdint>
namespace fine {
inline std::uint64_t address = 0;
inline const std::uint32_t* data = nullptr;
inline constexpr unsigned tiles = 80*50, stride = 480, draws = 65536;
inline constexpr unsigned bytes = 4 * (tiles*stride + draws*8*3 + 16);
inline bool clear = false, read = false;
}
"""
Path("cpp/fine.h").write_text(header)
for f in ("gpu/vulkan/device_vk.cpp", "render/sky/tests/world.h", "render/shadows/src/node.cpp",
          "render/view3d/src/lit.cpp", "render/sky/src/node.cpp", "render/view3d/src/shutter_motion.cpp"):
    p = Path("cpp", f)
    p.write_text('#include "' + '../' * f.count('/') + 'fine.h"\n' + p.read_text())

edit("cpp/gpu/vulkan/device_vk.cpp",
     ("bool makeBuffer(MemKind", "VkBuf counters10{}, host10{};\n    bool makeBuffer(MemKind"),
     ("    completer = std::thread", """    if (!makeBuffer(MemKind::Scratch, fine::bytes, counters10) ||
        !makeBuffer(MemKind::Readback, fine::bytes, host10) || !host10.map) return fail("study 10 buffers");
    fine::address = counters10.address;
    fine::data = static_cast<const uint32_t*>(host10.map);
    completer = std::thread"""),
     ("    for (auto& [id, b] : buffers) destroyBuffer(b);", """    if (counters10.buffer) destroyBuffer(counters10);
    if (host10.buffer) destroyBuffer(host10);
    for (auto& [id, b] : buffers) destroyBuffer(b);"""),
     ("    CmdSet timingSet;", """    auto sync10 = [](VkCommandBuffer cb) {
        VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        b.srcStageMask = b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        b.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
        b.dstAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT | VK_ACCESS_2_MEMORY_READ_BIT;
        VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        d.memoryBarrierCount = 1;
        d.pMemoryBarriers = &b;
        vkCmdPipelineBarrier2(cb, &d);
    };
    CmdSet timingSet;"""),
     ("        vkEndCommandBuffer(timingSet.cb);", """        if (fine::clear) vkCmdFillBuffer(timingSet.cb, counters10.buffer, 0, fine::bytes, 0);
        sync10(timingSet.cb);
        vkEndCommandBuffer(timingSet.cb);"""),
     ("        vkEndCommandBuffer(e.cb);\n        add(e.cb);", """        if (fine::read) {
            sync10(e.cb);
            const VkBufferCopy copy{0,0,fine::bytes};
            vkCmdCopyBuffer(e.cb, counters10.buffer, host10.buffer, 1, &copy);
            VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
            b.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
            b.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
            b.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
            b.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
            VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            d.memoryBarrierCount = 1;
            d.pMemoryBarriers = &b;
            vkCmdPipelineBarrier2(e.cb, &d);
        }
        vkEndCommandBuffer(e.cb);
        add(e.cb);"""))
edit("cpp/render/sky/tests/world.h",
     ("    const auto serial = d.submit(segs);", """    fine::clear = n == 0;
    fine::read = n + 1 == inst.units.size();
    const auto serial = d.submit(segs);"""))
edit("cpp/render/shadows/src/node.cpp",
     ("  put_points(f);", """  put_points(f);
  std::memcpy(f.point[0][0].pad, &fine::address, 8);
  for (std::size_t j = 0; j < a.lamps.size(); ++j) f.point[0][j+1].pad[0] = float(a.lamps[j]);"""))
edit("cpp/render/sky/src/node.cpp",
     ("  put_points(f);", """  put_points(f);
  std::memcpy(f.point[0].pad, &fine::address, 8);
  f.pad = form == Form::Key ? 2 : form == Form::Moving ? 1 : 0;"""))
edit("cpp/render/view3d/src/lit.cpp",
     ("  std::vector<Bytes> words(head_words", """  std::memcpy(lit.mirror.pad, &fine::address, 8);
  std::vector<Bytes> words(head_words"""))
edit("cpp/render/view3d/src/shutter_motion.cpp",
     ("s.slots[Chunks] = (2 +", "s.slots[Chunks] = (4 +"),
     ("  std::memcpy(c.stream[Chunks].data(), chunks.data(),", """  std::memcpy(c.stream[Chunks].data(), &fine::address, 8);
  std::memcpy(c.stream[Chunks].data()+8, chunks.data(),"""))

shared = """
// One complete tile per 4x4 tiles, jittered inside each block, fixed over a clip.
bool fineSkip(uint2 p) {
    uint v = (p.x >> 5) + 80u * (p.y >> 5);
    v = (v ^ (v >> 16)) * 0x7feb352du;
    v = (v ^ (v >> 15)) * 0x846ca68bu;
    return ((p.x >> 3) & 3u) + 4u * ((p.y >> 3) & 3u) != (v >> 28);
}
uint fineTile(uint2 p) { return 480u * ((p.y >> 5) * 80u + (p.x >> 5)); }
uint* fineData(uint x, uint y) { return (uint*)(uint64_t(x) | (uint64_t(y) << 32)); }
void fineAdd(uint* v, uint2 p, uint field, uint n = 1u) {
    if (v == nullptr) return;
    if (p.x >= 2560u || p.y >= 1600u || field >= 64u) { InterlockedOr(v[480u * 4000u + 65536u * 24u], 1u); return; }
    if (!fineSkip(p)) InterlockedAdd(v[fineTile(p) + field], n);
}
"""
edit("shaders/view3d/moved.slang",
     ("g.chunks[0]", "g.chunks[2]"), ("g.chunks[1u + chunk]", "g.chunks[3u + chunk]"),
     ("float2 moved<", shared + "float2 moved<"),
     ("        motion = resting(motion);", """        motion = resting(motion);
        fineAdd(fineData(g.chunks[0], g.chunks[1]), uint2(xy), length(motion) >= 2.0 ? 48u : 49u);"""))

edit("shaders/shadows/trace.slang",
     ("struct Spot {", """struct Spot {
    uint2 finePos;"""),
     ("    Spot o;\n    o.at =", "    Spot o;\n    o.finePos = p;\n    o.at ="),
     ("enum Asks {", shared + """
uint* fineLamp(ShadowFrame* f) { return fineData(asuint(f->point[0][0].pad0), asuint(f->point[0][0].pad1)); }
static uint fineStage;
void fineRay(ShadowFrame* f, uint2 id, uint j, uint stage) {
    uint lamp = uint(f->point[0][1u+j].pad0);
    if (lamp < 8u) fineAdd(fineLamp(f), id, lamp * 4u + stage);
}
enum Asks {"""),
     ("    if (weight <= 0.0) return;\n#ifdef MANY", """    if (weight <= 0.0) return;
#ifdef FINE_SHARED
    if (open && !fineSkip(shown.finePos)) fineRay(f, shown.finePos, lamp, fineStage);
#endif
#ifdef MANY"""))
edit("shaders/shadows/shared_rays.slang",
     ('#include "trace.slang"', '#define FINE_SHARED 1\n#include "trace.slang"'),
     ("    group.y += firstRow()", """    fineStage = 0u;
    group.y += firstRow()"""),
     ("    if (!inList(group.x, kThrough, g.edge)) return;", """    fineStage = 1u;
    if (!inList(group.x, kThrough, g.edge)) return;""", 2),
     ("    const uint those = behind", "    fineStage = 1u;\n    const uint those = behind"),
     ("                    past += weight * letByClear(", """                    fineRay(f, id, j, 1u);
                    past += weight * letByClear("""),
     ("    const uint many = min(g.own[", "    fineStage = g.spare == nullptr ? 3u : 2u;\n    const uint many = min(g.own["),
     ("    const uint2 id = tileAt(down ? kEdge : kNear, group) * 8u + lane;", """    const uint2 id = tileAt(down ? kEdge : kNear, group) * 8u + lane;
    if (lane.x == 0u && lane.y == 0u) fineAdd(fineLamp(g.frame), id, down ? 38u : 39u);"""),
     ("    if (all(id.xy < size())) {\n        const int2 p = int2(id.xy);\n        const Pixel x = pixelAt(p);", """    if (at == 0u) {
        fineAdd(fineLamp(f), id.xy, 54u);
        for (uint j = 0; j < f->lamps; ++j) {
            uint l = uint(f->point[0][1u+j].pad0);
            if (l < 8u) fineAdd(fineLamp(f), id.xy, 56u + l);
        }
    }
    if (all(id.xy < size())) {
        const int2 p = int2(id.xy);
        const Pixel x = pixelAt(p);"""))
edit("shaders/sky/around.slang",
     ("uint* after(SkyFrame* f)", shared + """
uint* fineSky(SkyFrame* f) { return fineData(asuint(f->point[0].pad0), asuint(f->point[0].pad1)); }
void skyCount(SkyFrame* f, uint2 p, uint field, uint n = 1u) {
    fineAdd(fineSky(f), p * max(f->by, 1u), field, n);
}
uint* after(SkyFrame* f)"""),
     ("    const uint2 p = at * kKnotsApart;", """    const uint2 p = at * kKnotsApart;
    skyCount(g.frame, p, Quick ? 44u : 45u);"""),
     ("    const Taken t = takenAt<Quick>(px, s);", """    skyCount(g.frame, px, Quick ? 42u : 43u);
    const Taken t = takenAt<Quick>(px, s);"""),
     ("    group.y += g.part.x, id.y += 8u * g.part.x;", """    group.y += g.part.x, id.y += 8u * g.part.x;
    if (at == 0u) skyCount(g.frame, id.xy, 50u);"""),
     ("Rays rayed(Ask whose, bool moving, Spot s, uint first,", "Rays rayed(Ask whose, bool moving, Spot s, uint2 pix, uint which, uint first,"),
     ("    const float each = whose == Ask::Moved", """    skyCount(g.frame, pix, 32u + 2u*g.frame->pad0 + which, uint(o.sum.whole));
    const float each = whose == Ask::Moved"""),
     ("spotOf(id, s), share * g.frame->rays", "spotOf(id, s), id, 0u, share * g.frame->rays"),
     ("spotOf(px, s), 16u * set", "spotOf(px, s), px, 1u, 16u * set"),
     ("    const uint2 id = tileAt(down ? kEdge : kNear, group) * 8u + lane;", """    const uint2 id = tileAt(down ? kEdge : kNear, group) * 8u + lane;
    if (lane.x == 0u && lane.y == 0u) skyCount(g.frame, id, (down ? 40u : 41u) + 6u*g.frame->pad0);"""))

edit("shaders/view3d/lit.slang",
     ("float4 surfaceLight(Lit*", shared + """
// Intersect the allowed intervals over every surface and both views. Unit
// exposure, local default look; no bloom, grade or mixing from other pixels.
void constrain10(uint* a, uint2 p, uint source, float share, float tolerance) {
    if (source >= 12u || p.x >= 2560u || p.y >= 1600u) return;
    const uint base = fineTile(p) + 64u + source*32u + 2u*((p.x & 7u)/2u + (p.y & 6u)*2u);
    InterlockedMax(a[base], uint(65535.0 * saturate(share - tolerance) + .5));
    InterlockedMax(a[base+1u], uint(65535.0 * saturate(1.0 - share - tolerance) + .5));
}
void measure10(Lit* lit, Surface f, int2 p, float3 total, Scattering s, ArrivesAt arriving, float open) {
    uint* v = fineData(lit->mirror.pad0, lit->mirror.pad1);
    if (v == nullptr) return;
    uint2 id = uint2(p);
    if (fineSkip(id)) return;
    fineAdd(v,id,51u);
    uint thing = drawOf(SHADED, f.triangle);
    if (id.x >= 2560u || id.y >= 1600u) return;
    uint base10 = fineTile(id)+448u;
    InterlockedMax(v[base10],thing);
    InterlockedMax(v[base10+1u],~thing);
    if (f.samples != 15u) InterlockedOr(v[base10+2u],1u);
    for (uint j=0u; j<3u; ++j) {
        uint n = uint(65535.0*saturate(0.5*s.normal[j]+0.5));
        InterlockedMax(v[base10+3u+2u*j],n);
        InterlockedMax(v[base10+4u+2u*j],65535u-n);
    }
    const float3 x = max(total, 0.0);
    const float3 y = x*(1.0 + x/16.0)/(1.0+x);
    const float3 gain = min(12.92, .4395833 * pow(max(y, .0031308), float3(-.583333))) *
          (1.0 + x/8.0 + x*x/16.0) / ((1.0+x)*(1.0+x)) * 255.0;
    Lamp* lights = (Lamp*)(lit->camera + 1);
    const PixelOn px = pixelOn(lit, s.position, f.flat);
    Lobe lobe = lobeOf(s);
    bool sky = (lit->kinds & (1u << kLampSky)) != 0u;
    AroundLight* ambient = (AroundLight*)(lights + lit->lamps);
    if (sky || lampsNeedShape(lit->kinds & kLitLamps)) {
        const LobeTableAt table = { (uint4*)(ambient + (sky ? 1 : 0)) };
        shapeLobe(lobe, s, table);
    }
    uint2 ok = lampsFor(lit,thing);
    for (uint i = 0; i < min(8u,lit->lamps); ++i) {
        if (!castsShares(lit,i) || !hasLamp(ok,i)) continue;
        const float sh = arriving.share(i).x;
        const LampLight one = lampLight<kLitLamps>(s, lobe, lights[i], px);
        const float3 g = abs(one.total()) * gain;
        const float w = one.cosine > 0.0 ? max(g.x,max(g.y,g.z)) : 0.0;
        constrain10(v,id,i,sh,1.0/max(w,.0001));
        if (w > 1.0) {
            const Lamp l = lights[i];
            const float angular = l.kind == kLampRectangle ?
                  max(length(l.x), length(l.y))/max(1e-6,length(l.at-s.position)) : l.size;
            const float3 gloss = gain * one.mirroredPart();
            const bool bright = s.width < .25 && max(gloss.x,max(gloss.y,gloss.z)) > 1.0;
            InterlockedOr(v[base10+9u+i], (sh*w>1.0 && (1.0-sh)*w>1.0 ? 1u : 0u) |
               (angular<.02 ? 2u : 4u) | (bright ? 8u : 0u));
        }
        if (thing < 65536u && w > 1.0) {
            uint b = 480u*4000u + 3u*(8u*thing+i);
            InterlockedAdd(v[b],1u);
            InterlockedMax(v[b+1u], uint(65535.0 * saturate(sh - 1.0/w)+.5));
            InterlockedMax(v[b+2u], uint(65535.0 * saturate(1.0-sh - 1.0/w)+.5));
        }
    }
#ifdef VIEW_AROUND
    if (sky && uint64_t(lit->around.rest) != 0u) {
        const Round r = arriving.around(lit,s.normal.z);
        const float3 whole = openSky(s.normal.z);
        const float3 part = r.part.xyz / max(whole,1e-6);
        const float3 a = abs(lobe.matte*gain*open);
        const float3 weights[3] = {ambient->overhead.rgb,ambient->horizon.rgb,ambient->ground.rgb};
        for (uint i = 0; i < 3; ++i) {
            const float3 g = a * weights[i] * whole[i];
            constrain10(v,id,8u+i,part[i],1.0/max(.0001,max(g.x,max(g.y,g.z))));
        }
        const float3 g = gain*open*evenLight(s,lobe,1.0).diffuse*filled(ambient,allArrives(s.normal.z),s.position,s.normal,s.diffuse);
        constrain10(v,id,11u,r.part.w,1.0/max(.0001,max(g.x,max(g.y,g.z))));
    }
#endif
}
float4 surfaceLight(Lit*"""),
     ("    return float4(roundHalf3(litLight(lit, s,", "    float3 total10 = litLight(lit, s,"),
     ("open, drawOf(SHADED, f.triangle), arriving)), 1.0);", """open, drawOf(SHADED, f.triangle), arriving);
    measure10(lit,f,p,total10,s,arriving,open);
    return float4(roundHalf3(total10),1.0);"""))
edit("cpp/render/sky/tests/film_main.cpp",
     ('#include "world.h"', '#include "world.h"\n#include "../../../../perf/tools/fine/read.h"'),
     ('      if (!pictures.empty()) {', '''      if (std::getenv("PLD_FINE")) fine::report(all[k]);
      if (!pictures.empty()) {'''))
edit("shaders/shadows/from_first.slang",
     ("    ShadowFrame* f = gFrom.frame;", """    ShadowFrame* f = gFrom.frame;
    if (at == 0u) fineAdd(fineLamp(f), id.xy, 55u);"""))
