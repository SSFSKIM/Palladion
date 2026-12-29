// The recording's life cycle, checked exhaustively to a stated bound (the N2 plan's M3 item "The recording's life cycle
// is checked exhaustively to a stated bound"), on the trace device.
//
// Each world is a few graph templates, a few handles and an alphabet of the public life-cycle operations: record (a
// graph whole, or its lists left to the alphabet), begin a list, end a list, open a pass against its declaration,
// submit (the next segment, one out of order, two recordings' in one submission, a recording's next two), complete the oldest submission
// cleanly or failed or with its owner's rejection of a segment (SegmentEvent::reject), drop, release the caller's last handle, release the frame, release or resize a product, and the
// reclaim step. Every sequence of the alphabet up to the world's depth is replayed from a new trace device, so the
// enumeration is sound by construction (no state digest prunes it). Each operation's outcome (accepted, or refused
// and by what name) and the counts it changes are predicted by the model below, written from gpu.h's sentences; the
// core and the model agree on every operation or the sequence is a finding. Where gpu.h leaves an outcome unstated the
// model says so instead of guessing: the case is logged (with the shortest sequence that reaches it), the core's
// answer is adopted so that the sequence can go on, and the case is printed as a finding against gpu.h.
//
// After every operation: no allocation was freed while a native list or an incomplete submission named it, no bad
// free, no budget credited past its charge; onDone delivered at most once per recording and exactly when the model
// says; the readers of a kept slot the frame retains bounded by the readers still pending. At the end of every
// sequence (every prefix is a sequence): a closer submits what each live recording still has; the symbolic checker
// finds no hazard in what was submitted; the wind-down completes everything and lets every handle go, and leaves no
// native list alive, every onDone delivered exactly once, every budget as it began and no allocation but the frame
// pool's idle chunks.
//
// PALLADION_LIFECYCLE_DEPTH: an absolute depth for every world ("6"), or one relative to each world's ("+1", "-2").
// Unset, each world runs at its own depth, lowered by 1 under the address sanitizer and by 2 under the thread
// sanitizer (each sequence runs on one thread, so the thread sanitizer sees little here that release does not; at the
// world's depth the two took 75 s and 360 s on 8 threads, against 4 s in release).
// PALLADION_LIFECYCLE_THREADS: replay threads (default: the hardware's, at most 8).
// PALLADION_LIFECYCLE_WORLDS: a comma-separated subset of the worlds by name.
// PALLADION_LIFECYCLE_ALL_FAILURES=1: every failing sequence printed, not only the shortest of each kind.
#include "symcheck_harness.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <deque>
#include <mutex>
#include <optional>
#include <thread>
#include <tuple>
#include <utility>

namespace palladion::gpu {
namespace {

using namespace testing;
using namespace symharness;

bool resized(const Refusal& r) { return !r; }  // Product::resize answered None

// ---- Worlds -----------------------------------------------------------------------------------------------------------

enum class K : uint8_t {
    Record,          // a: graph
    Begin,           // a: recording, b: list (its one pass recorded; a compute pass's encoder left open)
    End,             // a: recording, b: list (an open encoder ended, then the list)
    OpenWrong,       // a: recording: list 0's pass opened as a compute pass, against its declaration
    Submit,          // a: recording: its next segment (its last when all are submitted)
    SubmitSkip,      // a: recording: the segment after its next
    SubmitPair,      // a, b: recordings: each one's next segment, in one submission
    SubmitBoth,      // a: recording: its next segment and the one after, in one submission
    Complete,        // the oldest pending submission, cleanly
    Fail,            // the oldest pending submission, with the device's verdict
    Drop,            // a: recording
    Release,         // a: recording: the caller's last handle
    ReleaseFrame,    // a: frame
    Reclaim,         //
    Resize,          // a: product: component 0 to the same size (new memory)
    ReleaseProduct,  // a: product: the owner's handle
    Reject,          // the oldest pending submission, cleanly, its first Completed segment rejected in its onSegment hook
    CompleteByMark,  // the oldest pending submission, cleanly, delivered by mark() while its completing thread waits in
                     // the gap before its own delivery (Core::ParkPoint::Finished): a second deliverer
};
const char* kName[] = {"record", "begin", "end", "open-wrong", "submit", "submit-skip", "submit-pair", "submit-both", "complete",
                       "fail", "drop", "release", "release-frame", "reclaim", "resize", "release-product",
                       "reject", "complete-by-mark"};

struct Op {
    K k;
    int a = -1, b = -1;
};

struct GraphT {
    std::string name;
    PassGraph g;
    std::vector<std::pair<int, int>> bind;  // per slot: (product, component), or (-1, -1)
    // Derived from the graph.
    uint32_t segs = 0;
    std::vector<std::vector<uint8_t>> rd, wr;  // [segment][slot]
    std::vector<uint32_t> listSeg;              // each list's segment
    int kept = -1;                              // the frame-local slot it carries or keeps
    bool carries = false, keeps = false;
    bool keptReadback = false;  // the slot it carries or keeps is Readback memory (the CPU reads it in a hook)
    int keptFirstWrite = -1, keptLastWrite = -1, keptLastReadAfterWrite = -1, keptLastRead = -1;
    bool readsCarried(uint32_t s) const {  // reads what the earlier graph left (no write of its own before)
        return carries && rd[s][kept] && (keptFirstWrite < 0 || int(s) <= keptFirstWrite);
    }
    int producedProduct = -1, lastProdSeg = -1;
    std::vector<int> producedComps;          // components bound produced
    std::vector<std::vector<int>> readsProd;  // [segment]: products read (not produced)
};

GraphT makeGraph(std::string name, const Builder& b, std::vector<std::pair<int, int>> bind) {
    GraphT t;
    t.name = std::move(name);
    t.g = b.build();
    t.bind = std::move(bind);
    t.bind.resize(t.g.slots.size(), {-1, -1});
    t.segs = uint32_t(t.g.segments.size());
    t.rd.assign(t.segs, std::vector<uint8_t>(t.g.slots.size(), 0));
    t.wr = t.rd;
    t.listSeg.assign(t.g.lists.size(), 0);
    t.readsProd.assign(t.segs, {});
    for (uint32_t s = 0; s < t.segs; ++s)
        for (uint32_t l = t.g.segments[s].firstList; l < t.g.segments[s].firstList + t.g.segments[s].listCount; ++l) {
            t.listSeg[l] = s;
            for (uint32_t p = t.g.lists[l].firstPass; p < t.g.lists[l].firstPass + t.g.lists[l].passCount; ++p)
                for (uint32_t u = 0; u < t.g.passes[p].useCount; ++u) {
                    const UseDecl& use = t.g.uses[t.g.passes[p].firstUse + u];
                    if (use.access != Access::Write) t.rd[s][use.slot] = 1;
                    if (use.access != Access::Read) t.wr[s][use.slot] = 1;
                }
        }
    for (uint32_t i = 0; i < t.g.slots.size(); ++i) {
        const SlotDecl& sd = t.g.slots[i];
        if (sd.own == Ownership::FrameLocal && (sd.kept || sd.carried)) {
            t.kept = int(i), t.carries = sd.carried, t.keeps = sd.kept, t.keptReadback = sd.memory == Memory::Readback;
            for (uint32_t s = 0; s < t.segs; ++s) {
                if (t.wr[s][i] && t.keptFirstWrite < 0) t.keptFirstWrite = int(s);
                if (t.wr[s][i]) t.keptLastWrite = int(s);
                if (t.rd[s][i]) t.keptLastRead = int(s);
            }
            for (uint32_t s = 0; s < t.segs; ++s)
                if (t.rd[s][i] && t.keptLastWrite >= 0 && int(s) > t.keptLastWrite) t.keptLastReadAfterWrite = int(s);
        }
        if (sd.own == Ownership::SharedDerived && t.bind[i].first >= 0) {
            if (sd.produced) {
                t.producedProduct = t.bind[i].first;
                t.producedComps.push_back(t.bind[i].second);
                for (uint32_t s = 0; s < t.segs; ++s)
                    if (t.wr[s][i]) t.lastProdSeg = std::max(t.lastProdSeg, int(s));
            } else {
                for (uint32_t s = 0; s < t.segs; ++s)
                    if (t.rd[s][i]) t.readsProd[s].push_back(t.bind[i].first);
            }
        }
    }
    return t;
}

enum class Frames : uint8_t { Shared, PerRecording };

struct World {
    std::string name;
    Config cfg;
    std::vector<GraphT> graphs;
    std::vector<std::vector<ComponentDesc>> products;
    Frames frames = Frames::Shared;
    int maxRecordings = 3;
    bool fine = false;  // record leaves the lists to Begin and End
    std::set<K> alphabet;
    int depth = 4;
    bool failedGenerationEmpty = true;  // off: the comparison run (detail::setFailedGenerationEmpty)
    std::vector<std::string> mustReach;  // situations every run of the world reaches (Shared::reached)
};

Config lifecycleConfig(sc::Api api) {
    Config c;
    c.api = api;
    c.reclaimThread = false;
    return c;
}

const std::vector<ComponentDesc> kOne{{SlotKind::Bytes, 256, {}, "a"}};
const std::vector<ComponentDesc> kTwo{{SlotKind::Bytes, 256, {}, "a"}, {SlotKind::Bytes, 256, {}, "b"}};

// A carried slot: a graph that writes the kept slot and reads it in a later segment, one that carries it and reads it,
// one that carries it and overwrites it; one frame. Its memory a parameter: Readback (the CPU reads it in a hook,
// between graphs, so an overwrite waits for that hook) or Scratch (an overwrite goes behind the readers in flight).
World carriedWorld(sc::Api api, Memory mem = Memory::Readback) {
    World w;
    w.name = mem == Memory::Readback ? "carried" : "carried-scratch";
    w.cfg = lifecycleConfig(api);
    const auto kept = [mem](Builder& b) { return b.frame(mem, 256, 7); };
    {
        Builder b;
        const uint32_t k = kept(b), rb = b.readback(256);
        b.slot(k).kept = true;
        b.fill(k);
        b.copy(k, rb);
        b.lists({1}).segments({1});
        w.graphs.push_back(makeGraph("write|read", b, {}));
    }
    {
        Builder b;  // its output a Readback slot, and a timestamp: what an observer reads of a segment
        const uint32_t c = kept(b), out = b.readback(256, 1);
        b.slot(c).carried = true, b.slot(c).kept = true;
        b.compute({{c, R, kStageCompute}, {out, W, kStageCompute}});
        b.timestamp();
        w.graphs.push_back(makeGraph("carry-read", b, {}));
    }
    {
        Builder b;
        const uint32_t c = kept(b);
        b.slot(c).carried = true, b.slot(c).kept = true;
        b.compute({{c, W, kStageCompute}});
        w.graphs.push_back(makeGraph("carry-overwrite", b, {}));
    }
    w.alphabet = {K::Record, K::Submit,   K::SubmitSkip, K::SubmitPair, K::Drop,
                  K::Release, K::Complete, K::Fail,       K::Reject};
    w.depth = 6;
    w.mustReach = {"a segment accepted as already Invalidated",
                   "empty through an earlier empty segment of the same submission",
                   "a submission of empty segments alone (on the device with no lists)",
                   "a submission of empty and non-empty segments",
                   "precedence: a counted refusal in a submission where a segment would have been empty",
                   "a segment its owner rejected"};
    if (mem == Memory::Readback)
        w.mustReach.push_back("an overwrite of a carried Readback slot whose last write will never be submitted");
    return w;
}

// Retries of a two-component product, a frame per recording: a producer that writes in compute in segment 0 and fills
// in segment 1; one that fills and reads its own product in compute in segment 0 and fills again in segment 1 (its
// reads at a stage its writes are not at); a fill-only producer; a reader of component 1.
World retryWorld(sc::Api api) {
    World w;
    w.name = "retry";
    w.cfg = lifecycleConfig(api);
    w.products = {kTwo};
    w.frames = Frames::PerRecording;
    {
        Builder b;
        const uint32_t a = b.product(true), c = b.product(true);
        b.compute({{a, W, kStageCompute}, {c, W, kStageCompute}});
        b.fill(a);
        b.fill(c);
        b.lists({1}).segments({1});
        w.graphs.push_back(makeGraph("produce|refill", b, {{0, 0}, {0, 1}}));
    }
    {
        Builder b;
        const uint32_t a = b.product(true), c = b.product(true), s = b.scratch();
        b.fill(a);
        b.fill(c);
        b.compute({{a, R, kStageCompute}, {c, R, kStageCompute}, {s, W, kStageCompute}});
        b.fill(a);
        b.fill(c);
        b.lists({3}).segments({1});
        w.graphs.push_back(makeGraph("fill+read|refill", b, {{0, 0}, {0, 1}, {-1, -1}}));
    }
    {
        Builder b;
        const uint32_t a = b.product(true), c = b.product(true);
        b.fill(a);
        b.fill(c);
        w.graphs.push_back(makeGraph("fill", b, {{0, 0}, {0, 1}}));
    }
    {
        Builder b;
        const uint32_t q = b.product(false), s = b.scratch();
        b.compute({{q, R, kStageCompute}, {s, W, kStageCompute}});
        w.graphs.push_back(makeGraph("read-b", b, {{0, 1}}));
    }
    w.alphabet = {K::Record, K::Submit, K::Drop, K::Complete};
    w.depth = 7;
    w.mustReach = {"a segment accepted as already Invalidated",
                   "a submission of empty segments alone (on the device with no lists)"};
    return w;
}

// The components of a two-component product: a producer of both (two segments), a producer of component 0 alone, a
// reader of component 1, with failure, resize, release and the reclaim step. A frame per recording.
World componentsWorld(sc::Api api) {
    World w = retryWorld(api);
    w.name = "components";
    w.graphs.erase(w.graphs.begin() + 1, w.graphs.begin() + 3);  // the first producer and the reader
    {
        Builder b;
        const uint32_t a = b.product(true);
        b.fill(a);
        w.graphs.push_back(makeGraph("produce-a-alone", b, {{0, 0}}));
    }
    w.alphabet = {K::Record, K::Submit, K::SubmitSkip, K::Release, K::Complete, K::Fail, K::Resize,
                  K::ReleaseProduct, K::Reclaim};
    w.depth = 6;
    // A failure with the producer's last write still in flight: the Failed generation's key.
    w.mustReach.push_back("a reader of a generation Failed in the product's state, not replaced: empty");
    return w;
}

// A list begun and left unended: a producer whose segment has two lists (a fill of the product; a compute pass that
// reads it, its encoder left open), recorded list by list, with the frame, the product and the handles released in
// every order and the reclaim step between.
World listWorld(sc::Api api) {
    World w;
    w.name = "list";
    w.cfg = lifecycleConfig(api);
    w.products = {kOne};
    w.fine = true;
    w.maxRecordings = 2;
    {
        Builder b;
        const uint32_t p = b.product(true), s = b.scratch();
        b.fill(p);
        b.compute({{p, R, kStageCompute}, {s, W, kStageCompute}});
        b.lists({1});
        w.graphs.push_back(makeGraph("fill;read", b, {{0, 0}}));
    }
    w.alphabet = {K::Record,  K::Begin, K::End, K::OpenWrong, K::Submit, K::Drop, K::Release, K::ReleaseFrame,
                  K::Reclaim, K::ReleaseProduct, K::Complete};
    w.depth = 6;
    return w;
}

// Three recordings mixed: one frame, a product and a kept slot; a graph that writes the kept slot and reads it in a
// later segment, a reader of the product that carries the slot, and a producer of the product that carries the slot
// and overwrites it (so a producer can depend on another recording's write); two recordings' segments in one
// submission.
World mixedWorld(sc::Api api) {
    World w;
    w.name = "mixed";
    w.cfg = lifecycleConfig(api);
    w.products = {kOne};
    {
        Builder b;
        const uint32_t k = b.scratch(256, 7), s = b.scratch(256, 1);
        b.slot(k).kept = true;
        b.fill(k);
        b.compute({{k, R, kStageCompute}, {s, W, kStageCompute}});
        b.lists({1}).segments({1});
        w.graphs.push_back(makeGraph("write|read", b, {}));
    }
    {
        Builder b;
        const uint32_t p = b.product(false), c = b.scratch(256, 7), s = b.scratch(256, 1);
        b.slot(c).carried = true, b.slot(c).kept = true;
        b.compute({{p, R, kStageCompute}, {c, R, kStageCompute}, {s, W, kStageCompute}});
        w.graphs.push_back(makeGraph("read-both", b, {{0, 0}}));
    }
    {
        Builder b;
        const uint32_t p = b.product(true), c = b.scratch(256, 7);
        b.slot(c).carried = true, b.slot(c).kept = true;
        b.fill(p);
        b.compute({{c, W, kStageCompute}});
        w.graphs.push_back(makeGraph("produce+overwrite", b, {{0, 0}}));
    }
    w.alphabet = {K::Record, K::Submit, K::SubmitPair, K::Drop, K::Complete, K::Fail, K::Reject};
    w.depth = 6;
    w.mustReach = {"a segment accepted as already Invalidated",
                   "a submission of empty segments alone (on the device with no lists)",
                   "a reader of a producer emptied at an earlier submit, submitted alone: empty",
                   "a segment its owner rejected"};
    return w;
}

// A recording's segments against another recording's product, a frame shared: a producer, a two-segment producer, a
// reader whose second segment reads the product (its first independent), and one whose first does (its second
// independent); a recording's next two segments in one submission, rejection and failure. It reaches what a pair of
// recordings cannot: an empty segment with segments left, the cascade inside one recording, a rejected segment before
// an empty one in one submission, and a producer's last write in flight after its earlier segment failed.
World segmentsWorld(sc::Api api) {
    World w;
    w.name = "segments";
    w.cfg = lifecycleConfig(api);
    w.products = {kOne};
    {
        Builder b;
        b.fill(b.product(true));
        w.graphs.push_back(makeGraph("produce", b, {{0, 0}}));
    }
    {
        Builder b;
        const uint32_t p = b.product(true);
        b.fill(p);
        b.fill(p);
        b.lists({1}).segments({1});
        w.graphs.push_back(makeGraph("produce|produce", b, {{0, 0}}));
    }
    {
        Builder b;
        const uint32_t p = b.product(false), s = b.scratch(256, 1);
        b.fill(s);
        b.compute({{p, R, kStageCompute}, {s, W, kStageCompute}});
        b.lists({1}).segments({1});
        w.graphs.push_back(makeGraph("fill|read-p", b, {{0, 0}, {-1, -1}}));
    }
    {
        Builder b;
        const uint32_t p = b.product(false), s = b.scratch(256, 1);
        b.compute({{p, R, kStageCompute}, {s, W, kStageCompute}});
        b.fill(s);
        b.lists({1}).segments({1});
        w.graphs.push_back(makeGraph("read-p|fill", b, {{0, 0}, {-1, -1}}));
    }
    w.alphabet = {K::Record, K::Submit, K::SubmitBoth, K::Drop, K::Complete, K::Fail, K::Reject, K::CompleteByMark};
    w.depth = 6;
    w.mustReach = {"a completion delivered by mark() while its completing thread waited before its own delivery",
                   "an empty segment with segments left: its recording Refused, no error counted",
                   "empty through an earlier empty segment of the same submission",
                   "onDone of a recording with a rejected segment and a later empty one",
                   "a reader of a generation Failed in the product's state, not replaced: empty"};
    return w;
}

// ---- The model ----------------------------------------------------------------------------------------------------------

enum class PS : uint8_t { Empty, Producing, Complete, Failed, Unknown };
const char* psName(PS s) {
    switch (s) {
        case PS::Empty: return "Empty";
        case PS::Producing: return "Producing";
        case PS::Complete: return "Complete";
        case PS::Failed: return "Failed";
        default: return "Unknown";
    }
}
PS fromProductState(ProductState s) {
    switch (s) {
        case ProductState::Empty: return PS::Empty;
        case ProductState::Producing: return PS::Producing;
        case ProductState::Complete: return PS::Complete;
        case ProductState::Failed: return PS::Failed;
        default: return PS::Unknown;
    }
}
const char* rsName(RecordingState s) {
    switch (s) {
        case RecordingState::Recording: return "Recording";
        case RecordingState::Submitted: return "Submitted";
        case RecordingState::Done: return "Done";
        case RecordingState::Refused: return "Refused";
        default: return "Dropped";
    }
}

struct SegRef {
    int rec = -1, seg = -1;
    bool operator==(const SegRef& o) const { return rec == o.rec && seg == o.seg; }
};
enum Tri : uint8_t { No, Yes, Unknown };
enum class Stop : uint8_t { None, Refused, Dropped };
enum Out : int8_t { NotYet = -1, OCompleted = 0, OFailed = 1, OInvalidated = 2, OUnknown = 3 };

struct MProduct {
    PS st = PS::Empty;
    int producer = -1, gen = 0;
    bool handle = true;
};
struct MKept {
    Tri valid = No;  // kept by the frame's previous recording
    std::string why;  // Unknown: which case gpu.h leaves unstated
    SegRef writer;
    std::vector<SegRef> readers;  // of what it holds, one (the last reading segment) per recording
};
struct MFrame {
    bool released = false;
    MKept kept;
};
struct MRec {
    int graph = 0, frame = 0;
    bool handle = true, atRecord = false;
    Stop stop = Stop::None;
    bool failed = false;  // a segment of it failed or was invalidated: no more of it is submitted
    int next = 0, completed = 0;
    std::vector<int8_t> out;   // per segment
    std::vector<uint8_t> empty;       // per segment: accepted as already Invalidated (runs nothing)
    std::vector<uint8_t> wouldFire;   // per segment: the comparison run's reads
    std::vector<uint8_t> rejected;    // per segment: its owner rejected it in its onSegment hook
    int onDone = 0;
    bool stateAdopted = false;
    std::vector<uint8_t> begun, ended;
    SegRef carriedWriter;
    Tri carriedValid = No;
    std::vector<SegRef> carriedReaders;
    std::vector<std::tuple<PS, int, int>> bound;  // per product: state, producer, generation when recorded
};

struct MSub {
    std::vector<SegRef> refs;
    bool allEmpty = false;  // of empty segments alone: on the device with no lists, completed as any other
};

struct Counters {
    int done = 0;
    std::vector<int> events;    // per segment: onSegment calls
    std::vector<int> outcome;   // per segment: the event's outcome
    std::vector<int> readable;  // per segment: inside its hook, the Readback slots it last wrote were readable (-1: none)
    std::vector<int> rejected;  // per segment: the hook rejected it
    std::vector<int> settledInHook;  // per segment: Recording::settled said true inside its own hook
    int doneOutcome = -1;            // onDone's outcome
    bool notDelivering = false;      // a segment's hook ran on a thread not in the Delivering role
};

struct Failure {
    std::string sequence, what;
};
struct Shared {
    std::mutex m;
    std::map<std::string, std::pair<size_t, std::string>> unstated;  // case -> (length, shortest sequence)
    std::vector<Failure> failures;
    std::map<std::string, std::pair<size_t, std::string>> failureKinds;  // first line -> (count, shortest sequence)
    std::map<std::string, std::pair<size_t, std::string>> findings;      // case -> (count, shortest sequence)
    struct Reach {
        size_t count = 0, ops = ~size_t(0);
        std::string shortest;
    };
    std::map<std::string, Reach> reached;  // situation -> how often, and the shortest sequence that reaches it
    std::atomic<uint64_t> sequences{0}, maxOps{0};
};

std::string recName(int r) { return std::string(1, char('A' + r)); }
// A text with its numbers (recording ids, which differ between sequences) as '#', for a case's key.
std::string generic(const std::string& s) {
    std::string o;
    for (char ch : s)
        if (ch >= '0' && ch <= '9') {
            if (o.empty() || o.back() != '#') o += '#';
        } else {
            o += ch;
        }
    return o;
}

// One replay: a new trace device, the operations in order, the model beside it.
class Run {
public:
    Run(const World& w, Shared& sh) : w_(w), sh_(sh) {
        h_ = std::make_unique<Harness>(w.cfg, 1, true);
        Device& d = h_->d();
        Budget* b[4] = {&d.residentBudget(), &d.derivedBudget(), &d.frameBudget(), &d.surfaceBudget()};
        for (int i = 0; i < 4; ++i) used0_[i] = b[i]->used();
        live0_ = h_->trace().liveAllocations() - h_->trace().framePool().chunks;
        if (!w.failedGenerationEmpty) detail::setFailedGenerationEmpty(d, false);
        for (const auto& comps : w.products) {
            prods_.push_back(d.product(d.derivedBudget(), comps, "prod" + std::to_string(prods_.size())));
            mp_.push_back({});
        }
        if (w.frames == Frames::Shared) {
            frames_.push_back(h_->admit());
            weakFrames_.push_back(frames_.back());
            mf_.push_back({});
        }
    }
    ~Run() {
        // Handles before the device; the harness completes what is pending (the close's contract).
        dying_ = true;
        enc_.clear();
        recs_.clear();
        frames_.clear();
        prods_.clear();
        h_.reset();
    }

