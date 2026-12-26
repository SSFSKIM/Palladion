// The rules of sync_model.h, each with its source. Vulkan: the Vulkan 1.4.363 specification, chapters
// synchronization.adoc ("sync"), cmdbuffers.adoc ("cmdbuffers") and devsandqueues.adoc ("devsandqueues"). Metal:
// MTL4CommandEncoder.h of the macOS 27 SDK ("header"). Ported from cpp/rhi/tests/sync_model.cpp, whose rules these are
// less the layout transitions (the layer has none).
//
// The model is a happens-before graph over the operations that ran and the synchronisation commands, built only from
// the rules below. An execution dependency chain exists only through an operation (sync, "synchronization-dependencies-
// chains": "an execution dependency chain exists if the intersection of ScopedOps2 in ExeDep_A and ScopedOps1 in
// ExeDep_B is not an empty set"), so no synchronisation command has an edge to another one. Every edge runs from an
// earlier node to a later one in program order, so the graph's closure is taken in one pass from the last node back.
//
// Queue-family ownership is not modelled: the layer creates every buffer a second queue writes with concurrent sharing
// (the plan's residue 14).
#include "sync_model.h"

#include <algorithm>
#include <cstdio>

namespace palladion::gpu::symcheck {
namespace {

struct Node {
    enum Kind : uint8_t { Operation, Sync, Signal, Wait, Host } kind = Operation;
    int event = 0, command = 0;
    int queue = 0;
    long pos = 0;     // Operation, Sync: its place in its queue's submission order
    int encoder = 0;  // Metal: the encoder it is in, numbered in program order
    Op op;
    Barrier barrier;
    uint32_t waitStages = 0;
    int waitFor = 0;
};

struct Graph {
    std::vector<Node> nodes;
    std::vector<std::vector<int>> next;
    size_t words = 0;
    std::vector<uint64_t> reach;  // reach[a * words + b / 64] bit b: a happens-before b
    void edge(int a, int b) { next[a].push_back(b); }
    bool before(int a, int b) const { return (reach[size_t(a) * words + size_t(b) / 64] >> (b % 64)) & 1; }
    bool direct(int a, int b) const { return std::find(next[a].begin(), next[a].end(), b) != next[a].end(); }
    void close() {
        const size_t n = nodes.size();
        words = (n + 63) / 64;
        reach.assign(n * words, 0);
        for (size_t a = n; a-- > 0;) {
            uint64_t* row = &reach[a * words];
            for (int b : next[a]) {
                row[size_t(b) / 64] |= uint64_t(1) << (b % 64);
                const uint64_t* other = &reach[size_t(b) * words];
                for (size_t w = 0; w < words; ++w) row[w] |= other[w];
            }
        }
    }
};

constexpr uint32_t kVkWrites = vk::ShaderStorageWrite | vk::ColorAttachmentWrite | vk::DepthStencilWrite | vk::TransferWrite |
                               vk::StructureWrite | vk::TransitionWrite;

// sync, "synchronization-pipeline-stages-order": the graphics primitive pipeline's stages "with the logical ordering of
// the stages matching the order specified here" (those the layer records). DRAW_INDIRECT precedes them in the list,
// and precedes COMPUTE_SHADER in the compute pipeline; it is left out of both orders here (stricter: a dependency must
// name it), and so is INDEX_INPUT, which follows DRAW_INDIRECT and precedes VERTEX_SHADER there. Copies and clears
// belong to no ordered pipeline.
constexpr uint32_t kGraphicsOrder[] = {vk::VertexShader, vk::EarlyFragmentTests, vk::FragmentShader,
                                       vk::LateFragmentTests, vk::ColorAttachmentOutput};
constexpr int kOrderLength = 5;
// sync, "synchronization-pipeline-stages-masks": a source stage mask's first scope "only includes execution of the
// pipeline stages specified in that mask and any logically earlier stages"; a destination's second scope, those "and
// any logically later stages". The access scopes stay on the stages "explicitly specified". Vulkan only.
uint32_t andEarlier(Api api, uint32_t mask) {
    if (api != Api::Vulkan) return mask;
    uint32_t out = mask;
    for (int i = 0; i < kOrderLength; ++i)
        if (mask & kGraphicsOrder[i])
            for (int j = 0; j < i; ++j) out |= kGraphicsOrder[j];
    return out;
}
uint32_t andLater(Api api, uint32_t mask) {
    if (api != Api::Vulkan) return mask;
    uint32_t out = mask;
    for (int i = 0; i < kOrderLength; ++i)
        if (mask & kGraphicsOrder[i])
            for (int j = i + 1; j < kOrderLength; ++j) out |= kGraphicsOrder[j];
    return out;
}

// ALL_COMMANDS holds every stage (sync, VkPipelineStageFlagBits2: "all operations performed by all commands supported on
// the queue it is used with"), MEMORY_READ and MEMORY_WRITE every read and every write access ("all read accesses",
// "all write accesses"; sync, VkAccessFlagBits2). The masks are widened so when read.
constexpr uint32_t kAllStages = vk::DrawIndirect | vk::VertexShader | vk::FragmentShader | vk::EarlyFragmentTests |
                                vk::LateFragmentTests | vk::ColorAttachmentOutput | vk::ComputeShader | vk::Copy |
                                vk::Clear | vk::IndexInput | vk::StructureBuild | vk::Transition | vk::AllCommands;
uint32_t stagesOf(Api api, uint32_t mask) { return api == Api::Vulkan && (mask & vk::AllCommands) ? kAllStages : mask; }
uint32_t accessOf(Api api, uint32_t mask) {
    if (api != Api::Vulkan) return mask;
    constexpr uint32_t reads = vk::IndirectCommandRead | vk::ShaderSampledRead | vk::ShaderStorageRead |
                               vk::ColorAttachmentRead | vk::DepthStencilRead | vk::TransferRead | vk::HostRead |
                               vk::IndexRead | vk::StructureRead;
    if (mask & vk::MemoryRead) mask |= reads;
    if (mask & vk::MemoryWrite) mask |= kVkWrites;
    return mask;
}

}  // namespace

std::vector<Violation> check(const Program& p) {
    Graph g;
    const Api api = p.api;
    std::vector<int> signalOf(p.events.size(), -1);
    long pos[4] = {0, 0, 0, 0};
    int encoder = 0;
    std::vector<int> barriers, hosts, waits, signals, hostReads;
    for (int e = 0; e < int(p.events.size()); ++e) {
        const Event& ev = p.events[e];
        if (ev.kind == Event::Observe) {
            Node h;
            h.kind = Node::Host, h.event = e;
            hosts.push_back(int(g.nodes.size()));
            g.nodes.push_back(h);
            // What the host reads after it: operations on no queue.
            for (int c = 0; c < int(ev.observe.reads.size()); ++c) {
                Node r;
                r.kind = Node::Operation, r.event = e, r.command = c, r.queue = -1;
                r.op.resource = ev.observe.reads[size_t(c)], r.op.stage = kHostStage, r.op.write = false;
                r.op.access = api == Api::Vulkan ? uint32_t(vk::HostRead) : 0;
                hostReads.push_back(int(g.nodes.size()));
                g.nodes.push_back(r);
            }
            continue;
        }
        const Submission& s = ev.submission;
        for (const Submission::Wait& w : s.waits) {
            Node wt;
            wt.kind = Node::Wait, wt.event = e, wt.queue = s.queue, wt.waitStages = stagesOf(api, w.stages);
            wt.waitFor = w.submission;
            waits.push_back(int(g.nodes.size()));
            g.nodes.push_back(wt);
        }
        for (int c = 0; c < int(s.commands.size()); ++c) {
            const Command& cmd = s.commands[c];
            if (cmd.kind == Command::BeginEncoder) {
                ++encoder;
                continue;
            }
            Node n;
            n.event = e, n.command = c, n.queue = s.queue, n.encoder = encoder, n.pos = ++pos[s.queue];
            if (cmd.kind == Command::Access) {
                n.kind = Node::Operation;
                n.op = cmd.op;
            } else {
                n.kind = Node::Sync;
                n.barrier = cmd.barrier;
                n.barrier.srcStages = stagesOf(api, n.barrier.srcStages);
                n.barrier.dstStages = stagesOf(api, n.barrier.dstStages);
                n.barrier.srcAccess = accessOf(api, n.barrier.srcAccess);
                n.barrier.dstAccess = accessOf(api, n.barrier.dstAccess);
                barriers.push_back(int(g.nodes.size()));
            }
            g.nodes.push_back(n);
        }
        signalOf[e] = int(g.nodes.size());
        Node sig;
        sig.kind = Node::Signal, sig.event = e, sig.queue = s.queue, sig.pos = pos[s.queue];
        signals.push_back(int(g.nodes.size()));
        g.nodes.push_back(sig);
    }
    const int n = int(g.nodes.size());
    g.next.assign(size_t(n), {});

    // ---- The rules ------------------------------------------------------------------------------------------------
    for (int b : barriers) {
        const Node& B = g.nodes[b];
        if (B.barrier.kind == Barrier::Pipeline) {
            // V1. vkCmdPipelineBarrier2 outside a render pass instance (sync, vkCmdPipelineBarrier): "the first
            // synchronization scope includes all commands that occur earlier in submission order", "limited to
            // operations on the pipeline stages determined by the source stage mask"; the second "includes all
            // commands that occur later in submission order", limited by the destination stage mask, each with the
            // logically earlier or later stages. Submission order spans every submission to one queue (sync,
            // "synchronization-submission-order").
            const uint32_t src = andEarlier(api, B.barrier.srcStages), dst = andLater(api, B.barrier.dstStages);
            // V7. A barrier whose destination is the host stage: its memory dependency with HOST_READ "performs a
            // memory domain operation" making what is available in the device domain available in the host domain
            // (sync, "synchronization-dependencies-available-and-visible"). It is a command of its batch, so the
            // batch's signal follows it (V3, "every command in the same batch").
            if (B.barrier.dstStages & vk::Host) g.edge(b, signalOf[size_t(B.event)]);
            for (int x = 0; x < n; ++x) {
                const Node& X = g.nodes[x];
                if (X.kind != Node::Operation || X.queue != B.queue) continue;
                if (X.pos < B.pos && (X.op.stage & src)) g.edge(x, b);
                if (X.pos > B.pos && (X.op.stage & dst)) g.edge(b, x);
            }
            continue;
        }
        const Barrier& m = B.barrier;
        for (int x = 0; x < n; ++x) {
            const Node& X = g.nodes[x];
            if (X.kind != Node::Operation || X.queue != B.queue) continue;
            const bool before = X.pos < B.pos, after = X.pos > B.pos;
            if (m.kind == Barrier::Consumer) {
                // M1. Consumer barrier (header, barrierAfterQueueStages:beforeStages:): "any subsequent work you encode
                // in the current command encoder that corresponds to the beforeStages stages doesn't proceed until
                // Metal completes all work prior to the current command encoder corresponding to the afterQueueStages
                // stages"; afterQueueStages "applies to work ... you encode in prior command encoders, and not for the
                // current encoder". The header's scope (C1's ruling, kept).
                if (X.encoder < B.encoder && (X.op.stage & m.srcStages)) g.edge(x, b);
                if (X.encoder == B.encoder && after && (X.op.stage & m.dstStages)) g.edge(b, x);
            } else if (m.kind == Barrier::Producer) {
                // M2. Producer barrier (header, barrierAfterStages:beforeQueueStages:): "any work you encode using
                // subsequent command encoders, corresponding to beforeQueueStages, don't begin until all commands you
                // previously encode in the current encoder (and prior encoders), corresponding to afterStages,
                // complete".
                if (before && (X.op.stage & m.srcStages)) g.edge(x, b);
                if (X.encoder > B.encoder && (X.op.stage & m.dstStages)) g.edge(b, x);
            } else {
                // M3. Encoder barrier (header, barrierAfterEncoderStages:beforeEncoderStages:): "any subsequent work
                // you encode in the current command encoder, corresponding to beforeEncoderStages, doesn't begin until
                // all prior commands in this command encoder, corresponding to afterEncoderStages, completes".
                if (X.encoder == B.encoder && before && (X.op.stage & m.srcStages)) g.edge(x, b);
                if (X.encoder == B.encoder && after && (X.op.stage & m.dstStages)) g.edge(b, x);
            }
        }
    }
    for (int b : signals) {
        const Node& B = g.nodes[b];
        // V3. A semaphore signal operation of vkQueueSubmit2 (cmdbuffers, vkQueueSubmit2): its first scope "includes
        // every command in the same batch that the signal operation is defined in, and all commands that occur earlier
        // in submission order", limited by its stage mask (the layer signals at ALL_COMMANDS). Metal: a command
        // buffer's completion, which the host sees through the event the queue signals after it.
        for (int x = 0; x < b; ++x) {
            const Node& X = g.nodes[x];
            if (X.kind == Node::Operation && X.queue == B.queue) g.edge(x, b);
            // V3b. A batch's semaphore waits come before the rest of it (devsandqueues, queue submission: "Zero or more
            // semaphores to wait on before execution of the rest of the batch"), its signal included.
            if (X.kind == Node::Wait && X.event == B.event) g.edge(x, b);
            // V3c. Its first scope also holds the signal operations earlier in submission order (sync, the note on
            // signaling timeline semaphores). Vulkan: on Metal, the host's observation covers every earlier
            // submission already (V5).
            if (api == Api::Vulkan && X.kind == Node::Signal && X.queue == B.queue) g.edge(x, b);
        }
    }
    for (int b : waits) {
        const Node& B = g.nodes[b];
        // V4. A semaphore wait operation of vkQueueSubmit2 (cmdbuffers): its second scope "includes every command in
        // the same batch that the wait operation is defined in, and all commands that occur later in submission
        // order", limited by its stage mask (with the logically later stages). The signal waited for happens-before it.
        g.edge(signalOf[size_t(B.waitFor)], b);
        const uint32_t dst = andLater(api, B.waitStages);
        for (int x = b + 1; x < n; ++x) {
            const Node& X = g.nodes[x];
            if (X.kind == Node::Operation && X.queue == B.queue && (X.op.stage & dst)) g.edge(b, x);
        }
    }
    for (int x : hostReads) {
        // V5b. A host read happens-before every later submission (cmdbuffers, vkQueueSubmit2: its first scope "includes
        // execution of vkQueueSubmit on the host and anything that happened-before it"; Metal: a commit after it).
        for (int y = x + 1; y < n; ++y)
            if (g.nodes[y].kind == Node::Operation && g.nodes[y].event > g.nodes[x].event) g.edge(x, y);
    }
    for (int b : hosts) {
        const Node& B = g.nodes[b];
        // V5, an assumption (sync_model.h): the host saw submissions up to `through` complete. By analogy with fences
        // (sync, "synchronization-fences-waiting"); then (sync, "synchronization-submission-host-writes") a later queue
        // submission's first scope "includes execution of vkQueueSubmit on the host and anything that happened-before
        // it". What it makes visible is V6's.
        const int through = p.events[size_t(B.event)].observe.through;
        for (int e = 0; e <= through; ++e)
            if (signalOf[size_t(e)] >= 0) g.edge(signalOf[size_t(e)], b);
        for (int x = b + 1; x < n; ++x)
            if (g.nodes[x].kind == Node::Operation) g.edge(b, x);
    }
    for (auto& v : g.next) {
        std::sort(v.begin(), v.end());
        v.erase(std::unique(v.begin(), v.end()), v.end());
    }
    g.close();

    // Whether some host observation orders y before x (M5).
    auto throughHost = [&](int y, int x) {
        for (int h : hosts)
            if (h > y && h < x && g.before(y, h) && g.before(h, x)) return true;
        return false;
    };
    // Whether write y is made visible to access x (y happens-before x already).
    auto visible = [&](int y, int x) {
        const Node& Y = g.nodes[y];
        const Node& X = g.nodes[x];
        if (X.op.stage == kHostStage) {
            // M6, an assumption: completion the host saw is the CPU's coherency point on Metal.
            if (api == Api::Metal) return true;
            // V7: a barrier that makes y available (its first access scope holds y's stage and write) with HOST and
            // HOST_READ in its destination, and that happens-before the host's read. Host-coherent memory: available
            // in the host domain is visible to the host.
            for (int b : barriers) {
                const Node& B = g.nodes[b];
                if (!g.direct(y, b) || !(Y.op.stage & B.barrier.srcStages) || !(B.barrier.dstStages & vk::Host) ||
                    !(B.barrier.dstAccess & vk::HostRead))
                    continue;
                if ((Y.op.access & kVkWrites & B.barrier.srcAccess) == (Y.op.access & kVkWrites) && g.before(b, x))
                    return true;
            }
            return false;
        }
        if (api == Api::Metal) {
            // M4, an assumption. A flushing barrier that y happens-before makes y visible to the work it is ordered
            // before.
            for (int v : barriers)
                if (g.nodes[v].barrier.flush && g.before(y, v) && g.before(v, x)) return true;
            // M5, an assumption: a write after a write the host saw complete.
            return X.op.write && throughHost(y, x);
        }
        // V6. A memory dependency (sync, "synchronization-dependencies-memory") makes the writes in its first access
        // scope available, and "available memory writes, including those from ScopedMemOps1, are made visible to
        // ScopedMemOps2"; the first access scope is the first command's, the second the last command's, each on the
        // stages its mask names explicitly and the access types its access mask names; visibility is judged per access
        // type. A semaphore signal's first access scope "includes all memory access performed by the device"; a wait's
        // second likewise. A queue submission after the host saw a submission complete (V5) has a memory dependency
        // whose second access scope "includes all memory access performed by the device" (sync,
        // "synchronization-submission-host-writes"), so the writes that signal made available become visible.
        auto availability = [&](uint32_t w, std::vector<int>& out) {
            for (int a : g.next[y]) {
                const Node& A = g.nodes[a];
                if (A.kind == Node::Signal) out.push_back(a);
                if (A.kind == Node::Sync && (Y.op.stage & A.barrier.srcStages) && (w & A.barrier.srcAccess))
                    out.push_back(a);
            }
        };
        auto visibility = [&](uint32_t r, std::vector<int>& out) {
            for (int v = 0; v < x; ++v) {
                const Node& V = g.nodes[v];
                if (!g.direct(v, x)) continue;
                if (V.kind == Node::Host) out.push_back(v);
                // A wait's second access scope holds only the stages its mask names explicitly.
                if (V.kind == Node::Wait && (X.op.stage & V.waitStages)) out.push_back(v);
                if (V.kind == Node::Sync && (X.op.stage & V.barrier.dstStages) && (r & V.barrier.dstAccess))
                    out.push_back(v);
            }
        };
        const uint32_t writes = Y.op.access & kVkWrites;
        const uint32_t reads = X.op.access;
        for (uint32_t w = writes; w; w &= w - 1)
            for (uint32_t r = reads; r; r &= r - 1) {
                std::vector<int> avail, vis;
                availability(w & ~(w - 1), avail);
                visibility(r & ~(r - 1), vis);
                bool ok = false;
                for (int a : avail)
                    for (int v : vis) ok = ok || a == v || g.before(a, v);
                if (!ok) return false;
            }
        return true;
    };

    // ---- The checks -----------------------------------------------------------------------------------------------
    // A read comes after the last write of its resource before it and sees it; a write comes after every earlier access
    // of its resource and sees the last write (sync: "Write-after-read hazards can be solved with just an execution
    // dependency, but read-after-write and write-after-write hazards need appropriate memory dependencies"). The last
    // write is the last one that ran: its pass's writes of the resource.
    std::vector<Violation> out;
    auto end = [&](const Node& v) {
        Violation::End e;
        e.event = v.event, e.command = v.command, e.queue = v.queue, e.resource = v.op.resource, e.pass = v.op.pass;
        e.stage = v.op.stage, e.write = v.op.write;
        return e;
    };
    auto name = [&](const Node& v) {
        char buf[160];
        std::snprintf(buf, sizeof buf, "%s of resource %d (event %d, command %d, queue %d, stage 0x%x, pass %d)",
                      v.op.write ? "write" : "read", v.op.resource, v.event, v.command, v.queue, v.op.stage, v.op.pass);
        return std::string(buf);
    };
    auto samePass = [&](const Node& a, const Node& b) { return a.op.pass && a.op.pass == b.op.pass; };
    for (int x = 0; x < n; ++x) {
        const Node& X = g.nodes[x];
        if (X.kind != Node::Operation) continue;
        enum { Seeking, InPass, Done } state = Seeking;
        int pass = 0;
        for (int y = x - 1; y >= 0; --y) {
            const Node& Y = g.nodes[y];
            if (Y.kind != Node::Operation || Y.op.resource != X.op.resource || samePass(X, Y)) continue;
            bool last = false;
            if (Y.op.write) {
                if (state == InPass && Y.op.pass != pass) state = Done;
                if (state == InPass) {
                    last = true;
                } else if (state == Seeking) {
                    last = true;
                    pass = Y.op.pass;
                    state = pass ? InPass : Done;
                }
            }
            if (!last && !X.op.write) continue;
            Violation v;
            v.kind = !X.op.write ? Violation::ReadAfterWrite : Y.op.write ? Violation::WriteAfterWrite : Violation::WriteAfterRead;
            v.earlier = end(Y), v.later = end(X);
            if (!g.before(y, x)) {
                v.unordered = true;
                v.what = name(Y) + " does not happen-before " + name(X);
                out.push_back(v);
            } else if (last && !visible(y, x)) {
                v.unordered = false;
                v.what = name(Y) + " is not made visible to " + name(X);
                out.push_back(v);
            }
        }
    }
    return out;
}

std::string describe(const Program& p) {
    std::string s;
    char buf[200];
    for (int e = 0; e < int(p.events.size()); ++e) {
        const Event& ev = p.events[e];
        if (ev.kind == Event::Observe) {
            std::snprintf(buf, sizeof buf, "%d: host sees events up to %d complete", e, ev.observe.through);
            s += buf;
            for (int r : ev.observe.reads) {
                std::snprintf(buf, sizeof buf, ", reads r%d", r);
                s += buf;
            }
            s += "\n";
            continue;
        }
        std::snprintf(buf, sizeof buf, "%d: submission on queue %d", e, ev.submission.queue);
        s += buf;
        for (const Submission::Wait& w : ev.submission.waits) {
            std::snprintf(buf, sizeof buf, ", waits for %d at 0x%x", w.submission, w.stages);
            s += buf;
        }
        s += "\n";
        for (int c = 0; c < int(ev.submission.commands.size()); ++c) {
            const Command& cmd = ev.submission.commands[c];
            if (cmd.kind == Command::BeginEncoder) {
                std::snprintf(buf, sizeof buf, "   %d: encoder\n", c);
            } else if (cmd.kind == Command::Access) {
                std::snprintf(buf, sizeof buf, "   %d: %s r%d stage 0x%x access 0x%x (pass %d)\n", c,
                              cmd.op.write ? "write" : "read", cmd.op.resource, cmd.op.stage, cmd.op.access, cmd.op.pass);
            } else {
                const Barrier& b = cmd.barrier;
                static const char* kinds[] = {"pipeline", "consumer", "producer", "encoder"};
                std::snprintf(buf, sizeof buf, "   %d: %s barrier 0x%x/0x%x -> 0x%x/0x%x%s\n", c, kinds[b.kind],
                              b.srcStages, b.srcAccess, b.dstStages, b.dstAccess, b.flush ? " flush" : "");
            }
            s += buf;
        }
    }
    return s;
}

}  // namespace palladion::gpu::symcheck
