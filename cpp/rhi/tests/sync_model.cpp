// The rules of sync_model.h, each with its source. Vulkan: the Vulkan 1.4.363 specification, chapters
// synchronization.adoc ("sync") and cmdbuffers.adoc ("cmdbuffers"). Metal: MTL4CommandEncoder.h of the macOS 27 SDK
// ("header"), and Apple's Metal 4 barrier documentation ("barriers order work, not other barriers").
//
// The model is a happens-before graph over the operations that ran and the synchronisation commands, built only from
// the rules below; an execution dependency chain exists only through an operation (sync, "synchronization-dependencies-
// chains": "an execution dependency chain exists if the intersection of ScopedOps2 in ExeDep_A and ScopedOps1 in
// ExeDep_B is not an empty set"), so a synchronisation command never has an edge to another one.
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
    Op op;            // Operation; Transition: its resource, a write
    Barrier barrier;  // Sync
    uint32_t waitStages = 0;
    int waitFor = 0;  // Wait: the Signal node waited for
};

struct Graph {
    std::vector<Node> nodes;
    std::vector<std::vector<int>> next;
    std::vector<std::vector<bool>> reach;  // reach[a][b]: a happens-before b
    void edge(int a, int b) { next[a].push_back(b); }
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

bool isAccess(const Node& n) { return n.kind == Node::Operation || n.kind == Node::Transition; }

}  // namespace

