// The differential generator's graphs, their recording and their packs (differential.h): seeded random pass graphs
// over a vocabulary that covers every stage as writer and as reader (compute, vertex, fragment, colour and depth
// targets, copy, fill, indirect arguments), with work that runs, runs nothing or does not exist (a zero-count dispatch,
// a draw with no fragments, an indirect draw of no vertices), cut into lists and segments at random.
#include "battery.h"

#include "differential.h"

#include <cstdlib>
#include <deque>
#include <random>

namespace palladion::gpu::battery {

namespace shaders = palladion::gpu::battery;

bool vertexStores(Device& d) {
    if (d.facts().backend == Backend::Metal) return true;
    return testkit::manifest(d).find("\"vertexPipelineStoresAndAtomics\":true") != std::string::npos;
}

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
    std::vector<bool> live(b.g.slots.size(), false);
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
            op.src0 = chance(70) ? liveOf(bytes, target) : ~0u;
            op.src1 = chance(40) ? liveOf(bytes, target, op.src0) : ~0u;
            op.texIn = chance(30) ? liveOf(textures, target) : ~0u;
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
            op.src0 = chance(50) ? liveOf(bytes) : ~0u;  // read at the vertex stage
            op.src1 = chance(50) ? liveOf(bytes, op.src0) : ~0u;  // read at the fragment stage
            op.texIn = chance(30) ? liveOf(textures, op.color) : ~0u;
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
                op.src0 = liveOf(bytes);
                op.dst = bytes[pick(uint32_t(bytes.size()))];
                if (op.src0 == ~0u || op.src0 == op.dst) continue;
            } else if (form == 1) {
                op.src0 = liveOf(textures);
                op.dst = bytes[pick(uint32_t(bytes.size()))];
                if (op.src0 == ~0u) continue;
            } else {
                op.src0 = liveOf(bytes);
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
    return G;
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
    const Op* found = nullptr;
    for (const Op& op : G.ops)
        if (op.pass == pass) found = &op;
    if (!found) return false;
    const Op& op = *found;
    const PassGraph& g = G.g;
    auto use = [&](uint32_t slot) { return useOf(g, pass, slot); };
    switch (op.kind) {
        case Op::Fill: return l.fill(pass, 0, G.n * 4, op.salt * 0x10001u);
        case Op::Copy: return l.copy(pass, 0, 0, g.slots[op.src0].kind == SlotKind::Bytes &&
                                                         g.slots[op.dst].kind == SlotKind::Bytes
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
            if (op.args != ~0u) e->drawIndirect(const_cast<Pipeline*>(pipe), &p, sizeof p, use(op.args), 16);
            else e->draw(const_cast<Pipeline*>(pipe), &p, sizeof p, 3);
            e->end();
            return true;
        }
    }
    return false;
}

void writeStreamArgs(const GenGraph& G, Frame& f) {
    if (G.streamArgs == ~0u) return;
    auto s = f.stream(G.g.slots[G.streamArgs].key, 64);
    const uint32_t a[8] = {(G.n + 63) / 64, 1, 1, 0, 3, 1, 0, 0};
    std::memcpy(s.data(), a, sizeof a);
}

std::vector<Captures> runPacks(Device& d, const std::vector<GenGraph>& graphs, const PackOptions& o) {
    GenPipelines P(d);
    std::vector<Captures> out(graphs.size());
    std::mt19937 rng(o.packSeed);
    struct Live {
        std::shared_ptr<Frame> frame;
        std::shared_ptr<Recording> rec;
        std::shared_ptr<Captured> captured;  // its Readback slots, copied in its hooks
    };
    std::vector<Live> live(graphs.size());
    std::deque<Serial> inFlight;
    size_t next = 0;
    while (next < graphs.size()) {
        const size_t packSize = std::min<size_t>(1 + rng() % o.maxPack, graphs.size() - next);
        std::vector<size_t> pack;
        for (size_t i = 0; i < packSize; ++i) pack.push_back(next + i);
        next += packSize;
        uint32_t segments = 0;
        for (size_t i : pack) {
            const GenGraph& G = graphs[i];
            live[i].frame = testkit::admit(d, G.g);
            if (!live[i].frame) return {};
            writeStreamArgs(G, *live[i].frame);
            live[i].rec = d.record(live[i].frame, G.g);
            if (live[i].rec->state() != RecordingState::Recording) {
                ADD_FAILURE() << "seed graph " << i << ": " << live[i].rec->refusal();
                return {};
            }
            live[i].captured = Captured::on(live[i].rec, G.captures);
            segments = std::max(segments, uint32_t(G.g.segments.size()));
        }
        for (uint32_t s = 0; s < segments; ++s) {
            // Every list of this segment of every graph of the pack, on threads of their own when asked.
            std::vector<std::function<bool()>> jobs;
            for (size_t i : pack) {
                const GenGraph& G = graphs[i];
                if (s >= G.g.segments.size()) continue;
                const SegmentDecl& sd = G.g.segments[s];
                for (uint32_t l = sd.firstList; l < sd.firstList + sd.listCount; ++l)
                    jobs.push_back([&, i, l] {
                        const GenGraph& GG = graphs[i];
                        List* list = live[i].rec->list(l);
                        for (uint32_t p = GG.g.lists[l].firstPass; p < GG.g.lists[l].firstPass + GG.g.lists[l].passCount; ++p)
                            if (!recordOp(GG, P, *list, p)) return false;
                        return list->end();
                    });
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
                    for (size_t i : pack) ADD_FAILURE() << "  " << live[i].rec->refusal();
                    return {};
                }
            std::vector<SegmentRef> refs;
            for (size_t i : pack)
                if (s < graphs[i].g.segments.size()) refs.push_back({live[i].rec, s});
            const Serial serial = d.submit(refs);
            if (!serial) {
                ADD_FAILURE() << "submit refused";
                return {};
            }
            inFlight.push_back(serial);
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
    bool short_ = false;
    for (size_t i = 0; i < graphs.size(); ++i) {
        out[i] = live[i].captured->get();
        // A capture never readable would make Derived equal Oracle vacuously: each must hold its slot's bytes.
        for (size_t c = 0; c < out[i].size(); ++c)
            if (out[i][c].size() != graphs[i].g.slots[graphs[i].captures[c]].bytes) {
                ADD_FAILURE() << "graph " << i << ", capture " << c << ": " << out[i][c].size() << " bytes, the slot has "
                              << graphs[i].g.slots[graphs[i].captures[c]].bytes;
                short_ = true;
            }
        live[i].frame->release();
    }
    if (short_) return {};  // as every other failure: callers stop at their size check
    return out;
}

uint32_t differingCaptures(const std::vector<testkit::Captures>& want, const std::vector<testkit::Captures>& got,
                           uint32_t& incomplete) {
    uint32_t differ = 0;
    incomplete = 0;
    for (size_t i = 0; i < want.size(); ++i) {
        bool complete = i < got.size() && got[i].size() == want[i].size();
        for (size_t k = 0; complete && k < want[i].size(); ++k) complete = got[i][k].size() == want[i][k].size();
        if (!complete) ++incomplete;
        else differ += !testkit::difference(want[i], got[i]).empty();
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
