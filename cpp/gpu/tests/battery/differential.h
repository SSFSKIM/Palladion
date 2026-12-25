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
    // A direct draw made natively indexed (GenOptions::indexedPercent): its pass is flagged kPassIndexPinned and it draws
    // three indices, {0, 1, 2}, from triple `indexTriple` of the pack's index range (GenIndex).
    bool indexed = false;
    uint32_t indexTriple = 0;
};

// A shared-derived product (the composite's 4.12) the generator's graphs read: components of n words or a width x width
// texture, each written whole by one compute pass from its salt alone, so that every producer of it writes the same
// bytes and a reader's bytes are the same whichever produced it and when.
struct GenProduct {
    std::vector<SlotKind> kinds;
    std::vector<uint32_t> salts;
};
// A product's components as a device makes them (Device::product), for a graph of `width`.
std::vector<ComponentDesc> componentsOf(const GenProduct&, uint32_t width);
// Products for a seed: one or two, of one or two components each.
std::vector<GenProduct> generateProducts(uint32_t seed);

struct GenOptions {
    uint32_t width = 16;     // of a texture; a byte slot holds width * width words
    uint32_t maxPasses = 14;
    uint32_t maxIters = 8;   // the kernels' work per thread, at most
    bool gpuArgs = true;     // indirect arguments a kernel writes (not on a mutated device: the hang rule)
    bool vertexWrites = false;
    bool oneList = false;    // every graph one list (the same passes as without): the manifest's leadingBarrier
    // The products the graph reads, as read-only slots its passes read beside its own. With produceHere, the graph
    // makes them itself: their slots are `produced` and its first passes write them (a miss; without, a hit, which
    // another graph produced). The rest of the graph, and so its captures, are the same either way.
    std::vector<GenProduct> products;
    bool produceHere = false;
    // The share of direct draws made natively indexed, in percent (0: none, and every graph is as before the indexed
    // draw existed). Drawn from a generator of its own, so a seed's graphs are the same graphs either way, less the
    // flag on the indexed passes; an indexed draw draws what its plain draw would.
    uint32_t indexedPercent = 0;
};

// The index range a pack's indexed draws read (ResidentUsage::Index), uploaded at the head of the pack's first
// submission: kIndexTriples x kIndexSalts triples of uint32, where triple t holds {0, 1, 2} when t % kIndexSalts is the
// pack's salt and three indices of no vertex otherwise (a degenerate triangle). An op's triple is
// indexTriple * kIndexSalts + salt, so a read of memory another pack's range left there, or of new memory, draws nothing.
constexpr uint32_t kIndexTriples = 64, kIndexSalts = 7;
struct GenIndex {
    Pin pin;
    uint32_t salt = 0;
};
std::shared_ptr<ResidentRange> uploadIndexRange(Device&, uint32_t salt);

// One of the successive graphs a generated graph is cut into (cutIntoGraphs), on one frame: its passes are the whole
// graph's from firstPass on, its segments a run of the whole graph's. A frame-local slot used in an earlier part is
// carried into this one, one used in a later part is kept by it, and one used in both an earlier and a later part and
// not here passes through it, carried and kept with no use. A product slot is `produced` only in the part that writes
// it. A Stream slot is in every part that reads it, bound to the frame's region of its key.
struct GenPart {
    PassGraph g;
    uint32_t firstPass = 0;
    std::vector<uint32_t> slotOf;   // the whole graph's slot -> this part's (~0u: not in it)
    std::vector<uint32_t> wholeOf;  // this part's slot -> the whole graph's
};

struct GenGraph {
    Builder b;
    PassGraph g;
    std::vector<Op> ops;
    std::vector<uint32_t> captures;  // Readback slots, in order
    uint32_t width = 16, n = 256, streamArgs = 0, depthSlot = 0;
    // Per slot of g: the product (an index of GenOptions::products) and component it is bound to; ~0u: frame-local.
    std::vector<std::pair<uint32_t, uint32_t>> productOf;
    // The cut into successive graphs on one frame; empty: g is recorded whole.
    std::vector<GenPart> parts;
    uint32_t add(PassKind, const std::vector<U>&);
};

GenGraph generate(uint32_t seed, const GenOptions&);
bool hasIndexed(const GenGraph&);
// The graph that produces `products` alone (a producer of its own: one compute pass per component, one segment).
GenGraph generateProducer(const std::vector<GenProduct>& products, uint32_t width = 16);
// Cuts G into two to four successive graphs at its segment boundaries, at random (a graph of one segment stays whole).
void cutIntoGraphs(GenGraph& G, uint32_t seed);
// Differential's graphs for one seed: generate(seed * 8 + k) for k < 6, less any graph of no pass, counted in `dropped`
// (a device refuses to record a graph of no pass). generate() makes none since M3 (a graph whose steps all found
// nothing live gets one fill); the count stays as the guard it was.
std::vector<GenGraph> seedGraphs(uint32_t seed, const GenOptions&, uint32_t& dropped);