    bool failed() const { return !fail_.empty(); }
    const std::string& failure() const { return fail_; }
    std::string sequence() const {
        std::string s;
        for (size_t i = 0; i < seq_.size(); ++i) {
            if (i == opsInPrefix_ && closing_) s += " || closer:";
            s += (i ? " " : "") + seq_[i];
        }
        return s;
    }

    // The operations the alphabet allows now, in a fixed order.
    std::vector<Op> candidates() const {
        std::vector<Op> c;
        auto has = [&](K k) { return w_.alphabet.count(k) != 0; };
        if (has(K::Record) && int(mr_.size()) < w_.maxRecordings)
            for (size_t g = 0; g < w_.graphs.size(); ++g) {
                const GraphT& t = w_.graphs[g];
                bool ok = true;
                for (const auto& [p, comp] : t.bind)
                    if (p >= 0 && !mp_[p].handle) ok = false;
                if (ok) c.push_back({K::Record, int(g)});
            }
        for (size_t r = 0; r < mr_.size(); ++r) {
            const MRec& m = mr_[r];
            if (!m.handle) continue;
            const GraphT& t = w_.graphs[m.graph];
            const bool live = m.stop == Stop::None && !m.failed;
            if (w_.fine && !m.atRecord) {  // a recording refused at record has no lists (gpu.h, Recording::lists)
                // A list's first pass, on a live recording and (refused, counting nothing) on a stopped one.
                for (size_t l = 0; l < t.g.lists.size(); ++l)
                    if (!m.begun[l] && !m.ended[l] && int(t.listSeg[l]) >= m.next)
                        c.push_back({K::Begin, int(r), int(l)});
                if (live && has(K::OpenWrong) && !m.begun[0]) c.push_back({K::OpenWrong, int(r)});
                // A list's end, and on a live recording also before its pass is recorded (refused).
                for (size_t l = 0; l < t.g.lists.size(); ++l)
                    if ((m.begun[l] || live) && !m.ended[l] && int(t.listSeg[l]) >= m.next)
                        c.push_back({K::End, int(r), int(l)});
            }
            if (has(K::Submit)) c.push_back({K::Submit, int(r)});
            if (has(K::SubmitSkip) && m.next + 1 < int(t.segs)) c.push_back({K::SubmitSkip, int(r)});
            if (has(K::SubmitBoth) && m.next + 1 < int(t.segs)) c.push_back({K::SubmitBoth, int(r)});
            if (has(K::SubmitPair) && m.next < int(t.segs))
                for (size_t s = 0; s < mr_.size(); ++s)
                    if (s != r && mr_[s].handle && mr_[s].next < int(w_.graphs[mr_[s].graph].segs))
                        c.push_back({K::SubmitPair, int(r), int(s)});
            if (has(K::Drop) && m.stop == Stop::None && !m.failed && !(m.next == int(t.segs) && m.completed == m.next))
                c.push_back({K::Drop, int(r)});
            if (has(K::Release)) c.push_back({K::Release, int(r)});
        }
        if (!mpending_.empty()) {
            if (has(K::Complete)) c.push_back({K::Complete});
            if (has(K::Fail)) c.push_back({K::Fail});
            if (has(K::Reject)) c.push_back({K::Reject});
            if (has(K::CompleteByMark)) c.push_back({K::CompleteByMark});
        }
        if (has(K::ReleaseFrame))
            for (size_t f = 0; f < mf_.size(); ++f)
                if (!mf_[f].released) c.push_back({K::ReleaseFrame, int(f)});
        if (has(K::Reclaim)) c.push_back({K::Reclaim});
        for (size_t p = 0; p < mp_.size(); ++p) {
            if (!mp_[p].handle) continue;
            if (has(K::Resize)) c.push_back({K::Resize, int(p)});
            if (has(K::ReleaseProduct)) c.push_back({K::ReleaseProduct, int(p)});
        }
        return c;
    }

    std::string opName(const Op& o) const {
        std::string s = kName[int(o.k)];
        switch (o.k) {
            case K::Record: return s + "(" + w_.graphs[o.a].name + ")=" + recName(int(mr_.size()));
            case K::Begin:
            case K::End: return s + "(" + recName(o.a) + "." + std::to_string(o.b) + ")";
            case K::SubmitPair: return s + "(" + recName(o.a) + "," + recName(o.b) + ")";
            case K::Complete:
            case K::Fail:
            case K::Reject:
            case K::CompleteByMark:
            case K::Reclaim: return s;
            case K::ReleaseFrame: return s + "(" + std::to_string(o.a) + ")";
            case K::Resize:
            case K::ReleaseProduct: return s + "(prod" + std::to_string(o.a) + ")";
            default: return s + "(" + recName(o.a) + ")";
        }
    }

    // Applies one operation to the core and the model, and checks them against each other. False at the first
    // disagreement or broken invariant (failure() says which).
    bool apply(const Op& o) {
        if (failed()) return false;
        seq_.push_back(opName(o));
        if (!closing_) opsInPrefix_ = seq_.size();
        allowLists(o);
        armWaiters();
        switch (o.k) {
            case K::Record: record(o.a); break;
            case K::Begin: begin(o.a, o.b); break;
            case K::End: end(o.a, o.b); break;
            case K::OpenWrong: openWrong(o.a); break;
            case K::Submit: {
                const MRec& m = mr_[o.a];
                const int segs = int(w_.graphs[m.graph].segs);
                submit({{o.a, m.next < segs ? m.next : segs - 1}});
                break;
            }
            case K::SubmitSkip: submit({{o.a, mr_[o.a].next + 1}}); break;
            case K::SubmitPair: submit({{o.a, mr_[o.a].next}, {o.b, mr_[o.b].next}}); break;
            case K::SubmitBoth: submit({{o.a, mr_[o.a].next}, {o.a, mr_[o.a].next + 1}}); break;
            case K::Complete: complete(false); break;
            case K::Fail: complete(true); break;
            case K::Reject: complete(false, true); break;
            case K::CompleteByMark: complete(false, false, true); break;
            case K::Drop: drop(o.a, false); break;
            case K::Release: drop(o.a, true); break;
            case K::ReleaseFrame: {  // the handle is kept: a record on a released frame is generated
                frames_[o.a]->release();
                mf_[o.a].released = true;
                break;
            }
            case K::Reclaim: {
                const bool ok = h_->d().reclaim().allowed;
                if (!ok) disagree("reclaim on the owner's thread returned false (gpu.h, Device::reclaim)");
                break;
            }
            case K::Resize: resize(o.a); break;
            case K::ReleaseProduct: {
                prods_[o.a].reset();
                mp_[o.a].handle = false;
                break;
            }
        }
        if (!failed()) checkState();
        return !failed();
    }

    // The end of a sequence: the closer, the checker, the wind-down.
    void finish() {
        if (failed()) return;
        closing_ = true;
        // Lists: every live recording's lists recorded and ended.
        if (w_.fine)
            for (size_t r = 0; r < mr_.size() && !failed(); ++r) {
                const MRec& m = mr_[r];
                if (!m.handle || m.stop != Stop::None || m.failed) continue;
                for (size_t l = 0; l < w_.graphs[m.graph].g.lists.size() && !failed(); ++l) {
                    if (mr_[r].stop != Stop::None || mr_[r].failed) break;
                    if (!mr_[r].begun[l] && int(w_.graphs[m.graph].listSeg[l]) >= mr_[r].next)
                        apply({K::Begin, int(r), int(l)});
                    if (mr_[r].begun[l] && !mr_[r].ended[l]) apply({K::End, int(r), int(l)});
                }
            }
        // Segments: what each live recording still has, accepted ones first.
        for (int guard = 0; guard < 64 && !failed(); ++guard) {
            std::vector<int> left;
            for (size_t r = 0; r < mr_.size(); ++r) {
                const MRec& m = mr_[r];
                if (m.handle && m.stop == Stop::None && !m.failed && m.next < int(w_.graphs[m.graph].segs))
                    left.push_back(int(r));
            }
            if (left.empty()) break;
            int pick = left.front();
            for (int r : left)
                if (predictSubmit({{r, mr_[r].next}}).verdict == Verdict::Accept) {
                    pick = r;
                    break;
                }
            apply({K::Submit, pick});
        }
        if (failed()) return;
        // The checker, on every lowering's commands as recorded.
        {
            const sc::Program p = h_->program();
            const auto v = sc::check(p);
            if (!v.empty()) {
                std::string s = "the symbolic checker found " + std::to_string(v.size()) + " hazard(s):\n";
                for (size_t i = 0; i < v.size() && i < 3; ++i) s += "  " + v[i].what + "\n";
                s += sc::describe(p);
                disagree(s);
                return;
            }
        }
        // The wind-down.
        while (!mpending_.empty() && !failed()) apply({K::Complete});
        for (size_t r = 0; r < mr_.size() && !failed(); ++r)
            if (mr_[r].handle) apply({K::Release, int(r)});
        for (size_t f = 0; f < mf_.size() && !failed(); ++f)
            if (!mf_[f].released) apply({K::ReleaseFrame, int(f)});
        for (auto& f : frames_) f.reset();
        for (size_t p = 0; p < mp_.size() && !failed(); ++p)
            if (mp_[p].handle) apply({K::ReleaseProduct, int(p)});
        if (failed()) return;
        if (!h_->d().reclaim()) return disagree("the wind-down's reclaim returned false");
        checkState();
        if (failed()) return;
        auto& t = h_->trace();
        for (size_t r = 0; r < mr_.size(); ++r)
            if (ctr_[r]->done != 1)
                return disagree("after the wind-down, " + recName(int(r)) + "'s onDone was delivered " +
                                std::to_string(ctr_[r]->done) + " times");
        if (t.nativeListsAlive() != submittedLists())
            return disagree("after the wind-down, " + std::to_string(t.nativeListsAlive()) +
                            " native list(s) alive, and the submissions' records hold " +
                            std::to_string(submittedLists()));
        Device& d = h_->d();
        Budget* b[4] = {&d.residentBudget(), &d.derivedBudget(), &d.frameBudget(), &d.surfaceBudget()};
        for (int i = 0; i < 4; ++i)
            if (b[i]->used() != used0_[i])
                return disagree("after the wind-down, budget " + b[i]->name() + " uses " + std::to_string(b[i]->used()) +
                                " bytes, " + std::to_string(used0_[i]) + " before");
        // What a product let go with a frame in flight is kept for the next (gpu.h, "Release").
        const uint64_t live = t.liveAllocations() - t.framePool().idleChunks - d.outstanding().spareRanges;
        if (live != live0_)
            return disagree("after the wind-down, " + std::to_string(live) +
                            " allocations alive beside the frame pool's idle chunks and what is kept, " +
                            std::to_string(live0_) + " when the device opened");
        // And the device gives that back: under a limit nothing fits, one step frees it.
        const uint64_t limit = d.derivedBudget().limit();
        d.derivedBudget().setLimit(1);
        d.reclaim();
        d.derivedBudget().setLimit(limit);
        const uint64_t left = t.liveAllocations() - t.framePool().idleChunks;
        if (left != live0_ || d.outstanding().spareRanges || d.outstanding().pendingFrees)
            return disagree("after the wind-down, " + std::to_string(left) +
                            " allocations alive beside the frame pool's idle chunks once what was kept was freed, " +
                            std::to_string(live0_) + " when the device opened");
    }

private:
    enum class Verdict : uint8_t { Accept, Refuse, Unstated };
    struct Prediction {
        Verdict verdict = Verdict::Accept;
        int offender = -1;
        std::vector<std::string> names;  // texts the refusal may name, one of them (empty: unchecked)
        std::string notNamed;            // a text the refusal must not hold
        std::string unstated;  // the case, when Unstated
        std::vector<SegRef> empty;      // accepted as already Invalidated (gpu.h, Outcome)
        bool cascade = false;           // one of them empty through an earlier empty segment of this submission
        bool emptyBeforeRefusal = false;  // refused for a caller's mistake where a segment would have been empty
        bool failedGenKey = false;      // empty by the Failed generation's key alone
        bool readbackNeverWritten = false;  // an overwrite of a carried Readback slot whose writer never runs
        std::vector<SegRef> wouldFire;  // the comparison run: readers that key would have emptied
    };

    // ---- Bookkeeping ----
    void disagree(const std::string& what) {
        if (fail_.empty()) fail_ = what;
    }
    void unstated(const std::string& what) {
        const std::string s = sequence();
        std::lock_guard<std::mutex> l(sh_.m);
        auto it = sh_.unstated.find(what);
        if (it == sh_.unstated.end() || seq_.size() < it->second.first ||
            (seq_.size() == it->second.first && s < it->second.second))
            sh_.unstated[what] = {seq_.size(), s};
    }
    // A disagreement between the core and gpu.h's sentence that this file reports instead of failing on, because it is
    // listed in kAwaitingRuling (below): the core's answer is adopted.
    void finding(const std::string& what) {
        const std::string s = sequence();
        std::lock_guard<std::mutex> l(sh_.m);
        auto it = sh_.findings.find(what);
        if (it == sh_.findings.end()) sh_.findings[what] = {1, s};
        else {
            ++it->second.first;
            if (s.size() < it->second.second.size()) it->second.second = s;
        }
    }
    // A situation the check must show it reaches, with the shortest sequence that does.
    void reached(const std::string& what) {
        const std::string s = sequence();
        std::lock_guard<std::mutex> l(sh_.m);
        Shared::Reach& r = sh_.reached[what];
        ++r.count;
        if (seq_.size() < r.ops || (seq_.size() == r.ops && s < r.shortest)) r.ops = seq_.size(), r.shortest = s;
    }
    bool closed(const MRec& m) const {
        return m.stop != Stop::None || m.failed || m.next == int(w_.graphs[m.graph].segs);
    }
    bool closedEarly(const MRec& m) const { return m.stop != Stop::None || m.failed; }
    void deliverDone() {
        for (MRec& m : mr_)
            if (m.onDone == 0 && closed(m) && m.completed == m.next) m.onDone = 1;
    }
    // A recording stopped before submitting some segments: what gpu.h does not say about a kept slot or a product
    // whose last write lay in one of them.
    void stopped(int r) {
        MRec& m = mr_[r];
        const GraphT& t = w_.graphs[m.graph];
        if (t.producedProduct >= 0) {
            MProduct& p = mp_[t.producedProduct];
            // gpu.h, ProductState::Failed: "or its producer stopped before submitting the segment holding its last
            // write".
            if (p.producer == r && p.st == PS::Producing && t.lastProdSeg >= m.next) p.st = PS::Failed;
        }
        if (w_.frames == Frames::Shared) {
            MKept& k = mf_[m.frame].kept;
            // gpu.h, Bindings: "a kept slot whose last write lies in a segment that will never be submitted is no
            // longer kept".
            if (k.writer.rec == r && k.writer.seg >= m.next) k.valid = No;
        }
    }

    // ---- record ----
    void record(int gi) {
        const GraphT& t = w_.graphs[gi];
        Device& d = h_->d();
        const int r = int(mr_.size());
        std::shared_ptr<Frame> frame;
        int fi = 0;
        if (w_.frames == Frames::Shared) {
            frame = frames_[0];
        } else {
            frame = h_->admit();
            fi = int(frames_.size());
            frames_.push_back(frame);
            weakFrames_.push_back(frame);
            mf_.push_back({});
        }
        Bindings b;
        b.slots.resize(t.g.slots.size());
        for (size_t i = 0; i < t.bind.size(); ++i)
            if (t.bind[i].first >= 0) b.slots[i] = {prods_[t.bind[i].first], uint32_t(t.bind[i].second), nullptr, 0};
        const uint64_t errs = d.errorCount();
        auto rec = d.record(frame, t.g, b);
        auto c = std::make_shared<Counters>();
        c->events.assign(t.segs, 0);
        c->outcome.assign(t.segs, -1);
        c->readable.assign(t.segs, -1);
        c->rejected.assign(t.segs, 0);
        c->settledInHook.assign(t.segs, 0);
        const bool refused = rec->state() != RecordingState::Recording;
        const std::string refusal = rec->refusal();
        rec->onDone([c, this, r](const Completion& x) {
            ++c->done;
            c->doneOutcome = int(x.outcome);
            hookCheck("in " + recName(r) + "'s onDone");
            markWitness();
        });
        // Inside the hook, where an owner reads a Readback slot to give its verdict (gpu.h, Recording::readback), the
        // slots whose last write lies in this segment are read.
        std::vector<std::vector<uint32_t>> lastWrites(t.segs);
        for (uint32_t sl = 0; sl < t.g.slots.size(); ++sl)
            if (t.g.slots[sl].own == Ownership::FrameLocal && t.g.slots[sl].memory == Memory::Readback)
                for (int s = int(t.segs) - 1; s >= 0; --s)
                    if (t.wr[s][sl]) {
                        lastWrites[s].push_back(sl);
                        break;
                    }
        Recording* raw = rec.get();  // alive inside its own hook
        rec->onSegment([c, raw, lastWrites, this](SegmentEvent& e) {
            const uint32_t s = e.segment();
            if (s < c->events.size()) {
                ++c->events[s];
                c->outcome[s] = int(e.completion().outcome);
                // gpu.h, Recording::settled: "completed, and its onSegment hook returned (false inside it)".
                c->settledInHook[s] = raw->settled(s) ? 1 : 0;
                // gpu.h, the Delivering role: a segment's hook, an empty one's included, runs delivering and, under
                // Derived, never inside the submit that made it. This manual trace device has no completion thread
                // (the test's complete() delivers); "on the completion thread, never the submitter's" is asserted on
                // the threaded trace device and on hardware (battery/errors_test.cpp, EmptySubmissions).
                if (detail::role() != detail::Role::Delivering || inSubmit_) c->notDelivering = true;
                markWitness();
                if (!lastWrites[s].empty()) {
                    c->readable[s] = 1;
                    for (uint32_t sl : lastWrites[s]) c->readable[s] &= !raw->readback(sl).empty();
                }
                // K::Reject: the owner's verdict on the first segment of the submission that Completed (the event's
                // outcome is the device's; the rejection makes the segment as a Failed one: gpu.h, SegmentEvent).
                if (rejectArmed_ && e.completion().outcome == Outcome::Completed) {
                    rejectArmed_ = false;
                    c->rejected[s] = 1;
                    e.reject("the owner's verdict");
                }
            }
        });
        recs_.push_back(rec);
        ctr_.push_back(c);
        enc_.push_back(std::vector<PassEncoder*>(t.g.lists.size(), nullptr));
        MRec m;
        m.graph = gi, m.frame = fi;
        m.out.assign(t.segs, NotYet);
        m.empty.assign(t.segs, 0);
        m.wouldFire.assign(t.segs, 0);
        m.rejected.assign(t.segs, 0);
        m.begun.assign(t.g.lists.size(), 0);
        m.ended.assign(t.g.lists.size(), 0);
        m.bound.assign(mp_.size(), {PS::Empty, -1, 0});
        if (w_.frames == Frames::PerRecording) {
            frame->release();
            frames_[fi].reset();
            mf_[fi].released = true;
        }
        // The prediction: the checks gpu.h lists for record ("Checked at record", Bindings).
        std::vector<std::pair<std::string, std::string>> reasons;  // (rule, a text its refusal names)
        std::string why;
        // gpu.h, Device::record: "a Recording already Refused ..., a frame already released among them".
        if (w_.frames == Frames::Shared && mf_[fi].released) reasons.push_back({"a released frame", ""});
        if (t.carries) {
            const MKept& k = mf_[fi].kept;
            // gpu.h, Bindings: "a carried slot's key is one the frame's previous recording left kept (a failure, a
            // rejection or a stop may have dropped it ...)".
            if (k.valid == No) reasons.push_back({"a carried key the previous recording did not leave kept", ""});
            if (k.valid == Unknown) why = "record of a graph that carries a slot after " + k.why;
        }
        if (t.producedProduct >= 0) {
            const MProduct& p = mp_[t.producedProduct];
            // gpu.h, Bindings: "a graph that binds a product produced binds every component of it (refused by the
            // product's name and the component left out)".
            if (t.producedComps.size() != w_.products[t.producedProduct].size())
                reasons.push_back({"a producer of some components", prods_[t.producedProduct]->label()});
            // gpu.h, Bindings: "a produced slot's product is one nothing has produced or one whose producer failed".
            if (p.st == PS::Producing || p.st == PS::Complete)
                reasons.push_back({"a producer of a product being produced or complete", ""});
            if (p.st == PS::Unknown) why = "record of a producer of a product whose state gpu.h leaves unstated";
        }
        // gpu.h, ProductState: "A reader of a product that is Empty or Failed when it is recorded is refused at record,
        // by the product's name ...: a Failed product's reader with no error counted ...; an Empty product's with one
        // counted". A caller's mistake beside a Failed product's reader is refused and counted by the mistake.
        std::string failedReader;
        for (size_t s = 0; s < t.segs; ++s)
            for (int p : t.readsProd[s]) {
                const PS st = mp_[p].st;
                if (st == PS::Empty) reasons.push_back({"a reader of an Empty product", "prod" + std::to_string(p)});
                else if (st == PS::Failed && failedReader.empty()) failedReader = "prod" + std::to_string(p);
                else if (st == PS::Unknown) why = "record of a reader of a product whose state gpu.h leaves unstated";
            }
        const bool uncounted = reasons.empty() && !failedReader.empty();
        if (uncounted) reasons.push_back({"a reader of a Failed product", failedReader});
        if (!why.empty()) {
            unstated(why + (refused ? " [the core refuses: " + generic(refusal) + "]" : " [the core accepts]"));
        } else if (refused != !reasons.empty()) {
            std::string rs;
            for (auto& [rule, n] : reasons) rs += rule + "; ";
            disagree("record " + (refused ? "refused (" + refusal + ")" : std::string("accepted")) + ", the model " +
                     (reasons.empty() ? std::string("accepts") : "refuses: " + rs));
            return;
        } else if (refused && reasons.size() == 1 && !reasons[0].second.empty() &&
                   refusal.find(reasons[0].second) == std::string::npos) {
            disagree("record refused, but not by the name '" + reasons[0].second + "': " + refusal);
            return;
        }
        if (refused) {
            // gpu.h, Device::record: "a Recording already Refused with the rule broken (a counted error, delivered by
            // its onDone)"; onDone: "at once when it had submitted none".
            if (refusal.empty()) disagree("a recording refused at record names no rule");
            // gpu.h, Recording::lists: "A recording refused at record has none: lists() is 0, and list() is null."
            if (rec->lists() != 0 || rec->list(0) != nullptr)
                disagree("a recording refused at record has lists (" + std::to_string(rec->lists()) + ")");
            if (d.errorCount() != errs + (uncounted ? 0 : 1))
                disagree("a refusal at record counted " + std::to_string(d.errorCount() - errs) + " errors, not " +
                         (uncounted ? "none (a reader of a Failed product)" : "one"));
            m.atRecord = true, m.stop = Stop::Refused;
            // gpu.h, Bindings: "a recording refused at record is not the frame's previous recording": the frame's
            // kept slots are as they were.
            mr_.push_back(m);
            errors_ = d.errorCount();
            deliverDone();
            return;
        }
        // Accepted: what it binds.
        if (t.carries) {
            const MKept& k = mf_[fi].kept;
            m.carriedWriter = k.writer, m.carriedValid = k.valid == Unknown ? Unknown : Yes;
            m.carriedReaders = k.readers;
        }
        for (size_t s = 0; s < t.segs; ++s)
            for (int p : t.readsProd[s]) m.bound[p] = {mp_[p].st, mp_[p].producer, mp_[p].gen};
        if (t.producedProduct >= 0) {
            MProduct& p = mp_[t.producedProduct];
            p.st = PS::Producing, p.producer = r, ++p.gen;
        }
        if (w_.frames == Frames::Shared) {
            MKept& k = mf_[fi].kept;
            if (t.kept >= 0 && t.keeps) {
                if (t.keptLastWrite >= 0) {
                    k.valid = Yes, k.writer = {r, t.keptLastWrite}, k.readers.clear();
                    if (t.keptLastReadAfterWrite >= 0) k.readers.push_back({r, t.keptLastReadAfterWrite});
                } else {
                    if (k.valid != Unknown) k.valid = Yes;
                    if (t.keptLastRead >= 0) k.readers.push_back({r, t.keptLastRead});
                }
            } else {
                k = {};
            }
        }
        mr_.push_back(m);
        errors_ = d.errorCount();
        if (!w_.fine && !recordLists(r)) disagree("a live recording's lists did not record whole");
    }

