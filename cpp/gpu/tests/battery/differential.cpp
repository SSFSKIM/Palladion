// The differential generator's graphs, their recording and their packs (differential.h): seeded random pass graphs
// over a vocabulary that covers every stage as writer and as reader (compute, vertex, fragment, colour and depth
// targets, copy, fill, indirect arguments), with work that runs, runs nothing or does not exist (a zero-count dispatch,
// a draw with no fragments, an indirect draw of no vertices), cut into lists and segments at random.
#include "battery.h"

#include "differential.h"

#include <algorithm>
#include <cstdlib>
#include <deque>
#include <random>

namespace palladion::gpu::battery {

namespace shaders = palladion::gpu::battery;

bool vertexStores(Device& d) {
    if (d.facts().backend == Backend::Metal) return true;
    return testkit::manifest(d).find("\"vertexPipelineStoresAndAtomics\":true") != std::string::npos;
}

namespace {
TextureDesc productTexture(uint32_t width) {
    TextureDesc t;
    t.format = Format::R32Uint, t.width = width, t.height = width, t.usage = kTexSampled | kTexStorage | kTexCopySrc;
    return t;
}
}  // namespace

std::vector<ComponentDesc> componentsOf(const GenProduct& p, uint32_t width) {
    std::vector<ComponentDesc> out;
    for (size_t c = 0; c < p.kinds.size(); ++c) {
        ComponentDesc d;
        d.kind = p.kinds[c];
        if (d.kind == SlotKind::Bytes) d.bytes = uint64_t(width) * width * 4;
        else d.texture = productTexture(width);
        d.label = "component " + std::to_string(c);
        out.push_back(d);
    }
    return out;
}

std::vector<GenProduct> generateProducts(uint32_t seed) {
    std::mt19937 rng(seed * 40503u + 11u);
    std::vector<GenProduct> out(1 + rng() % 2);
    for (GenProduct& p : out)
        for (uint32_t c = 0, k = 1 + rng() % 2; c < k; ++c) {
            p.kinds.push_back(rng() % 10 < 7 ? SlotKind::Bytes : SlotKind::Texture);
            p.salts.push_back(rng() & 0xFFFF);
        }
    return out;
}

namespace {
// The product slots of a graph being built: declared after its own slots, live from its start.
struct ProductSlots {
    std::vector<uint32_t> slots;
    std::vector<std::pair<uint32_t, uint32_t>> of;  // per slot of `slots`: (product, component)
};
ProductSlots declareProducts(Builder& b, const std::vector<GenProduct>& products, bool produced, uint32_t width) {
    ProductSlots ps;
    for (uint32_t p = 0; p < products.size(); ++p)
        for (uint32_t c = 0; c < products[p].kinds.size(); ++c) {
            SlotDecl sd;
            sd.own = Ownership::SharedDerived, sd.produced = produced, sd.kind = products[p].kinds[c];
            if (sd.kind == SlotKind::Bytes) sd.bytes = uint64_t(width) * width * 4;
            else sd.texture = productTexture(width);
            ps.slots.push_back(b.add(sd));
            ps.of.push_back({p, c});
        }
    return ps;
}
// One compute pass per component, writing it whole from its salt (what every producer of the product writes).
void producerOps(GenGraph& G, const std::vector<GenProduct>& products, const ProductSlots& ps) {
    for (size_t i = 0; i < ps.slots.size(); ++i) {
        const auto [p, c] = ps.of[i];
        Op op;
        op.kind = Op::Compute;
        if (products[p].kinds[c] == SlotKind::Bytes) op.dst = ps.slots[i];
        else op.texOut = ps.slots[i];
        op.salt = products[p].salts[c], op.iters = 2;
        G.ops.push_back(op);
    }
}
}  // namespace

GenGraph generate(uint32_t seed, const GenOptions& o) {
    std::mt19937 rng(seed * 2654435761u + 17u);
    auto pick = [&](uint32_t n) { return uint32_t(rng() % n); };
    auto chance = [&](uint32_t percent) { return pick(100) < percent; };
    GenGraph G;
    G.width = o.width;
    const uint32_t n = o.width * o.width;
    Builder& b = G.b;
    std::vector<uint32_t> bytes, textures;
    for (uint32_t i = 0, k = 2 + pick(4); i < k; ++i) bytes.push_back(b.scratch(n * 4));
    for (uint32_t i = 0, k = 1 + pick(2); i < k; ++i)
        textures.push_back(b.texture(kTexSampled | kTexStorage | kTexColorTarget | kTexCopySrc | kTexCopyDst,
                                     Format::R32Uint, o.width, o.width));
    const uint32_t depth = b.texture(kTexDepthTarget | kTexCopySrc, Format::Depth32Float, o.width, o.width);
    const uint32_t streamArgs = b.stream(64);
    // What passes may read: the graph's own slots and the products' (which no pass but their producer's writes). With
    // no product these are the graph's own, and the seed's graph is what it was before products existed.
    const ProductSlots ps = declareProducts(b, o.products, o.produceHere, o.width);
    std::vector<uint32_t> readBytes = bytes, readTextures = textures;
    for (size_t i = 0; i < ps.slots.size(); ++i)
        (o.products[ps.of[i].first].kinds[ps.of[i].second] == SlotKind::Bytes ? readBytes : readTextures).push_back(ps.slots[i]);
    std::vector<bool> live(b.g.slots.size(), false);
    for (uint32_t s : ps.slots) live[s] = true;
    if (o.produceHere) producerOps(G, o.products, ps);
    auto liveOf = [&](const std::vector<uint32_t>& from, uint32_t except = ~0u, uint32_t except2 = ~0u) {
        std::vector<uint32_t> c;
        for (uint32_t s : from)
            if (live[s] && s != except && s != except2) c.push_back(s);
        return c.empty() ? ~0u : c[pick(uint32_t(c.size()))];
    };
    const uint32_t passes = 4 + pick(o.maxPasses - 3);
    for (uint32_t step = 0; step < passes; ++step) {
        Op op;
        op.salt = rng() & 0xFFFF;
        op.iters = pick(o.maxIters + 1);
        const uint32_t kind = pick(100);
        if (kind < 35) {  // compute
            op.kind = Op::Compute;
            const bool toTexture = chance(25);
            if (toTexture) {
                op.texOut = textures[pick(uint32_t(textures.size()))];
            } else {
                op.dst = bytes[pick(uint32_t(bytes.size()))];
            }
            const uint32_t target = toTexture ? op.texOut : op.dst;
            op.src0 = chance(70) ? liveOf(readBytes, target) : ~0u;
            op.src1 = chance(40) ? liveOf(readBytes, target, op.src0) : ~0u;
            op.texIn = chance(30) ? liveOf(readTextures, target) : ~0u;
            // An indirect dispatch: its groups from a kernel's arguments (not on a mutated Apple device) or the CPU's.
            if (chance(25)) {
                if (o.gpuArgs && chance(60)) {
                    Op a;
                    a.kind = Op::Args;
                    a.dst = bytes[pick(uint32_t(bytes.size()))];
                    if (a.dst != target && a.dst != op.src0 && a.dst != op.src1) {
                        a.salt = rng() & 0xFFFF;
                        G.ops.push_back(a);
                        live[a.dst] = true;
                        op.args = a.dst;
                    }
                } else {
                    op.args = streamArgs;
                }
            }
            // Work that runs nothing: a zero-count dispatch, only over what is whole already.
            if (op.args == ~0u && live[target] && chance(10)) op.zero = true;
            live[target] = true;
        } else if (kind < 60) {  // render
            op.kind = Op::Render;
            op.color = textures[pick(uint32_t(textures.size()))];
            op.loadColor = live[op.color] && chance(40);
            if (chance(50)) {
                op.depth = depth;
                op.loadDepth = live[depth] && chance(50);
            }
            op.src0 = chance(50) ? liveOf(readBytes) : ~0u;  // read at the vertex stage
            op.src1 = chance(50) ? liveOf(readBytes, op.src0) : ~0u;  // read at the fragment stage
            op.texIn = chance(30) ? liveOf(readTextures, op.color) : ~0u;
            if (chance(15)) op.degenerate = true;
            if (chance(25)) {
                if (o.gpuArgs && chance(60)) {
                    Op a;
                    a.kind = Op::Args;
                    a.dst = bytes[pick(uint32_t(bytes.size()))];
                    if (a.dst != op.src0 && a.dst != op.src1) {
                        a.salt = rng() & 0xFFFF;
                        a.noVertices = chance(20);
                        G.ops.push_back(a);
                        live[a.dst] = true;
                        op.args = a.dst;
                        op.noVertices = a.noVertices;
                    }
                } else {
                    op.args = streamArgs;
                }
            }
            const uint32_t w = bytes[pick(uint32_t(bytes.size()))];
            const bool free = w != op.src0 && w != op.src1 && w != op.args;
            // A fragment-stage write is partial where fragments fail (a degenerate draw, none, the depth test), so only
            // over a slot already whole: what it leaves is the graph's own earlier bytes.
            if (free && chance(35) && live[w]) {
                op.dst = w, op.fragmentWrite = true;
            } else if (free && o.vertexWrites && live[w] && chance(30)) {
                op.dst = w, op.vertexWrite = true;
            }
            if (op.dst != ~0u && op.fragmentWrite) live[op.dst] = true;
            live[op.color] = true;
            if (op.depth != ~0u) live[op.depth] = true;
        } else if (kind < 82) {  // copy
            op.kind = Op::Copy;
            const uint32_t form = pick(3);
            if (form == 0) {
                op.src0 = liveOf(readBytes);
                op.dst = bytes[pick(uint32_t(bytes.size()))];
                if (op.src0 == ~0u || op.src0 == op.dst) continue;
            } else if (form == 1) {
                op.src0 = liveOf(readTextures);
                op.dst = bytes[pick(uint32_t(bytes.size()))];
                if (op.src0 == ~0u) continue;
            } else {
                op.src0 = liveOf(readBytes);
                op.dst = textures[pick(uint32_t(textures.size()))];
                if (op.src0 == ~0u) continue;
            }
            live[op.dst] = true;
        } else {  // fill
            op.kind = Op::Fill;
            op.dst = bytes[pick(uint32_t(bytes.size()))];
            live[op.dst] = true;
        }
        G.ops.push_back(op);
    }
    // Every step can find nothing live to use (gpu-fuzz's window meets three such graphs), and a graph of no pass is
    // refused at record: such a graph gets one fill, which draws nothing, so every graph that had a pass is unchanged.
    if (G.ops.empty()) {
        Op f;
        f.kind = Op::Fill;
        f.dst = bytes[0];
        live[f.dst] = true;
        G.ops.push_back(f);
    }
    // The captures: every slot written, copied to a Readback slot of its own.
    for (uint32_t s = 0; s < live.size(); ++s) {
        if (!live[s]) continue;
        Op c;
        c.kind = Op::Copy;
        c.src0 = s;
        c.dst = b.readback(n * 4);
        c.capture = true;
        G.ops.push_back(c);
        G.captures.push_back(c.dst);
    }
    // The passes, from the ops.
    for (Op& op : G.ops) {
        switch (op.kind) {
            case Op::Args: op.pass = b.compute({{op.dst, W, kStageCompute}}); break;
            case Op::Fill: op.pass = b.fill(op.dst); break;
            case Op::Copy: op.pass = b.copy(op.src0, op.dst); break;
            case Op::Compute: {
                std::vector<U> u;
                const uint32_t target = op.dst != ~0u ? op.dst : op.texOut;
                u.push_back({target, W, kStageCompute});
                if (op.src0 != ~0u) u.push_back({op.src0, R, kStageCompute});
                if (op.src1 != ~0u) u.push_back({op.src1, R, kStageCompute});
                if (op.texIn != ~0u) u.push_back({op.texIn, R, kStageCompute});
                if (op.args != ~0u) u.push_back({op.args, R, kStageIndirect});
                op.pass = G.add(PassKind::Compute, u);
                break;
            }
            case Op::Render: {
                std::vector<U> u;
                u.push_back({op.color, op.loadColor ? RW : W, kStageColorTarget});
                if (op.depth != ~0u) u.push_back({op.depth, op.loadDepth ? RW : W, kStageDepthTarget});
                if (op.src0 != ~0u) u.push_back({op.src0, R, kStageVertex});
                if (op.src1 != ~0u) u.push_back({op.src1, R, kStageFragment});
                if (op.texIn != ~0u) u.push_back({op.texIn, R, kStageFragment});
                if (op.args != ~0u) u.push_back({op.args, R, kStageIndirect});
                if (op.dst != ~0u) u.push_back({op.dst, op.vertexWrite ? RW : W, op.vertexWrite ? kStageVertex : kStageFragment});
                op.pass = G.add(PassKind::Render, u);
                break;
            }
        }
    }
    // Indexed draws, from a generator of their own: the rest of the graph is drawn as before.
    if (o.indexedPercent) {
        std::mt19937 irng(seed * 2246822519u + 101u);
        for (Op& op : G.ops)
            if (op.kind == Op::Render && op.args == ~0u && irng() % 100 < o.indexedPercent) {
                op.indexed = true;
                op.indexTriple = irng() % kIndexTriples;
                b.g.passes[op.pass].flags |= kPassIndexPinned;
            }
    }
    // Cuts: lists at random, then segments at random.
    const uint32_t nPasses = uint32_t(b.g.passes.size());
    std::vector<uint32_t> listStarts{0};
    for (uint32_t p = 1; p < nPasses; ++p)
        if (chance(25) && !o.oneList) listStarts.push_back(p);  // drawn either way: the same passes for a seed
    for (size_t i = 0; i < listStarts.size(); ++i) {
        const uint32_t end = i + 1 < listStarts.size() ? listStarts[i + 1] : nPasses;
        b.g.lists.push_back({listStarts[i], end - listStarts[i]});
    }
    const uint32_t nLists = uint32_t(b.g.lists.size());
    std::vector<uint32_t> segStarts{0};
    for (uint32_t l = 1; l < nLists; ++l)
        if (chance(30)) segStarts.push_back(l);
    for (size_t i = 0; i < segStarts.size(); ++i) {
        const uint32_t end = i + 1 < segStarts.size() ? segStarts[i + 1] : nLists;
        b.g.segments.push_back({segStarts[i], end - segStarts[i]});
    }
    // Slots no pass uses are dropped (NX4 rule 5: every slot that is not both carried and kept has a use), and every
    // index renumbered.
    std::vector<uint32_t> remap(b.g.slots.size(), ~0u);
    PassGraph out = b.g;
    out.slots.clear();
    for (uint32_t s = 0; s < b.g.slots.size(); ++s) {
        bool used = false;
        for (const UseDecl& u : b.g.uses) used |= u.slot == s;
        if (!used) continue;
        remap[s] = uint32_t(out.slots.size());
        out.slots.push_back(b.g.slots[s]);
    }
    for (UseDecl& u : out.uses) u.slot = remap[u.slot];
    auto re = [&](uint32_t& x) {
        if (x != ~0u) x = remap[x];
    };
    for (Op& op : G.ops) {
        re(op.dst), re(op.src0), re(op.src1), re(op.texIn), re(op.texOut), re(op.args), re(op.color), re(op.depth);
    }
    for (uint32_t& c : G.captures) re(c);
    G.g = out;
    G.n = n;
    G.streamArgs = remap[streamArgs];
    G.depthSlot = remap[depth];
    G.productOf.assign(out.slots.size(), {~0u, ~0u});
    for (size_t i = 0; i < ps.slots.size(); ++i)
        if (remap[ps.slots[i]] != ~0u) G.productOf[remap[ps.slots[i]]] = ps.of[i];
    return G;
}

bool hasIndexed(const GenGraph& G) {
    return std::any_of(G.ops.begin(), G.ops.end(), [](const Op& op) { return op.indexed; });
}

std::shared_ptr<ResidentRange> uploadIndexRange(Device& d, uint32_t salt) {
    constexpr uint32_t triples = kIndexTriples * kIndexSalts;
    auto range = d.allocate(d.residentBudget(), triples * 12, "differential indices", {}, ResidentUsage::Index);
    auto st = d.stage(range);
    if (st->bytes().size() != triples * 12) {
        ADD_FAILURE() << "the index range's staging was refused: " << range->refusal();
        return nullptr;
    }
    for (uint32_t t = 0; t < triples; ++t) {
        const bool valid = t % kIndexSalts == salt % kIndexSalts;
        const uint32_t w[3] = {valid ? 0u : 0x7FFFFFF0u, valid ? 1u : 0x7FFFFFF1u, valid ? 2u : 0x7FFFFFF2u};
        std::memcpy(st->bytes().data() + t * 12, w, 12);
    }
    if (!st->commit()) {
        ADD_FAILURE() << "the index range's copy was not committed";
        return nullptr;
    }
    return range;
}

GenGraph generateProducer(const std::vector<GenProduct>& products, uint32_t width) {
    GenGraph G;
    G.width = width, G.n = width * width;
    const ProductSlots ps = declareProducts(G.b, products, true, width);
    producerOps(G, products, ps);
    for (Op& op : G.ops) op.pass = G.add(PassKind::Compute, {{op.dst != ~0u ? op.dst : op.texOut, W, kStageCompute}});
    G.b.g.lists.push_back({0, uint32_t(G.b.g.passes.size())});
    G.b.g.segments.push_back({0, 1});
    G.g = G.b.g;
    G.streamArgs = G.depthSlot = ~0u;
    G.productOf.assign(G.g.slots.size(), {~0u, ~0u});
    for (size_t i = 0; i < ps.slots.size(); ++i) G.productOf[ps.slots[i]] = ps.of[i];
    return G;
}

void cutIntoGraphs(GenGraph& G, uint32_t seed) {
    G.parts.clear();
    const PassGraph& g = G.g;
    const uint32_t nSegs = uint32_t(g.segments.size());
    auto segOfPass = [&](uint32_t p) {
        for (uint32_t s = 0; s < nSegs; ++s) {
            const SegmentDecl& sd = g.segments[s];
            const ListDecl& last = g.lists[sd.firstList + sd.listCount - 1];
            if (p < last.firstPass + last.passCount) return s;
        }
        return nSegs - 1;
    };
    // A product is produced by one recording: no cut before the segment holding the last write of a produced slot.
    uint32_t firstCut = 1;
    for (uint32_t p = 0; p < g.passes.size(); ++p)
        for (uint32_t u = g.passes[p].firstUse; u < g.passes[p].firstUse + g.passes[p].useCount; ++u)
            if (g.slots[g.uses[u].slot].produced && g.uses[u].access != Access::Read)
                firstCut = std::max(firstCut, segOfPass(p) + 1);
    std::vector<uint32_t> cuts;
    std::mt19937 rng(seed * 2246822519u + 3u);
    for (uint32_t s = firstCut; s < nSegs; ++s)
        if (rng() % 100 < 60 && cuts.size() < 3) cuts.push_back(s);
    if (cuts.empty()) return;
    std::vector<uint32_t> starts{0};
    starts.insert(starts.end(), cuts.begin(), cuts.end());
    const uint32_t nParts = uint32_t(starts.size());
    // Which parts use each slot, and which write it.
    std::vector<uint32_t> partOfPass(g.passes.size());
    for (uint32_t p = 0; p < g.passes.size(); ++p) {
        const uint32_t s = segOfPass(p);
        partOfPass[p] = uint32_t(std::upper_bound(starts.begin(), starts.end(), s) - starts.begin()) - 1;
    }
    const uint32_t nSlots = uint32_t(g.slots.size());
    std::vector<std::vector<char>> used(nParts, std::vector<char>(nSlots, 0)), writes(nParts, std::vector<char>(nSlots, 0));
    for (uint32_t p = 0; p < g.passes.size(); ++p)
        for (uint32_t u = g.passes[p].firstUse; u < g.passes[p].firstUse + g.passes[p].useCount; ++u) {
            used[partOfPass[p]][g.uses[u].slot] = 1;
            if (g.uses[u].access != Access::Read) writes[partOfPass[p]][g.uses[u].slot] = 1;
        }
    std::vector<int> first(nSlots, -1), last(nSlots, -1);
    for (uint32_t k = 0; k < nParts; ++k)
        for (uint32_t s = 0; s < nSlots; ++s)
            if (used[k][s]) {
                if (first[s] < 0) first[s] = int(k);
                last[s] = int(k);
            }
    for (uint32_t k = 0; k < nParts; ++k) {
        GenPart part;
        part.slotOf.assign(nSlots, ~0u);
        for (uint32_t s = 0; s < nSlots; ++s) {
            SlotDecl sd = g.slots[s];
            const bool frame = sd.own == Ownership::FrameLocal && !(sd.kind == SlotKind::Bytes && sd.memory == Memory::Stream);
            bool in = used[k][s];
            if (frame) {
                in = first[s] >= 0 && first[s] <= int(k) && int(k) <= last[s];
                sd.carried = int(k) > first[s];
                sd.kept = int(k) < last[s];
            } else if (sd.own == Ownership::SharedDerived) {
                sd.produced = sd.produced && writes[k][s];
            }
            if (!in) continue;
            part.slotOf[s] = uint32_t(part.g.slots.size());
            part.wholeOf.push_back(s);
            part.g.slots.push_back(sd);
        }
        const uint32_t s0 = starts[k], s1 = k + 1 < nParts ? starts[k + 1] : nSegs;
        const uint32_t l0 = g.segments[s0].firstList, l1 = g.segments[s1 - 1].firstList + g.segments[s1 - 1].listCount;
        const uint32_t p0 = g.lists[l0].firstPass, p1 = g.lists[l1 - 1].firstPass + g.lists[l1 - 1].passCount;
        part.firstPass = p0;
        for (uint32_t p = p0; p < p1; ++p) {
            PassDecl pd = g.passes[p];
            const uint32_t firstUse = uint32_t(part.g.uses.size());
            for (uint32_t u = pd.firstUse; u < pd.firstUse + pd.useCount; ++u) {
                UseDecl ud = g.uses[u];
                ud.slot = part.slotOf[ud.slot];
                part.g.uses.push_back(ud);
            }
            pd.firstUse = firstUse;
            part.g.passes.push_back(pd);
        }
        for (uint32_t l = l0; l < l1; ++l) part.g.lists.push_back({g.lists[l].firstPass - p0, g.lists[l].passCount});
        for (uint32_t sg = s0; sg < s1; ++sg)
            part.g.segments.push_back({g.segments[sg].firstList - l0, g.segments[sg].listCount});
        G.parts.push_back(std::move(part));
    }
}

uint32_t GenGraph::add(PassKind k, const std::vector<U>& uses) {
    PassDecl p;
    p.kind = k, p.firstUse = uint32_t(b.g.uses.size()), p.useCount = uint32_t(uses.size());
    for (const U& u : uses) b.g.uses.push_back({u.slot, u.access, u.stages});
    b.g.passes.push_back(p);
    return uint32_t(b.g.passes.size() - 1);
}

GenPipelines::GenPipelines(Device& d) {
    Kernels k(d);
    mix = k.compute(shaders::differential(), "csMix");
    args = k.compute(shaders::differential(), "csArgs");
    draw = k.render(shaders::differential(), "vsDiff", "fsDiff", Format::R32Uint);
    drawDepthWrite = k.render(shaders::differential(), "vsDiff", "fsDiff", Format::R32Uint, Format::Depth32Float,
                              CompareOp::Always, true);
    drawDepthTest = k.render(shaders::differential(), "vsDiff", "fsDiff", Format::R32Uint, Format::Depth32Float,
                             CompareOp::Less, true);
}

bool recordOp(const GenGraph& G, const GenPipelines& P, List& l, uint32_t pass) {
    return recordOpIn(G, nullptr, P, l, pass);
}

bool recordOpIn(const GenGraph& G, const GenPart* part, const GenPipelines& P, List& l, uint32_t pass,
                const GenIndex* index) {
    const uint32_t whole = part ? part->firstPass + pass : pass;
    const Op* found = nullptr;
    for (const Op& op : G.ops)
        if (op.pass == whole) found = &op;
    if (!found) return false;
    const Op& op = *found;
    const PassGraph& g = part ? part->g : G.g;
    auto use = [&](uint32_t slot) { return useOf(g, pass, part ? part->slotOf[slot] : slot); };
    switch (op.kind) {
        case Op::Fill: return l.fill(pass, 0, G.n * 4, op.salt * 0x10001u);
        case Op::Copy: return l.copy(pass, 0, 0, G.g.slots[op.src0].kind == SlotKind::Bytes &&
                                                         G.g.slots[op.dst].kind == SlotKind::Bytes
                                                     ? G.n * 4
                                                     : 0);
        case Op::Args: {
            PassEncoder* e = l.compute(pass);
            if (!e) return false;
            DiffPush a;
            a.dst = e->address(0), a.n = G.n, a.width = G.width, a.salt = op.salt;
            a.flags = op.noVertices ? kNoVertices : 0;
            e->dispatch(P.args.get(), &a, sizeof a, (G.n + 63) / 64);
            e->end();
            return true;
        }
        case Op::Compute: {
            PassEncoder* e = l.compute(pass);
            if (!e) return false;
            DiffPush p;
            p.n = G.n, p.width = G.width, p.salt = op.salt, p.iters = op.iters;
            if (op.dst != ~0u) p.dst = e->address(use(op.dst)), p.flags |= kWriteDst;
            if (op.texOut != ~0u) p.texOut = e->handle(use(op.texOut)), p.flags |= kWriteTex;
            if (op.src0 != ~0u) p.src0 = e->address(use(op.src0)), p.flags |= kReadSrc0;
            if (op.src1 != ~0u) p.src1 = e->address(use(op.src1)), p.flags |= kReadSrc1;
            if (op.texIn != ~0u) p.texIn = e->handle(use(op.texIn)), p.flags |= kReadTex;
            if (op.args != ~0u) e->dispatchIndirect(P.mix.get(), &p, sizeof p, use(op.args), 0);
            else e->dispatch(P.mix.get(), &p, sizeof p, op.zero ? 0 : (G.n + 63) / 64);
            e->end();
            return true;
        }
        case Op::Render: {
            std::vector<Attachment> atts;
            Attachment c;
            c.use = use(op.color), c.load = op.loadColor;
            c.clear[0] = float(op.salt & 0xFF);
            atts.push_back(c);
            if (op.depth != ~0u) {
                Attachment dd;
                dd.use = use(op.depth), dd.load = op.loadDepth, dd.clearDepth = 1.0f;
                atts.push_back(dd);
            }
            PassEncoder* e = l.render(pass, atts);
            if (!e) return false;
            DiffPush p;
            p.n = G.n, p.width = G.width, p.salt = op.salt, p.iters = op.iters;
            p.depth = 1 + (op.salt % 254);
            if (op.src0 != ~0u) p.src0 = e->address(use(op.src0)), p.flags |= kReadSrc0;
            if (op.src1 != ~0u) p.src1 = e->address(use(op.src1)), p.flags |= kReadSrc1;
            if (op.texIn != ~0u) p.texIn = e->handle(use(op.texIn)), p.flags |= kReadTex;
            if (op.dst != ~0u) {
                p.dst = e->address(use(op.dst));
                p.flags |= op.vertexWrite ? kVertexWrite : kFragmentWrite;
            }
            if (op.degenerate) p.flags |= kDegenerate;
            const Pipeline* pipe = op.depth == ~0u ? P.draw.get() : op.loadDepth ? P.drawDepthTest.get() : P.drawDepthWrite.get();
            if (op.args != ~0u) {
                e->drawIndirect(const_cast<Pipeline*>(pipe), &p, sizeof p, use(op.args), 16);
            } else if (op.indexed && index) {
                const uint64_t offset = uint64_t(op.indexTriple * kIndexSalts + index->salt % kIndexSalts) * 12;
                e->drawIndexed(const_cast<Pipeline*>(pipe), &p, sizeof p, IndexSource::pinned(index->pin, offset), 3);
            } else {
                e->draw(const_cast<Pipeline*>(pipe), &p, sizeof p, 3);
            }
            e->end();
            return true;
        }
    }
    return false;
}

void writeStreamArgs(const GenGraph& G, Frame& f) {
    if (G.streamArgs == ~0u) return;
    auto s = f.stream(G.g.slots[G.streamArgs].key, 64).bytes;
    const uint32_t a[8] = {(G.n + 63) / 64, 1, 1, 0, 3, 1, 0, 0};
    std::memcpy(s.data(), a, sizeof a);
}

std::vector<Captures> runPacks(Device& d, const std::vector<GenGraph>& graphs, const PackOptions& o) {
    std::vector<Unit> units;
    for (const GenGraph& G : graphs) units.push_back({&G, {}});
    return runUnits(d, units, o);
}

std::vector<std::shared_ptr<Product>> makeProducts(Device& d, const std::vector<GenProduct>& products, uint32_t width) {
    std::vector<std::shared_ptr<Product>> out;
    for (size_t i = 0; i < products.size(); ++i)
        out.push_back(d.product(d.derivedBudget(), componentsOf(products[i], width), "generated product " + std::to_string(i)));
    return out;
}

std::vector<Captures> runUnits(Device& d, const std::vector<Unit>& units, const PackOptions& o) {
    GenPipelines P(d);
    std::mt19937 rng(o.packSeed);
    auto partsOf = [](const GenGraph& G) { return G.parts.empty() ? size_t(1) : G.parts.size(); };
    auto graphOf = [](const GenGraph& G, size_t k) -> const PassGraph& { return G.parts.empty() ? G.g : G.parts[k].g; };
    auto partPtr = [](const GenGraph& G, size_t k) -> const GenPart* { return G.parts.empty() ? nullptr : &G.parts[k]; };
    struct Live {
        std::shared_ptr<Frame> frame;
        std::vector<std::shared_ptr<Recording>> recs;       // per part, once recorded
        std::vector<std::shared_ptr<Captured>> caps;        // per part
        std::vector<std::vector<uint32_t>> capSlots;        // per part: the whole graph's capture slots in it
        std::vector<std::pair<uint32_t, uint32_t>> segs;    // (part, segment of the part), in submission order
        size_t next = 0;
        std::shared_ptr<ResidentRange> indexRange;  // its pack's, when its graph draws indexed
        uint32_t indexSalt = 0;
        std::vector<GenIndex> index;  // per part: the range as that part's recording pinned it
        bool shares = true, whole = false;  // the queue's memory (differential.h)
    };
    auto shaped = [&](const Live& L, const PassGraph& g) {
        PassGraph x = g;
        x.pieces = !L.whole;
        return x;
    };
    std::vector<Live> live(units.size());
    // Records part k of unit i on its frame, with its products bound and its captures copied in its hooks.
    auto recordPart = [&](size_t i, size_t k) -> bool {
        const GenGraph& G = *units[i].G;
        const PassGraph& g = graphOf(G, k);
        const GenPart* part = partPtr(G, k);
        Bindings b;
        b.slots.resize(g.slots.size());
        for (uint32_t s = 0; s < g.slots.size(); ++s) {
            const uint32_t w = part ? part->wholeOf[s] : s;
            const auto [prod, comp] = G.productOf.empty() ? std::pair<uint32_t, uint32_t>{~0u, ~0u} : G.productOf[w];
            if (prod == ~0u) continue;
            if (prod >= units[i].products.size() || !units[i].products[prod]) {
                ADD_FAILURE() << "unit " << i << " has no product " << prod;
                return false;
            }
            b.slots[s].product = units[i].products[prod], b.slots[s].component = comp;
        }
        auto r = d.record(live[i].frame, shaped(live[i], g), b);
        if (r->state() != RecordingState::Recording) {
            ADD_FAILURE() << "unit " << i << ", graph " << k << ": " << r->refusal();
            return false;
        }
        std::vector<uint32_t> local;
        for (uint32_t c : live[i].capSlots[k]) local.push_back(part ? part->slotOf[c] : c);
        live[i].caps[k] = Captured::on(r, local);
        live[i].recs[k] = r;
        if (live[i].indexRange) {
            const Pin pin = r->pin(live[i].indexRange);
            if (!pin.ok()) {
                ADD_FAILURE() << "unit " << i << ", graph " << k << ": the index range's pin: " << r->refusal();
                return false;
            }
            live[i].index[k] = {pin, live[i].indexSalt};
        }
        return true;
    };
    std::vector<std::shared_ptr<ResidentRange>> indexRanges;  // every pack's, held to the end
    uint32_t packs = 0;
    std::deque<Serial> inFlight;
    Serial lastSerial = 0;
    size_t next = 0;
    while (next < units.size()) {
        const size_t packSize = std::min<size_t>(1 + rng() % o.maxPack, units.size() - next);
        std::vector<size_t> pack;
        for (size_t i = 0; i < packSize; ++i) pack.push_back(next + i);
        next += packSize;
        // A pack whose graphs draw indexed uploads its index range now: the copy rides its first submission's head.
        const uint32_t salt = packs++ % kIndexSalts;
        std::shared_ptr<ResidentRange> packIndex;
        if (std::any_of(pack.begin(), pack.end(), [&](size_t i) { return hasIndexed(*units[i].G); })) {
            packIndex = uploadIndexRange(d, salt);
            if (!packIndex) return {};
            indexRanges.push_back(packIndex);
        }
        size_t steps = 0;
        for (size_t i : pack) {
            const GenGraph& G = *units[i].G;
            Live& L = live[i];
            const size_t nParts = partsOf(G);
            // The frame holds every graph's memory: a later graph is recorded while an earlier one's may still be in
            // flight.
            const uint32_t draw = mix(uint32_t(i), 0, o.packSeed, 0x51);
            L.shares = draw % 4 != 0, L.whole = draw >> 8 & 1;
            Reservation r;
            for (size_t k = 0; k < nParts; ++k) {
                Reservation n = d.need(shaped(L, graphOf(G, k)));
                if (!L.shares) n.scratch += n.queueScratch, n.textures += n.queueTextures, n.queueScratch = n.queueTextures = 0;
                r.also(n);
            }
            Admission a = d.admit(d.frameBudget(), r);
            if (!a.frame) {
                ADD_FAILURE() << "unit " << i << ": a frame of " << r.total() << " bytes was not admitted: " << a.what;
                return {};
            }
            L.frame = a.frame;
            writeStreamArgs(G, *L.frame);
            L.recs.resize(nParts), L.caps.resize(nParts), L.capSlots.resize(nParts), L.index.resize(nParts);
            if (hasIndexed(G)) L.indexRange = packIndex, L.indexSalt = salt;
            for (uint32_t c : G.captures)
                for (size_t k = 0; k < nParts; ++k)
                    if (!partPtr(G, k) || partPtr(G, k)->slotOf[c] != ~0u) {
                        L.capSlots[k].push_back(c);
                        break;
                    }
            for (size_t k = 0; k < nParts; ++k)
                for (uint32_t sg = 0; sg < (L.whole ? 1u : graphOf(G, k).segments.size()); ++sg) L.segs.push_back({uint32_t(k), sg});
            steps = std::max(steps, L.segs.size());
        }
        if (!o.log.empty()) {
            std::printf("[gpu-battery] %s: the pack of seeds %u to %u, after submission %llu\n", o.log.c_str(),
                        o.firstSeed + uint32_t(pack.front()), o.firstSeed + uint32_t(pack.back()),
                        (unsigned long long)lastSerial);
            std::fflush(stdout);
        }
        for (size_t step = 0; step < steps; ++step) {
            // A unit's next graph is recorded when its first segment is due; then every list of this step's segment of
            // every unit of the pack, on threads of their own when asked.
            std::vector<std::function<bool()>> jobs;
            std::vector<SegmentRef> refs;
            for (size_t i : pack) {
                Live& L = live[i];
                if (L.next >= L.segs.size()) continue;
                const auto [k, sg] = L.segs[L.next++];
                if (!L.recs[k] && !recordPart(i, k)) return {};
                const GenGraph& G = *units[i].G;
                const PassGraph& g = graphOf(G, k);
                const GenPart* part = partPtr(G, k);
                Recording* rec = L.recs[k].get();
                const GenIndex* index = L.indexRange ? &L.index[k] : nullptr;
                const uint32_t last = L.whole ? uint32_t(g.segments.size()) - 1 : sg;
                for (uint32_t l = g.segments[sg].firstList; l < g.segments[last].firstList + g.segments[last].listCount; ++l)
                    jobs.push_back([&, i, rec, part, l, index] {
                        const PassGraph& gg = part ? part->g : units[i].G->g;
                        List* list = rec->list(l);
                        for (uint32_t p = gg.lists[l].firstPass; p < gg.lists[l].firstPass + gg.lists[l].passCount; ++p)
                            if (!recordOpIn(*units[i].G, part, P, *list, p, index)) return false;
                        return list->end();
                    });
                for (uint32_t x = sg; x <= last; ++x) refs.push_back({L.recs[k], x});
            }
            std::vector<char> ok(jobs.size(), 0);
            if (o.threads) {
                std::vector<std::thread> ts;
                for (size_t j = 0; j < jobs.size(); ++j) ts.emplace_back([&, j] { ok[j] = jobs[j](); });
                for (auto& t : ts) t.join();
            } else {
                for (size_t j = 0; j < jobs.size(); ++j) ok[j] = jobs[j]();
            }
            for (size_t j = 0; j < jobs.size(); ++j)
                if (!ok[j]) {
                    ADD_FAILURE() << "a pass was refused";
                    for (const SegmentRef& r : refs) ADD_FAILURE() << "  " << r.recording->refusal();
                    return {};
                }
            const Serial serial = d.submit(refs);
            if (!serial) {
                ADD_FAILURE() << "submit refused";
                for (const SegmentRef& r : refs)
                    if (!r.recording->refusal().empty()) ADD_FAILURE() << "  " << r.recording->refusal();
                return {};
            }
            inFlight.push_back(serial);
            lastSerial = serial;
            while (inFlight.size() > o.inFlight) {
                d.wait(inFlight.front());
                inFlight.pop_front();
            }
        }
    }
    while (!inFlight.empty()) {
        d.wait(inFlight.front());
        inFlight.pop_front();
    }
    std::vector<Captures> out(units.size());
    bool short_ = false;
    for (size_t i = 0; i < units.size(); ++i) {
        const GenGraph& G = *units[i].G;
        Live& L = live[i];
        std::vector<Captures> perPart(L.caps.size());
        for (size_t k = 0; k < L.caps.size(); ++k) perPart[k] = L.caps[k] ? L.caps[k]->get() : Captures{};
        for (uint32_t c : G.captures)
            for (size_t k = 0; k < L.capSlots.size(); ++k) {
                auto it = std::find(L.capSlots[k].begin(), L.capSlots[k].end(), c);
                if (it == L.capSlots[k].end()) continue;
                const size_t at = size_t(it - L.capSlots[k].begin());
                out[i].push_back(at < perPart[k].size() ? perPart[k][at] : std::vector<uint8_t>{});
            }
        // A capture never readable would make Derived equal Oracle vacuously: each must hold its slot's bytes.
        if (out[i].size() != G.captures.size()) {
            ADD_FAILURE() << "unit " << i << ": " << out[i].size() << " of " << G.captures.size() << " captures";
            short_ = true;
        }
        for (size_t c = 0; c < out[i].size() && c < G.captures.size(); ++c)
            if (out[i][c].size() != G.g.slots[G.captures[c]].bytes) {
                ADD_FAILURE() << "unit " << i << ", capture " << c << ": " << out[i][c].size() << " bytes, the slot has "
                              << G.g.slots[G.captures[c]].bytes;
                short_ = true;
            }
        L.frame->release();
    }
    if (short_) return {};  // as every other failure: callers stop at their size check
    return out;
}

ProductScenario productScenario(uint32_t seed, const GenOptions& base, uint32_t readers) {
    ProductScenario sc;
    sc.products = generateProducts(seed);
    for (uint32_t k = 0; k < readers; ++k)
        for (bool here : {true, false}) {
            GenOptions o = base;
            o.products = sc.products, o.produceHere = here;
            GenGraph G = generate(seed * 16 + k, o);
            if (k % 2 == 1) cutIntoGraphs(G, seed * 16 + k);
            (here ? sc.miss : sc.hit).push_back(std::move(G));
        }
    sc.producer = generateProducer(sc.products, base.width);
    return sc;
}

const char* producedName(Produced p) {
    switch (p) {
        case Produced::Here: return "produced in the reader's graph";
        case Produced::InFlight: return "produced in a submission still in flight";
        case Produced::Complete: return "complete";
    }
    return "?";
}

std::vector<Captures> runProductScenario(Device& d, const ProductScenario& sc, Produced when, const PackOptions& o) {
    std::vector<Unit> units;
    if (when == Produced::Here) {
        for (const GenGraph& G : sc.miss) units.push_back({&G, makeProducts(d, sc.products, G.width)});
        return runUnits(d, units, o);
    }
    const auto shared = makeProducts(d, sc.products, sc.producer.width);
    if (when == Produced::Complete) {
        runUnits(d, {{&sc.producer, shared}}, o);
        d.wait(d.mark());
        for (const auto& p : shared)
            if (p->state() != ProductState::Complete) ADD_FAILURE() << "product '" << p->label() << "' is not complete";
    } else {
        units.push_back({&sc.producer, shared});
    }
    for (const GenGraph& G : sc.hit) units.push_back({&G, shared});
    auto out = runUnits(d, units, o);
    if (when == Produced::InFlight && !out.empty()) out.erase(out.begin());  // the producer's: none
    return out;
}

uint32_t differingCaptures(const std::vector<testkit::Captures>& want, const std::vector<testkit::Captures>& got,
                           uint32_t& incomplete, std::vector<uint32_t>* which) {
    uint32_t differ = 0;
    incomplete = 0;
    for (size_t i = 0; i < want.size(); ++i) {
        bool complete = i < got.size() && got[i].size() == want[i].size();
        for (size_t k = 0; complete && k < want[i].size(); ++k) complete = got[i][k].size() == want[i][k].size();
        if (!complete) {
            ++incomplete;
        } else if (!testkit::difference(want[i], got[i]).empty()) {
            ++differ;
            if (which) which->push_back(uint32_t(i));
        }
    }
    return differ;
}

std::vector<GenGraph> seedGraphs(uint32_t seed, const GenOptions& o, uint32_t& dropped) {
    std::vector<GenGraph> graphs;
    for (uint32_t k = 0; k < 6; ++k) {
        GenGraph G = generate(seed * 8 + k, o);
        if (G.g.passes.empty()) {
            ++dropped;
            continue;
        }
        graphs.push_back(std::move(G));
    }
    return graphs;
}

std::vector<uint32_t> fixedSeeds() {
    std::vector<uint32_t> s;
    for (uint32_t i = 1; i <= 24; ++i) s.push_back(i);
    s.push_back(37);
    s.push_back(670);
    return s;
}

uint32_t envOr(const char* name, uint32_t fallback) {
    const char* v = std::getenv(name);
    return v && *v ? uint32_t(std::strtoul(v, nullptr, 10)) : fallback;
}

}  // namespace palladion::gpu::battery
