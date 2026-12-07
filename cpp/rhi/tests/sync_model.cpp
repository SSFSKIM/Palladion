// The rules of sync_model.h, each with its source. Vulkan: the Vulkan 1.4.363 specification, chapters
// synchronization.adoc ("sync"), cmdbuffers.adoc ("cmdbuffers") and devsandqueues.adoc ("devsandqueues"). Metal:
// MTL4CommandEncoder.h of the macOS 27 SDK ("header"), and Apple's Metal 4 barrier documentation ("barriers order
// work, not other barriers").
//
// The model is a happens-before graph over the operations that ran and the synchronisation commands, built only from
// the rules below. An execution dependency chain exists only through an operation (sync, "synchronization-dependencies-
// chains": "an execution dependency chain exists if the intersection of ScopedOps2 in ExeDep_A and ScopedOps1 in
// ExeDep_B is not an empty set"), so no synchronisation command has an edge to another one. V4b orders a layout
// transition after a wait outside the graph, so that nothing chains through it.
//
// Queue-family ownership is not modelled: "Resources created with a VkSharingMode of VK_SHARING_MODE_EXCLUSIVE must
// have their ownership explicitly transferred" (sync, "synchronization-queue-transfers"), and the RHI creates every
// resource the copy queue may touch with VK_SHARING_MODE_CONCURRENT (device_vk.cpp; an exported buffer, exclusive to
// the main queue's family, is refused on the copy queue).
#include "sync_model.h"

#include <algorithm>
#include <cstdio>