    bool recordLists(int r) {
        Recording& rec = *recs_[r];
        const GraphT& t = w_.graphs[mr_[r].graph];
        for (uint32_t l = 0; l < t.g.lists.size(); ++l) {
            List* list = rec.list(l);
            for (uint32_t p = t.g.lists[l].firstPass; p < t.g.lists[l].firstPass + t.g.lists[l].passCount; ++p)
                if (!recordPass(*list, t.g, p, nullptr)) return false;
            if (!list->end()) return false;
            mr_[r].begun[l] = mr_[r].ended[l] = 1;
        }
        return true;
    }
    // Records pass p; a compute pass's encoder is ended unless `keep` takes it.
    static bool recordPass(List& list, const PassGraph& g, uint32_t p, PassEncoder** keep) {
        switch (g.passes[p].kind) {
            case PassKind::Compute: {
                PassEncoder* e = list.compute(p);
                if (!e) return false;
                if (keep) *keep = e;
                else e->end();
                return true;
            }
            case PassKind::Copy: return list.copy(p, 0, 0, 16);
            case PassKind::Fill: return list.fill(p, 0, 16, 0);
            case PassKind::Timestamp: return list.timestamp(p);
            default: return false;
        }
    }

    // ---- lists ----
    void begin(int r, int l) {
        MRec& m = mr_[r];
        const GraphT& t = w_.graphs[m.graph];
        const uint64_t errs = h_->d().errorCount();
        const uint32_t p = t.g.lists[l].firstPass;
        PassEncoder* e = nullptr;
        const bool ok = recordPass(*recs_[r]->list(l), t.g, p, t.g.passes[p].kind == PassKind::Compute ? &e : nullptr);
        m.begun[l] = 1;
        enc_[r][l] = e;
        const bool live = m.stop == Stop::None && !m.failed;
        // gpu.h, List: passes "are opened in graph order"; the lists "in any order". A live recording's pass opens;
        // "Opening a pass of a recording that has stopped gives null (false ...) and counts nothing".
        if (ok != live)
            disagree(std::string("opening list ") + std::to_string(l) + "'s first pass on a " +
                     (live ? "live" : "stopped") + " recording " + (ok ? "succeeded" : "failed"));
        if (h_->d().errorCount() != errs) disagree("opening a pass in order counted an error");
    }
    void end(int r, int l) {
        MRec& m = mr_[r];
        const bool live = m.stop == Stop::None && !m.failed;
        if (live && !m.begun[l]) {
            // gpu.h, List::end: "one with passes not yet recorded is refused (false, a counted error, and the recording
            // Refused)".
            const uint64_t errs = h_->d().errorCount();
            const bool ok = recs_[r]->list(l)->end();
            m.begun[l] = m.ended[l] = 1;
            if (ok) return disagree("ending a list with its pass not recorded returned true");
            if (h_->d().errorCount() != errs + 1)
                return disagree("ending a list with its pass not recorded counted " +
                                std::to_string(h_->d().errorCount() - errs) + " errors, not one");
            errors_ = h_->d().errorCount();
            m.stop = Stop::Refused;
            stopped(r);
            deliverDone();
            return;
        }
        if (PassEncoder* e = enc_[r][l]) {
            // gpu.h, PassEncoder::address: "Zero ... once the recording has stopped".
            const uint64_t a = e->address(0);
            if (live && a == 0) disagree("an open pass of a live recording gave address 0");
            if (!live && a != 0) disagree("an open pass of a stopped recording gave a non-zero address");
            e->end();
            enc_[r][l] = nullptr;
        }
        const bool ok = recs_[r]->list(l)->end();
        m.ended[l] = 1;
        // gpu.h, Recording: a list of a stopped recording "touch[es] nothing freed. The list's end() then returns false".
        if (ok != live)
            disagree(std::string("ending a list of a ") + (live ? "live" : "stopped") + " recording returned " +
                     (ok ? "true" : "false"));
        if (!live && m.failed && m.stop == Stop::None)
            unstated("a list ended after a segment of its recording failed (the recording's state is unstated)");
    }
    void openWrong(int r) {
        MRec& m = mr_[r];
        const uint64_t errs = h_->d().errorCount();
        PassEncoder* e = recs_[r]->list(0)->compute(w_.graphs[m.graph].g.lists[0].firstPass);
        m.begun[0] = 1;  // nothing more of list 0 is generated
        m.ended[0] = 1;
        // gpu.h, List: "Opening a pass out of order, or with record-time arguments that contradict its declaration, is
        // refused (null, a counted error, and the recording Refused)".
        if (e) disagree("a pass opened against its declaration was not refused");
        if (h_->d().errorCount() != errs + 1)
            disagree("a pass opened against its declaration counted " + std::to_string(h_->d().errorCount() - errs) +
                     " errors, not one");
        errors_ = h_->d().errorCount();
        m.stop = Stop::Refused;
        stopped(r);
        deliverDone();
    }

    // ---- submit ----
    // Whether the core's state at submit says segment `w` failed or will never be written: it completed Failed or
    // Invalidated, it will never be submitted, it was found empty (now, or at an earlier submit not yet delivered).
    bool knownBad(const SegRef& w, const std::vector<int>& next, const std::set<std::pair<int, int>>& emptyHere) const {
        if (w.rec < 0) return false;
        const MRec& x = mr_[w.rec];
        const int8_t o = x.out[w.seg];
        return o == OFailed || o == OInvalidated || (closedEarly(x) && next[w.rec] <= w.seg) || x.empty[w.seg] ||
               emptyHere.count({w.rec, w.seg});
    }

    Prediction predictSubmit(const std::vector<SegRef>& refs) const {
        Prediction pr;
        std::vector<int> next(mr_.size());
        for (size_t r = 0; r < mr_.size(); ++r) next[r] = mr_[r].next;
        std::set<std::pair<int, int>> emptyHere;
        std::set<int> emptyRecs;
        auto refuse = [&](int r, std::string name = {}) {
            if (pr.verdict != Verdict::Refuse) pr.verdict = Verdict::Refuse, pr.offender = r;
            if (!name.empty()) pr.names.push_back(std::move(name));
        };
        for (const SegRef& ref : refs) {
            const MRec& m = mr_[ref.rec];
            const GraphT& t = w_.graphs[m.graph];
            const uint32_t s = uint32_t(ref.seg);
            // What the caller could know comes first, and is a counted refusal (gpu.h, beside Outcome). Device::submit:
            // out of order, already submitted, of a recording that has stopped; "with a list not ended".
            if (m.stop != Stop::None || m.failed || next[ref.rec] >= int(t.segs) || ref.seg != next[ref.rec]) {
                refuse(ref.rec);
                pr.emptyBeforeRefusal = !emptyHere.empty();
                return pr;
            }
            if (w_.fine)
                for (size_t l = 0; l < t.g.lists.size(); ++l)
                    if (t.listSeg[l] == s && !m.ended[l]) refuse(ref.rec);
            // gpu.h, Outcome: a segment the layer knows at submit will be Invalidated runs nothing. The check's set
            // (one principle: the core's state at submit says a thing it is bound to is failed or will never be
            // written): a dependency's segment completed Failed or Invalidated, will never be submitted, or is empty
            // earlier in this submission; an earlier segment of its own recording is empty in this submission; a
            // product it reads was bound in a generation the product's state marks Failed (replaced or not).
            bool empty = emptyRecs.count(ref.rec) > 0;
            bool viaHere = empty;  // empty through an earlier empty segment of this submission
            const bool usesCarried = t.carries && (t.rd[s][t.kept] || t.wr[s][t.kept]);
            if (usesCarried) {
                const SegRef wtr = m.carriedWriter;
                // Device::submit: "reading a product or carried slot whose last writing segment has not been submitted
                // (and will be)". The carried side has no failed state for a write still in flight: such a dependent
                // runs, and is Invalidated at its completion.
                if (knownBad(wtr, next, emptyHere)) empty = true, viaHere |= emptyHere.count({wtr.rec, wtr.seg}) > 0;
                else if (wtr.rec >= 0 && next[wtr.rec] <= wtr.seg) refuse(ref.rec, "carried slot");
            }
            // Synchronisation: a segment "that writes a carried slot before the slot's last writing segment and every
            // earlier graph's segment that reads what the slot holds are submitted is refused"; "a reader whose
            // recording stopped before submitting it never runs, and does not count".
            if (pr.verdict != Verdict::Refuse && t.carries && t.keptFirstWrite == int(s))
                for (const SegRef& q : m.carriedReaders)
                    if (!closedEarly(mr_[q.rec]) && next[q.rec] <= q.seg && !emptyHere.count({q.rec, q.seg})) {
                        refuse(ref.rec, recs_[q.rec] ? "recording " + std::to_string(recs_[q.rec]->id()) : "carried slot");
                        break;
                    }
            // Device::submit: "writing a carried Readback slot before the onSegment hook of the segment holding its
            // last earlier write has returned"; a write that will never be submitted has no hook to wait for. (Either
            // name may be the refusal's where the overwrite's readers are not submitted either.)
            if (t.carries && t.keptReadback && t.wr[s][t.kept]) {
                const SegRef wtr = m.carriedWriter;
                if (wtr.rec >= 0 && next[wtr.rec] > wtr.seg && mr_[wtr.rec].out[wtr.seg] == NotYet)
                    refuse(ref.rec, "carried Readback slot");
                if (wtr.rec >= 0 && next[wtr.rec] <= wtr.seg && closedEarly(mr_[wtr.rec]))
                    pr.readbackNeverWritten = true;
            }
            for (int p : t.readsProd[s]) {
                const auto [bst, x, gen] = m.bound[p];
                const std::string label = "prod" + std::to_string(p);
                if (bst == PS::Complete) continue;
                // ProductState: a reader of an Empty or Failed product is refused at record, so none is bound so here;
                // the model refuses it by name should one ever reach a submit.
                if (bst == PS::Empty || bst == PS::Failed) {
                    refuse(ref.rec, label);
                    continue;
                }
                // Producing: "submitted after the producer failed it is accepted and Invalidated, ... whether or not a
                // new producer has begun; so is one whose producer stopped before submitting the product's last
                // write" (empty: the bound generation is Failed in the product's state, or its last write known bad).
                const int last = w_.graphs[mr_[x].graph].lastProdSeg;
                const bool failedGen = mp_[p].gen != gen || (w_.failedGenerationEmpty && mp_[p].st == PS::Failed);
                if (failedGen || knownBad({x, last}, next, emptyHere)) {
                    empty = true;
                    viaHere |= !failedGen && emptyHere.count({x, last}) > 0;
                    if (mp_[p].gen == gen && mp_[p].st == PS::Failed && !knownBad({x, last}, next, emptyHere))
                        pr.failedGenKey = true;
                    continue;
                }
                if (mp_[p].gen == gen && mp_[p].st == PS::Failed) pr.wouldFire.push_back(ref);  // comparison run
                if (next[x] <= last) refuse(ref.rec, label);
            }
            if (pr.verdict == Verdict::Refuse) {
                pr.emptyBeforeRefusal = !emptyHere.empty() || empty;
                return pr;
            }
            if (empty) {
                if (viaHere) pr.cascade = true;
                emptyHere.insert({ref.rec, ref.seg});
                emptyRecs.insert(ref.rec);
                pr.empty.push_back(ref);
            }
            ++next[ref.rec];
        }
        return pr;
    }

    void submit(const std::vector<SegRef>& refs) {
        Device& d = h_->d();
        const Prediction pr = predictSubmit(refs);
        std::vector<SegmentRef> real;
        for (const SegRef& r : refs) real.push_back({recs_[r.rec], uint32_t(r.seg)});
        std::vector<RecordingState> before;
        for (const SegRef& r : refs) before.push_back(recs_[r.rec]->state());
        const uint64_t errs = d.errorCount();
        inSubmit_ = true;
        const Serial s = d.submit(real);
        inSubmit_ = false;
        h_->noteSubmissions();
        const bool accepted = s != 0;
        Verdict v = pr.verdict;
        if (v == Verdict::Unstated) {
            unstated(pr.unstated + (accepted ? " [the core accepts]" : " [the core refuses: " + generic(refusalOf(refs)) + "]"));
            v = accepted ? Verdict::Accept : Verdict::Refuse;
        } else if (accepted != (v == Verdict::Accept)) {
            disagree(std::string("submit ") + (accepted ? "accepted" : "refused (" + refusalOf(refs) + ")") +
                     ", the model " + (v == Verdict::Accept ? "accepts" : "refuses"));
            return;
        }
        if (!accepted) {
            int off = pr.offender, actual = -1;
            for (size_t i = 0; i < refs.size() && actual < 0; ++i)
                if (before[i] == RecordingState::Recording && recs_[refs[i].rec]->state() == RecordingState::Refused)
                    actual = refs[i].rec;
            if (actual >= 0 && actual != off) {
                if (pr.verdict != Verdict::Unstated && off >= 0)
                    return disagree("submit refused " + recName(actual) + ", the model refuses " + recName(off) + " (" +
                                    refusalOf(refs) + ")");
                off = actual;
            }
            if (off < 0) off = refs.front().rec;
            const std::string why = recs_[off]->refusal();
            MRec& m = mr_[off];
            const bool wasLive = m.stop == Stop::None && !m.failed && m.next < int(w_.graphs[m.graph].segs);
            if (pr.verdict == Verdict::Refuse && off == pr.offender && !pr.names.empty()) {
                bool named = false;
                std::string all;
                for (const std::string& n : pr.names) named |= why.find(n) != std::string::npos, all += "'" + n + "' ";
                if (!named) return disagree("submit refused, but by none of the names " + all + ": " + why);
                if (!pr.notNamed.empty() && why.find(pr.notNamed) != std::string::npos)
                    return disagree("submit refused with a text that holds '" + pr.notNamed + "': " + why);
            }
            // gpu.h, Device::submit: "Zero when a segment cannot be submitted. Of a recording that has stopped (Refused
            // or Dropped), no error is counted and nothing changes ... Otherwise an error is counted against the
            // offending recording and its refusal() names the rule; one still Recording is Refused, and a Submitted or
            // Done one keeps its state".
            const RecordingState after = recs_[off]->state();
            RecordingState was = before[0];
            for (size_t i = 0; i < refs.size(); ++i)
                if (refs[i].rec == off) was = before[i];
            const bool stoppedBefore = m.stop != Stop::None;
            const uint64_t counted = d.errorCount() - errs;
            if (stoppedBefore) {
                if (counted != 0 || after != was)
                    return disagree(std::string("a submit of a stopped recording (") + rsName(was) + ") counted " +
                                    std::to_string(counted) + " errors and left it " + rsName(after));
            } else {
                if (why.empty()) return disagree("submit refused, and the offending recording names no refusal");
                if (counted != 1)
                    return disagree("a refused submit counted " + std::to_string(counted) + " errors, not one");
                const RecordingState want = wasLive ? RecordingState::Refused : was;
                if (after != want)
                    return disagree(std::string("a refused submit left the offending recording ") + rsName(after) +
                                    ", the model " + rsName(want));
            }
            errors_ = d.errorCount();
            if (wasLive) {
                m.stop = Stop::Refused;
                stopped(off);
            }
            if (pr.emptyBeforeRefusal && !stoppedBefore)
                reached("precedence: a counted refusal in a submission where a segment would have been empty");
            deliverDone();
            return;
        }
        if (d.errorCount() != errs) return disagree("an accepted submit counted an error");
        for (const SegRef& r : refs) ++mr_[r.rec].next;
        // gpu.h, Outcome: an empty segment's consequences are known at submit: a product it would have produced is
        // Failed, a slot it would have kept is not kept, its recording with segments left is Refused (no error).
        for (const SegRef& r : pr.empty) {
            mr_[r.rec].empty[r.seg] = 1;
            const bool left = mr_[r.rec].next < int(w_.graphs[mr_[r.rec].graph].segs);
            markBad(r.rec, uint32_t(r.seg));
            reached("a segment accepted as already Invalidated");
            if (left) reached("an empty segment with segments left: its recording Refused, no error counted");
        }
        for (const SegRef& r : pr.wouldFire) mr_[r.rec].wouldFire[r.seg] = 1;
        if (pr.cascade) reached("empty through an earlier empty segment of the same submission");
        if (pr.readbackNeverWritten)
            reached("an overwrite of a carried Readback slot whose last write will never be submitted");
        if (pr.failedGenKey) reached("a reader of a generation Failed in the product's state, not replaced: empty");
        for (const SegRef& r : pr.empty)
            if (refs.size() == 1 && w_.graphs[mr_[r.rec].graph].readsProd[r.seg].size() &&
                [&] {
                    for (int p : w_.graphs[mr_[r.rec].graph].readsProd[r.seg]) {
                        const int x = std::get<1>(mr_[r.rec].bound[p]);
                        if (x >= 0 && std::count(mr_[x].empty.begin(), mr_[x].empty.end(), 1)) return true;
                    }
                    return false;
                }())
                reached("a reader of a producer emptied at an earlier submit, submitted alone: empty");
        const bool allEmpty = pr.empty.size() == refs.size();
        if (allEmpty) reached("a submission of empty segments alone (on the device with no lists)");
        else if (!pr.empty.empty()) reached("a submission of empty and non-empty segments");
        mpending_.push_back({refs, allEmpty});
    }
    std::string refusalOf(const std::vector<SegRef>& refs) const {
        std::string s;
        for (const SegRef& r : refs)
            if (!recs_[r.rec]->refusal().empty()) s += recName(r.rec) + ": " + recs_[r.rec]->refusal() + "; ";
        return s;
    }

    // ---- completion ----
    // A segment that failed or was invalidated, at its completion or (empty) at its submit. gpu.h, SegmentEvent: "a
    // product whose last write lies in that segment or a later one of the recording is Failed, and a kept slot whose
    // last write lies there is no longer kept; ... no more are submitted"; RecordingState: Refused when it has segments
    // not yet submitted (no error counted).
    void markBad(int r, uint32_t s) {
        MRec& m = mr_[r];
        const GraphT& t = w_.graphs[m.graph];
        m.failed = true;
        if (m.stop == Stop::None && m.next < int(t.segs)) m.stop = Stop::Refused;
        if (t.producedProduct >= 0) {
            MProduct& p = mp_[t.producedProduct];
            if (p.producer == r && (p.st == PS::Producing || p.st == PS::Unknown) && int(s) <= t.lastProdSeg)
                p.st = PS::Failed;
        }
        if (w_.frames == Frames::Shared) {
            MKept& k = mf_[m.frame].kept;
            if (k.writer.rec == r && k.writer.seg >= int(s)) k.valid = No;
        }
        stopped(r);
    }

    void complete(bool fail, bool reject = false, bool byMark = false) {
        const MSub sub = mpending_.front();
        mpending_.pop_front();
        rejectArmed_ = reject;
        if (byMark) {
            // K::CompleteByMark: the completing thread is held after marking the submission finished, before it pumps;
            // mark() on this thread delivers it (every hook here), and the held thread then finds nothing to deliver.
            // Every hook from here until the completer is joined is the witness's: one on another thread is a
            // delivery the completer made, and mark() must have delivered (a hook on this thread) before it returns.
            detail::Core& core = detail::coreOf(h_->d());
            markThread_ = std::this_thread::get_id();
            hooksByMark_ = 0, notByMark_ = false, byMark_ = true;
            core.armPark(detail::Core::ParkPoint::Finished);
            std::thread completer([&] { h_->complete(fail, fail ? "the device's verdict" : ""); });
            const bool parked = core.waitParked(detail::Core::ParkPoint::Finished, 10000);
            uint64_t byMark = 0;
            if (parked) {
                h_->d().mark();
                byMark = hooksByMark_;
            }
            core.releasePark(detail::Core::ParkPoint::Finished);
            completer.join();
            byMark_ = false;
            if (!parked) return disagree("the completing thread never reached the gap before its delivery");
            if (!byMark) return disagree("mark() returned without delivering the finished submission (no hook on it)");
            if (notByMark_) return disagree("a hook of the submission mark() was to take ran on its completing thread");
            reached("a completion delivered by mark() while its completing thread waited before its own delivery");
        } else {
            h_->complete(fail, fail ? "the device's verdict" : "");
        }
        rejectArmed_ = false;
        // gpu.h, trace.h: a failed completion is "counted as one error against it".
        if (fail) ++errors_;
        deliver(sub, fail, reject);
        deliverDone();
    }
    void deliver(const MSub& sub, bool fail, bool reject = false) {
        for (const SegRef& ref : sub.refs) {
            MRec& m = mr_[ref.rec];
            const GraphT& t = w_.graphs[m.graph];
            const uint32_t s = uint32_t(ref.seg);
            int8_t out = OCompleted;
            auto worse = [&](const SegRef& wr) -> int8_t {  // what a read of a write's result makes of this segment
                if (wr.rec < 0) return OCompleted;
                const int8_t o = mr_[wr.rec].out[wr.seg];
                if (o == OFailed || o == OInvalidated || mr_[wr.rec].empty[wr.seg]) return OInvalidated;
                if (o == NotYet && mr_[wr.rec].failed && mr_[wr.rec].next <= wr.seg) return OInvalidated;  // never runs
                if (o == OUnknown || o == NotYet) return OUnknown;
                return OCompleted;
            };
            bool ownBad = false;  // an earlier segment of its own recording failed, was invalidated, or was empty
            for (uint32_t s2 = 0; s2 < s; ++s2) ownBad |= m.out[s2] == OFailed || m.out[s2] == OInvalidated || m.empty[s2];
            // gpu.h, Outcome: Invalidated: "it read a product or an upload, or used a carried slot (read it or wrote
            // it), whose last writer failed, was rejected, was invalidated or will never run ...; or an earlier
            // segment of its own recording failed, was rejected or was invalidated"; and an empty segment.
            if (fail) out = OFailed;
            else if (m.empty[s] || ownBad) out = OInvalidated;
            else {
                if (t.carries && (t.rd[s][t.kept] || t.wr[s][t.kept])) out = std::max<int8_t>(out, worse(m.carriedWriter));
                for (int p : t.readsProd[s]) {
                    const auto [bst, x, gen] = m.bound[p];
                    if (bst != PS::Producing) continue;
                    out = std::max<int8_t>(out, worse({x, w_.graphs[mr_[x].graph].lastProdSeg}));
                }
                if (out == OUnknown || m.stateAdopted) out = OUnknown;
            }
            // Where the model cannot say, the core's outcome is adopted (it was delivered inside the completion).
            if (out == OUnknown && ctr_[ref.rec]->outcome[s] >= 0) out = int8_t(ctr_[ref.rec]->outcome[s]);
            // gpu.h, SegmentEvent::reject: "A rejected segment is as a Failed one"; the hooks of one submission run in
            // the order of its segments, each outcome settled after every earlier hook returned. The owner rejects the
            // first that Completed; its event carries the device's outcome, Completed.
            if (reject && out == OCompleted) {
                reject = false;
                m.rejected[s] = 1;
                out = OFailed;
                reached("a segment its owner rejected");
            }
            if (m.rejected[s] != uint8_t(ctr_[ref.rec]->rejected[s]))
                return disagree(recName(ref.rec) + "'s segment " + std::to_string(s) +
                                (m.rejected[s] ? " was not rejected by its hook, the model's first Completed segment"
                                               : " was rejected by its hook, not the model's first Completed segment"));
            m.out[s] = out;
            ++m.completed;
            // The comparison run: a read the Failed generation's key would have emptied ends Invalidated on the path
            // a dependency found bad at completion takes.
            if (m.wouldFire[s] && !fail) {  // a device fault on the segment itself is the ordinary verdict
                reached("comparison: a read the Failed generation's key would have emptied, run instead");
                if (ctr_[ref.rec]->outcome[s] != int(Outcome::Invalidated))
                    return disagree(recName(ref.rec) + "'s segment " + std::to_string(s) +
                                    ", which the Failed generation's key would have emptied, ran and ended " +
                                    (ctr_[ref.rec]->outcome[s] < 0 ? std::string("without an event")
                                                                   : outcomeName(Outcome(ctr_[ref.rec]->outcome[s]))));
            }
            if (out == OFailed || out == OInvalidated) {
                if (!m.empty[s]) markBad(ref.rec, s);  // an empty one's consequences were settled at its submit
                else m.failed = true;
            } else if (out == OCompleted && t.producedProduct >= 0 && int(s) == t.lastProdSeg) {
                // gpu.h, ProductState::Producing: "complete when the segment holding its last write settles".
                MProduct& p = mp_[t.producedProduct];
                if (p.producer == ref.rec && (p.st == PS::Producing || p.st == PS::Unknown)) p.st = PS::Complete;
            } else if (out == OUnknown && t.producedProduct >= 0 && mp_[t.producedProduct].producer == ref.rec) {
                mp_[t.producedProduct].st = PS::Unknown;
            }
        }
    }

