// The differential generator (differential_test.cpp), shared with the negative controls (mutations_test.cpp).
#pragma once

#include "battery.h"

namespace palladion::gpu::battery {

// One pass of a generated graph, with what it reads and writes (~0u: none).
struct Op {
    enum Kind { Compute, Render, Copy, Fill, Args } kind = Compute;
    uint32_t pass = ~0u;
    uint32_t dst = ~0u, src0 = ~0u, src1 = ~0u, texIn = ~0u, texOut = ~0u, args = ~0u;
    uint32_t color = ~0u, depth = ~0u;
    bool loadColor = false, loadDepth = false, degenerate = false, noVertices = false, zero = false;
    bool vertexWrite = false, fragmentWrite = false, capture = false;
    uint32_t salt = 0, iters = 0;
};

struct GenOptions {
    uint32_t width = 16;     // of a texture; a byte slot holds width * width words
    uint32_t maxPasses = 14;
    uint32_t maxIters = 8;   // the kernels' work per thread, at most
    bool gpuArgs = true;     // indirect arguments a kernel writes (not on a mutated Apple device: the hang rule)
    bool vertexWrites = false;
    bool oneList = false;    // every graph one list (the same passes as without): the manifest's leadingBarrier
};

struct GenGraph {
    Builder b;
    PassGraph g;
    std::vector<Op> ops;
    std::vector<uint32_t> captures;  // Readback slots, in order
    uint32_t width = 16, n = 256, streamArgs = 0, depthSlot = 0;
    uint32_t add(PassKind, const std::vector<U>&);
};

GenGraph generate(uint32_t seed, const GenOptions&);
// Differential's graphs for one seed: generate(seed * 8 + k) for k < 6, less any graph of no pass, counted in `dropped`
// (each of the generator's steps can find nothing live to use, and a device refuses to record a graph of no pass).
std::vector<GenGraph> seedGraphs(uint32_t seed, const GenOptions&, uint32_t& dropped);

struct GenPipelines {
    explicit GenPipelines(Device&);
    std::shared_ptr<Pipeline> mix, args, draw, drawDepthWrite, drawDepthTest;
};

bool recordOp(const GenGraph&, const GenPipelines&, List&, uint32_t pass);
// The CPU's indirect arguments for the graph's Stream slot, into its frame (before the graph is recorded).
void writeStreamArgs(const GenGraph&, Frame&);

struct PackOptions {
    bool threads = false;
    uint32_t packSeed = 1;
    uint32_t maxPack = 4;   // graphs a submission
    uint32_t inFlight = 3;  // submissions
};
// Each graph in a frame of its own, in packs of one to maxPack graphs a submission (segment by segment), up to
// inFlight submissions outstanding; per graph, its captures.
std::vector<Captures> runPacks(Device&, const std::vector<GenGraph>&, const PackOptions&);

// The battery's fixed seeds (gpu-battery's Differential cases): 1..24, and the seeds added so that they hold every
// structural shape a wider window holds (graphs_test.cpp, BatteryShapes): 37 (a copy read by a render pass in a later
// segment, after its list's first pass) and 670 (#343's signature). A seed is added here, never a shape removed there.
std::vector<uint32_t> fixedSeeds();

bool vertexStores(Device&);
uint32_t envOr(const char* name, uint32_t fallback);

// Of graphs run twice, per graph its captures: how many of `got` differ from `want`, comparing only complete ones (as
// many captures as `want`'s, each of its size); the rest are counted in `incomplete` and never as a difference (a run
// that captured nothing shows nothing).
uint32_t differingCaptures(const std::vector<testkit::Captures>& want, const std::vector<testkit::Captures>& got,
                           uint32_t& incomplete);

}  // namespace palladion::gpu::battery