namespace palladion::rhi::symcheck {
namespace {

struct Node {
    enum Kind : uint8_t { Operation, Sync, Transition, Signal, Wait, Host } kind = Operation;
    int event = 0, command = 0;  // where it sits in the program (Signal: the submission; Host: the observation)
    int queue = 0;
    long pos = 0;     // Operation, Sync: its place in its queue's submission order
    int encoder = 0;  // Metal: the encoder it is in, numbered in queue order
    Op op;            // Operation; Transition: its image, a write
    Barrier barrier;  // Sync; Transition: its barrier
    uint32_t waitStages = 0;
    int waitFor = 0;  // Wait: the submission waited for
};

struct Graph {
    std::vector<Node> nodes;
    std::vector<std::vector<int>> next;
    std::vector<std::vector<bool>> reach;  // reach[a][b]: a happens-before b, by the edges
    std::vector<std::vector<int>> v4b;     // v4b[t]: the waits layout transition t follows (V4b)
    void edge(int a, int b) { next[a].push_back(b); }
    // a happens-before b: by the edges, or b is a transition that follows a wait a happens-before (or is). V4b's
    // order ends at the transition: nothing after the transition follows the wait through it.
    bool before(int a, int b) const {
        if (reach[a][b]) return true;
        for (int w : v4b[b])
            if (a == w || reach[a][w]) return true;
        return false;
    }
    void close() {
        const size_t n = nodes.size();
        reach.assign(n, std::vector<bool>(n, false));
        for (size_t s = 0; s < n; ++s) {
            std::vector<int> stack(next[s].begin(), next[s].end());
            while (!stack.empty()) {
                const int v = stack.back();
                stack.pop_back();
                if (reach[s][v]) continue;
                reach[s][v] = true;
                for (int w : next[v]) stack.push_back(w);
            }
        }
    }
};

constexpr uint32_t kVkWrites =
    vk::ShaderStorageWrite | vk::ColorAttachmentWrite | vk::DepthStencilWrite | vk::TransferWrite;

// sync, "synchronization-pipeline-stages-order": the graphics primitive pipeline's stages "with the logical ordering of
// the stages matching the order specified here" (those the RHI records). The compute pipeline orders only DRAW_INDIRECT
// before COMPUTE_SHADER, which the RHI does not record; copies and clears belong to no ordered pipeline.
constexpr uint32_t kGraphicsOrder[] = {vk::VertexInput,       vk::VertexShader,      vk::EarlyFragmentTests,
                                       vk::FragmentShader,    vk::LateFragmentTests, vk::ColorAttachmentOutput};
// sync, "synchronization-pipeline-stages-masks": a source stage mask's first synchronization scope "only includes
// execution of the pipeline stages specified in that mask and any logically earlier stages"; a destination stage
// mask's second scope, those "and any logically later stages". The access scopes stay on the stages "explicitly
// specified". Vulkan only: Metal documents no such order.
uint32_t andEarlier(Api api, uint32_t mask) {
    if (api != Api::Vulkan) return mask;
    uint32_t out = mask;
    for (int i = 0; i < 6; ++i)
        if (mask & kGraphicsOrder[i])
            for (int j = 0; j < i; ++j) out |= kGraphicsOrder[j];
    return out;
}
uint32_t andLater(Api api, uint32_t mask) {
    if (api != Api::Vulkan) return mask;
    uint32_t out = mask;
    for (int i = 0; i < 6; ++i)
        if (mask & kGraphicsOrder[i])
            for (int j = i + 1; j < 6; ++j) out |= kGraphicsOrder[j];
    return out;
}

bool isAccess(const Node& n) { return n.kind == Node::Operation || n.kind == Node::Transition; }

}  // namespace

std::vector<Violation> check(const Program& p) {
    Graph g;
    std::vector<int> signalOf(p.events.size(), -1);
    // Nodes, in program order.
    long pos[4] = {0, 0, 0, 0};  // queues 0-3 (the RHI has two; the model tests use more)
    int encoder = 0;
    for (int e = 0; e < int(p.events.size()); ++e) {
        const Event& ev = p.events[e];
        if (ev.kind == Event::Observe) {
            Node h;
            h.kind = Node::Host, h.event = e;
            g.nodes.push_back(h);
            continue;
        }
        const Submission& s = ev.submission;
        for (const Submission::Wait& w : s.waits) {
            Node wt;
            wt.kind = Node::Wait, wt.event = e, wt.queue = s.queue, wt.waitStages = w.stages, wt.waitFor = w.submission;
            g.nodes.push_back(wt);
        }
        for (int c = 0; c < int(s.commands.size()); ++c) {
            const Command& cmd = s.commands[c];
            if (cmd.kind == Command::BeginEncoder) {
                ++encoder;
                continue;
            }
            Node n;
            n.event = e, n.command = c, n.queue = s.queue, n.pos = ++pos[s.queue], n.encoder = encoder;
            if (cmd.kind == Command::Access) {
                n.kind = Node::Operation;
                n.op = cmd.op;
                g.nodes.push_back(n);
            } else {
                n.kind = Node::Sync;
                n.barrier = cmd.barrier;
                g.nodes.push_back(n);
                if (cmd.barrier.image >= 0) {
                    Node t = n;
                    t.kind = Node::Transition;
                    t.op = {cmd.barrier.image, 0, 0, true, 0};
                    g.nodes.push_back(t);
                }
            }
        }
        signalOf[e] = int(g.nodes.size());
        Node sig;
        sig.kind = Node::Signal, sig.event = e, sig.queue = s.queue, sig.pos = pos[s.queue];
        g.nodes.push_back(sig);
    }
    g.next.assign(g.nodes.size(), {});
    g.v4b.assign(g.nodes.size(), {});
    const int n = int(g.nodes.size());
    const Api api = p.api;

    // ---- The rules ------------------------------------------------------------------------------------------------
    for (int b = 0; b < n; ++b) {
        const Node& B = g.nodes[b];
        if (B.kind == Node::Sync && B.barrier.kind == Barrier::Pipeline) {
            // V1. vkCmdPipelineBarrier2 outside a render pass instance (sync, vkCmdPipelineBarrier): "the first
            // synchronization scope includes all commands that occur earlier in submission order", "limited to
            // operations on the pipeline stages determined by the source stage mask"; the second "includes all
            // commands that occur later in submission order", limited by the destination stage mask, each with the
            // logically earlier or later stages. Submission order spans every submission to one queue (sync,
            // "synchronization-submission-order"). An image barrier's execution scopes are not limited to its image
            // (only its access scopes are, V6).
            const uint32_t src = andEarlier(api, B.barrier.srcStages), dst = andLater(api, B.barrier.dstStages);
            for (int x = 0; x < n; ++x) {
                const Node& X = g.nodes[x];
                if (X.kind != Node::Operation || X.queue != B.queue) continue;
                if (X.pos < B.pos && (X.op.stage & src)) g.edge(x, b);
                if (X.pos > B.pos && (X.op.stage & dst)) g.edge(b, x);
            }
        }
        if (B.kind == Node::Transition) {
            // V2. Image layout transitions (sync, "synchronization-image-layout-transitions"): a transition "happens-
            // after the availability operations in the memory dependency, and happens-before the visibility
            // operations". Its barrier's first scope is before it, its second scope after it. The specification puts
            // it in no pipeline stage, so no later barrier's first scope holds it (nor a semaphore signal's; V3 is
            // the exception, below). Stricter than practice.
            const int barrier = b - 1;  // its Sync node, laid out just before it
            g.edge(barrier, b);
            const uint32_t dst = andLater(api, B.barrier.dstStages);
            for (int x = 0; x < n; ++x) {
                const Node& X = g.nodes[x];
                if (X.kind == Node::Operation && X.queue == B.queue && X.pos > B.pos && (X.op.stage & dst))
                    g.edge(b, x);
            }
        }
        if (B.kind == Node::Signal) {
            // V3. A semaphore signal operation of vkQueueSubmit2 (cmdbuffers, vkQueueSubmit2): its first scope
            // "includes every command in the same batch that the signal operation is defined in, and all commands that
            // occur earlier in submission order", limited by its stage mask (the RHI signals at ALL_COMMANDS, which
            // takes in the layout transitions of those commands). Metal: a command buffer's completion, which the host
            // sees through the event the queue signals after it.
            for (int x = 0; x < n; ++x) {
                const Node& X = g.nodes[x];
                if (isAccess(X) && X.queue == B.queue && X.event <= B.event) g.edge(x, b);
                // V3b. A batch's semaphore waits come before the rest of it (devsandqueues, queue submission: "Zero or
                // more semaphores to wait on before execution of the rest of the batch"), its signal included: a batch
                // that runs nothing still relays what it waited for.
                if (X.kind == Node::Wait && X.event == B.event) g.edge(x, b);
                // V3c. Its first scope also holds the signal operations earlier in submission order (sync, the note
                // on signaling timeline semaphores: "the first synchronization scope for a semaphore signal operation
                // contains all semaphore signal operations which occur earlier in submission order"). Vulkan: on
                // Metal, the host's observation of a completion covers every earlier submission already (V5).
                if (api == Api::Vulkan && X.kind == Node::Signal && X.queue == B.queue && X.event < B.event)
                    g.edge(x, b);
            }
        }
        if (B.kind == Node::Wait) {
            // V4. A semaphore wait operation of vkQueueSubmit2 (cmdbuffers): its second scope "includes every command
            // in the same batch that the wait operation is defined in, and all commands that occur later in
            // submission order", limited by its stage mask (with the logically later stages). The signal waited for
            // happens-before it (sync, "the semaphore wait operation happens-after the first set of operations in the
            // execution dependency").
            g.edge(signalOf[B.waitFor], b);
            const uint32_t dst = andLater(api, B.waitStages);
            for (int x = 0; x < n; ++x) {
                const Node& X = g.nodes[x];
                if (X.queue != B.queue || X.event < B.event) continue;
                if (X.kind == Node::Operation && (X.op.stage & dst)) g.edge(b, x);
                // V4b, an assumption from an informative note (sync_model.h): the layout transition of an image barrier
                // whose source stages meet the wait's stages follows the wait with nothing run between. cmdbuffers, the
                // note on pWaitDstStageMask: a wait at COLOR_ATTACHMENT_OUTPUT and an image barrier from
                // COLOR_ATTACHMENT_OUTPUT, "the first operation submitted to the queue", accomplish "a dependency chain
                // ... with the layout transition performed in between", from UNDEFINED too. By the letter a transition
                // is in no stage, so in no wait's second scope (scopes are sets of operations, sync, "synchronization-
                // dependencies-scopes"). Only the transition follows the wait, the note's case, whose consumer is in
                // the wait's own second scope: no edge, so neither the barrier's other dependencies nor the
                // transition's second scope (V2) chain from the wait, as the normative definition (sync,
                // "synchronization-dependencies-chains") has it. Stricter than practice.
                if (X.kind == Node::Transition && (dst & andEarlier(api, X.barrier.srcStages))) g.v4b[x].push_back(b);
            }
        }
        if (B.kind == Node::Host) {
            // V5, an assumption (sync_model.h): the host saw submissions up to `through` complete. By analogy with
            // fences (sync, "synchronization-fences-waiting": waiting for a fence defines an execution dependency from
            // its signal to the host operations that see it signaled); the specification states no such rule for a
            // host query of a timeline semaphore, and none for Metal's shared event. Then (sync, "synchronization-
            // submission-host-writes") a later queue submission's first scope "includes execution of vkQueueSubmit on
            // the host and anything that happened-before it". What it makes visible is V6's.
            const int through = p.events[B.event].observe.through;
            for (int e = 0; e <= through; ++e)
                if (signalOf[e] >= 0) g.edge(signalOf[e], b);
            for (int x = 0; x < n; ++x)
                if (isAccess(g.nodes[x]) && g.nodes[x].event > B.event) g.edge(b, x);
        }
        if (B.kind == Node::Sync && B.barrier.kind != Barrier::Pipeline) {
            const Barrier& m = B.barrier;
            for (int x = 0; x < n; ++x) {
                const Node& X = g.nodes[x];
                if (X.kind != Node::Operation || X.queue != B.queue) continue;
                const bool before = X.pos < B.pos, after = X.pos > B.pos;
                if (m.kind == Barrier::Consumer) {
                    // M1. Consumer barrier (header, barrierAfterQueueStages:beforeStages:): "any subsequent work you
                    // encode in the current command encoder that corresponds to the beforeStages stages doesn't
                    // proceed until Metal completes all work prior to the current command encoder corresponding to
                    // the afterQueueStages stages"; afterQueueStages "applies to work ... you encode in prior command
                    // encoders, and not for the current encoder". The header's scope (C1's ruling): Apple's online
                    // article "Synchronizing passes with consumer barriers" gives beforeStages the current and all
                    // subsequent passes, which would make the RHI's per-encoder barriers redundant, not unsound.
                    if (X.encoder < B.encoder && (X.op.stage & m.srcStages)) g.edge(x, b);
                    if (X.encoder == B.encoder && after && (X.op.stage & m.dstStages)) g.edge(b, x);
                } else if (m.kind == Barrier::Producer) {
                    // M2. Producer barrier (header, barrierAfterStages:beforeQueueStages:): "any work you encode using
                    // subsequent command encoders, corresponding to beforeQueueStages, don't begin until all commands
                    // you previously encode in the current encoder (and prior encoders), corresponding to afterStages,
                    // complete".
                    if (before && (X.op.stage & m.srcStages)) g.edge(x, b);
                    if (X.encoder > B.encoder && (X.op.stage & m.dstStages)) g.edge(b, x);
                } else {
                    // M3. Encoder barrier (header, barrierAfterEncoderStages:beforeEncoderStages:): "any subsequent
                    // work you encode in the current command encoder, corresponding to beforeEncoderStages, doesn't
                    // begin until all prior commands in this command encoder, corresponding to afterEncoderStages,
                    // completes".
                    if (X.encoder == B.encoder && before && (X.op.stage & m.srcStages)) g.edge(x, b);
                    if (X.encoder == B.encoder && after && (X.op.stage & m.dstStages)) g.edge(b, x);
                }
            }
        }
    }
    g.close();

    auto direct = [&](int a, int b) { return std::find(g.next[a].begin(), g.next[a].end(), b) != g.next[a].end(); };
    // Whether write y is made visible to access x (y happens-before x already).
    auto visible = [&](int y, int x) {
        const Node& Y = g.nodes[y];
        const Node& X = g.nodes[x];
        if (api == Api::Metal) {
            // M4, an assumption (sync_model.h). MTL4VisibilityOptionDevice (header): "Flushes caches to the GPU
            // (device) memory coherence point"; MTL4VisibilityOptionNone "turns it into an execution barrier". A
            // flushing barrier that y happens-before makes y visible to the work it is ordered before.
            for (int v = 0; v < n; ++v)
                if (g.nodes[v].kind == Node::Sync && g.nodes[v].barrier.flush && g.reach[y][v] && g.reach[v][x])
                    return true;
            return false;
        }
        // V6. A memory dependency (sync, "synchronization-dependencies-memory") makes the writes in its first access
        // scope available, and "available memory writes, including those from ScopedMemOps1, are made visible to
        // ScopedMemOps2"; the first access scope is the first command's, the second the last command's
        // (vkCmdPipelineBarrier2), each on the stages its mask names explicitly (sync, "synchronization-pipeline-
        // stages-masks") and the access types its access mask names; "Any type of access that is in a memory
        // dependency's second access scope and occurs in ScopedOps2 has any available writes made visible to it", so
        // visibility is judged per access type. An image memory barrier's access scopes are limited to its image
        // (sync, VkImageMemoryBarrier2: "access to memory through the specified image subresource range"). A
        // semaphore signal's first access scope "includes all memory access performed by the device"; a wait's second
        // likewise (sync, semaphore signaling and waiting). A queue submission after the host saw a submission complete
        // (V5): its memory dependency with the host's earlier operations has a second access scope that "includes all
        // memory access performed by the device" (sync, "synchronization-submission-host-writes"), so its visibility
        // operation makes the writes that signal made available visible to the later submissions. A layout
        // transition: "Available memory is automatically made visible to a layout transition, and writes performed by
        // a layout transition are automatically made available"; its own barrier's second access scope sees them.
        auto availability = [&](uint32_t w, std::vector<int>& out) {
            if (Y.kind == Node::Transition) out.push_back(y);
            for (int a = 0; a < n; ++a) {
                const Node& A = g.nodes[a];
                if (!direct(y, a)) continue;
                if (A.kind == Node::Signal) out.push_back(a);
                if (A.kind == Node::Sync && Y.kind == Node::Operation && (Y.op.stage & A.barrier.srcStages) &&
                    (w & A.barrier.srcAccess) && (A.barrier.image < 0 || A.barrier.image == Y.op.resource))
                    out.push_back(a);
            }
        };
        auto visibility = [&](uint32_t r, std::vector<int>& out) {
            if (X.kind == Node::Transition) out.push_back(x);
            for (int v = 0; v < n; ++v) {
                const Node& V = g.nodes[v];
                if (!direct(v, x)) continue;
                // A wait's second access scope holds only the stages its mask names explicitly (sync,
                // "synchronization-pipeline-stages-masks"), though its execution scope takes in the later ones.
                if (V.kind == Node::Host) out.push_back(v);
                if (V.kind == Node::Wait && X.kind == Node::Operation && (X.op.stage & V.waitStages)) out.push_back(v);
                if (V.kind == Node::Sync && X.kind == Node::Operation && (X.op.stage & V.barrier.dstStages) &&
                    (r & V.barrier.dstAccess) && (V.barrier.image < 0 || V.barrier.image == X.op.resource))
                    out.push_back(v);
            }
        };
        const uint32_t writes = Y.kind == Node::Transition ? 1u : Y.op.access & kVkWrites;
        const uint32_t reads = X.kind == Node::Transition ? 1u : X.op.access;
        for (uint32_t w = writes; w; w &= w - 1)
            for (uint32_t r = reads; r; r &= r - 1) {
                std::vector<int> avail, vis;
                availability(w & ~(w - 1), avail);
                visibility(r & ~(r - 1), vis);
                bool ok = false;
                for (int a : avail)
                    for (int v : vis)
                        ok = ok || a == v || g.before(a, v) || (Y.kind == Node::Transition && a == y && v == y - 1);
                if (!ok) return false;
            }
        return true;
    };

    // ---- The checks -----------------------------------------------------------------------------------------------
    // A read comes after the last write of its resource before it and sees it; a write comes after every earlier
    // access of its resource and sees the last write (sync: "Write-after-read hazards can be solved with just an
    // execution dependency, but read-after-write and write-after-write hazards need appropriate memory dependencies").
    // The last write is the last one that ran: its pass's writes of the resource, or a layout transition, and through
    // a transition that keeps the contents (sync, "synchronization-image-layout-transitions": a transition "may
    // perform read and write accesses", and from a layout other than UNDEFINED "preserves the contents") the last write
    // before it as well, and for a write through a transition from UNDEFINED too.
    std::vector<Violation> out;
    auto end = [&](const Node& v) {
        Violation::End e;
        e.event = v.event, e.command = v.command, e.queue = v.queue, e.resource = v.op.resource, e.pass = v.op.pass;
        e.stage = v.op.stage, e.write = v.op.write, e.transition = v.kind == Node::Transition;
        return e;
    };
    auto name = [&](const Node& v) {
        char buf[160];
        std::snprintf(buf, sizeof buf, "%s of resource %d (event %d, command %d, queue %d, stage 0x%x)",
                      v.kind == Node::Transition ? "layout transition" : v.op.write ? "write" : "read", v.op.resource,
                      v.event, v.command, v.queue, v.op.stage);
        return std::string(buf);
    };
    auto samePass = [&](const Node& a, const Node& b) { return a.op.pass && a.op.pass == b.op.pass; };
    for (int x = 0; x < n; ++x) {
        const Node& X = g.nodes[x];
        if (!isAccess(X) || X.op.resource < 0) continue;
        enum { Seeking, InPass, Done } state = Seeking;
        int pass = 0;
        for (int y = x - 1; y >= 0; --y) {
            const Node& Y = g.nodes[y];
            if (!isAccess(Y) || Y.op.resource != X.op.resource || samePass(X, Y)) continue;
            bool last = false;
            if (Y.op.write) {
                if (state == InPass && Y.op.pass != pass) state = Done;
                if (state == InPass) {
                    last = true;
                } else if (state == Seeking) {
                    last = true;
                    if (Y.kind == Node::Transition) {
                        // From UNDEFINED, a reader need not see the write before it. A writer must still be ordered
                        // after it and see it: the transition "may" discard, so it does not retire the earlier store
                        // (sync, "synchronization-image-layout-transitions"), and a write-after-write hazard needs a
                        // memory dependency. Else the write before it is a last write for every access.
                        if (Y.barrier.discard && !X.op.write) state = Done;
                    } else {
                        pass = Y.op.pass;
                        state = pass ? InPass : Done;
                    }
                }
            }
            if (!last && !X.op.write) continue;
            // V2b. "Layout transitions that are performed via image memory barriers execute in their entirety in
            // submission order, relative to other image layout transitions submitted to the same queue" (sync,
            // "synchronization-image-barrier-layout-transition-order"), and see each other's writes (V2). That pair
            // only: "An application must not rely on ordering of image layout transitions to influence ordering of
            // other commands".
            if (X.kind == Node::Transition && Y.kind == Node::Transition && X.queue == Y.queue) continue;
            Violation v;
            v.cls = X.kind == Node::Transition || Y.kind == Node::Transition ? Violation::Transition
                                                                             : Violation::Hazard;
            v.kind = !X.op.write ? Violation::ReadAfterWrite
                     : Y.op.write ? Violation::WriteAfterWrite
                                  : Violation::WriteAfterRead;
            v.earlier = end(Y), v.later = end(X);
            for (int z = 0; z < n && !v.orderable; ++z) {
                const Node& Z = g.nodes[z];
                v.orderable = Z.kind == Node::Operation && Z.queue == X.queue && Z.pos < X.pos && !samePass(Z, X) &&
                              g.before(y, z);
            }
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
            std::snprintf(buf, sizeof buf, "%d: host sees events up to %d complete\n", e, ev.observe.through);
            s += buf;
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
                              cmd.op.write ? "write" : "read", cmd.op.resource, cmd.op.stage, cmd.op.access,
                              cmd.op.pass);
            } else {
                const Barrier& b = cmd.barrier;
                static const char* kinds[] = {"pipeline", "consumer", "producer", "encoder"};
                std::snprintf(buf, sizeof buf, "   %d: %s barrier 0x%x/0x%x -> 0x%x/0x%x%s%s%s\n", c, kinds[b.kind],
                              b.srcStages, b.srcAccess, b.dstStages, b.dstAccess, b.flush ? " flush" : "",
                              b.image >= 0 ? (" transition r" + std::to_string(b.image)).c_str() : "",
                              b.discard ? " (discard)" : "");
            }
            s += buf;
        }
    }
    return s;
}

}  // namespace palladion::rhi::symcheck