    // ---- drop and release ----
    void drop(int r, bool release) {
        MRec& m = mr_[r];
        const GraphT& t = w_.graphs[m.graph];
        const uint64_t errs = h_->d().errorCount();
        if (release) {
            recs_[r].reset();
            for (auto& e : enc_[r]) e = nullptr;  // its lists go with it
            m.handle = false;
        } else {
            recs_[r]->drop();
        }
        const bool live = m.stop == Stop::None && !m.failed && m.next < int(t.segs);
        // gpu.h, Recording::drop: "Abandons the recording before its last segment is submitted ... A recording whose
        // last handle is released before it is over is dropped".
        if (live) {
            m.stop = Stop::Dropped;
            stopped(r);
        }  // gpu.h, Recording::drop: "A drop once its last segment is submitted changes nothing."
        if (h_->d().errorCount() != errs) {
            unstated("a drop or a last handle's release counted an error");
            errors_ = h_->d().errorCount();
        }
        deliverDone();
    }

    void resize(int p) {
        const bool ok = resized(prods_[p]->resize(0, 256));
        const PS st = mp_[p].st;
        // gpu.h, Product::resize: "Failed (or Empty): a component's new size ... New memory at once"; false only for
        // want of room, the device's refusal, or zero bytes.
        // and "false, changing nothing, while the product is Producing or Complete".
        if (ok != (st == PS::Failed || st == PS::Empty))
            disagree(std::string("resize of a ") + psName(st) + " product returned " + (ok ? "true" : "false"));
    }

    // ---- native lists at the hooks ----
    // What may hold a native list once the operation has done its part: the lists of every segment submitted (the
    // trace device keeps each submission's record, native lists included, for the device's life: trace.h,
    // nativeListsAlive), and the other lists of a recording whose caller still holds it. Inside a hook the operation
    // runs (an onDone; a room waiter, which runs where a frame's or a product's memory is credited back), more native
    // lists alive than these is memory given back while a native list a released recording held may name it (gpu.h,
    // "A recording's lifetime as its lists see it": its lists go with its last handle, "their native recordings
    // discarded first").
    void allowLists(const Op& o) {
        allowed_ = submittedLists(true);
        for (size_t r = 0; r < mr_.size(); ++r) {
            const MRec& m = mr_[r];
            if (!m.handle || (o.k == K::Release && o.a == int(r))) continue;
            const GraphT& t = w_.graphs[m.graph];
            for (size_t l = 0; l < t.g.lists.size(); ++l) allowed_ += int(t.listSeg[l]) >= m.next;
        }
    }
    // The lists of submitted segments the device's records hold: an empty segment's are held by the core until its
    // delivery (`undelivered`), never by the device.
    uint64_t submittedLists(bool undelivered = false) const {
        uint64_t n = 0;
        for (const MRec& m : mr_) {
            const GraphT& t = w_.graphs[m.graph];
            for (size_t l = 0; l < t.g.lists.size(); ++l) {
                const int s = int(t.listSeg[l]);
                if (s < m.next && (!m.empty[s] || (undelivered && m.out[s] == NotYet))) ++n;
            }
        }
        return n;
    }
    void armWaiters() {
        Budget* budgets[2] = {&h_->d().frameBudget(), &h_->d().derivedBudget()};
        for (int i = 0; i < 2; ++i) {
            if (waiting_[i]) continue;
            waiting_[i] = true;
            Budget* b = budgets[i];
            b->whenRoom(detail::rootTicket(h_->d(), *b), [this, b, i]() {
                waiting_[i] = false;
                hookCheck("in a room waiter of budget " + b->name());
            });
        }
    }
    void hookCheck(const std::string& where) {
        if (dying_ || !h_) return;
        const uint64_t alive = h_->trace().nativeListsAlive();
        if (alive > allowed_)
            disagree(where + ", " + std::to_string(alive) + " native lists are alive, and at most " +
                     std::to_string(allowed_) + " may be");
    }

    // ---- what is checked after every operation ----
    void checkState() {
        auto& t = h_->trace();
        if (t.lifetimeViolations() != 0) return disagree("lifetime violation: " + t.lastLifetimeViolation());
        if (t.badFrees() != 0) return disagree("the core freed an allocation that was not alive");
        if (detail::budgetUnderruns(h_->d()) != 0) return disagree("a budget was credited past what it had charged");
        const size_t realPending = mpending_.size();
        if (t.pending().size() != realPending)
            return disagree(std::to_string(t.pending().size()) + " submissions pending on the device, the model has " +
                            std::to_string(realPending));
        if (h_->d().errorCount() != errors_)
            return disagree("the device counted " + std::to_string(h_->d().errorCount()) + " errors, the model " +
                            std::to_string(errors_));
        for (size_t r = 0; r < mr_.size(); ++r) {
            MRec& m = mr_[r];
            const Counters& c = *ctr_[r];
            const GraphT& g = w_.graphs[m.graph];
            // gpu.h, Recording::onDone: "Called once after the last of them".
            if (c.done != m.onDone)
                return disagree(recName(int(r)) + "'s onDone delivered " + std::to_string(c.done) + " times, the model " +
                                std::to_string(m.onDone));
            for (uint32_t s = 0; s < g.segs; ++s) {
                const int want = m.out[s] == NotYet ? 0 : 1;
                if (c.events[s] != want)
                    return disagree(recName(int(r)) + "'s segment " + std::to_string(s) + " had " +
                                    std::to_string(c.events[s]) + " onSegment events, the model " + std::to_string(want));
                const int8_t seen = m.rejected[s] ? OCompleted : m.out[s];  // the event's: the device's outcome
                if (want && m.out[s] != OUnknown && c.outcome[s] != seen)
                    return disagree(recName(int(r)) + "'s segment " + std::to_string(s) + " ended " +
                                    outcomeName(Outcome(c.outcome[s])) + ", the model " +
                                    outcomeName(Outcome(seen)));
                if (want && m.out[s] == OUnknown && c.outcome[s] >= 0) m.out[s] = int8_t(c.outcome[s]);
                if (c.settledInHook[s])
                    return disagree(recName(int(r)) + "'s segment " + std::to_string(s) +
                                    " was settled inside its own onSegment hook");
                // Settled at its delivery and not before, an empty one's included.
                if (recs_[r] && int(s) < m.next && recs_[r]->settled(s) != (m.out[s] != NotYet))
                    return disagree(recName(int(r)) + "'s segment " + std::to_string(s) +
                                    (m.out[s] != NotYet ? " is not settled after its event" : " is settled before its event"));
            }
            if (c.notDelivering)
                return disagree(recName(int(r)) + "'s segment hook ran outside the Delivering role, or inside a submit");
            // gpu.h, Recording::onDone: "its outcome is the recording's worst" (Failed over Invalidated over
            // Completed), for one that was not stopped.
            if (c.done == 1 && m.stop == Stop::None && m.next > 0) {
                int8_t worst = OCompleted;
                bool known = true;
                for (int s = 0; s < m.next; ++s) {
                    const int8_t o = m.out[s];
                    if (o == OUnknown || o == NotYet) known = false;
                    else if (o == OFailed) worst = OFailed;
                    else if (o == OInvalidated && worst != OFailed) worst = OInvalidated;
                }
                if (known && c.doneOutcome != worst)
                    return disagree(recName(int(r)) + "'s onDone outcome was " + outcomeName(Outcome(c.doneOutcome)) +
                                    ", the recording's worst " + outcomeName(Outcome(worst)));
                bool rejectedThenEmpty = false;
                for (int s = 0; s < m.next; ++s)
                    for (int s2 = s + 1; s2 < m.next; ++s2) rejectedThenEmpty |= m.rejected[s] && m.empty[s2];
                if (rejectedThenEmpty) reached("onDone of a recording with a rejected segment and a later empty one");
            }
            if (!recs_[r]) continue;
            // gpu.h, Recording::readback: "only when every submission that wrote it has completed and none failed or
            // was invalidated. Readable inside the onSegment hook of the segment that holds its last write";
            // Recording::timestamp: "once the segment that wrote it has Completed".
            for (uint32_t s = 0; s < g.segs; ++s) {
                if (c.readable[s] < 0 || m.out[s] == NotYet || m.out[s] == OUnknown) continue;
                bool want = true;
                // Read inside the hook, before its own verdict: a segment its hook rejected was Completed there.
                for (uint32_t s2 = 0; s2 <= s; ++s2)
                    want = want && (m.out[s2] == OCompleted || (s2 == s && m.rejected[s2]));
                if ((c.readable[s] == 1) != want)
                    return disagree(recName(int(r)) + "'s Readback slot last written in segment " + std::to_string(s) +
                                    (want ? " was not readable in its hook" : " was readable in its hook") +
                                    ", the segment " + (want ? "Completed" : "not Completed"));
            }
            for (uint32_t s = 0; s < g.segs; ++s)
                for (uint32_t l = g.g.segments[s].firstList; l < g.g.segments[s].firstList + g.g.segments[s].listCount; ++l)
                    for (uint32_t p = g.g.lists[l].firstPass; p < g.g.lists[l].firstPass + g.g.lists[l].passCount; ++p)
                        if (g.g.passes[p].kind == PassKind::Timestamp &&
                            recs_[r]->timestamp(p).has_value() != (m.out[s] == OCompleted))
                            return disagree(recName(int(r)) + "'s timestamp " + std::to_string(p) +
                                            (m.out[s] == OCompleted ? " has no value" : " has a value") +
                                            ", its segment " + std::to_string(s) + " not Completed or Completed");
            const RecordingState st = recs_[r]->state();
            const bool quiet = m.completed == m.next;
            std::vector<RecordingState> ok;
            if (m.stateAdopted) continue;
            // gpu.h, RecordingState: "Refused and Dropped are terminal and say why the recording stopped; Done is
            // reached only from Submitted. A recording a segment of which failed or was rejected is Refused when it has
            // segments not yet submitted ...; with every segment submitted it stays Submitted, and is Done at its last
            // segment's completion."
            if (m.stop == Stop::Refused) {
                ok = {RecordingState::Refused};
            } else if (m.stop == Stop::Dropped) {
                ok = {RecordingState::Dropped};
            } else if (m.failed && m.next < int(g.segs)) {
                ok = {RecordingState::Refused};
            } else if (m.next < int(g.segs)) {
                ok = {RecordingState::Recording};
            } else {
                ok = {quiet ? RecordingState::Done : RecordingState::Submitted};
            }
            if (std::find(ok.begin(), ok.end(), st) == ok.end()) {
                std::string want;
                for (RecordingState x : ok) want += std::string(want.empty() ? "" : " or ") + rsName(x);
                return disagree(recName(int(r)) + " is " + rsName(st) + ", the model " + want);
            }
            if ((m.stop == Stop::Refused) != (st == RecordingState::Refused || !recs_[r]->refusal().empty()) &&
                m.stop == Stop::Refused && recs_[r]->refusal().empty())
                return disagree(recName(int(r)) + " was refused and names no refusal");
        }
        for (size_t p = 0; p < mp_.size(); ++p) {
            if (!prods_[p]) continue;
            const PS st = fromProductState(prods_[p]->state());
            if (mp_[p].st == PS::Unknown) {
                unstated(std::string("a product's state after its producer stopped before submitting its last write (") +
                         psName(st) + ")");
                mp_[p].st = st;
            } else if (st != mp_[p].st) {
                return disagree("prod" + std::to_string(p) + " is " + psName(st) + ", the model " + psName(mp_[p].st));
            }
        }
        // Stored histories bounded (the plan's item as ruled): the readers of a kept slot a frame retains (its kept
        // slots' and its live recordings' bindings', detail::retainedReaders) are at most the readers since the last
        // write, one per recording, plus those an overwrite binds; the core prunes them at the next record.
        if (w_.frames == Frames::Shared)
            for (size_t f = 0; f < mf_.size(); ++f) {
                auto fr = weakFrames_[f].lock();
                if (!fr) continue;
                const size_t held = detail::retainedReaders(*fr);
                // since: the readers of what the slot holds since its last write, one per recording, and those an
                // overwrite binds (a graph that only reads the slot binds none: it passes them on through the frame).
                size_t pending = 0, since = mf_[f].kept.readers.size();
                auto counts = [&](const SegRef& q) { return !closedEarly(mr_[q.rec]) && mr_[q.rec].next <= q.seg; };
                for (const SegRef& q : mf_[f].kept.readers) pending += counts(q);
                for (size_t r = 0; r < mr_.size(); ++r) {
                    const GraphT& t = w_.graphs[mr_[r].graph];
                    if (!(recs_[r] || mr_[r].completed < mr_[r].next) || !t.carries || t.keptFirstWrite < 0) continue;
                    since += mr_[r].carriedReaders.size();
                    for (const SegRef& q : mr_[r].carriedReaders) pending += counts(q);
                }
                if (held > since)
                    return disagree("the frame retains " + std::to_string(held) + " readers of kept slots, more than " +
                                    std::to_string(since) + " since the last write (" + std::to_string(pending) +
                                    " of them pending)");
            }
    }