std::vector<Violation> check(const Program& p) {
    Graph g;
    std::vector<int> signalOf(p.events.size(), -1);
    // Nodes, in program order.
    long pos[2] = {0, 0};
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
                if (cmd.barrier.transition >= 0) {
                    Node t = n;
                    t.kind = Node::Transition;
                    t.op = {cmd.barrier.transition, 0, 0, true};
                    g.nodes.push_back(t);
                }
            }
        }
        signalOf[e] = int(g.nodes.size());
        Node sig;
        sig.kind = Node::Signal, sig.event = e, sig.queue = s.queue, sig.pos = pos[s.queue];
        g.nodes.push_back(sig);
        for (const Submission::Wait& w : s.waits) {
            Node wt;
            wt.kind = Node::Wait, wt.event = e, wt.queue = s.queue, wt.waitStages = w.stages;
            wt.waitFor = w.submission;
            g.nodes.push_back(wt);
        }
    }
    g.next.assign(g.nodes.size(), {});
    const int n = int(g.nodes.size());

    // ---- The rules ------------------------------------------------------------------------------------------------
    for (int b = 0; b < n; ++b) {
        const Node& B = g.nodes[b];
        if (B.kind == Node::Sync && B.barrier.kind == Barrier::Pipeline) {
            // V1. vkCmdPipelineBarrier2 outside a render pass instance (sync, vkCmdPipelineBarrier): "the first
            // synchronization scope includes all commands that occur earlier in submission order", "limited to
            // operations on the pipeline stages determined by the source stage mask"; the second "includes all
            // commands that occur later in submission order", limited by the destination stage mask. Submission order
            // spans every submission to one queue (sync, "synchronization-submission-order").
            for (int x = 0; x < n; ++x) {
                const Node& X = g.nodes[x];
                if (X.kind != Node::Operation || X.queue != B.queue) continue;
                if (X.pos < B.pos && (X.op.stage & B.barrier.srcStages)) g.edge(x, b);
                if (X.pos > B.pos && (X.op.stage & B.barrier.dstStages)) g.edge(b, x);
            }
        }
        if (B.kind == Node::Transition) {
            // V2. Image layout transitions (sync, "synchronization-image-layout-transitions"): a transition "happens-
            // after the availability operations in the memory dependency, and happens-before the visibility
            // operations". Its barrier's first scope is before it, its second scope after it. The specification puts
            // it in no pipeline stage, so no later barrier's first scope (nor a semaphore wait's second) holds it.
            const int barrier = b - 1;  // its Sync node, laid out just before it
            g.edge(barrier, b);
            for (int x = 0; x < n; ++x) {
                const Node& X = g.nodes[x];
                if (X.kind == Node::Operation && X.queue == B.queue && X.pos > B.pos &&
                    (X.op.stage & B.barrier.dstStages))
                    g.edge(b, x);
            }
        }
        if (B.kind == Node::Signal) {
            // V3. A semaphore signal operation of vkQueueSubmit2 (cmdbuffers, vkQueueSubmit2): its first scope
            // "includes every command in the same batch that the signal operation is defined in, and all commands that
            // occur earlier in submission order", limited by its stage mask (the RHI signals at ALL_COMMANDS). Metal:
            // a command buffer's completion, which the host sees through the event the queue signals after it.
            for (int x = 0; x < n; ++x) {
                const Node& X = g.nodes[x];
                if (isAccess(X) && X.queue == B.queue && X.event <= B.event) g.edge(x, b);
            }
        }
        if (B.kind == Node::Wait) {
            // V4. A semaphore wait operation of vkQueueSubmit2 (cmdbuffers): its second scope "includes every command
            // in the same batch that the wait operation is defined in, and all commands that occur later in
            // submission order", limited by its stage mask. The signal waited for happens-before it (sync, "the
            // semaphore wait operation happens-after the first set of operations in the execution dependency").
            g.edge(signalOf[B.waitFor], b);
            for (int x = 0; x < n; ++x) {
                const Node& X = g.nodes[x];
                if (X.kind == Node::Operation && X.queue == B.queue && X.event >= B.event &&
                    (X.op.stage & B.waitStages))
                    g.edge(b, x);
            }
        }
        if (B.kind == Node::Host) {
            // V5. The host saw submissions up to `through` complete. Assumption, by analogy with fences (sync,
            // "synchronization-fences-waiting": waiting for a fence defines an execution dependency from its signal to
            // the host operations that see it signaled): the specification states no such rule for a host query of a
            // timeline semaphore, and none for Metal's shared event. Then (sync, "synchronization-submission-host-
            // writes") a later queue submission's first scope "includes execution of vkQueueSubmit on the host and
            // anything that happened-before it". What it makes visible is V6's.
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
                    // encoders, and not for the current encoder".
                    if (X.encoder < B.encoder && (X.op.stage & m.srcStages)) g.edge(x, b);
                    if (X.encoder == B.encoder && after && (X.op.stage & m.dstStages)) g.edge(b, x);
                } else if (m.kind == Barrier::Producer) {
                    // M2. Producer barrier (header, barrierAfterStages:beforeQueueStages:): "any work you encode using
                    // subsequent command encoders, corresponding to beforeQueueStages, don't begin until all commands
                    // you previously encode in the current encoder ..., corresponding to afterStages, complete";
                    // afterStages "applies to work ... you encode in the current command encoder prior to this
                    // barrier command" (the narrower reading).
                    if (X.encoder == B.encoder && before && (X.op.stage & m.srcStages)) g.edge(x, b);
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
        if (p.api == Api::Metal) {
            // M4. MTL4VisibilityOptionDevice (header): "Flushes caches to the GPU (device) memory coherence point";
            // MTL4VisibilityOptionNone "turns it into an execution barrier". A flushing barrier that y happens-before
            // makes y visible to the work it orders directly; another barrier's flush is not ordered before that work
            // (barriers order work, not other barriers).
            for (int v = 0; v < n; ++v)
                if (g.nodes[v].kind == Node::Sync && g.nodes[v].barrier.flush && g.reach[y][v] && direct(v, x))
                    return true;
            return false;
        }
        // V6. A memory dependency (sync, "synchronization-dependencies-memory") makes the writes in its first access
        // scope available, and "available memory writes, including those from ScopedMemOps1, are made visible to
        // ScopedMemOps2"; the first access scope is the first command's, limited to its source stages and access
        // mask, the second the last command's (vkCmdPipelineBarrier2). A semaphore signal's first access scope
        // "includes all memory access performed by the device"; a wait's second "includes all memory access performed
        // by the device" (sync, semaphore signaling and waiting). A queue submission after the host saw a submission
        // complete (V5): its memory dependency with the host's earlier operations has a second access scope that
        // "includes all memory access performed by the device" (sync, "synchronization-submission-host-writes"), so
        // its visibility operation makes the writes that signal made available visible to the later submissions. A
        // layout transition: "Available memory is automatically made visible to a layout transition, and writes
        // performed by a layout transition are automatically made available"; its own barrier's second access scope
        // sees them.
        std::vector<int> avail, vis;
        if (Y.kind == Node::Transition) avail.push_back(y);
        for (int a = 0; a < n; ++a) {
            const Node& A = g.nodes[a];
            if (!direct(y, a)) continue;
            if (A.kind == Node::Signal) avail.push_back(a);
            if (A.kind == Node::Sync && (Y.op.access & kVkWrites & ~A.barrier.srcAccess) == 0) avail.push_back(a);
        }
        if (X.kind == Node::Transition) vis.push_back(x);
        for (int v = 0; v < n; ++v) {
            const Node& V = g.nodes[v];
            if (!direct(v, x)) continue;
            if (V.kind == Node::Wait || V.kind == Node::Host) vis.push_back(v);
            if (V.kind == Node::Sync && (X.op.access & ~V.barrier.dstAccess) == 0) vis.push_back(v);
        }
        for (int a : avail)
            for (int v : vis)
                if (a == v || g.reach[a][v] || (Y.kind == Node::Transition && a == y && v == y - 1)) return true;
        return false;
    };

    // ---- The checks -----------------------------------------------------------------------------------------------
    // A read comes after the last write of its resource before it and sees it; a write comes after every earlier
    // access of its resource and sees the last write (sync: "Write-after-read hazards can be solved with just an
    // execution dependency, but read-after-write and write-after-write hazards need appropriate memory dependencies").
    // The last write is the last one that ran: its pass's writes of the resource, or a layout transition.
    std::vector<Violation> out;
    auto name = [&](const Node& v) {
        char buf[160];
        std::snprintf(buf, sizeof buf, "%s of resource %d (event %d, command %d, queue %d, stage 0x%x)",
                      v.kind == Node::Transition ? "layout transition" : v.op.write ? "write" : "read", v.op.resource,
                      v.event, v.command, v.queue, v.op.stage);
        return std::string(buf);
    };
    // V2b. "Layout transitions that are performed via image memory barriers execute in their entirety in submission
    // order, relative to other image layout transitions submitted to the same queue" (sync, "synchronization-image-
    // barrier-layout-transition-order"), and see each other's writes (V2). It orders a transition before a later one
    // and what happens after that one, never other commands through them: "An application must not rely on ordering
    // of image layout transitions to influence ordering of other commands".
    auto transitionBefore = [&](int y, int x) {
        if (g.nodes[y].kind != Node::Transition) return false;
        for (int z = y + 1; z <= x; ++z)
            if (g.nodes[z].kind == Node::Transition && g.nodes[z].queue == g.nodes[y].queue &&
                (z == x || g.reach[z][x]))
                return true;
        return false;
    };
    auto samePass = [&](const Node& a, const Node& b) { return a.op.pass && a.op.pass == b.op.pass; };
    for (int x = 0; x < n; ++x) {
        const Node& X = g.nodes[x];
        if (!isAccess(X)) continue;
        int lastPass = -1;  // the last write's pass (0: a write of its own; -1: none found yet)
        for (int y = x - 1; y >= 0; --y) {
            const Node& Y = g.nodes[y];
            if (!isAccess(Y) || Y.op.resource != X.op.resource || samePass(X, Y)) continue;
            const bool last = Y.op.write && (lastPass < 0 || (lastPass > 0 && Y.op.pass == lastPass));
            if (Y.op.write && lastPass < 0) lastPass = Y.kind == Node::Transition ? 0 : Y.op.pass;
            if (!last && !X.op.write) continue;
            if (transitionBefore(y, x)) continue;
            const Violation::Class cls = X.kind == Node::Transition || Y.kind == Node::Transition
                                             ? Violation::Transition
                                             : Violation::Hazard;
            if (!g.reach[y][x]) {
                out.push_back({cls, name(Y) + " does not happen-before " + name(X)});
            } else if (last && !visible(y, x)) {
                out.push_back({cls, name(Y) + " is not made visible to " + name(X)});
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
                std::snprintf(buf, sizeof buf, "   %d: %s r%d stage 0x%x access 0x%x\n", c,
                              cmd.op.write ? "write" : "read", cmd.op.resource, cmd.op.stage, cmd.op.access);
            } else {
                const Barrier& b = cmd.barrier;
                static const char* kinds[] = {"pipeline", "consumer", "producer", "encoder"};
                std::snprintf(buf, sizeof buf, "   %d: %s barrier 0x%x/0x%x -> 0x%x/0x%x%s%s\n", c, kinds[b.kind],
                              b.srcStages, b.srcAccess, b.dstStages, b.dstAccess, b.flush ? " flush" : "",
                              b.transition >= 0 ? (" transition r" + std::to_string(b.transition)).c_str() : "");
            }
            s += buf;
        }
    }
    return s;
}

}  // namespace palladion::rhi::symcheck