struct GenPipelines {
    explicit GenPipelines(Device&);
    std::shared_ptr<Pipeline> mix, args, draw, drawDepthWrite, drawDepthTest;
};

bool recordOp(const GenGraph&, const GenPipelines&, List&, uint32_t pass);
// The same for pass `pass` of a part of G (numbered in the part).
// An indexed op draws from `index` (its pack's range, pinned by the recording); without one, it draws as it would
// unindexed, which gives the same bytes.
bool recordOpIn(const GenGraph&, const GenPart*, const GenPipelines&, List&, uint32_t pass,
                const GenIndex* index = nullptr);
// The CPU's indirect arguments for the graph's Stream slot, into its frame (before the graph is recorded).
void writeStreamArgs(const GenGraph&, Frame&);

struct PackOptions {
    bool threads = false;
    uint32_t packSeed = 1;
    uint32_t maxPack = 4;   // graphs a submission
    uint32_t inFlight = 3;  // submissions
    // Non-empty: before a pack's first submission, a line names this label and the pack's units as seeds (unit i is
    // seed firstSeed + i) and the device's last submission so far, flushed, so that a run the watchdog ends (abort
    // flushes nothing) still says where it was.
    std::string log;
    uint32_t firstSeed = 0;
};
// Each graph in a frame of its own, in packs of one to maxPack graphs a submission (segment by segment), up to
// inFlight submissions outstanding; per graph, its captures.
std::vector<Captures> runPacks(Device&, const std::vector<GenGraph>&, const PackOptions&);

// A graph to run in a frame of its own, with the products its product slots are bound to (by GenProduct index).
struct Unit {
    const GenGraph* G = nullptr;
    std::vector<std::shared_ptr<Product>> products;
};
// On a device with the queue's memory (gpu.h) three units in four have a share of it, and so meet each other's bytes there,
// and the fourth has its memory for itself; and half the units' graphs go to the queue whole, all segments of one in a
// submission, the others' in pieces. By the unit's index and packSeed, apart from what the packing draws.
// runPacks over units: a unit's successive graphs (its parts) are recorded on its frame one after another, each when
// its first segment is due, and its segments go in order into the packs, so that other units' segments are submitted
// between a unit's graphs. Units are recorded in order at the start of their pack, so a producer unit placed before
// its readers is recorded first and, in the same pack, submitted first. Per unit, its captures (G->captures' order).
std::vector<Captures> runUnits(Device&, const std::vector<Unit>&, const PackOptions&);
// The products of a GenProduct list on a device, under its derived budget.
std::vector<std::shared_ptr<Product>> makeProducts(Device&, const std::vector<GenProduct>&, uint32_t width = 16);

// The products of a seed and the graphs that read them (the plan's M3, "Products"): `readers` graphs, each reading every
// product beside its own slots, in the miss form (it makes them itself: the product produced in this graph) and the hit
// form (the producer made them), with some of each cut into successive graphs; and the producer.
struct ProductScenario {
    std::vector<GenProduct> products;
    std::vector<GenGraph> miss, hit;
    GenGraph producer;
};
ProductScenario productScenario(uint32_t seed, const GenOptions& base, uint32_t readers = 4);
// When the readers find their products: Here (each makes its own), InFlight (the producer is recorded and submitted
// before them in the same run: in an earlier submission still in flight, or earlier in the same one), Complete (the
// producer ran and completed first). The readers' captures, which are the same in each.
enum class Produced { Here, InFlight, Complete };
const char* producedName(Produced);
std::vector<Captures> runProductScenario(Device&, const ProductScenario&, Produced, const PackOptions&);
// The battery's fixed seeds (gpu-battery's Differential cases): 1..24, and the seeds added so that they hold every
// structural shape a wider window holds (graphs_test.cpp, BatteryShapes): 37 (a copy read by a render pass in a later
// segment, after its list's first pass) and 670 (#343's signature). A seed is added here, never a shape removed there.
std::vector<uint32_t> fixedSeeds();

bool vertexStores(Device&);
uint32_t envOr(const char* name, uint32_t fallback);

// Of graphs run twice, per graph its captures: how many of `got` differ from `want`, comparing only complete ones (as
// many captures as `want`'s, each of its size); the rest are counted in `incomplete` and never as a difference (a run
// that captured nothing shows nothing).
// `which`, when given, receives the indices of the graphs that differ.
uint32_t differingCaptures(const std::vector<testkit::Captures>& want, const std::vector<testkit::Captures>& got,
                           uint32_t& incomplete, std::vector<uint32_t>* which = nullptr);

}  // namespace palladion::gpu::battery