    const World& w_;
    Shared& sh_;
    std::unique_ptr<Harness> h_;
    std::vector<std::shared_ptr<Recording>> recs_;
    std::vector<std::shared_ptr<Counters>> ctr_;
    std::vector<std::vector<PassEncoder*>> enc_;
    std::vector<std::shared_ptr<Frame>> frames_;
    std::vector<std::weak_ptr<Frame>> weakFrames_;
    std::vector<std::shared_ptr<Product>> prods_;
    std::vector<MRec> mr_;
    std::vector<MFrame> mf_;
    std::vector<MProduct> mp_;
    std::deque<MSub> mpending_;
    uint64_t errors_ = 0;
    uint64_t used0_[4] = {};
    uint64_t live0_ = 0;
    std::vector<std::string> seq_;
    size_t opsInPrefix_ = 0;
    bool closing_ = false;
    bool dying_ = false, waiting_[2] = {false, false};
    bool rejectArmed_ = false;  // K::Reject: the next Completed segment's hook rejects it
    bool inSubmit_ = false;     // inside Device::submit: no hook runs there under Derived
    // K::CompleteByMark: mark() on this thread is delivering; a hook seen elsewhere meanwhile is a delivery the held
    // completer made.
    std::atomic<bool> byMark_{false}, notByMark_{false};
    std::atomic<uint64_t> hooksByMark_{0};
    std::thread::id markThread_;
    void markWitness() {  // every hook, onSegment and onDone
        if (!byMark_) return;
        if (std::this_thread::get_id() == markThread_) ++hooksByMark_;
        else notByMark_ = true;
    }
    uint64_t allowed_ = ~uint64_t(0);
    std::string fail_;
};

// ---- The enumeration ------------------------------------------------------------------------------------------------

// Disagreements between the core and gpu.h reported to the design's writer and not yet ruled on: printed, not failed.
// Each goes when its ruling lands (gpu.h's sentence changes, or the core does).
const std::vector<std::string> kAwaitingRuling = {};

// Replays `prefix` on a new device, checks the end of the sequence, and returns the operations that extend it (none
// when the replay failed before its end: the failure is recorded, and its extensions share it).
std::vector<Op> visit(const World& w, Shared& sh, const std::vector<Op>& prefix) {
    std::vector<Op> next;
    {
        Run run(w, sh);
        bool ok = true;
        for (const Op& o : prefix)
            if (!run.apply(o)) {
                ok = false;
                break;
            }
        if (ok) next = run.candidates();
        if (ok) run.finish();
        sh.sequences.fetch_add(1);
        uint64_t m = sh.maxOps.load();
        while (prefix.size() > m && !sh.maxOps.compare_exchange_weak(m, prefix.size())) {
        }
        if (run.failed()) {
            const std::string s = run.sequence();
            const std::string what = run.failure();
            const std::string kind = generic(what.substr(0, what.find('\n')));
            std::lock_guard<std::mutex> l(sh.m);
            if (const char* e = std::getenv("PALLADION_LIFECYCLE_ALL_FAILURES"); e && *e == '1')
                std::printf("[lifecycle] failed: %s\n[lifecycle]   %s\n", s.c_str(), kind.c_str());
            if (sh.failures.size() < 8) sh.failures.push_back({s, what});
            auto it = sh.failureKinds.find(kind);
            if (it == sh.failureKinds.end()) sh.failureKinds[kind] = {1, s};
            else {
                ++it->second.first;
                if (s.size() < it->second.second.size()) it->second.second = s;
            }
        }
    }
    return next;
}

void dfs(const World& w, Shared& sh, std::vector<Op>& prefix, int depth) {
    const std::vector<Op> next = visit(w, sh, prefix);
    if (int(prefix.size()) >= depth) return;
    for (const Op& o : next) {
        prefix.push_back(o);
        dfs(w, sh, prefix, depth);
        prefix.pop_back();
    }
}

#if defined(__SANITIZE_THREAD__)
constexpr int kSanitizerLowers = 2;
#elif defined(__SANITIZE_ADDRESS__)
constexpr int kSanitizerLowers = 1;
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer)
constexpr int kSanitizerLowers = 2;
#elif __has_feature(address_sanitizer)
constexpr int kSanitizerLowers = 1;
#else
constexpr int kSanitizerLowers = 0;
#endif
#else
constexpr int kSanitizerLowers = 0;
#endif

int envDepth(int base) {
    const char* e = std::getenv("PALLADION_LIFECYCLE_DEPTH");
    if (!e || !*e) return std::max(0, base - kSanitizerLowers);
    if (*e == '+' || *e == '-') return std::max(0, base + std::atoi(e));
    return std::max(0, std::atoi(e));
}
unsigned envThreads() {
    if (const char* e = std::getenv("PALLADION_LIFECYCLE_THREADS"); e && *e) return std::max(1, std::atoi(e));
    return std::max(1u, std::min(8u, std::thread::hardware_concurrency()));
}
bool worldSelected(const std::string& name) {
    const char* e = std::getenv("PALLADION_LIFECYCLE_WORLDS");
    if (!e || !*e) return true;
    const std::string s = std::string(",") + e + ",";
    return s.find("," + name + ",") != std::string::npos;
}

std::string alphabetOf(const World& w) {
    std::string s;
    for (K k : w.alphabet) s += std::string(s.empty() ? "" : " ") + kName[int(k)];
    return s;
}

void explore(const World& w) {
    if (!worldSelected(w.name)) GTEST_SKIP() << "not in PALLADION_LIFECYCLE_WORLDS";
    const int depth = envDepth(w.depth);
    const unsigned threads = envThreads();
    Shared sh;
    const auto t0 = std::chrono::steady_clock::now();
    // Work items: the prefixes at the first level that has enough of them for the threads; the levels above are
    // visited here.
    std::vector<std::vector<Op>> level{{}};
    int lv = 0;
    while (lv < depth && level.size() < size_t(threads) * 8) {
        std::vector<std::vector<Op>> deeper;
        for (const auto& p : level)
            for (const Op& o : visit(w, sh, p)) {
                deeper.push_back(p);
                deeper.back().push_back(o);
            }
        level = std::move(deeper);
        ++lv;
    }
    std::atomic<size_t> nextItem{0};
    auto worker = [&]() {
        for (size_t i; (i = nextItem.fetch_add(1)) < level.size();) {
            std::vector<Op> p = level[i];
            dfs(w, sh, p, depth);
        }
    };
    std::vector<std::thread> pool;
    for (unsigned i = 0; i < threads; ++i) pool.emplace_back(worker);
    for (auto& t : pool) t.join();
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("[lifecycle] world %s on %s: operations {%s}; depth %d; %llu sequences (longest %llu operations) in "
                "%.1f s on %u threads\n",
                w.name.c_str(), nameOf(w.cfg), alphabetOf(w).c_str(), depth,
                (unsigned long long)sh.sequences.load(), (unsigned long long)sh.maxOps.load(), secs, threads);
    for (const auto& [what, v] : sh.unstated)
        std::printf("[lifecycle]   unstated by gpu.h: %s\n[lifecycle]     shortest: %s\n", what.c_str(), v.second.c_str());
    for (const auto& [what, v] : sh.reached)
        std::printf("[lifecycle]   reached (%zu sequences): %s\n[lifecycle]     shortest: %s\n", v.count, what.c_str(),
                    v.shortest.c_str());
    if (depth >= w.depth)  // a shallower run (a sanitizer's) need not reach them
        for (const std::string& want : w.mustReach)
            EXPECT_TRUE(sh.reached.count(want)) << "world " << w.name << " never reached: " << want;
    std::string unruled;
    for (const auto& [what, v] : sh.findings) {
        bool known = false;
        for (const std::string& k : kAwaitingRuling) known |= what.find(k) != std::string::npos;
        std::printf("[lifecycle]   finding%s (%zu sequences): %s\n[lifecycle]     shortest: %s\n",
                    known ? " awaiting a ruling" : "", v.first, what.c_str(), v.second.c_str());
        if (!known) unruled += "  " + what + "\n    shortest: " + v.second + "\n";
    }
    EXPECT_TRUE(unruled.empty()) << "world " << w.name << ": findings not listed in kAwaitingRuling:\n" << unruled;
    std::fflush(stdout);
    ::testing::Test::RecordProperty("sequences", int(sh.sequences.load()));
    ::testing::Test::RecordProperty("depth", depth);
    std::string kinds;
    for (const auto& [k, v] : sh.failureKinds)
        kinds += "  " + std::to_string(v.first) + "x " + k + "\n    shortest: " + v.second + "\n";
    std::string first;
    for (size_t i = 0; i < sh.failures.size() && i < 2; ++i)
        first += "  " + sh.failures[i].sequence + "\n    " + sh.failures[i].what + "\n";
    EXPECT_TRUE(sh.failureKinds.empty()) << "world " << w.name << ": the core and the model disagree, or an invariant "
                                         << "broke:\n"
                                         << kinds << "first:\n"
                                         << first;
}

TEST(Lifecycle, ACarriedSlotOnVulkan) { explore(carriedWorld(sc::Api::Vulkan)); }
TEST(Lifecycle, ACarriedSlotOnMetal) { explore(carriedWorld(sc::Api::Metal)); }
TEST(Lifecycle, ACarriedScratchSlotOnVulkan) { explore(carriedWorld(sc::Api::Vulkan, Memory::Scratch)); }
TEST(Lifecycle, ACarriedScratchSlotOnMetal) { explore(carriedWorld(sc::Api::Metal, Memory::Scratch)); }
TEST(Lifecycle, RetriesOfAProductOnVulkan) { explore(retryWorld(sc::Api::Vulkan)); }
TEST(Lifecycle, RetriesOfAProductOnMetal) { explore(retryWorld(sc::Api::Metal)); }
TEST(Lifecycle, TheComponentsOfAProductOnVulkan) { explore(componentsWorld(sc::Api::Vulkan)); }
TEST(Lifecycle, AListLeftUnendedOnVulkan) { explore(listWorld(sc::Api::Vulkan)); }
TEST(Lifecycle, ThreeRecordingsMixedOnVulkan) { explore(mixedWorld(sc::Api::Vulkan)); }
TEST(Lifecycle, ThreeRecordingsMixedOnMetal) { explore(mixedWorld(sc::Api::Metal)); }
TEST(Lifecycle, ARecordingsSegmentsAgainstAProductOnVulkan) { explore(segmentsWorld(sc::Api::Vulkan)); }
TEST(Lifecycle, ARecordingsSegmentsAgainstAProductOnMetal) { explore(segmentsWorld(sc::Api::Metal)); }

// The comparison run for the Failed generation's key: with the key off (detail::setFailedGenerationEmpty), every read
// it would have emptied runs on the path a dependency found bad at completion takes, and ends Invalidated.
World comparison(World w) {
    w.name += "-comparison";
    w.failedGenerationEmpty = false;
    w.mustReach = {"comparison: a read the Failed generation's key would have emptied, run instead"};
    return w;
}
TEST(Lifecycle, TheFailedGenerationKeyChangesNoOutcomeInTheComponents) {
    explore(comparison(componentsWorld(sc::Api::Vulkan)));
}
TEST(Lifecycle, TheFailedGenerationKeyChangesNoOutcomeInARecordingsSegments) {
    explore(comparison(segmentsWorld(sc::Api::Vulkan)));
}
TEST(Lifecycle, TheFailedGenerationKeyChangesNoOutcomeInThreeRecordings) {
    World w = comparison(mixedWorld(sc::Api::Vulkan));
    w.mustReach.clear();  // where a failure leaves a producer's last write in flight, if any; required in the components
    explore(w);
}

// One named sequence, replayed in a world and finished as the enumeration finishes it: the failure, or empty.
std::string replay(const World& w, const std::vector<std::string>& names) {
    Shared sh;
    Run run(w, sh);
    for (const std::string& n : names) {
        std::optional<Op> pick;
        for (const Op& o : run.candidates())
            if (run.opName(o) == n) pick = o;
        if (!pick) return "no operation " + n + " after " + run.sequence();
        if (!run.apply(*pick)) break;
    }
    if (!run.failed()) run.finish();
    return run.failed() ? run.sequence() + ": " + run.failure() : "";
}

// A device fault on a reader the Failed generation's key would have emptied is that reader's own verdict, Failed:
// the comparison run's assertion holds for clean completions only.
TEST(Lifecycle, AFaultOnAReaderTheKeyWouldHaveEmptiedIsItsOwnVerdict) {
    EXPECT_EQ(replay(comparison(componentsWorld(sc::Api::Vulkan)),
                     {"record(produce|refill)=A", "record(read-b)=B", "submit(A)", "submit(A)", "fail", "submit(B)",
                      "complete", "fail"}),
              "");
}

// A recording's worst outcome: its first segment rejected, its second empty (its product's producer dropped before
// its write) in the same submission; onDone says Failed.
TEST(Lifecycle, ARejectedSegmentBeforeAnEmptyOneMakesTheRecordingFailed) {
    EXPECT_EQ(replay(segmentsWorld(sc::Api::Vulkan),
                     {"record(produce)=A", "record(fill|read-p)=B", "drop(A)", "submit-both(B)", "reject"}),
              "");
}


// ---- The pressure world -----------------------------------------------------------------------------------------------
//
// Every waiter is called when it should be, and only then (the coordinator's ruling on M3's pressure findings): an
// admission told to wait (Budget::whenRoom), a growth told to wait (Frame::grow), a resident range the device refused
// (whenRoom). Each world is a small root (far under the pools' floor, so an idle point frees nothing), a few agents with
// fixed reservations, and an alphabet: admit; admit with the pool's growth held outside the lock (ParkPoint::Growth)
// and resume it; grow; record and submit a one-pass graph; complete the oldest submission; release a frame; the reclaim
// step; cap the device at its live bytes and lift the cap; allocate and release a resident range. Every sequence up to
// the world's depth is replayed from a new trace device with no reclaim thread. Two invariants:
//  (1) No stuck waiter. At the end of every sequence (every prefix is one), a drain resumes a held growth, retries an
//      admission whose waiter was called and still holds its need (its owner's retry), releases every frame whose owner
//      does not wait to grow, completes every submission, releases every range and runs the reclaim step, to a fixpoint: a waiter still uncalled then waited on nothing that could come back but what other
//      waiters hold. And an admission answered never at the sequence's last operation, which the drain then admits
//      (retried with the reclaim step between), was answered never while room could still come back.
//  (2) No spin (the coordinator's ruling): with no real return to its root between them, a waiter (an agent's waits
//      for room, or its growth, across its retries) is called at most once. A real return is a frame finished (its
//      memory and its surfaces), a range released, memory the reclaim step freed, or, for a waiter told to wait after
//      it began, a growth or a reservation held outside the lock and rolled back (what finding 14's waiter waits on).
//      The fourth form's device-pressure events (a cohort's recovery, the gate made available, nothing able to come
//      back; gpu.h, "Room") justify a call as a rollback does: bounded by attempts, so the rollback-only bound applies.
//      The strict form, a call with no return since the waiter sampled its epoch, is counted and printed as a figure:
//      a single idle call (the epoch calls every waiter under the root, so a rollback's call for the one told to wait
//      beside it also reaches the rest). PALLADION_PRESSURE_STRICT=1 makes the strict form the gate.
//      Named sequences are judged in the strict form (replay below): the stale flag's and P1's, whose wrong call is a
//      single idle call that the no-spin gate does not see.
// Ranges are judged by (2) only: gpu.h gives a refused range no "never", so waiting for nothing is its owner's choice.
// PALLADION_LIFECYCLE_DEPTH, _THREADS and _WORLDS apply as above (the pressure worlds are named "pressure-*").
namespace pressure {

enum class P : uint8_t {
    Admit, AdmitHeld, Resume, Grow, Submit, Release, Complete, Reclaim, Cap, Uncap, Range, RangeHeld, ReleaseRange,
    Product, ReleaseProduct, MakeSurface, ReleaseSurface, RangeMade, ProductMade, SurfaceMade, AdmitMade, DropHold
};
const char* kPName[] = {"admit", "admit-held", "resume", "grow", "submit", "release", "complete", "reclaim", "cap",
                        "uncap", "range", "range-held", "release-range", "product",
                        "release-product", "make-surface", "release-surface", "range-made", "product-made",
                        "make-surface-made", "admit-made", "drop-hold"};

// The worlds' unit of memory. Every part a world admits (4 to 56 units) is then a size the frame pool makes as it is
// (framepool::chunkSize), so a world's sums are what its frames are charged.
constexpr uint64_t kUnit = 128 * KiB;

struct AgentSpec {
    std::string name;
    uint64_t scratch = 0, readback = 0;
    int surface = -1;      // the world's surface its reservation names
    uint64_t grow = 0;     // what its frame asks Frame::grow for
    uint64_t range = 0;    // a resident range's bytes (a range agent admits nothing)
    bool admitted = false;  // admitted as the world opens
    int budget = -1;        // the world's child budget of the frame root it admits on (-1: none)
    int root = 0;           // with no child budget, the root it admits on: 0 frame, 1 resident, 2 derived
    uint64_t product = 0;   // a product of two byte components of this size each, on the derived budget
    uint64_t planes = 0;    // a surface of two byte planes of this size each, on the surface budget
    bool hold = false;      // its frame writes a readback slot, which its hook holds (Recording::holdReadback) until a
                            // drop-hold: the chunk stays charged to its budget past the frame's finish
};

struct PWorld {
    std::string name;
    uint64_t frameRoot = 64 * kUnit, residentRoot = 64 * kUnit, derivedRoot = 64 * kUnit, surfaceRoot = 256 * kUnit;
    uint64_t capSlack = 0;  // cap: the device takes this many bytes more than it holds
    int surfaces = 0;
    std::vector<uint64_t> children;  // child budgets of the frame root, by limit
    std::vector<AgentSpec> agents;
    std::vector<P> alphabet;
    int depth = 4;
    std::vector<std::string> mustReach;
};

struct POp {
    P k;
    int a = -1;
};

enum class Root : uint8_t { Frame, Resident, Derived, Surface, All };
struct Return {
    int op;
    Root root;
    int heldSince = -1;      // a growth refused outside the lock: the operation it began in
    uint64_t liveAfter = 0;  // device memory freed (a reclaim's, a release's): the device's live bytes after it
    bool device = false;     // returned only below the waiter's live bytes when it sampled (any root)
    bool rollback = false;   // a refused attempt's own memory given back (held and rolled back, or freed in one operation)
    bool mark = false;       // a marked change under the root (gpu.h, "Release", "Room"): it calls admission tickets only
};

struct PShared {
    std::atomic<uint64_t> sequences{0};
    std::mutex m;
    std::map<std::string, std::pair<size_t, std::string>> failures;  // kind -> (count, shortest)
    std::map<std::string, std::pair<size_t, std::string>> reached;
    std::atomic<uint64_t> idleCalls{0}, idleSequences{0};                // the strict form's single idle calls
    std::map<std::string, std::pair<size_t, std::string>> idle;          // by waiter: (count, shortest)
};

bool strictForm() {
    const char* e = std::getenv("PALLADION_PRESSURE_STRICT");
    return e && *e == '1';
}

class PRun {
public:
    PRun(const PWorld& w, PShared& sh, bool strict = strictForm()) : w_(w), sh_(sh), st_(w.agents.size()), strict_(strict) {
        DeviceOptions o;
        o.reclaimThread = false;  // sequences are replayed exactly: the reclaim step runs where an operation calls it
        o.budgets.frame = w.frameRoot, o.budgets.resident = w.residentRoot;
        o.budgets.derived = w.derivedRoot, o.budgets.surface = w.surfaceRoot;
        t_ = TraceDevice::create(DeviceClass::VulkanCore, trace::factsFor(DeviceClass::VulkanCore), o);
        if (w.surfaces) surfaces_ = t_->surfaces(Format::R8Unorm, 16, 16, uint32_t(w.surfaces));
        for (size_t c = 0; c < w.children.size(); ++c)
            children_.push_back(d().frameBudget().child("j" + std::to_string(c), w.children[c]));
        Builder b;
        b.fill(b.scratch(256));
        graph_ = b.build();
        Builder h;  // a frame that holds its readback writes it
        h.fill(h.readback(256));
        holdGraph_ = h.build();
        Builder e;  // a frame with no memory of its own (surfaces only) submits a pass that names nothing
        e.compute({});
        emptyGraph_ = e.build();
        for (size_t i = 0; i < w.agents.size(); ++i)
            if (w.agents[i].admitted) {
                const Admission a = d().admit(budgetOf(int(i)), reservation(int(i)));
                if (!a.frame) fail("the world's opening admission of " + w.agents[i].name + " was refused: " + a.what, "the world's opening refused");
                st_[i].frame = a.frame;
            }
        settle();
    }
    ~PRun() {
        for (size_t i = 0; i < st_.size(); ++i)
            if (st_[i].held) {
                detail::coreOf(d()).releasePark(st_[i].heldAt);
                st_[i].th.join();
            }
        t_->completeAll();
        for (auto& s : st_) s.hold.reset();  // a hold is dropped while its device is open
        for (auto& s : st_) {
            if (s.frame) s.frame->release();
            s.frame.reset();
            s.range.reset();
            s.heldRange.reset();
            s.heldProduct.reset();
            s.heldSurface.reset();
            s.product.reset();
            s.surface.reset();
            s.heldAnswer = {};  // a held admission joined above answered here: its frame must go before the device
        }
        surfaces_.clear();
        t_.reset();  // waiters still registered are discarded by the close, uncalled
    }

    Device& d() { return t_->device(); }
    bool failed() const { return !failure_.empty(); }
    const std::string& failure() const { return failure_; }
    const std::string& failureKind() const { return failureKind_; }
    std::string sequence() const {
        std::string s;
        for (const std::string& n : names_) s += (s.empty() ? "" : " ") + n;
        return s.empty() ? "(empty)" : s;
    }
    std::string opName(const POp& o) const {
        return std::string(kPName[int(o.k)]) + (o.a >= 0 ? "(" + w_.agents[o.a].name + ")" : "");
    }

    std::vector<POp> candidates() const {
        std::vector<POp> out;
        bool anyHeld = false;
        for (const auto& s : st_) anyHeld |= s.held;
        for (P k : w_.alphabet) {
            switch (k) {
                case P::Complete:
                    if (!pending_.empty()) out.push_back({k});
                    break;
                case P::Reclaim: out.push_back({k}); break;
                case P::Cap:
                    if (!capped_) out.push_back({k});
                    break;
                case P::Uncap:
                    if (capped_) out.push_back({k});
                    break;
                default:
                    for (int i = 0; i < int(st_.size()); ++i)
                        if (enabled(k, i, anyHeld)) out.push_back({k, i});
            }
        }
        return out;
    }

    void apply(const POp& o) {
        names_.push_back(opName(o));
        ++op_;
        liveAt_[op_] = t_->liveBytes();
        switch (o.k) {
            case P::Admit: admit(o.a, false); break;
            case P::AdmitHeld: admit(o.a, true); break;
            case P::Resume: resume(o.a); break;
            case P::Grow: grow(o.a); break;
            case P::Submit: submit(o.a); break;
            case P::Release: release(o.a); break;
            case P::Complete: complete(); break;
            case P::Reclaim: reclaim(); break;
            case P::Cap:
                t_->capMemory(t_->liveBytes() + w_.capSlack);
                capped_ = true, capOp_ = op_;
                break;
            case P::Uncap:
                t_->capMemory(~uint64_t(0));
                capped_ = false, capOp_ = liftOp_ = op_;
                break;
            case P::Range: range(o.a, false); break;
            case P::RangeHeld: range(o.a, true); break;
            case P::RangeMade: range(o.a, true, detail::Core::ParkPoint::Made); break;
            case P::ReleaseRange: releaseRange(o.a); break;
            case P::Product: product(o.a, false); break;
            case P::ProductMade: product(o.a, true); break;
            case P::SurfaceMade: makeSurface(o.a, true); break;
            case P::AdmitMade: admit(o.a, true, detail::Core::ParkPoint::Made); break;
            case P::ReleaseProduct:
                st_[o.a].product.reset();
                returns_.push_back({op_, Root::Derived});
                deviceFreed();
                break;
            case P::MakeSurface: makeSurface(o.a, false); break;
            case P::ReleaseSurface:
                st_[o.a].surface.reset();
                returns_.push_back({op_, Root::Surface});
                deviceFreed();
                break;
            case P::DropHold: dropHold(o.a); break;
        }
        liveFell();
        settle();
    }
    // Device memory the operation freed in all (a rollback of what another attempt made before a waiter sampled, say):
    // a return to a waiter the device refused, when below what it held as that waiter sampled.
    void liveFell() {
        if (t_->liveBytes() < liveAt_[op_]) returns_.push_back({op_, Root::All, -1, t_->liveBytes(), true, true});
    }

    // Invariant (1): see the section's head.
    void drain() {
        const int last = op_;
        for (int round = 0; round < 64 && !failed(); ++round) {
            bool progress = false;
            auto step = [&](const POp& o) {
                names_.push_back("[drain] " + opName(o));
                ++op_;
                liveAt_[op_] = t_->liveBytes();
                progress = true;
                switch (o.k) {
                    case P::Admit: admit(o.a, false); break;
                    case P::Resume: resume(o.a); break;
                    case P::Release: release(o.a); break;
                    case P::Complete: complete(); break;
                    case P::ReleaseRange: releaseRange(o.a); break;
                    case P::ReleaseProduct:
                        st_[o.a].product.reset();
                        returns_.push_back({op_, Root::Derived});
                        deviceFreed();
                        break;
                    case P::ReleaseSurface:
                        st_[o.a].surface.reset();
                        returns_.push_back({op_, Root::Surface});
                        deviceFreed();
                        break;
                    case P::DropHold: dropHold(o.a); break;
                    default: break;
                }
                liveFell();
                settle();
            };
            for (int i = 0; i < int(st_.size()); ++i)
                if (st_[i].held) step({P::Resume, i});
            // A waiter called retries, as its owner does (gpu.h, Budget::whenRoom): its retry may schedule the batch
            // its room needs (gpu.h, "Release", "Room").
            for (int i = 0; i < int(st_.size()); ++i)
                if (admits(i) && st_[i].called && st_[i].wait == Wait::None && (!st_[i].frame || st_[i].released) &&
                    !st_[i].held)
                    step({P::Admit, i});
            for (int i = 0; i < int(st_.size()); ++i)
                if (st_[i].frame && !st_[i].released && st_[i].wait != Wait::Growth) step({P::Release, i});
            while (!pending_.empty() && !failed()) step({P::Complete});
            for (int i = 0; i < int(st_.size()); ++i) {
                if (st_[i].range) step({P::ReleaseRange, i});
                if (st_[i].product) step({P::ReleaseProduct, i});
                if (st_[i].surface) step({P::ReleaseSurface, i});
                if (st_[i].hold) step({P::DropHold, i});
            }
            ++op_;
            if (reclaim()) progress = true, names_.push_back("[drain] reclaim");
            settle();
            if (!progress) break;
        }
        if (failed()) return;
        for (int i = 0; i < int(st_.size()); ++i) {
            const St& s = st_[i];
            if (s.wait == Wait::Growth)
                return fail(w_.agents[i].name + "'s growth still waits with nothing outstanding but what other waiters hold",
                            "(1) a growth left waiting");
            if (s.wait == Wait::Room && admits(i))
                return fail(w_.agents[i].name + "'s admission still waits for room with nothing outstanding but what " +
                                "other waiters hold" + surfaceStates(),
                            "(1) an admission left waiting");
            // A creation still waiting, its retry made now with the device's cap as it was when it began: memory came
            // back after it began (nothing else lets a retry through), and its waiter was not called (D2).
            if (s.wait == Wait::Room && !admits(i) && capOp_ < std::min(s.since, s.capSince) && retryMakes(i))
                return fail(w_.agents[i].name + "'s creation still waits, uncalled, though its retry is made",
                            "(1) a creation left waiting while its retry is made");
        }
        for (int i = 0; i < int(st_.size()); ++i) {
            // Not judged when the device's cap was lifted after the attempt began (held, its never came after it): the
            // drain then admits it on capacity no release gave back, which the layer cannot see.
            if (st_[i].neverOp != last || last == 0 || liftOp_ >= st_[i].neverSince) continue;
            for (int k = 0; k < 3; ++k) {
                ++op_;
                const Admission a = d().admit(budgetOf(i), reservation(i));
                if (a.frame) {
                    a.frame->release();
                    return fail(w_.agents[i].name + "'s admission was answered never (" + st_[i].neverWhat +
                                    "), and the drain then admitted it",
                                "(1) an admission answered never while room could come back");
                }
                if (a.refused.never()) break;
                ++op_;
                reclaim();
            }
            settle();
        }
    }

    // A creation's retry, made and let go at once: whether it is made now.
    bool retryMakes(int i) {
        const AgentSpec& a = w_.agents[i];
        ++op_;
        if (a.range) return d().allocate(d().residentBudget(), a.range, a.name)->state() != RangeState::Refused;
        if (a.product) {
            ComponentDesc c;
            c.kind = SlotKind::Bytes, c.bytes = a.product, c.label = "c";
            return d().product(d().derivedBudget(), {c, c}, a.name)->state() != ProductState::Refused;
        }
        if (a.planes) {
            PlaneDesc pl;
            pl.kind = SlotKind::Bytes, pl.bytes = a.planes;
            return t_->surface({pl, pl}, a.name).surface != nullptr;
        }
        return false;
    }

    std::string surfaceStates() const {
        std::string out;
        for (const auto& sf : surfaces_) out += std::string(out.empty() ? " (surfaces:" : "") + " " + std::to_string(int(sf->state()));
        return out.empty() ? out : out + ")";
    }
    // Whether the agent the named operation acts for is waiting, uncalled.
    bool waiting(const std::string& opName) const {
        for (int i = 0; i < int(st_.size()); ++i)
            if (opName.find("(" + w_.agents[i].name + ")") != std::string::npos) return st_[i].wait != Wait::None;
        return false;
    }

    void reached(const std::string& what) {
        std::lock_guard<std::mutex> l(sh_.m);
        auto it = sh_.reached.find(what);
        const std::string s = sequence();
        if (it == sh_.reached.end()) sh_.reached[what] = {1, s};
        else {
            ++it->second.first;
            if (s.size() < it->second.second.size()) it->second.second = s;
        }
    }

private:
    enum class Wait : uint8_t { None, Room, Growth };
    enum class Call : uint8_t { Room, Granted, Refused };
    struct St {
        std::shared_ptr<Frame> frame;
        bool released = false, finished = false;
        int pending = 0;  // submissions of its frame not yet completed
        Wait wait = Wait::None;
        int since = -1;     // the operation its epoch was sampled in
        int lastCall = -1;  // the operation it was last called in (across its retries)
        int byRollbacks = 0;  // its calls since a return that is no rollback (a release, a frame finished, a reclaim)
        uint64_t liveAtSince = 0;  // the device's live bytes when it sampled (a reclaim returns only below them)
        std::shared_ptr<Product> product;
        std::shared_ptr<Surface> surface;
        int neverOp = -1;
        int neverSince = -1;  // the operation its never's attempt began in
        std::string neverWhat;
        bool held = false;  // its admission is held at the pool's growth, or its range at its creation
        detail::Core::ParkPoint heldAt = detail::Core::ParkPoint::Growth;
        std::shared_ptr<ResidentRange> heldRange;
        enum class Held : uint8_t { Admit, Range, Product, Surface } heldKind = Held::Admit;
        std::shared_ptr<Product> heldProduct;
        std::shared_ptr<Surface> heldSurface;
        Refusal heldRefused;  // a held surface creation's
        // Its last refusal's lineage, which its next attempt presents (gpu.h, Lineage: the caller's contract); empty
        // after a grant. The drain's attempts present none (arrivals). `linOp`: the operation its lineage began in. A
        // retry held back at the gate is answered by that entry's state (a cap lifted since is no event, gpu.h), so
        // the checks against the device's cap date such an answer from there (`capSince`, `neverSince`).
        Lineage lin;
        int linOp = -1;
        int capSince = -1;
        int heldOp = -1;
        std::thread th;
        Admission heldAnswer;
        bool called = false;  // its waiting admission was called and has not retried since
        std::shared_ptr<std::atomic<bool>> heldDone = std::make_shared<std::atomic<bool>>(false);
        std::shared_ptr<ResidentRange> range;
        std::unique_ptr<ReadbackHold> hold;  // its readback chunk, held by its last submission's hook
    };
    bool admits(int i) const {
        const AgentSpec& a = w_.agents[i];
        return !a.range && !a.product && !a.planes;
    }
    Root rootOf(int i) const {
        const AgentSpec& a = w_.agents[i];
        if (a.range) return Root::Resident;
        if (a.product) return Root::Derived;
        if (a.planes) return Root::Surface;
        if (a.budget >= 0) return Root::Frame;
        return a.root == 1 ? Root::Resident : a.root == 2 ? Root::Derived : Root::Frame;
    }
    void sampled(int i, int since) {
        st_[i].since = since;
        st_[i].liveAtSince = liveAt_.count(since) ? liveAt_[since] : t_->liveBytes();
        // Held, its refusal came as it was resumed (this operation): the device held then what it held as this began.
        if (since < op_ && liveAt_.count(op_)) st_[i].liveAtSince = std::max(st_[i].liveAtSince, liveAt_[op_]);
    }

    bool enabled(P k, int i, bool anyHeld) const {
        const AgentSpec& a = w_.agents[i];
        const St& s = st_[i];
        const bool idle = !s.frame && !s.held && s.wait == Wait::None && !s.hold;  // a hold's drop comes first
        switch (k) {
            case P::Admit: return admits(i) && idle;
            case P::AdmitHeld: return admits(i) && idle && !anyHeld && a.surface < 0;
            case P::Product: return a.product && !s.product && !s.held && s.wait == Wait::None;
            case P::ProductMade: return a.product && !s.product && !s.held && s.wait == Wait::None && !anyHeld;
            case P::SurfaceMade: return a.planes && !s.surface && !s.held && s.wait == Wait::None && !anyHeld;
            case P::AdmitMade: return admits(i) && idle && !anyHeld && a.surface < 0;
            case P::ReleaseProduct: return bool(s.product);
            case P::MakeSurface: return a.planes && !s.surface && !s.held && s.wait == Wait::None;
            case P::ReleaseSurface: return bool(s.surface);
            case P::RangeHeld:
            case P::RangeMade: return a.range && !s.range && !s.held && s.wait == Wait::None && !anyHeld;
            case P::Resume: return s.held;
            case P::Grow: return a.grow && s.frame && !s.released && s.wait == Wait::None;
            case P::Submit: return s.frame && !s.released && s.wait == Wait::None && s.pending == 0;
            case P::Release: return s.frame && !s.released;
            case P::Range: return a.range && !s.range && !s.held && s.wait == Wait::None;
            case P::ReleaseRange: return bool(s.range);
            case P::DropHold: return bool(s.hold);
            default: return false;
        }
    }

    Budget& budgetOf(int i) {
        const int c = w_.agents[i].budget;
        if (c >= 0) return *children_[c];
        const int r = w_.agents[i].root;
        return r == 1 ? d().residentBudget() : r == 2 ? d().derivedBudget() : d().frameBudget();
    }

    Reservation reservation(int i) const {
        const AgentSpec& a = w_.agents[i];
        Reservation r;
        r.scratch = a.scratch, r.readback = a.readback;
        if (a.surface >= 0) r.surfaces.push_back(surfaces_[a.surface]);
        return r;
    }

    void fail(const std::string& what, const std::string& kind) {
        if (failed()) return;
        failure_ = what;
        failureKind_ = kind;
    }

    void logCall(int i, Call c) {
        std::lock_guard<std::mutex> l(callsM_);
        calls_.push_back({i, c});
    }

    // The lineage an attempt that began in `since` presented, and the one its answer hands back: the operation its
    // answer is dated from against the device's cap.
    int lineageAnswer(St& s, Lineage back, int since) {
        const bool presented = bool(s.lin);
        s.lin = back;
        const int from = presented && s.linOp >= 0 ? std::min(since, s.linOp) : since;
        if (!back) s.linOp = -1;
        else if (!presented || s.linOp < 0) s.linOp = since;
        s.capSince = from;
        return from;
    }

    void answer(int i, Admission a, int since) {
        St& s = st_[i];
        const int from = lineageAnswer(s, a.frame ? Lineage{} : a.refused.lineage(), since);
        if (a.frame) {
            s.frame = a.frame, s.released = false, s.finished = false, s.pending = 0;
            reached("an admission granted");
            return;
        }
        if (a.refused.never()) {
            s.neverOp = op_, s.neverSince = from, s.neverWhat = a.what;
            reached("an admission answered never");
            return;
        }
        reached(a.what.empty() ? "an admission told to wait (budget, surface or a waiting growth)"
                               : a.what.find("bound") != std::string::npos ? "an admission told to wait at the pool's bound"
                                                                         : "an admission told to wait on the device's refusal");
        s.wait = Wait::Room;
        sampled(i, since);
        budgetOf(i).whenRoom(a.refused.ticket(), [this, i] { logCall(i, Call::Room); });
    }

    // Held at `at`: Growth, its growth held before the driver call; Made, after it.
    void admit(int i, bool hold, detail::Core::ParkPoint at = detail::Core::ParkPoint::Growth) {
        St& s = st_[i];
        s.neverOp = -1;
        s.called = false;
        Reservation r = reservation(i);
        r.retryOf = s.lin;
        if (!hold) return answer(i, d().admit(budgetOf(i), r), op_);
        detail::Core& core = detail::coreOf(d());
        core.armPark(at);
        s.heldDone->store(false);
        auto done = s.heldDone;
        Admission* out = &s.heldAnswer;
        Budget* budget = &budgetOf(i);
        Device* dev = &d();
        s.th = std::thread([dev, budget, r, out, done]() mutable {
            *out = dev->admit(*budget, r);
            done->store(true);
        });
        bool parked = false;
        for (int k = 0; k < 10000 && !parked && !done->load(); ++k) parked = core.waitParked(at, 1);
        if (!parked) {
            core.releasePark(at);
            s.th.join();
            return answer(i, std::exchange(s.heldAnswer, {}), op_);
        }
        s.held = true, s.heldOp = op_, s.heldAt = at, s.heldKind = St::Held::Admit;
        reached(at == detail::Core::ParkPoint::Made ? "an admission's growth answer held after its driver call"
                                                    : "an admission's growth held outside the lock");
    }

    void resume(int i) {
        St& s = st_[i];
        if (s.heldKind != St::Held::Admit) {
            detail::coreOf(d()).releasePark(s.heldAt);
            s.th.join();
            s.held = false;
            if (s.heldKind == St::Held::Product) return productAnswer(i, std::move(s.heldProduct), s.heldOp, true);
            if (s.heldKind == St::Held::Surface)
                return surfaceAnswer(i, std::move(s.heldSurface), s.heldRefused, s.heldOp, true);
            return rangeAnswer(i, std::move(s.heldRange), s.heldOp, true);
        }
        const uint64_t made = t_->framePool().made;
        detail::coreOf(d()).releasePark(s.heldAt);
        s.th.join();
        s.held = false;
        const bool heldMade = t_->framePool().made > made;
        if (!heldMade) {
            returns_.push_back({op_, Root::Frame, s.heldOp, 0, false, true});
            reached("a growth held outside the lock refused by the device");
        }
        // Its answer was decided at the attempt that asked for the held growth when that growth was refused (the epoch
        // admitOnce sampled, kept), else at a retry in this operation.
        answer(i, std::exchange(s.heldAnswer, {}), heldMade ? op_ : s.heldOp);
    }

    void grow(int i) {
        St& s = st_[i];
        const Grow g = s.frame->grow(kWholeFrame, w_.agents[i].grow, [this, i](bool granted, const std::string&) {
            logCall(i, granted ? Call::Granted : Call::Refused);
        });
        if (g == Grow::Waiting) {
            s.wait = Wait::Growth;
            sampled(i, op_);
            reached("a growth told to wait");
        }
    }

    void submit(int i) {
        St& s = st_[i];
        const bool hold = w_.agents[i].hold;
        const bool memory = w_.agents[i].scratch >= 256 || hold;
        auto rec = d().record(s.frame, hold ? holdGraph_ : memory ? graph_ : emptyGraph_);
        // Its own held chunk is out of reuse and charged to its reservation: a second readback needs room beyond it.
        if (rec->state() != RecordingState::Recording && s.hold)
            return reached("a frame's next recording refused while its own readback chunk is held");
        if (rec->state() != RecordingState::Recording) return fail("record refused: " + rec->refusal(), "record refused");
        if (hold)  // delivered on the thread that completes it (this one): a hold made before an earlier one's drop
            rec->onSegment([this, i, r = rec.get()](SegmentEvent&) {
                st_[i].hold = r->holdReadback(0).hold;
                if (!st_[i].hold) fail(w_.agents[i].name + "'s readback was not held", "a readback hold refused");
            });
        List* l = rec->list(0);
        if (memory) l->fill(0, 0, 16, 0);
        else l->compute(0)->end();
        l->end();
        const SegmentRef ref{rec, 0};
        if (!d().submit(std::span<const SegmentRef>(&ref, 1))) return fail("submit refused: " + rec->refusal(), "submit refused");
        ++s.pending;
        pending_.push_back(i);
    }

    void finishIfDone(int i) {
        St& s = st_[i];
        if (!s.released || s.finished || s.pending) return;
        s.finished = true;
        s.frame.reset();
        // Its bytes to its own root; a surface it held, to whoever waits for it, on any root. A chunk it holds stays
        // charged to its budget: the finish returns what it reserved beyond it, if anything.
        if (s.hold) {
            reached("a readback chunk held past its frame's finish");
            if (budgetOf(i).used() >= usedBefore_) return;
        }
        returns_.push_back({op_, w_.agents[i].surface >= 0 ? Root::All : rootOf(i)});
    }

    // The last hold's drop: after its frame's finish, the chunk to its pool and its charge to the budget, a real
    // return; before it, the chunk is the frame's again (no return).
    void dropHold(int i) {
        St& s = st_[i];
        s.hold.reset();
        if (!s.finished) return;
        reached("a held chunk dropped after its frame's finish");
        returns_.push_back({op_, rootOf(i)});
        dropOp_ = op_;
    }

    void release(int i) {
        St& s = st_[i];
        usedBefore_ = budgetOf(i).used();
        s.frame->release();
        s.released = true;
        if (s.pending) reached("a frame released with its submission in flight");
        finishIfDone(i);
    }

    void complete() {
        const int i = pending_.front();
        pending_.pop_front();
        usedBefore_ = budgetOf(i).used();
        t_->complete();
        --st_[i].pending;
        if (st_[i].released && !st_[i].pending) reached("a frame finished by its submission's delivery");
        finishIfDone(i);
    }

    bool reclaim() {
        const uint64_t before = t_->liveBytes(), freed = t_->framePool().freed;
        d().reclaim();
        if (t_->liveBytes() >= before) return false;
        // The frame pool's chunks freed are room in its pool (a bound's waiter's), whatever the device held.
        if (t_->framePool().freed > freed) returns_.push_back({op_, Root::Frame});
        returns_.push_back({op_, Root::All, -1, t_->liveBytes(), true});
        reached("the reclaim step freed memory");
        return true;
    }

    // Held at `at`: Create, its reservation held before the driver call; Made, its answer held after it.
    void range(int i, bool hold, detail::Core::ParkPoint at = detail::Core::ParkPoint::Create) {
        St& s = st_[i];
        if (!hold)
            return rangeAnswer(i, d().allocate(d().residentBudget(), w_.agents[i].range, w_.agents[i].name, s.lin), op_,
                               false);
        detail::Core& core = detail::coreOf(d());
        core.armPark(at);
        s.heldDone->store(false);
        auto done = s.heldDone;
        std::shared_ptr<ResidentRange>* out = &s.heldRange;
        Device* dev = &d();
        const uint64_t bytes = w_.agents[i].range;
        const std::string label = w_.agents[i].name;
        const Lineage lin = s.lin;
        s.th = std::thread([dev, bytes, label, lin, out, done] {
            *out = dev->allocate(dev->residentBudget(), bytes, label, lin);
            done->store(true);
        });
        bool parked = false;
        for (int k = 0; k < 10000 && !parked && !done->load(); ++k)
            parked = core.waitParked(at, 1);
        if (!parked) {
            core.releasePark(at);
            s.th.join();
            return rangeAnswer(i, std::move(s.heldRange), op_, false);
        }
        s.held = true, s.heldOp = op_, s.heldAt = at, s.heldKind = St::Held::Range;
        reached(at == detail::Core::ParkPoint::Made ? "a range's answer held after its driver call"
                                                     : "a range's reservation held while its memory is made");
    }

    void rangeAnswer(int i, std::shared_ptr<ResidentRange> r, int since, bool wasHeld) {
        St& s = st_[i];
        lineageAnswer(s, r->state() == RangeState::Refused ? r->refused().lineage() : Lineage{}, since);
        if (r->state() != RangeState::Refused) {
            s.range = std::move(r);
            return;
        }
        const bool byDevice = r->refusal().find("device") != std::string::npos;
        if (byDevice && wasHeld) {
            returns_.push_back({op_, Root::Resident, s.heldOp, 0, false, true});  // the reservation it held, rolled back
            reached("a held range refused by the device");
        }
        reached(byDevice ? "a range refused by the device" : "a range refused by its budget");
        s.wait = Wait::Room;
        sampled(i, since);
        d().residentBudget().whenRoom(r->refused().ticket(), [this, i] { logCall(i, Call::Room); });
    }

    // An operation run on its own thread and held at `at` (ParkPoint::Made: after its first driver call, before it
    // takes the lock again): true when held, else it has run to its end.
    template <class F>
    bool holdAt(int i, detail::Core::ParkPoint at, St::Held kind, F op) {
        St& s = st_[i];
        detail::Core& core = detail::coreOf(d());
        core.armPark(at);
        s.heldDone->store(false);
        auto done = s.heldDone;
        s.th = std::thread([op, done] {
            op();
            done->store(true);
        });
        bool parked = false;
        for (int k = 0; k < 10000 && !parked && !done->load(); ++k) parked = core.waitParked(at, 1);
        if (!parked) {
            core.releasePark(at);
            s.th.join();
            return false;
        }
        s.held = true, s.heldOp = op_, s.heldAt = at, s.heldKind = kind;
        return true;
    }

    std::shared_ptr<Product> makeProduct(int i, Lineage lin) {
        ComponentDesc c;
        c.kind = SlotKind::Bytes, c.bytes = w_.agents[i].product, c.label = "c";
        return d().product(d().derivedBudget(), {c, c}, w_.agents[i].name, lin);
    }
    void product(int i, bool hold) {
        St& s = st_[i];
        const Lineage lin = s.lin;
        if (!hold) return productAnswer(i, makeProduct(i, lin), op_, false);
        std::shared_ptr<Product>* out = &s.heldProduct;
        if (!holdAt(i, detail::Core::ParkPoint::Made, St::Held::Product,
                    [this, i, lin, out] { *out = makeProduct(i, lin); }))
            return productAnswer(i, std::move(s.heldProduct), op_, false);
        reached("a product's answer held after its first driver call");
    }
    void productAnswer(int i, std::shared_ptr<Product> p, int since, bool wasHeld) {
        St& s = st_[i];
        lineageAnswer(s, p->state() == ProductState::Refused ? p->refused().lineage() : Lineage{}, since);
        if (p->state() != ProductState::Refused) {
            s.product = std::move(p);
            return;
        }
        const bool byDevice = p->refusal().find("device") != std::string::npos;
        if (byDevice && wasHeld) returns_.push_back({op_, Root::Derived, s.heldOp, 0, false, true});  // its reservation, rolled back
        reached(byDevice ? "a product refused by the device" : "a product refused by its budget");
        s.wait = Wait::Room;
        sampled(i, since);
        d().derivedBudget().whenRoom(p->refused().ticket(), [this, i] { logCall(i, Call::Room); });
    }

    std::shared_ptr<Surface> createSurface(int i, Lineage lin, Refusal* refused) {
        PlaneDesc pl;
        pl.kind = SlotKind::Bytes, pl.bytes = w_.agents[i].planes;
        detail::SurfaceAnswer a = t_->surface({pl, pl}, w_.agents[i].name, lin);
        *refused = a.refused;
        return std::move(a.surface);
    }
    void makeSurface(int i, bool hold) {
        St& s = st_[i];
        const Lineage lin = s.lin;
        Refusal refused;
        if (!hold) return surfaceAnswer(i, createSurface(i, lin, &refused), refused, op_, false);
        std::shared_ptr<Surface>* out = &s.heldSurface;
        Refusal* t = &s.heldRefused;
        if (!holdAt(i, detail::Core::ParkPoint::Made, St::Held::Surface,
                    [this, i, lin, out, t] { *out = createSurface(i, lin, t); }))
            return surfaceAnswer(i, std::move(s.heldSurface), s.heldRefused, op_, false);
        reached("a surface's answer held after its first driver call");
    }
    void surfaceAnswer(int i, std::shared_ptr<Surface> sf, const Refusal& refused, int since, bool wasHeld) {
        St& s = st_[i];
        const RoomTicket& ticket = refused.ticket();
        lineageAnswer(s, sf ? Lineage{} : refused.lineage(), since);
        if (sf) {
            s.surface = std::move(sf);
            return;
        }
        if (wasHeld) returns_.push_back({op_, Root::Surface, s.heldOp, 0, false, true});  // its reservation, rolled back
        reached("a surface refused");
        s.wait = Wait::Room;
        sampled(i, since);
        d().surfaceBudget().whenRoom(ticket, [this, i] { logCall(i, Call::Room); });
    }

    void releaseRange(int i) {
        st_[i].range.reset();
        returns_.push_back({op_, Root::Resident});
        deviceFreed();
    }
    // A release that freed device memory there and then (at an idle point): a return to a waiter on any root that the
    // device refused, when it takes the device below what it held as that waiter sampled.
    void deviceFreed() { returns_.push_back({op_, Root::All, -1, t_->liveBytes(), true}); }

    // The calls made during the operation, judged by invariant (2).
    void settle() {
        // The marked changes under each root since the last settle (gpu.h, "Release", "Room"): returns to the
        // admission tickets under it, which are called by scope.
        {
            Budget* roots[] = {&d().frameBudget(), &d().residentBudget(), &d().derivedBudget(), &d().surfaceBudget()};
            const Root names[] = {Root::Frame, Root::Resident, Root::Derived, Root::Surface};
            for (int r = 0; r < 4; ++r) {
                const uint64_t m = detail::roomMarks(d(), *roots[r]);
                if (m != marks_[r]) returns_.push_back({op_, names[r], -1, 0, false, false, true});
                marks_[r] = m;
            }
        }
        // The fourth form's bounded events since the last settle (gpu.h, "Room"): a cohort's recovery (E5), the gate
        // made available (E4) and nothing able to come back (E6) call Device and Gate tickets with no memory returned.
        // Each is bounded by attempts, so it counts as a rollback does: no real return, and the rollback-only bound
        // below still applies. E6 is a state, not only an edge: a refusal while it holds is a Wait whose ticket is
        // called at once, for the retry that presents its lineage and is answered Never (the standing refusal).
        {
            const detail::PressureView p = detail::pressureView(d());
            if (pressureSeen_ && (p.cohort != pressure_.cohort || (p.available && !pressure_.available) ||
                                  p.nothingBack))
                returns_.push_back({op_, Root::All, -1, 0, false, true, false});
            pressure_ = p, pressureSeen_ = true;
        }
        std::vector<std::pair<int, Call>> calls;
        {
            std::lock_guard<std::mutex> l(callsM_);
            calls.swap(calls_);
        }
        for (const auto& [i, c] : calls) {
            St& s = st_[i];
            const std::string who = w_.agents[i].name;
            if (s.wait == Wait::None)
                return fail(who + "'s waiter was called with nothing waiting (a second call)", "(2) a waiter called twice");
            if (c != Call::Refused) {
                const Root root = rootOf(i);
                const bool admission = admits(i);
                auto returned = [&](int after) {  // a return to it at an operation past `after`
                    for (const Return& r : returns_)
                        if ((r.root == root || r.root == Root::All) && r.op > after && (!r.mark || admission) &&
                            (r.heldSince < 0 || r.heldSince < s.since) && (!r.device || r.liveAfter < s.liveAtSince))
                            return true;
                    return false;
                };
                const std::string what = who + "'s " + (c == Call::Granted ? "waiting growth was granted" : "waiter was called");
                if (s.lastCall >= 0 && !returned(s.lastCall))
                    return fail(what + " again with no return to its root since its last call", "(2) a waiter called twice "
                                "with no return between (a spin)");
                // Rollback-only exchanges end (the layer's bound ratchets: a refusal counts its own rollback out): at
                // most one call per actor with only rollbacks between real returns, and one more for the waiter's own
                // finality (Never is answered on a retry, the standing refusal's: the call that precedes it is one).
                auto realReturn = [&](int after) {
                    for (const Return& r : returns_)
                        if ((r.root == root || r.root == Root::All) && r.op > after && !r.rollback &&
                            (!r.mark || admission))
                            return true;
                    return false;
                };
                if (s.lastCall < 0 || realReturn(s.lastCall)) s.byRollbacks = 0;
                if (++s.byRollbacks > int(w_.agents.size()) + 1)
                    return fail(what + " " + std::to_string(s.byRollbacks) + " times with only rollbacks between",
                                "(2) a rollback-only exchange");
                s.lastCall = op_;
                if (!returned(s.since - 1)) {
                    ++idleCalls_;
                    if (idleFirst_.empty()) idleFirst_ = what + " with nothing returned since it sampled its epoch";
                    if (strict_)
                        return fail(what + " with nothing returned since it sampled its epoch",
                                    "(2, strict) a single idle call");
                }
            }
            if (c == Call::Refused) reached("a waiting growth refused");
            else if (op_ == dropOp_) reached("a waiter answered by a held chunk's drop");
            if (c == Call::Room && admits(i)) s.called = true;
            s.wait = Wait::None;
        }
        circles();
    }

    // Invariant (1) for growths, after every operation (gpu.h, Frame::grow): on a budget that blocks a waiting growth,
    // when every frame holding memory on it (its own and its children's) waits to grow and is not released, the
    // youngest's growth must have been refused. A frame on an ancestor or a sibling gives that budget no room.
    void circles() {
        if (failed()) return;
        for (int i = 0; i < int(st_.size()); ++i) {
            if (st_[i].wait != Wait::Growth) continue;
            const int c = w_.agents[i].budget;
            std::vector<int> chain;  // -1: the frame root
            if (c >= 0) chain.push_back(c);
            chain.push_back(-1);
            for (int b : chain) {
                Budget& bud = b < 0 ? d().frameBudget() : *children_[b];
                if (bud.used() + w_.agents[i].grow <= bud.limit()) continue;
                bool all = true, any = false;
                for (int j = 0; j < int(st_.size()); ++j) {
                    const AgentSpec& a = w_.agents[j];
                    if (b >= 0 && a.budget != b) continue;  // not on this child budget
                    if (b < 0 && a.root != 0) continue;     // not under the frame root
                    // A finished frame's held chunk is memory held on the budget that its drop brings back: no circle.
                    if (st_[j].finished && st_[j].hold) any = true, all = false;
                    // An admission held between its commit and its makes holds its reservation and progresses on its
                    // own (gpu.h, "Release", "Room"): a holder that waits for no growth, so no circle.
                    if (st_[j].held && st_[j].heldKind == St::Held::Admit && a.scratch + a.readback != 0)
                        any = true, all = false;
                    if (!st_[j].frame || st_[j].finished || a.scratch + a.readback == 0) continue;
                    any = true;
                    all &= st_[j].wait == Wait::Growth && !st_[j].released;
                }
                if (any && all)
                    return fail("every frame holding memory on budget " + std::string(b < 0 ? "frame" : "j" + std::to_string(b)) +
                                    " waits to grow, and none was refused",
                                "(1) a growth circle left unbroken");
            }
        }
    }

    const PWorld& w_;
    PShared& sh_;
    std::vector<St> st_;
    std::vector<std::shared_ptr<Surface>> surfaces_;
    std::vector<Budget*> children_;
    PassGraph graph_, emptyGraph_, holdGraph_;
    uint64_t usedBefore_ = 0;
    int dropOp_ = -1;  // the operation that last dropped a hold after its frame's finish  // the finishing frame's budget's used bytes before its release or its delivery
    std::deque<int> pending_;
    std::vector<Return> returns_;
    uint64_t marks_[4] = {};  // each root's marked changes at the last settle
    detail::PressureView pressure_;  // the device's pressure at the last settle
    bool pressureSeen_ = false;
    std::map<int, uint64_t> liveAt_;  // the device's live bytes as each operation began
    std::mutex callsM_;
    std::vector<std::pair<int, Call>> calls_;
    std::vector<std::string> names_;
    std::string failure_, failureKind_;
    int op_ = 0;
    bool strict_ = false;
    uint64_t idleCalls_ = 0;
    std::string idleFirst_;

public:
    uint64_t idleCalls() const { return idleCalls_; }
    const std::string& idleFirst() const { return idleFirst_; }

private:
    bool capped_ = false;
    int capOp_ = -1;   // the operation that last capped the device or lifted its cap
    int liftOp_ = -1;  // the operation that last lifted its cap
    std::unique_ptr<TraceDevice> t_;  // last: closed first, while what its hooks reach is alive
};

std::vector<POp> visit(const PWorld& w, PShared& sh, const std::vector<POp>& prefix) {
    PRun run(w, sh);
    for (const POp& o : prefix) {
        if (run.failed()) break;
        run.apply(o);
    }
    std::vector<POp> next;
    if (!run.failed()) {
        next = run.candidates();
        run.drain();
    }
    ++sh.sequences;
    if (run.idleCalls()) {
        sh.idleCalls += run.idleCalls();
        ++sh.idleSequences;
        std::lock_guard<std::mutex> l(sh.m);
        const std::string s = run.sequence();
        auto it = sh.idle.find(run.idleFirst());
        if (it == sh.idle.end()) sh.idle[run.idleFirst()] = {1, s};
        else {
            ++it->second.first;
            if (s.size() < it->second.second.size()) it->second.second = s;
        }
    }
    if (run.failed()) {
        std::lock_guard<std::mutex> l(sh.m);
        const std::string s = run.sequence();
        if (const char* e = std::getenv("PALLADION_LIFECYCLE_ALL_FAILURES"); e && *e == '1')
            std::printf("[pressure] failed: %s\n[pressure]   %s\n", s.c_str(), run.failure().c_str());
        auto it = sh.failures.find(run.failureKind());
        const std::string entry = s + "\n      " + run.failure();
        if (it == sh.failures.end()) sh.failures[run.failureKind()] = {1, entry};
        else {
            ++it->second.first;
            if (entry.size() < it->second.second.size()) it->second.second = entry;
        }
        return {};  // a failing sequence is not extended: its extensions fail the same way
    }
    return next;
}

void dfs(const PWorld& w, PShared& sh, std::vector<POp>& prefix, int depth) {
    const std::vector<POp> next = visit(w, sh, prefix);
    if (int(prefix.size()) >= depth) return;
    for (const POp& o : next) {
        prefix.push_back(o);
        dfs(w, sh, prefix, depth);
        prefix.pop_back();
    }
}

void explore(const PWorld& w) {
    if (!worldSelected(w.name)) GTEST_SKIP() << "not in PALLADION_LIFECYCLE_WORLDS";
    const int depth = envDepth(w.depth);
    const unsigned threads = envThreads();
    PShared sh;
    const auto t0 = std::chrono::steady_clock::now();
    std::vector<std::vector<POp>> level{{}};
    int lv = 0;
    while (lv < depth && level.size() < size_t(threads) * 8) {
        std::vector<std::vector<POp>> deeper;
        for (const auto& p : level)
            for (const POp& o : visit(w, sh, p)) {
                deeper.push_back(p);
                deeper.back().push_back(o);
            }
        level = std::move(deeper);
        ++lv;
    }
    std::atomic<size_t> nextItem{0};
    auto worker = [&]() {
        for (size_t i; (i = nextItem.fetch_add(1)) < level.size();) {
            std::vector<POp> p = level[i];
            dfs(w, sh, p, depth);
        }
    };
    std::vector<std::thread> pool;
    for (unsigned i = 0; i < threads; ++i) pool.emplace_back(worker);
    for (auto& t : pool) t.join();
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::string alphabet;
    for (P k : w.alphabet) alphabet += std::string(alphabet.empty() ? "" : " ") + kPName[int(k)];
    std::printf("[pressure] world %s: operations {%s}; depth %d; %llu sequences in %.1f s on %u threads\n", w.name.c_str(),
                alphabet.c_str(), depth, (unsigned long long)sh.sequences.load(), secs, threads);
    for (const auto& [what, v] : sh.reached)
        std::printf("[pressure]   reached (%zu sequences): %s\n[pressure]     shortest: %s\n", v.first, what.c_str(),
                    v.second.c_str());
    std::printf("[pressure]   single idle calls (the strict form's figure): %llu, in %llu of %llu sequences\n",
                (unsigned long long)sh.idleCalls.load(), (unsigned long long)sh.idleSequences.load(),
                (unsigned long long)sh.sequences.load());
    for (const auto& [what, v] : sh.idle)
        std::printf("[pressure]     first in %zu sequences: %s\n[pressure]       shortest: %s\n", v.first, what.c_str(),
                    v.second.c_str());
    if (depth >= w.depth)
        for (const std::string& want : w.mustReach)
            EXPECT_TRUE(sh.reached.count(want)) << "world " << w.name << " never reached: " << want;
    std::string kinds;
    for (const auto& [k, v] : sh.failures)
        kinds += "  " + std::to_string(v.first) + "x " + k + "\n    shortest: " + v.second + "\n";
    std::fflush(stdout);
    ::testing::Test::RecordProperty("sequences", int(sh.sequences.load()));
    EXPECT_TRUE(sh.failures.empty()) << "world " << w.name << ": a waiter stuck or called idly:\n" << kinds;
}

// The frame pool at its bound: chunks of other sizes and kinds idle, a growth held outside the lock (an admission
// beside it), the device refusing a growth.
PWorld poolWorld() {
    PWorld w;
    w.name = "pressure-pool";
    w.agents = {{"A", 56 * kUnit}, {"B", 16 * kUnit, 32 * kUnit}, {"C", 8 * kUnit}};
    w.alphabet = {P::Admit, P::AdmitHeld, P::AdmitMade, P::Resume, P::Release, P::Reclaim, P::Cap, P::Uncap};
    w.depth = 5;
    w.mustReach = {"an admission told to wait at the pool's bound", "an admission's growth held outside the lock",
                   "an admission's growth answer held after its driver call",
                   "a growth held outside the lock refused by the device", "the reclaim step freed memory",
                   "an admission told to wait on the device's refusal", "an admission answered never"};
    return w;
}
// Growths on one root: two frames of 30 units that ask for 8 more and one of 4 that submits, on 64.
PWorld growthWorld() {
    PWorld w;
    w.name = "pressure-growths";
    AgentSpec a{"A", 30 * kUnit}, b{"B", 30 * kUnit}, c{"C", 4 * kUnit};
    a.grow = b.grow = 8 * kUnit, c.grow = 4 * kUnit;
    a.admitted = b.admitted = c.admitted = true;
    w.agents = {a, b, c};
    w.alphabet = {P::Grow, P::Submit, P::Release, P::Complete, P::Admit, P::Reclaim};
    w.depth = 5;
    w.mustReach = {"a growth told to wait", "a waiting growth refused", "a frame finished by its submission's delivery",
                   "an admission told to wait (budget, surface or a waiting growth)"};
    return w;
}
// Surfaces: frames that reserve one surface and nothing else, and one that reserves memory and the same surface.
PWorld surfaceWorld() {
    PWorld w;
    w.name = "pressure-surfaces";
    w.surfaces = 1;
    AgentSpec x{"X"}, y{"Y"}, z{"Z", 8 * kUnit};
    x.surface = y.surface = z.surface = 0;
    w.agents = {x, y, z};
    w.alphabet = {P::Admit, P::Submit, P::Release, P::Complete, P::Reclaim};
    w.depth = 4;
    w.mustReach = {"an admission told to wait (budget, surface or a waiting growth)"};
    return w;
}
// Resident ranges the device refuses after their budget reserved them.
PWorld residentWorld() {
    PWorld w;
    w.name = "pressure-resident";
    AgentSpec r1{"R1"}, r2{"R2"}, r3{"R3"};
    r1.range = 32 * kUnit, r2.range = 32 * kUnit, r3.range = 48 * kUnit;
    w.agents = {r1, r2, r3};
    w.alphabet = {P::Range, P::RangeHeld, P::RangeMade, P::Resume, P::ReleaseRange, P::Reclaim, P::Cap, P::Uncap};
    w.depth = 5;
    w.mustReach = {"a range refused by the device", "a range refused by its budget", "a held range refused by the device",
                   "a range's answer held after its driver call"};
    return w;
}

// Two child budgets under the root, growths and admissions on each and on the root, a growth held outside the lock.
PWorld childWorld() {
    PWorld w;
    w.name = "pressure-children";
    w.children = {40 * kUnit, 40 * kUnit};
    AgentSpec a{"A", 24 * kUnit}, b{"B", 24 * kUnit}, c{"C", 16 * kUnit};
    a.budget = 0, b.budget = 1;
    a.grow = 16 * kUnit, b.grow = 16 * kUnit, c.grow = 24 * kUnit;
    w.agents = {a, b, c};
    w.alphabet = {P::Admit, P::AdmitHeld, P::Resume, P::Grow, P::Submit, P::Release, P::Complete, P::Reclaim};
    w.depth = 6;
    w.mustReach = {"a growth told to wait", "a waiting growth refused", "an admission told to wait (budget, surface or a waiting growth)"};
    return w;
}

// A readback chunk held past its frame's finish (Recording::holdReadback): H's frame holds its readback in its hook,
// and its chunk stays charged to the frame root until drop-hold; A and B ask for the root's rest and more, and grow.
PWorld heldReadbackWorld() {
    PWorld w;
    w.name = "pressure-held-readback";
    AgentSpec h{"H", 0, 32 * kUnit}, a{"A", 40 * kUnit}, b{"B", 16 * kUnit};
    h.hold = true, b.grow = 24 * kUnit;
    w.agents = {h, a, b};
    w.alphabet = {P::Admit, P::Grow, P::Submit, P::Complete, P::Release, P::DropHold, P::Reclaim};
    w.depth = 6;
    w.mustReach = {"a readback chunk held past its frame's finish", "a held chunk dropped after its frame's finish",
                   "a waiter answered by a held chunk's drop",
                   "an admission told to wait (budget, surface or a waiting growth)", "a growth told to wait"};
    return w;
}

TEST(Pressure, ThePoolAtItsBound) { explore(poolWorld()); }
TEST(Pressure, AReadbackChunkHeldPastItsFramesFinish) { explore(heldReadbackWorld()); }
TEST(Pressure, GrowthsOnOneRoot) { explore(growthWorld()); }
TEST(Pressure, SurfacesAlone) { explore(surfaceWorld()); }
TEST(Pressure, ResidentRangesTheDeviceRefuses) { explore(residentWorld()); }
TEST(Pressure, ChildBudgetsUnderOneRoot) { explore(childWorld()); }

// One named sequence of a world, drained as the enumeration drains it, judged in the strict form when asked: the
// failure, or empty.
std::string replay(const PWorld& w, const std::vector<std::string>& names, bool strict) {
    PShared sh;
    PRun run(w, sh, strict);
    for (const std::string& n : names) {
        std::optional<POp> pick;
        for (const POp& o : run.candidates())
            if (run.opName(o) == n) pick = o;
        // An agent still waiting, never called, does not retry: the loop the sequence names did not happen.
        if (!pick && run.waiting(n)) break;
        if (!pick) return "no operation " + n + " after " + run.sequence();
        run.apply(*pick);
        if (run.failed()) break;
    }
    if (!run.failed()) run.drain();
    return run.failed() ? run.sequence() + ": " + run.failure() : "";
}

// Creations made outside the lock: a product of two components and a surface of two planes, under a device that
// takes one component's or plane's bytes more than it holds.
PWorld creationWorld() {
    PWorld w;
    w.name = "pressure-creations";
    w.capSlack = 8 * kUnit;
    AgentSpec p{"P"}, q{"Q"};
    p.product = 8 * kUnit, q.planes = 8 * kUnit;
    w.agents = {p, q};
    w.alphabet = {P::Product, P::ProductMade, P::Resume, P::ReleaseProduct, P::MakeSurface, P::SurfaceMade,
                  P::ReleaseSurface, P::Reclaim, P::Cap, P::Uncap};
    w.depth = 5;
    w.mustReach = {"a product refused by the device", "a surface refused",
                   "a product's answer held after its first driver call",
                   "a surface's answer held after its first driver call"};
    return w;
}
// The creations beside a frame in flight (F, admitted as the world opens): while it is, a rollback's free goes to the
// retire list and is released late, by a reclaim step, after a real return (a release once F is released) or with it.
PWorld creationInFlightWorld() {
    PWorld w = creationWorld();
    w.name = "pressure-creations-in-flight";
    AgentSpec f{"F", 4 * kUnit};
    f.admitted = true;
    w.agents.push_back(f);
    w.alphabet = {P::Product, P::ReleaseProduct, P::MakeSurface, P::ReleaseSurface, P::Release, P::Reclaim, P::Cap,
                  P::Uncap};
    w.mustReach = {"a product refused by the device", "a surface refused"};
    return w;
}
// A rollback-only exchange: H holds a product and never releases it (until the drain); A and B each ask for a product
// one component more than the device has, each made part rolled back when the next is refused. Each component has memory of
// its own: larger than what lies beside others in a shared chunk (gpu.h, "A product's memory").
PWorld rollbackExchangeWorld() {
    PWorld w = creationWorld();
    w.name = "pressure-rollback-exchange";
    w.derivedRoot = 64 * 9 * kUnit, w.capSlack = 72 * kUnit;
    AgentSpec a{"A"}, b{"B"}, h{"H"};
    a.product = b.product = h.product = 72 * kUnit;
    w.agents = {a, b, h};
    w.alphabet = {P::Product, P::ProductMade, P::Resume, P::Reclaim, P::Cap};
    w.mustReach = {"a product refused by the device", "a product's answer held after its first driver call"};
    return w;
}
// The same three whose components share a chunk, and may be let go: with the device full, a place that comes free is all there
// is to wait for.
PWorld productPlacesWorld() {
    PWorld w = creationWorld();
    w.name = "pressure-product-places";
    AgentSpec a{"A"}, b{"B"}, h{"H"};
    a.product = b.product = h.product = 8 * kUnit;
    w.agents = {a, b, h};
    w.alphabet = {P::Product, P::ProductMade, P::Resume, P::ReleaseProduct, P::Reclaim, P::Cap};
    w.mustReach = {"a product refused by the device", "a product's answer held after its first driver call"};
    return w;
}
// Admissions on the resident root beside ranges whose reservations are held while their memory is made.
PWorld residentAdmitWorld() {
    PWorld w;
    w.name = "pressure-resident-admissions";
    AgentSpec r1{"R1"}, a{"A", 8 * kUnit};
    r1.range = 32 * kUnit, a.root = 1;
    w.agents = {r1, a};
    w.alphabet = {P::Range, P::RangeHeld, P::Resume, P::ReleaseRange, P::Admit, P::Release, P::Reclaim, P::Cap, P::Uncap};
    w.depth = 5;
    return w;
}
// A chunk larger than its part lent at the pool's bound: the frame's charge is less than the chunk it holds.
PWorld lentWorld() {
    PWorld w;
    w.name = "pressure-lent";
    AgentSpec b{"B", 8 * kUnit, 8 * kUnit};
    w.agents = {{"Y", 24 * kUnit}, {"Z", 32 * kUnit}, {"W", 8 * kUnit}, {"X", 8 * kUnit}, b};
    w.alphabet = {P::Admit, P::Release, P::Reclaim};
    w.depth = 4;
    return w;
}
// A surface reserved by admissions on two roots.
PWorld surfaceRootsWorld() {
    PWorld w;
    w.name = "pressure-surface-roots";
    w.surfaces = 1;
    AgentSpec x{"X"}, y{"Y"};
    x.surface = y.surface = 0, y.root = 2;
    w.agents = {x, y};
    w.alphabet = {P::Admit, P::Release, P::Reclaim};
    w.depth = 4;
    return w;
}
// R5's budgets: two frames on a child budget that both ask to grow past it, a sibling child's long-lived frame, and a
// frame directly on the root released while its submission is in flight.
PWorld childCircleWorld() {
    PWorld w;
    w.name = "pressure-child-circle";
    w.frameRoot = 128 * kUnit;
    w.children = {64 * kUnit, 64 * kUnit};
    AgentSpec a{"A", 30 * kUnit}, b{"B", 30 * kUnit}, sib{"S", 30 * kUnit}, r{"R", 4 * kUnit};
    a.budget = b.budget = 0, sib.budget = 1;
    a.grow = b.grow = 8 * kUnit;
    a.admitted = b.admitted = sib.admitted = r.admitted = true;
    w.agents = {a, b, sib, r};
    w.alphabet = {P::Grow, P::Submit, P::Release, P::Complete, P::Reclaim};
    w.depth = 5;
    w.mustReach = {"a growth told to wait", "a waiting growth refused"};
    return w;
}
// Admissions on two roots under one capped device: one root's frame in flight holds the device's memory another
// root's admission is refused for (D13).
PWorld twoRootsWorld() {
    PWorld w;
    w.name = "pressure-two-roots";
    AgentSpec x{"X", 8 * kUnit}, y{"Y", 8 * kUnit};
    x.root = 1;
    w.agents = {x, y};
    w.alphabet = {P::Admit, P::Submit, P::Release, P::Complete, P::Reclaim, P::Cap, P::Uncap};
    w.depth = 6;
    return w;
}
TEST(Pressure, CreationsUnderACappedDevice) { explore(creationWorld()); }
TEST(Pressure, AdmissionsOnTwoRootsUnderOneDevice) { explore(twoRootsWorld()); }
TEST(Pressure, CreationsBesideAFrameInFlight) { explore(creationInFlightWorld()); }
TEST(Pressure, ARollbackOnlyExchange) { explore(rollbackExchangeWorld()); }
TEST(Pressure, ProductsInPlacesOfOneChunk) { explore(productPlacesWorld()); }
TEST(Pressure, AGrowthCircleUnderAChildBudget) { explore(childCircleWorld()); }
TEST(Pressure, AdmissionsOnTheResidentRootBesideHeldRanges) { explore(residentAdmitWorld()); }
TEST(Pressure, AChunkLentAtTheBound) { explore(lentWorld()); }
TEST(Pressure, ASurfaceWaitedForOnTwoRoots) { explore(surfaceRootsWorld()); }

// The named cases: each finding's sequence, replayed and drained as the enumeration does, judged by the gate, or in
// the strict form where its wrong call is a single idle call the no-spin gate does not see.
struct Named {
    const char* name;
    PWorld (*world)();
    std::vector<std::string> sequence;
    bool strict;
};
const Named kNamed[] = {
    {"Finding14", poolWorld, {"admit-held(A)", "admit(B)"}, false},
    {"Livelock", poolWorld, {"cap", "admit(A)", "admit(A)"}, false},
    {"StaleFlag", poolWorld, {"admit-held(A)", "admit(B)", "resume(A)", "cap", "admit(C)"}, true},
    {"C2", poolWorld, {"admit(A)", "release(A)", "admit(B)"}, false},
    {"C3", surfaceWorld, {"admit(X)", "admit(Y)", "release(X)"}, false},
    {"C3ReleasedFirst", surfaceWorld, {"admit(X)", "submit(X)", "release(X)", "admit(Y)", "complete"}, false},
    {"C3Delivered", surfaceWorld, {"admit(X)", "submit(X)", "admit(Y)", "release(X)", "complete"}, false},
    {"C8", growthWorld, {"grow(A)", "submit(C)", "release(C)", "grow(B)", "complete"}, false},
    {"I2", residentWorld, {"cap", "range(R1)", "range(R1)"}, false},
    {"StaleDevice", poolWorld, {"admit(A)", "cap", "admit(B)", "admit(C)"}, true},
    {"P1", poolWorld, {"admit-held(A)", "admit(B)", "cap", "resume(A)"}, true},
    {"P2", poolWorld, {"admit-held(A)", "admit(B)", "cap", "admit(C)"}, true},
    {"P3", residentWorld, {"range-held(R1)", "range(R3)", "cap", "resume(R1)"}, true},
    {"S1", poolWorld, {"admit-held(C)", "cap", "admit(A)", "admit(B)", "admit(A)", "admit(B)"}, false},
    {"S2", residentWorld,
     {"range-held(R1)", "range(R3)", "cap", "resume(R1)", "range-held(R1)", "range(R3)", "resume(R1)"}, false},
    {"ShortTempSpin", residentWorld, {"range-held(R1)", "range(R3)", "cap", "range(R2)", "range(R2)"}, false},
    {"R1Product", creationWorld, {"cap", "product(P)", "product(P)"}, false},
    {"R1Surface", creationWorld, {"cap", "make-surface(Q)", "make-surface(Q)"}, false},
    {"R3", residentAdmitWorld, {"range-held(R1)", "cap", "admit(A)", "resume(R1)"}, false},
    {"R4", lentWorld,
     {"admit(Y)", "admit(Z)", "admit(W)", "release(Y)", "admit(X)", "release(W)", "admit(B)", "reclaim", "admit(B)",
      "reclaim"},
     false},
    {"R5", childCircleWorld, {"submit(R)", "release(R)", "grow(A)", "grow(B)", "complete"}, false},
    {"R6", surfaceRootsWorld, {"admit(X)", "admit(Y)", "release(X)"}, false},
    // D2: a release lands between a range's refusal by the device and its record (the device's state sampled after).
    {"D2", residentWorld, {"range(R1)", "cap", "range-made(R2)", "release-range(R1)", "resume(R2)"}, false},
    // (a): a product's rollback released late (retired while F is in flight), after a real return (Q's surface).
    {"LateRollback", creationInFlightWorld,
     {"make-surface(Q)", "cap", "product(P)", "release(F)", "release-surface(Q)", "reclaim"}, true},
    // D2 as a product: a release lands between its first part made and its second refused.
    {"D2Product", creationWorld, {"make-surface(Q)", "cap", "product-made(P)", "release-surface(Q)", "resume(P)"}, false},
    // D12's correction: another attempt's rollback on the retire list is room that can come back (C waits, not never).
    {"OthersRollback", poolWorld, {"admit-made(B)", "cap", "resume(B)", "admit(C)"}, false},
    // Three holders: H never releases; A and B, each one component short, refused beside the other's made part and
    // rolling back, called by the other's rollback, as long as their retries go on (cut where one waits uncalled).
    {"RollbackExchange", rollbackExchangeWorld,
     {"product(H)", "cap", "product-made(B)", "product(A)", "resume(B)", "product-made(A)", "product(B)", "resume(A)",
      "product-made(B)", "product(A)", "resume(B)", "product-made(A)", "product(B)", "resume(A)", "product(A)",
      "product(B)", "product(A)", "product(B)"},
     false},
    // The same with no hold: each attempt's own rollback, at once.
    {"OwnRollbacks", rollbackExchangeWorld,
     {"product(H)", "cap", "product(A)", "product(A)", "product(A)", "product(A)", "product(A)"}, false},
    // D13: another root's frame in flight holds the device's memory: a wait, not never.
    {"D13", twoRootsWorld, {"admit(X)", "submit(X)", "release(X)", "cap", "admit(Y)"}, false},
};
void PrintTo(const Named& n, std::ostream* os) { *os << n.name; }

// D1: a refusal's record is a ring's slot. A ticket passed back after the ring reused its slot, or after its sequence
// wrapped onto a later refusal's, or registered twice, is never silently another wait: it waits on its own record, or
// is called at once ("retry now").
struct D1Device {
    std::unique_ptr<TraceDevice> t;
    D1Device() {
        DeviceOptions o;
        o.reclaimThread = false;
        o.budgets.resident = 64 * KiB;
        t = TraceDevice::create(DeviceClass::VulkanCore, trace::factsFor(DeviceClass::VulkanCore), o);
    }
    Device& d() { return t->device(); }
    std::shared_ptr<ResidentRange> range(uint64_t bytes) { return d().allocate(d().residentBudget(), bytes, "r"); }
};
// A 64 KiB range's reservation held while its memory is made; an 8 KiB range refused by the budget beside it; then
// `more` refusals before its ticket is registered (`twice`: registered twice); then the held range refused by the
// device, its reservation rolled back: the 8 KiB retry fits, so every registration is called.
int d1HeldRollback(int more, bool twice) {
    D1Device x;
    detail::Core& core = detail::coreOf(x.d());
    core.armPark(detail::Core::ParkPoint::Create);
    std::shared_ptr<ResidentRange> held;
    std::thread th([&] { held = x.range(64 * KiB); });
    if (!core.waitParked(detail::Core::ParkPoint::Create, 5000)) {
        core.releasePark(detail::Core::ParkPoint::Create);
        th.join();
        return -1;
    }
    auto first = x.range(8 * KiB);
    const RoomTicket ticket = first->refused().ticket();
    for (int i = 0; i < more; ++i) (void)x.range(8 * KiB);
    std::atomic<int> calls{0};
    x.d().residentBudget().whenRoom(ticket, [&] { ++calls; });
    if (twice) x.d().residentBudget().whenRoom(ticket, [&] { ++calls; });
    x.t->capMemory(0);
    core.releasePark(detail::Core::ParkPoint::Create);
    th.join();
    const bool rolledBack = held->state() == RangeState::Refused;
    held.reset();
    return rolledBack ? calls.load() : -2;
}
TEST(Pressure, D1ATicketPassedBackAfterTheRingReusedItsSlot) {
    EXPECT_EQ(d1HeldRollback(1024, false), 1);
}
TEST(Pressure, D1TwoWaitsOnOneTicket) {
    EXPECT_EQ(d1HeldRollback(0, true), 2);
}
// A ticket passed back after 65,535 more refusals, the last of a size its budget never fits: it is not that refusal's
// wait. Its own (8 KiB) fits once the 64 KiB range is released.
// D4: memory the reclaim step released is a return on the reclaim step's thread, which calls the device's waiter as
// it takes the lock again; not on an unrelated thread whose own change (a frame of no memory finished) runs decide()
// while the step is between its frees and its lock.
TEST(Pressure, D4AReleaseIsCalledOnTheThreadThatMadeIt) {
    DeviceOptions o;
    o.reclaimThread = false;
    o.budgets.resident = 64 * KiB, o.budgets.derived = 64 * KiB;
    auto t = TraceDevice::create(DeviceClass::VulkanCore, trace::factsFor(DeviceClass::VulkanCore), o);
    Device& d = t->device();
    ComponentDesc c;
    c.kind = SlotKind::Bytes, c.bytes = 8 * KiB, c.label = "c";
    auto product = d.product(d.derivedBudget(), {c}, "p");
    ASSERT_NE(product->state(), ProductState::Refused);
    const Admission f = d.admit(d.frameBudget(), Reservation{});  // in flight: a free goes to the retire list
    ASSERT_TRUE(f.frame);
    t->capMemory(t->liveBytes());
    auto refused = d.allocate(d.residentBudget(), 8 * KiB, "r");
    ASSERT_EQ(refused->state(), RangeState::Refused);
    // The first device refusal under no pressure is its cohort's: the recovery calls it once, here at its registration
    // (nothing was being made or pending). Its retry, gated, is the wait a release answers.
    int recovery = 0;
    d.residentBudget().whenRoom(refused->refused().ticket(), [&] { ++recovery; });
    EXPECT_EQ(recovery, 1) << "the first refusal's recovery did not call it once";
    refused = d.allocate(d.residentBudget(), 8 * KiB, "r");
    ASSERT_EQ(refused->state(), RangeState::Refused);
    ASSERT_TRUE(refused->refused().waits()) << refused->refusal();
    std::mutex m;
    std::vector<std::thread::id> calledOn;
    d.residentBudget().whenRoom(refused->refused().ticket(), [&] {
        std::lock_guard<std::mutex> l(m);
        calledOn.push_back(std::this_thread::get_id());
    });
    product.reset();  // retired: only the reclaim step frees it
    detail::Core& core = detail::coreOf(d);
    core.armPark(detail::Core::ParkPoint::Freed);
    std::thread::id reclaimer;
    std::thread th([&] {
        reclaimer = std::this_thread::get_id();
        d.reclaim();
    });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Freed, 5000);
    const Admission g = d.admit(d.frameBudget(), Reservation{});  // an unrelated frame of no memory, finished
    if (g.frame) g.frame->release();
    core.releasePark(detail::Core::ParkPoint::Freed);
    th.join();
    f.frame->release();
    ASSERT_TRUE(parked);
    ASSERT_EQ(calledOn.size(), 1u);
    EXPECT_EQ(calledOn[0], reclaimer) << "the device's waiter was called on the unrelated thread";
}

// D8: a surface back to Free is no memory: an admission the device refused (a scratch chunk, no surface) is not
// called when a frame of surfaces only, on the same root, is released, however often.
TEST(Pressure, D8ASurfaceFreedIsNoMemoryForADeviceWait) {
    DeviceOptions o;
    o.reclaimThread = false;
    o.budgets.frame = 64 * KiB;
    auto t = TraceDevice::create(DeviceClass::VulkanCore, trace::factsFor(DeviceClass::VulkanCore), o);
    Device& d = t->device();
    auto sfs = t->surfaces(Format::R8Unorm, 16, 16, 1);
    Reservation small;
    small.scratch = 8 * KiB;
    const Admission held = d.admit(d.frameBudget(), small);  // under the root: the device's refusal is a wait
    ASSERT_TRUE(held.frame);
    t->capMemory(t->liveBytes());
    Reservation big;
    big.scratch = 16 * KiB;
    Reservation surfaceOnly;
    surfaceOnly.surfaces = {sfs[0]};
    {
        // The first device refusal under no pressure is its cohort's: the recovery calls it once (nothing was being
        // made). The retries below are gated: what a surface freed must not call.
        const Admission a = d.admit(d.frameBudget(), big);
        ASSERT_FALSE(a.frame);
        ASSERT_FALSE(a.refused.never());
        int recovery = 0;
        d.frameBudget().whenRoom(a.refused.ticket(), [&] { ++recovery; });
        EXPECT_EQ(recovery, 1) << "the first refusal's recovery did not call it once";
    }
    std::atomic<int> calls{0};
    for (int round = 0; round < 3; ++round) {
        const Admission a = d.admit(d.frameBudget(), big);
        ASSERT_FALSE(a.frame);
        ASSERT_FALSE(a.refused.never());
        d.frameBudget().whenRoom(a.refused.ticket(), [&] { ++calls; });
        const Admission s = d.admit(d.frameBudget(), surfaceOnly);
        ASSERT_TRUE(s.frame);
        s.frame->release();
        if (calls.load() == 0) break;  // still waiting: the surface was no memory
    }
    EXPECT_EQ(calls.load(), 0) << "the device's waiter was called by a surface freed, with no memory back";
    held.frame->release();
}

// D12: an admission's own chunks, made for it and left idle when the device refuses its next part, are not room
// that comes back for it: on an empty device capped at 8 KiB, 8 KiB of scratch and 8 KiB of readback end with never
// or a wait that its own chunk's reclaim does not call, not a retry that repeats itself.
TEST(Pressure, D12AnAdmissionsOwnChunksAreNoProgress) {
    DeviceOptions o;
    o.reclaimThread = false;
    o.budgets.frame = 64 * KiB;
    auto t = TraceDevice::create(DeviceClass::VulkanCore, trace::factsFor(DeviceClass::VulkanCore), o);
    Device& d = t->device();
    t->capMemory(8 * KiB);
    Reservation r;
    r.scratch = 8 * KiB, r.readback = 8 * KiB;
    std::atomic<int> calls{0};
    bool ended = false;
    for (int round = 0; round < 4 && !ended; ++round) {
        const int before = calls.load();
        const Admission a = d.admit(d.frameBudget(), r);
        ASSERT_FALSE(a.frame);
        if (a.refused.never()) {
            ended = true;
            break;
        }
        r.retryOf = a.refused.lineage();  // its retry presents its lineage (gpu.h, Lineage)
        d.frameBudget().whenRoom(a.refused.ticket(), [&] { ++calls; });
        d.reclaim();  // the owner's reclaim step, under the pressure the refusal marked
        ended = calls.load() == before;  // a wait nothing called: its owner waits for a real return
    }
    // At most two calls: the first refusal's cohort recovery, and the gated retry's ticket once nothing can come back
    // (E6), for the retry that presents its lineage and is answered Never.
    EXPECT_TRUE(ended) << "the admission was called back and refused again " << calls.load() << " times";
    EXPECT_LE(calls.load(), 2);
}

// D3: a reservation is checked whole before any surface's state is: one naming a busy surface of its device and then
// another device's surface is refused for good, by name, not told to wait for the first (whose wait would read the
// other device's surface under this device's lock, and sleep, as that device tells this one nothing).
TEST(Pressure, D3AnotherDevicesSurfaceAfterABusyOneIsNever) {
    DeviceOptions o;
    o.reclaimThread = false;
    auto ta = TraceDevice::create(DeviceClass::VulkanCore, trace::factsFor(DeviceClass::VulkanCore), o);
    auto tb = TraceDevice::create(DeviceClass::VulkanCore, trace::factsFor(DeviceClass::VulkanCore), o);
    auto sa = ta->surfaces(Format::R8Unorm, 16, 16, 1);
    auto sb = tb->surfaces(Format::R8Unorm, 16, 16, 1);
    Reservation busy;
    busy.surfaces = {sa[0]};
    const Admission holder = ta->device().admit(ta->device().frameBudget(), busy);
    ASSERT_TRUE(holder.frame);
    Reservation both;
    both.surfaces = {sa[0], sb[0]};
    const Admission a = ta->device().admit(ta->device().frameBudget(), both);
    EXPECT_FALSE(a.frame);
    EXPECT_TRUE(a.refused.never()) << "told to wait for the busy surface: " << a.what;
    EXPECT_NE(a.what.find("another device's"), std::string::npos) << a.what;
    holder.frame->release();
}

// D11: an admission secures its surfaces at its commit, with its chunks (gpu.h, "Release", "Room"), so it cannot stop
// at a busy surface after making a chunk and leave it unused: a call for that surface while A's chunk is being made
// waits, A gets its frame, and B, waiting at the bound beside A's growing chunk, is called as A's frame goes.
TEST(Pressure, D11AnAdmissionHoldsItsSurfaceWhileItsChunkIsMade) {
    DeviceOptions o;
    o.reclaimThread = false;
    o.budgets.frame = 64 * KiB;
    auto t = TraceDevice::create(DeviceClass::VulkanCore, trace::factsFor(DeviceClass::VulkanCore), o);
    Device& d = t->device();
    auto x = t->surfaces(Format::R8Unorm, 16, 16, 1);
    detail::Core& core = detail::coreOf(d);
    Reservation withX;
    withX.scratch = 64 * KiB, withX.surfaces = {x[0]};
    core.armPark(detail::Core::ParkPoint::Growth);
    Admission a;
    std::thread th([&] { a = d.admit(d.frameBudget(), withX); });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Growth, 5000);
    Reservation plain;
    plain.scratch = 64 * KiB;
    const Admission b = d.admit(d.frameBudget(), plain);  // the pool's room is A's growing chunk: a wait at the bound
    std::atomic<int> calls{0};
    if (!b.frame && !b.refused.never()) d.frameBudget().whenRoom(b.refused.ticket(), [&] { ++calls; });
    Reservation onlyX;
    onlyX.surfaces = {x[0]};
    const Admission c = d.admit(d.frameBudget(), onlyX);  // X is A's already
    core.releasePark(detail::Core::ParkPoint::Growth);
    th.join();
    ASSERT_TRUE(parked);
    ASSERT_FALSE(b.frame);
    EXPECT_FALSE(c.frame || c.refused.never()) << "X was A's from its commit: " << c.what;
    ASSERT_TRUE(a.frame) << a.what;
    EXPECT_EQ(calls.load(), 0) << "B was called with nothing back";
    a.frame->release();
    EXPECT_EQ(calls.load(), 1) << "A's frame went, and B was not called";
}

// D12's correction: another admission's rollback on the retire list is room that can come back. B (16 KiB of scratch,
// 32 KiB of readback) is held after its scratch chunk is made, the device capped, and B's readback refused: its scratch
// is rolled back, retired. C's 8 KiB, refused by the device beside it, waits for that memory: not never.
TEST(Pressure, D12AnothersRollbackIsRoomThatCanComeBack) {
    DeviceOptions o;
    o.reclaimThread = false;
    o.budgets.frame = 64 * KiB;
    auto t = TraceDevice::create(DeviceClass::VulkanCore, trace::factsFor(DeviceClass::VulkanCore), o);
    Device& d = t->device();
    detail::Core& core = detail::coreOf(d);
    Reservation rb;
    rb.scratch = 16 * KiB, rb.readback = 32 * KiB;
    core.armPark(detail::Core::ParkPoint::Made);
    Admission b;
    std::thread th([&] { b = d.admit(d.frameBudget(), rb); });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Made, 5000);
    t->capMemory(t->liveBytes());
    core.releasePark(detail::Core::ParkPoint::Made);
    th.join();
    ASSERT_TRUE(parked);
    ASSERT_FALSE(b.frame);
    Reservation rc;
    rc.scratch = 8 * KiB;
    const Admission c = d.admit(d.frameBudget(), rc);
    EXPECT_FALSE(c.frame);
    EXPECT_FALSE(c.refused.never()) << "answered never beside B's rolled-back chunk, which the reclaim step frees: " << c.what;
    std::atomic<int> calls{0};
    if (!c.frame && !c.refused.never()) d.frameBudget().whenRoom(c.refused.ticket(), [&] { ++calls; });
    ASSERT_TRUE(d.reclaim());
    EXPECT_EQ(calls.load(), 1);
    const Admission retry = d.admit(d.frameBudget(), rc);
    EXPECT_TRUE(retry.frame) << retry.what;
    if (retry.frame) retry.frame->release();
}

// F3: a creation refused while another's memory was made by the driver but not yet counted (at every sample point
// before the lock is taken again) records a bound that counts it once that memory is counted before it registers: B's
// product is held after its driver call made it, A's range is refused and held before it takes the lock, B goes on
// (counted, published), A registers; B's product dropped, A is called (its retry fits).
TEST(Pressure, F3MemoryCountedBeforeTheWaiterRegistersIsInItsBound) {
    DeviceOptions o;
    o.reclaimThread = false;
    o.budgets.resident = 64 * KiB, o.budgets.derived = 64 * KiB;
    auto t = TraceDevice::create(DeviceClass::VulkanCore, trace::factsFor(DeviceClass::VulkanCore), o);
    Device& d = t->device();
    detail::Core& core = detail::coreOf(d);
    t->capMemory(t->liveBytes() + 8 * KiB);
    core.armPark(detail::Core::ParkPoint::Driven);
    std::shared_ptr<Product> product;
    std::thread tb([&] {
        ComponentDesc c;
        c.kind = SlotKind::Bytes, c.bytes = 8 * KiB, c.label = "c";
        product = d.product(d.derivedBudget(), {c}, "b");
    });
    const bool bParked = core.waitParked(detail::Core::ParkPoint::Driven, 5000);
    core.armPark(detail::Core::ParkPoint::Made);
    std::shared_ptr<ResidentRange> range;
    std::thread ta([&] { range = d.allocate(d.residentBudget(), 8 * KiB, "a"); });
    const bool aParked = core.waitParked(detail::Core::ParkPoint::Made, 5000);
    core.releasePark(detail::Core::ParkPoint::Driven);
    tb.join();
    core.releasePark(detail::Core::ParkPoint::Made);
    ta.join();
    ASSERT_TRUE(bParked);
    ASSERT_TRUE(aParked);
    ASSERT_NE(product->state(), ProductState::Refused);
    ASSERT_EQ(range->state(), RangeState::Refused);
    std::atomic<int> calls{0};
    d.residentBudget().whenRoom(range->refused().ticket(), [&] { ++calls; });
    const uint64_t live = t->liveAllocations();
    product.reset();
    EXPECT_EQ(calls.load(), 1) << "A's bound did not count B's memory, counted before A registered";
    EXPECT_EQ(t->liveAllocations(), live) << "the drop freed on the dropping thread";
    d.reclaim();  // no reclaim thread: the owner's call frees what was let go
    EXPECT_NE(d.allocate(d.residentBudget(), 8 * KiB, "a")->state(), RangeState::Refused);
}

// B2 of the fourth form's design read, red until the fourth form: F3 with its resume order reversed, beside one
// persistent unit. B's derived product fills the device's cap but is held after its driver call, before its memory is
// counted; A's resident range is refused by the device and registers before B goes on, so every sample A took is the
// persistent unit alone. B is counted, published and dropped: the device's live bytes return to A's samples, not
// below; only the derived root's credit moved; the persistent range keeps A from never. A's retry fits, so A must be
// called.
TEST(Pressure, B2ADeviceWaiterIsCalledWhenMemoryCountedAfterItsSamplesComesBack) {
    DeviceOptions o;
    o.reclaimThread = false;
    o.budgets.resident = 64 * KiB, o.budgets.derived = 64 * KiB;
    auto t = TraceDevice::create(DeviceClass::VulkanCore, trace::factsFor(DeviceClass::VulkanCore), o);
    Device& d = t->device();
    detail::Core& core = detail::coreOf(d);
    auto persistent = d.allocate(d.residentBudget(), 8 * KiB, "persistent");
    ASSERT_NE(persistent->state(), RangeState::Refused);
    t->capMemory(t->liveBytes() + 8 * KiB);
    core.armPark(detail::Core::ParkPoint::Driven);
    std::shared_ptr<Product> product;
    std::thread tb([&] {
        ComponentDesc c;
        c.kind = SlotKind::Bytes, c.bytes = 8 * KiB, c.label = "c";
        product = d.product(d.derivedBudget(), {c}, "b");
    });
    const bool bParked = core.waitParked(detail::Core::ParkPoint::Driven, 5000);
    std::shared_ptr<ResidentRange> range = d.allocate(d.residentBudget(), 8 * KiB, "a");
    std::atomic<int> calls{0};
    if (range->state() == RangeState::Refused) d.residentBudget().whenRoom(range->refused().ticket(), [&] { ++calls; });
    core.releasePark(detail::Core::ParkPoint::Driven);
    tb.join();
    ASSERT_TRUE(bParked);
    ASSERT_EQ(range->state(), RangeState::Refused) << "A was not refused by the device";
    ASSERT_NE(product->state(), ProductState::Refused);
    product.reset();
    d.reclaim();
    EXPECT_EQ(calls.load(), 1) << "A sleeps though B's memory, counted after A's samples, came back";
    EXPECT_NE(d.allocate(d.residentBudget(), 8 * KiB, "a")->state(), RangeState::Refused) << "A's retry does not fit";
}

// F2: with the reclaim thread on and a frame open (no idle point), an admission the device refused waits for a
// resident range another root holds (D13); the range dropped goes to the kept ranges (spare_), which only a pressure
// step frees once the frame stays open: the waiter keeps pressure marked, and the reclaimer frees it and calls it.
// L2: a device wait that stays marks no pressure for a chunk the backend holds until a serial not yet delivered (the
// delivery that makes it due wakes the reclaim step): later changes wake no empty steps.
TEST(Pressure, L2AHeldChunkWakesNoEmptyReclaimSteps) {
    std::atomic<int> calls{0};  // before the device: a call the reclaim thread makes late finds it alive
    DeviceOptions o;
    o.budgets.frame = 64 * KiB, o.budgets.resident = 64 * KiB;
    o.reclaimIdleMs = 60000;  // no idle step in the window
    auto t = TraceDevice::create(DeviceClass::VulkanCore, trace::factsFor(DeviceClass::VulkanCore), o);
    Device& d = t->device();
    detail::Core& core = detail::coreOf(d);
    Reservation r8;
    r8.scratch = 8 * KiB;
    const Admission f = d.admit(d.frameBudget(), r8);  // its submission stays pending
    ASSERT_TRUE(f.frame);
    Builder bld;
    bld.fill(bld.scratch(256));
    const PassGraph g = bld.build();
    auto rec = d.record(f.frame, g);
    List* l = rec->list(0);
    l->fill(0, 0, 16, 0);
    l->end();
    const SegmentRef ref{rec, 0};
    const Serial s = d.submit(std::span<const SegmentRef>(&ref, 1));
    ASSERT_NE(s, 0u);
    Reservation r4;
    r4.scratch = 4 * KiB;
    const Admission idle = d.admit(d.frameBudget(), r4);  // its chunk goes idle
    ASSERT_TRUE(idle.frame);
    idle.frame->release();
    t->holdFrees(s);
    t->capMemory(t->liveBytes());
    auto waitFor = [](auto pred) {
        for (int k = 0; k < 400 && !pred(); ++k) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        return pred();
    };
    const uint64_t before = core.reclaimStats().runs;
    auto refused = d.allocate(d.residentBudget(), 8 * KiB, "r");  // a creation the device refuses, another root
    ASSERT_EQ(refused->state(), RangeState::Refused);
    d.residentBudget().whenRoom(refused->refused().ticket(), [&calls] { ++calls; });
    ASSERT_TRUE(waitFor([&] { return core.reclaimStats().runs > before; }));  // the refusal's step: the chunk held
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    const uint64_t settled = core.reclaimStats().runs;
    for (int i = 0; i < 20; ++i) {  // unrelated changes: a frame of no memory, finished
        const Admission z = d.admit(d.frameBudget(), Reservation{});
        if (z.frame) z.frame->release();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    EXPECT_LE(core.reclaimStats().runs - settled, 1u) << "each change woke an empty reclaim step for the held chunk";
    f.frame->release();
    t->holdFrees(0);
    t->completeAll();
}

TEST(Pressure, F2AKeptRangeIsFreedForADeviceWaitWhileAFrameStaysOpen) {
    std::atomic<int> calls{0};  // before the device: a call the reclaim thread makes late (a timeout) finds it alive
    std::atomic<int> recovery{0};
    DeviceOptions o;
    o.budgets.frame = 64 * KiB, o.budgets.resident = 64 * KiB;
    o.reclaimIdleMs = 60000;  // no idle step in the window: the step seen below is the refusal's pressure step
    auto t = TraceDevice::create(DeviceClass::VulkanCore, trace::factsFor(DeviceClass::VulkanCore), o);
    Device& d = t->device();
    detail::Core& core = detail::coreOf(d);
    const Admission open = d.admit(d.frameBudget(), Reservation{});  // held open: no idle point
    ASSERT_TRUE(open.frame);
    auto range = d.allocate(d.residentBudget(), 32 * KiB, "r");
    ASSERT_NE(range->state(), RangeState::Refused);
    t->capMemory(t->liveBytes());
    const uint64_t runs = core.reclaimStats().runs;
    Reservation r;
    r.scratch = 8 * KiB;
    const Admission first = d.admit(d.frameBudget(), r);
    ASSERT_FALSE(first.frame);
    ASSERT_FALSE(first.refused.never()) << first.what;
    // The first device refusal under no pressure is its cohort's: the recovery calls it once (nothing was being made
    // or pending). Its retry, gated, is the device wait the kept range answers.
    d.frameBudget().whenRoom(first.refused.ticket(), [&recovery] { ++recovery; });
    EXPECT_EQ(recovery.load(), 1) << "the first refusal's recovery did not call it once";
    const Admission a = d.admit(d.frameBudget(), r);
    ASSERT_FALSE(a.frame);
    ASSERT_FALSE(a.refused.never()) << "D13: the range under another root can come back";
    d.frameBudget().whenRoom(a.refused.ticket(), [&calls] { ++calls; });
    EXPECT_EQ(calls.load(), 0) << "the gated retry was called with nothing returned";
    auto waitFor = [](auto pred) {
        for (int k = 0; k < 400 && !pred(); ++k) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        return pred();
    };
    ASSERT_TRUE(waitFor([&] { return core.reclaimStats().runs > runs; })) << "the reclaimer took the refusal's pressure";
    range.reset();  // kept (spare_), the frame still open
    EXPECT_TRUE(waitFor([&] { return calls.load() == 1; })) << "the admission was never called: its room sits kept";
    const Admission retry = d.admit(d.frameBudget(), r);
    EXPECT_TRUE(retry.frame) << retry.what;
    if (retry.frame) retry.frame->release();
    open.frame->release();
}

TEST(Pressure, D1ATicketPassedBackAfterItsIdWrapped) {
    D1Device x;
    auto full = x.range(64 * KiB);
    ASSERT_NE(full->state(), RangeState::Refused);
    auto first = x.range(8 * KiB);
    ASSERT_EQ(first->state(), RangeState::Refused);
    const RoomTicket ticket = first->refused().ticket();
    for (int i = 0; i < 65535; ++i) (void)x.range(72 * KiB);
    std::atomic<int> calls{0};
    x.d().residentBudget().whenRoom(ticket, [&] { ++calls; });
    full.reset();
    EXPECT_EQ(calls.load(), 1);
}
class Named_ : public ::testing::TestWithParam<Named> {};
TEST_P(Named_, Replays) {
    const Named& n = GetParam();
    EXPECT_EQ(replay(n.world(), n.sequence, n.strict), "") << n.name;
}
INSTANTIATE_TEST_SUITE_P(Pressure, Named_, ::testing::ValuesIn(kNamed),
                         [](const ::testing::TestParamInfo<Named>& i) { return std::string(i.param.name); });

}  // namespace pressure

}  // namespace
}  // namespace palladion::gpu
