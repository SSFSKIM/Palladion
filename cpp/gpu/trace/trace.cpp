// The trace device (trace.h): a backend that records what it is given and runs nothing, over the layer's core.
#include "palladion/gpu/trace.h"

#include "../src/core.h"
#include "sharing.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <set>
#include <mutex>
#include <set>
#include <stdexcept>
#include <thread>
#include <utility>

namespace palladion::gpu::trace {

namespace {

class TracePipeline final : public Pipeline {
public:
    TracePipeline(std::shared_ptr<const ShaderModule> m, std::string label, uint32_t threads = 0)
        : module_(std::move(m)), label_(std::move(label)), threads_(threads) {}
    const std::string& label() const override { return label_; }
    const ShaderModule& module() const override { return *module_; }
    uint32_t groupThreads() const override { return threads_; }

private:
    std::shared_ptr<const ShaderModule> module_;
    std::string label_;
    uint32_t threads_ = 0;
};

}  // namespace

DeviceFacts factsFor(DeviceClass c) {
    DeviceFacts f;
    f.limits.maxSlotBytes = uint64_t(1) << 32;
    f.limits.maxTextureExtent = 16384;
    f.limits.maxDispatch[0] = f.limits.maxDispatch[1] = f.limits.maxDispatch[2] = 65535;
    f.limits.maxDrawIndexValue = kMaxDrawIndexValue;  // a device with fullDrawIndexUint32, as the L4; Metal's always
    f.limits.timestampsPerSubmission = 256;
    f.limits.timestampsInFlight = 1024;
    f.limits.memoryBudget = uint64_t(8) << 30;
    f.timestamps = true;
    f.subgroupSize = 32;
    f.sampleCounts = 0b111;
    // Every MsaaFacts fact at 1, 2 and 4 samples, at standard locations; a test clears one in a copy of these and makes
    // its device with create(cls, facts, options).
    f.msaa = {.targetDepth32Float = 0b111,
              .sampledTargetRGBA16Float = 0b111,
              .sampledTargetR32Uint = 0b111,
              .sampledTargetDepth32Float = 0b111,
              .standardSampleLocations = true};
    f.rays.supported = true;  // enabled, with its figures, on a device opened for them (openedFor)
    if (c == DeviceClass::AppleTile) {
        f.backend = Backend::Metal;
        f.adapter = "trace apple8";
        f.driver = "trace";
        f.apiVersion = 4;
        f.appleGpu = true;
        f.appleFamily = 8;
        f.tile = {.pixelBytes16x16 = 512, .pixelBytes32x16 = 128, .depthResolve = true};  // the Metal backend's
        f.msaa.transientTargetRGBA32Uint = 0b111;
        for (auto& d : f.limits.maxDispatch) d = kMetalMaxDispatch;  // as the Metal backend reports it
        f.unifiedMemory = true;
        f.deviceLocalMapped = true;
        f.encoderInterop = kInteropVideoToolbox;
    } else {
        f.backend = Backend::Vulkan;
        f.adapter = "trace vulkan";
        f.driver = "trace";
        f.apiVersion = (1u << 22) | (3u << 12);
        f.requiredFeatures = true;
    }
    return f;
}

namespace {
// The facts of a device opened with `o`: its texture border, and rays, with their figures, where both ask for them.
DeviceFacts openedFor(DeviceFacts f, const DeviceOptions& o) {
    if (o.textureBorder) f.limits.textureBorder = *o.textureBorder;
    if (!f.rays.supported || !o.rays) return f;
    f.rays = {.supported = true, .enabled = true, .structureAlign = 256, .scratchAlign = 128,
              .instanceBytes = f.backend == Backend::Metal ? 72u : 64u,
              .maxGeometries = 1u << 24, .maxTriangles = uint64_t(1) << 29, .maxInstances = uint64_t(1) << 24,
              .setTransforms = f.backend == Backend::Vulkan};
    return f;
}
}  // namespace

std::shared_ptr<const ShaderModule> module(std::string id, bool noContract, bool mutationSafe) {
    auto m = std::make_shared<ShaderModule>();
    m->id = std::move(id);
    m->entries = {{"main", EntryStage::Compute, {64, 1, 1}, 0}, {"vs", EntryStage::Vertex, {1, 1, 1}, 0},
                  {"fs", EntryStage::Fragment, {1, 1, 1}, 0}};
    m->noContract = noContract;
    m->mutationSafe = mutationSafe;
    return m;
}

struct TraceList;

struct TraceDevice::Backend final : detail::BackendImpl {
    DeviceFacts facts_;
    // As on a discrete GPU: what the host writes or reads back through is the host's own memory.
    static constexpr uint32_t kCounted = ((1u << detail::kMemKinds) - 1) & ~(1u << int(detail::MemKind::Staging) |
        1u << int(detail::MemKind::Stream) | 1u << int(detail::MemKind::Readback));
    uint64_t countedBytes() const {  // under m
        uint64_t n = 0;
        for (const auto& [id, a] : live) n += kCounted >> int(a.kind) & 1 ? a.size : 0;
        return n;
    }
    bool tellsMemoryBudget() const override { return tellsBudget; }
    std::optional<MemoryBudget> memoryBudget() override {
        std::optional<MemoryBudget> b;
        std::function<void()> then;
        {
            std::lock_guard<std::mutex> l(m);
            if (!systemBudget) return b;
            b = MemoryBudget{*systemBudget, countedBytes(), kCounted, systemHeap};
            then.swap(budgetRead);
        }
        if (then) then();
        return b;
    }
    bool runsNoKernel() const override { return true; }
    // Sizes of a plausible shape: they grow with what is built.
    StructureSizes structureSizes(const StructureDesc& d) const override {
        uint64_t n = d.instances;
        for (const TriangleDesc& t : d.triangles) n += t.triangles;
        return {256 + 64 * n, 128 + 32 * n, d.refit ? 128 + 16 * n : 0, {}};
    }
    bool suspendsRenderPasses() const override { return true; }  // modelled: the core's checks are what it shows
    mutable std::mutex m;
    std::deque<std::shared_ptr<const detail::SubmissionRec>> pending;
    std::map<Serial, std::shared_ptr<const detail::SubmissionRec>> recs;
    // Memory: host bytes by allocation id. A freed allocation's id, address and bytes are reused by the next allocation
    // of the same size, as a real allocator recycles memory (the symbolic checker sees reuse through it).
    // A new one is zero, and takes memory only where it is written: a frame reserves gigabytes of which a test writes little.
    struct Free {
        void operator()(std::byte* p) const { std::free(p); }
    };
    using HostBytes = std::unique_ptr<std::byte[], Free>;
    struct Mem {
        HostBytes bytes;
        uint64_t size = 0;
        detail::MemKind kind = detail::MemKind::Scratch;  // what the core asked for (TraceDevice::usageOf)
    };
    std::map<uint64_t, Mem> live;
    std::multimap<uint64_t, std::pair<uint64_t, HostBytes>> freed;  // size -> id, bytes
    // Ids start far from any count: a list's check reads the ids it names out of the upper half of a pushed block's
    // words (TraceList::notePush), and two counts side by side make such a word too. Below bit 30, which placed
    // textures' own numbers and a storage handle's mark stay clear of once an id is shifted into an address.
    static constexpr uint64_t kFirstId = 0x2d0d0000;
    uint64_t nextId = kFirstId, made = 0;
    uint64_t nextTexture = 0, texturesLive = 0, texturesMade = 0, texturesReused = 0;
    uint64_t full = 0;  // full dependencies in what was submitted (Oracle's; none under Derived), as a backend counts
    uint64_t badFrees = 0;                 // frees of an id not live (unknown, or freed already)
    std::set<uint64_t> placed;             // textures placed and not unplaced
    uint64_t allowed = ~uint64_t(0);       // allocations still granted before the device refuses
    uint64_t placementsAllowed = ~uint64_t(0);  // textures still placed in arenas before the device refuses one
    uint64_t opensAllowed = ~uint64_t(0);  // passes still opened before the device refuses one's memory
    uint64_t opensRefused = 0;             // and how many it refuses before it opens them again
    uint64_t cap = ~uint64_t(0);           // the device refuses an allocation that would take live bytes past it
    uint64_t throwAfter = ~uint64_t(0);    // allocations still answered before one throws (throwOnAllocate)
    uint64_t liveBytes = 0;
    std::optional<uint64_t> systemBudget;  // TraceDevice::memoryBudget
    uint64_t systemHeap = 0;
    std::atomic<bool> tellsBudget{false};  // of systemBudget: whether there is one
    std::function<void()> budgetRead;      // TraceDevice::onMemoryBudgetRead
    Serial holdUntil = 0;  // testing (holdFrees): frees answer this serial until it has ended
    std::atomic<bool> coreCounts{false};  // testing (releasesCountedByCore): countsReleases false, free counts nothing
    uint64_t heldFrees = 0;
    std::atomic<int64_t> freeTakesUs{0};  // testing (slowFrees)
    // Testing (parkFrees): memory answered held is released by the device as `holdUntil` lands (Metal's park), and a
    // later ask of it only acknowledges. By id: the serial it waits for; then released, awaiting the acknowledgement.
    bool parkMode = false;
    std::map<uint64_t, std::pair<Serial, bool>> parkedFrees;  // id: the serial it waits for, its speculative bit
    std::set<uint64_t> releasedParked;
    // Under m: the memory of `id` leaves the device (a free that releases).
    // `quarantined`: a parked release, whose id stays out of reuse until the core acknowledges it (free asked again),
    // so a replacement never carries the id an acknowledgement is still owed to.
    void release(uint64_t id, uint64_t bytes, bool speculative, bool quarantined = false) {
        detail::countDriver(detail::DriverOp::Released, detail::DriverClass::Memory);
        auto it = live.find(id);
        if (it == live.end()) {
            ++badFrees;
            return;
        }
        liveBytes -= it->second.size;
        if (!coreCounts.load()) releasedHere(bytes, speculative);
        if (quarantined) quarantine.emplace(id, std::make_pair(it->second.size, std::move(it->second.bytes)));
        else freed.emplace(it->second.size, std::make_pair(id, std::move(it->second.bytes)));
        live.erase(it);
    }
    std::map<uint64_t, std::pair<uint64_t, HostBytes>> quarantine;  // id: size, bytes
    uint64_t clock = 1000;
    // Armed failures (armNext): serials the device reports failed when they complete.
    bool failNext = false, dropNext = false, throwNext = false;
    bool failStructure = false;  // the next structure named in a list is refused as a driver out of memory would
    const char* loseNext = nullptr;  // armed LoseDevice or LoseDeviceUnknownResult: the result it is learned as
    // Testing: every texture's footprint scripted to this many bytes (0: its bytes, textureBytes).
    std::atomic<uint64_t> scriptedFootprint{0};
    detail::TextureFootprint footprint(const TextureDesc& d) override {
        const uint64_t b = scriptedFootprint.load();
        return {b ? b : textureBytes(d), 1};
    }
    std::vector<TexturePlace> texturePlaces;  // every texture placed in an arena, in order
    std::set<Serial> failSerials;
    Serial loseAt = 0;  // armed LoseDevice: the device is lost as this serial completes
    const char* loseAs = nullptr;
    bool refuseNext = false;  // armed RefuseSubmission: the next submission's batch is refused
    // A running device (TraceDevice::running): a thread completes each submission, in order, `latencyUs` after it was
    // made at the earliest.
    std::thread runner;
    std::condition_variable runCv;
    bool stopping = false;
    uint32_t latencyUs = 0;
    std::map<Serial, uint64_t> madeAt;  // a running device's submissions: when made (steady clock, ns)
    // The delivery watchdog the GPU backends run always, on here from TraceDevice::watchDelivery (tests): its own lock,
    // never `m`; `ended` is what this device has ended (completed or failed), read with no lock.
    std::atomic<Serial> ended{0};
    std::thread watcher;
    std::mutex watchM;
    std::condition_variable watchCv;
    bool watchStop = false;
    void watchDelivery(std::chrono::milliseconds bound, std::chrono::milliseconds every) {
        watcher = std::thread([this, bound, every] {
            detail::DeliveryWatch watch;
            const bool lines = detail::deliveryLinesAsked();
            std::unique_lock<std::mutex> l(watchM);
            while (!watchCv.wait_for(l, std::chrono::milliseconds(50), [&] { return watchStop; })) {
                char line[1024];
                const auto now = detail::DeliveryWatch::Clock::now();
                if (watch.observe(delivery, ended.load(), now, line, sizeof line, "trace", bound))
                    detail::stallAbort("%s", line);
                if (lines && watch.periodic(delivery, now, line, sizeof line, "trace", every))
                    detail::watchdogWrite(line, std::strlen(line));
            }
        });
    }
    // Native lists still being recorded or in flight (submitted, not completed), and the frees and unplacings of an
    // object one of them names (lifetimeViolations).
    std::set<TraceList*> activeLists;
    std::map<Serial, std::vector<TraceList*>> inFlight;
    uint64_t listsAlive = 0;  // native lists made and not yet destroyed
    uint64_t madeUnderLock[16] = {};  // allocations asked for by a thread holding a lock of the layer's, by MemKind
    std::vector<TraceDevice::IndexedDraw> indexedDraws;  // every indexed draw recorded, in the order recorded
    std::map<std::string, uint64_t> commands;            // draws and dispatches recorded, by pipeline
    std::vector<TraceDevice::QueueHead> queueHeads, begins;
    uint64_t freedUnderLock = 0;      // frees made by a thread holding a lock of the layer's
    std::shared_ptr<TraceDevice::AtClose> atClose;  // raiseAtClose
    TraceDevice::Sharing sharing;
    void judgePlaced(const detail::Placed& r) override {
        const SharingVerdict v = judgeSharing(r, [this](const TextureDesc& d) { return std::max(footprint(d).bytes, textureBytes(d)); });
        if (!v.fault.empty() && r.mutation == Mutation::None) {
            std::fprintf(stderr, "[palladion] recording %llu: %s\n", static_cast<unsigned long long>(r.recording), v.fault.c_str());
            std::abort();
        }
        std::lock_guard<std::mutex> l(m);
        ++sharing.recordings, sharing.pairs += v.pairs;
        if (!v.fault.empty()) ++sharing.faults, sharing.last = v.fault;
    }
    uint64_t violations = 0;
    std::string lastViolation;
    bool named(uint64_t object, const char* what);  // under m: counts a violation if an active list names `object`
    void landed(Serial serial);                     // under m: the submission's lists are no longer in flight
    std::unique_ptr<detail::NativeList> list(const detail::ListContext&) override;

    // The submissions it kept go first: their native lists leave the registry below while it is alive.
    ~Backend() override {
        pending.clear();
        recs.clear();
        // A message at close reaches no core: the core is gone (Vulkan's backend reports it on its own).
        if (atClose) ++(core ? atClose->reachedCore : atClose->routedAway);
    }

    DeviceFacts facts() const override { return facts_; }

    bool armNext(Hook h) override {
        std::lock_guard<std::mutex> l(m);
        switch (h) {
            case Hook::FailSubmission: failNext = true; return true;
            case Hook::LoseDevice: loseNext = "LoseDevice"; return true;
            case Hook::LoseDeviceUnknownResult: loseNext = "LoseDeviceUnknownResult"; return true;
            case Hook::RefuseSubmission: refuseNext = true; return true;
            case Hook::DropSubmission: dropNext = true; return true;
            case Hook::ThrowSubmission: throwNext = true; return true;
            case Hook::LoseObservedEnd:  // the observer's error, on a thread of its own, with nothing outstanding
                std::thread([] {
                    detail::deviceLost("trace", "LoseObservedEnd", "trace", 0, 0, "the end-time observer's wait failed");
                }).detach();
                return true;
            case Hook::LoseCounterRead:  // a fault outside a wait or a submission, on a thread of its own
                std::thread([] {
                    detail::deviceLost("trace", "LoseCounterRead", "trace", 0, 0,
                                       "the watchdog's read of the completion counter failed");
                }).detach();
                return true;
            case Hook::LoseCompletionSignal:  // nothing signals here: the test completes each submission
            case Hook::DropFeedback:
            case Hook::ThrowSubmissionAfterCommit: return false;  // Metal's
            case Hook::FailTextureView: return false;             // Vulkan's
            case Hook::FailStructure: failStructure = facts_.rays.enabled; return failStructure;
            case Hook::PoolAllocatorBeforeItsCommandBuffers: return false;  // Metal's
        }
        return false;
    }
    // An armed loss as `serial` completes: the completion's wait fails, and the process ends (gpu.h, kDeviceLostExit).
    [[noreturn]] static void loseAt_(const char* as, Serial serial) {
        detail::deviceLost("trace", as, "trace", 0, serial, "the completion's wait failed (testing: armed)");
    }
    // Under the lock: whether `serial` was armed to fail (and no longer is).
    bool takeFailure(Serial serial) { return failSerials.erase(serial) > 0; }
    // Under the lock: the oldest pending submission taken as it completes, the one take of run(), drain() and
    // TraceDevice::complete(). An armed loss ends the process first, before it leaves `pending`; else it leaves, its
    // armed failure is read into `failed`, and it lands.
    Serial takeFront(bool& failed) {
        const Serial next = pending.front()->serial;
        if (next == loseAt) loseAt_(loseAs, next);
        pending.pop_front();
        failed = takeFailure(next) || failed;
        landed(next);
        return next;
    }
    // The test's verdict as one incident (source Injected, domain Layer): `what`, or the armed failure's text.
    static Incident verdictOf(const std::string& what) {
        Incident e;
        e.source = IncidentSource::Injected, e.domain = IncidentDomain::Layer;
        e.code = int64_t(LayerRule::Injected), e.codeName = layerRuleName(LayerRule::Injected);
        e.text = what.empty() ? "the trace device failed it (armed)" : what;
        return e;
    }
    void finish(Serial serial, bool failed, const std::string& what, uint64_t hostEndNs = 0) {
        std::vector<Incident> errs;
        if (failed || !what.empty()) errs.push_back(verdictOf(what));
        core->backendFinished(serial, errs, 0, 0, hostEndNs);
    }

    void run() {
        std::unique_lock<std::mutex> l(m);
        for (;;) {
            runCv.wait(l, [&] { return stopping || !pending.empty(); });
            if (pending.empty()) return;  // stopping, nothing left
            if (!stopping && latencyUs) {
                l.unlock();
                std::this_thread::sleep_for(std::chrono::microseconds(latencyUs));
                l.lock();
                if (pending.empty()) continue;
            }
            bool failed = false;
            const Serial next = takeFront(failed);
            // When this device ended it: `latencyUs` after it was made (the runner may be late, inside a hook).
            uint64_t ended = 0;
            if (auto it = madeAt.find(next); it != madeAt.end()) ended = it->second + uint64_t(latencyUs) * 1000, madeAt.erase(it);
            l.unlock();
            finish(next, failed, {}, ended);
            l.lock();
        }
    }
    void shutdown() override {
        {
            std::lock_guard<std::mutex> l(m);
            stopping = true;
        }
        runCv.notify_all();
        if (runner.joinable()) runner.join();
        {
            std::lock_guard<std::mutex> wl(watchM);
            watchStop = true;
        }
        watchCv.notify_all();
        if (watcher.joinable()) watcher.join();
    }

    bool allocate(detail::MemKind kind, uint64_t bytes, detail::Allocation& out) override {
        const bool underLock = detail::layerLocksHeld() > 0;
        std::lock_guard<std::mutex> l(m);
        if (underLock) ++madeUnderLock[size_t(kind)];
        if (throwAfter != ~uint64_t(0) && throwAfter-- == 0) throw std::bad_alloc();
        if (allowed == 0) return false;
        const uint64_t size = bytes ? bytes : 1;
        if (liveBytes + size > cap) return false;
        if (facts_.limits.maxSlotBytes && size > facts_.limits.maxSlotBytes) return false;  // as a driver does
        if (allowed != ~uint64_t(0)) --allowed;
        liveBytes += size;
        Mem mem;
        uint64_t id;
        auto it = freed.find(size);
        if (it != freed.end()) {
            id = it->second.first;
            mem.bytes = std::move(it->second.second);
            freed.erase(it);
        } else {
            id = ++nextId;
            mem.bytes.reset(static_cast<std::byte*>(std::calloc(size, 1)));
            if (!mem.bytes) throw std::bad_alloc();
        }
        mem.size = size;
        mem.kind = kind;
        ++made;
        detail::countDriver(detail::DriverOp::Made, detail::DriverClass::Memory);
        out.id = id;
        out.buffer = id;
        out.address = id << 32;
        out.cpu = mem.bytes.get();
        out.bytes = bytes;
        live[id] = std::move(mem);
        return true;
    }

    std::string importPlane(void*, size_t, const TextureDesc&, detail::Allocation& out) override {
        std::lock_guard<std::mutex> l(m);
        if (!takesImports) return "the test refuses it";
        out.id = out.buffer = out.texture = ++nextId;
        imported.insert(out.id);
        return {};
    }
    std::set<uint64_t> imported;  // the planes over another API's memory, by id: no memory of this device's
    bool takesImports = true;

    // Under m: the serial a free answers while TraceDevice::holdFrees holds it (0: none).
    Serial held() {
        if (!holdUntil || ended.load() >= holdUntil) return 0;
        ++heldFrees;
        return holdUntil;
    }
    Serial free(const detail::Allocation& a) override {
        const bool underLock = detail::layerLocksHeld() > 0;
        if (const int64_t us = freeTakesUs.load()) std::this_thread::sleep_for(std::chrono::microseconds(us));
        std::lock_guard<std::mutex> l(m);
        if (releasedParked.erase(a.id)) {  // released as its serial landed: acknowledged, and its id reusable now
            if (auto q = quarantine.find(a.id); q != quarantine.end()) {
                freed.emplace(q->second.first, std::make_pair(a.id, std::move(q->second.second)));
                quarantine.erase(q);
            }
            return 0;
        }
        if (auto it = parkedFrees.find(a.id); it != parkedFrees.end()) return it->second.first;
        if (const Serial h = held()) {
            if (parkMode) parkedFrees[a.id] = {h, a.speculative};
            return h;
        }
        if (underLock) ++freedUnderLock;
        named(a.id, "freed allocation");
        if (a.texture) named(a.texture, "freed texture");
        if (imported.erase(a.id)) return 0;
        release(a.id, a.bytes, a.speculative);
        return 0;
    }
    bool countsReleases() const override { return !coreCounts.load(); }

    uint64_t fullBarriers() const override {
        std::lock_guard<std::mutex> l(m);
        return full;
    }

    void submit(const std::shared_ptr<const detail::SubmissionRec>& rec) override;

    void drain(Serial serial) override {
        for (;;) {
            Serial next = 0;
            bool failed = false;
            {
                std::lock_guard<std::mutex> l(m);
                if (pending.empty() || pending.front()->serial > serial) return;
                next = takeFront(failed);
            }
            finish(next, failed, {});
        }
    }

    std::shared_ptr<Pipeline> computePipeline(const ComputePipelineDesc& d, std::string&) override {
        ++builds;
        return std::make_shared<TracePipeline>(d.module, d.label, groupThreadsOf(*d.module, d.entry));
    }
    std::shared_ptr<Pipeline> renderPipeline(const RenderPipelineDesc& d, std::string&) override {
        ++builds;
        return std::make_shared<TracePipeline>(d.module, d.label);
    }
    std::shared_ptr<Pipeline> tilePipeline(const TilePipelineDesc& d, std::string&) override {
        ++builds;
        return std::make_shared<TracePipeline>(d.module, d.label, 512);  // what a tile of 32 x 16 asks
    }
    // testkit::CacheStats: the creations that reached this backend (no cache: every one a miss, timed at nothing).
    CacheStats cacheStats() const override {
        CacheStats c;
        c.missBuilds = builds.load();
        return c;
    }
    std::atomic<uint64_t> builds{0};
    // The resident textures' table entries, handed out under the device's lock (the core asks outside its own, from
    // any number of threads at once), each once; at most `tableCap` live (TraceDevice::capTableEntries), past which
    // the table is full and answers kNoTableIndex.
    TableIndex tableNext = 0;
    uint64_t tableLive = 0, tableCap = ~uint64_t(0);
    TableIndex tableEntry(const detail::Allocation&) override {
        std::lock_guard<std::mutex> l(m);
        if (tableLive >= tableCap) return kNoTableIndex;
        ++tableLive;
        return tableNext++;
    }
    void releaseTableEntry(TableIndex) override {
        std::lock_guard<std::mutex> l(m);
        if (tableLive) --tableLive;
    }
    bool allocateTexture(detail::MemKind kind, const TextureDesc& d, detail::Allocation& out) override {
        if (!allocate(kind, textureBytes(d), out)) return false;
        out.texture = (out.id << 32) | 1;
        return true;
    }
    // A texture slot's object: made and destroyed as a driver's would be, so the core's calls are counted. Its id is
    // unique (several kept images may sit at one place in a chunk).
    uint64_t placeTexture(const detail::Allocation& arena, uint64_t offset, const TextureDesc& d) override {
        std::lock_guard<std::mutex> l(m);
        if (placementsAllowed == 0) return 0;  // refused, as a driver out of memory refuses an image
        if (placementsAllowed != ~uint64_t(0)) --placementsAllowed;
        texturePlaces.push_back({arena.id, offset, footprint(d).bytes});
        detail::countDriver(detail::DriverOp::Made, detail::DriverClass::Texture);
        ++texturesLive, ++texturesMade;
        const uint64_t id = (uint64_t(1) << 62) | ++nextTexture;
        placed.insert(id);
        return id;
    }
    Serial unplaceTexture(uint64_t id) override {
        std::lock_guard<std::mutex> l(m);
        if (const Serial h = held()) return h;
        detail::countDriver(detail::DriverOp::Released, detail::DriverClass::Texture);
        named(id, "unplaced texture");
        --texturesLive;
        placed.erase(id);
        return 0;
    }
    // As if a submission of those holdFrees stands for had each texture at its head.
    bool textureClear(uint64_t) override {
        std::lock_guard<std::mutex> l(m);
        return !holdUntil || ended.load() >= holdUntil;
    }
    void reuseTexture(uint64_t) override {
        std::lock_guard<std::mutex> l(m);
        ++texturesReused;
    }
    uint64_t textureHandle(uint64_t texture, bool storage) override {
        return texture | (storage ? uint64_t(1) << 63 : 0);
    }
    uint64_t timestamp(const detail::StampKey& k) override {
        std::lock_guard<std::mutex> l(m);
        if (timestampsRefused) return 0;
        return timestampsHeld ? kTimestampNotYet : (k.serial << 20) + k.pass + 1;
    }
    bool timestampsHeld = false, timestampsRefused = false;
    ValidationState validation;
    ValidationState validationState() const override {
        std::lock_guard<std::mutex> l(m);
        return validation;
    }
};

// A list's native recording on the trace device: it records nothing, but notes every object its commands name (the
// slots of its passes, and the allocations an 8-byte word of a pushed block addresses), so the device can tell when
// one of them is freed or unplaced while the list is still recorded or in flight: the lifetime rule of gpu.h
// (Recording) broken.
struct TraceList final : detail::NativeList {
    TraceList(TraceDevice::Backend* b, uint64_t recording) : b_(b), recording_(recording) {}
    ~TraceList() override {
        std::lock_guard<std::mutex> l(b_->m);
        b_->activeLists.erase(this);
        --b_->listsAlive;
    }
    void open(const detail::PassOpen& po) override {
        std::lock_guard<std::mutex> l(b_->m);
        if (b_->opensAllowed == 0) {  // refused, as a driver out of memory refuses an attachment's view
            if (b_->opensRefused != ~uint64_t(0) && !--b_->opensRefused) b_->opensAllowed = ~uint64_t(0);
            detail::noteRefusal("out of memory for the pass's attachment views", true);
            return;
        }
        if (b_->opensAllowed != ~uint64_t(0)) --b_->opensAllowed;
        pass_ = po.pass;
        for (const detail::AttachmentView& a : po.attachments) note(a.slot), note(a.resolve);
        note(po.src), note(po.dst);
        for (const detail::Command& c : po.lowered)
            if (c.kind == detail::Command::Barrier && c.barrier.queue)
                b_->queueHeads.push_back({recording_, po.pass, {po.dead.begin(), po.dead.end()}});
        for (const detail::Command& c : po.lowered)
            if (c.kind == detail::Command::Barrier && c.barrier.begins) b_->begins.push_back({recording_, po.pass, po.begins});
    }
    void dispatch(Pipeline& p, const void* push, uint32_t pushBytes, uint32_t, uint32_t, uint32_t) override {
        given(p);
        notePush(push, pushBytes, nullptr);
    }
    void dispatchIndirect(Pipeline& p, const void* push, uint32_t pushBytes, const detail::SlotView& args,
                          uint64_t) override {
        given(p);
        notePush(push, pushBytes, &args);
    }
    void draw(Pipeline& p, const void* push, uint32_t pushBytes, uint32_t, uint32_t) override {
        given(p);
        notePush(push, pushBytes, nullptr);
    }
    void drawIndirect(Pipeline& p, const void* push, uint32_t pushBytes, const detail::SlotView& args,
                      uint64_t) override {
        given(p);
        notePush(push, pushBytes, &args);
    }
    void tile(Pipeline& p, const void* push, uint32_t pushBytes, uint32_t, uint32_t) override {
        given(p);
        notePush(push, pushBytes, nullptr);
    }
    // The index buffer is one more object the list names (the lifetime rule), and the draw is recorded as given.
    void drawIndexed(Pipeline& p, const void* push, uint32_t pushBytes, const detail::SlotView& indices, uint64_t offset,
                     uint32_t count, uint32_t instances) override {
        given(p);
        notePush(push, pushBytes, &indices);
        std::lock_guard<std::mutex> l(b_->m);
        b_->indexedDraws.push_back({recording_, pass_, indices.buffer, indices.address, indices.bytes, offset, count,
                                    instances});
    }
    void given(const Pipeline& p) {
        std::lock_guard<std::mutex> l(b_->m);
        ++b_->commands[p.label()];
    }
    void buildBottom(std::span<const detail::BottomView> builds) override {
        std::lock_guard<std::mutex> l(b_->m);
        for (const detail::BottomView& v : builds) {
            for (const detail::TriangleView& t : v.triangles) note(t.vertices.slot), note(t.indices.slot), note(t.transform.slot);
            if (!structure(v.into) || (v.from && !structure(*v.from))) return;
            note(v.scratch.slot);
        }
    }
    void buildTop(const detail::TopView& v) override {
        std::lock_guard<std::mutex> l(b_->m);
        for (const detail::StructureView& s : v.structures)
            if (!structure(s)) return;
        if (!structure(v.into)) return;
        note(v.scratch.slot), note(v.records.slot);
    }
    void references(std::span<const detail::StructureView> from, std::byte* to) override {
        std::lock_guard<std::mutex> l(b_->m);
        for (const detail::StructureView& s : from) {
            if (!structure(s)) return;
            const uint64_t at = s.slot.address + s.offset;
            std::memcpy(to, &at, 8), to += 8;
        }
    }
    void compactedSizes(std::span<const detail::StructureView> from, const detail::BuildBytes& to) override {
        std::lock_guard<std::mutex> l(b_->m);
        for (const detail::StructureView& s : from)
            if (!structure(s)) return;
        note(to.slot);
    }
    void compact(const detail::StructureView& from, const detail::StructureView& into) override {
        std::lock_guard<std::mutex> l(b_->m);
        if (structure(from)) structure(into);
    }
    uint64_t structureHandle(const detail::StructureView& v) override {
        std::lock_guard<std::mutex> l(b_->m);
        return structure(v) ? v.slot.address + v.offset : 0;
    }
    // Under b_->m: a structure named; false when the device refuses its object.
    bool structure(const detail::StructureView& v) {
        note(v.slot);
        if (!std::exchange(b_->failStructure, false)) return true;
        detail::noteRefusal("out of memory for an acceleration structure", true);
        return false;
    }
    void* native() override { return nullptr; }
    void close() override {}
    void end() override {
        std::lock_guard<std::mutex> l(b_->m);
        b_->activeLists.erase(this);  // recorded whole: what it names may go until it is submitted
    }

    // Under b_->m.
    void note(const detail::SlotView& v) {
        if (v.buffer) refs.insert(v.buffer);
        if (v.address) refs.insert(v.address >> 32);
        if (v.texture) refs.insert(v.texture), refs.insert(v.texture >> 32);
    }
    void notePush(const void* push, uint32_t bytes, const detail::SlotView* args) {
        std::lock_guard<std::mutex> l(b_->m);
        if (args) note(*args);
        for (uint32_t i = 0; push && i + 8 <= bytes; i += 8) {
            uint64_t w;
            std::memcpy(&w, static_cast<const std::byte*>(push) + i, 8);
            if (b_->live.count(w >> 32)) refs.insert(w >> 32);
        }
    }

    TraceDevice::Backend* b_;
    uint64_t recording_ = 0;
    uint32_t pass_ = 0;       // the pass open last
    std::set<uint64_t> refs;  // allocation ids and texture objects
};

std::unique_ptr<detail::NativeList> TraceDevice::Backend::list(const detail::ListContext& ctx) {
    auto l = std::make_unique<TraceList>(this, ctx.recording);
    std::lock_guard<std::mutex> g(m);
    activeLists.insert(l.get());
    ++listsAlive;
    return l;
}

bool TraceDevice::Backend::named(uint64_t object, const char* what) {
    for (TraceList* l : activeLists)
        if (l->refs.count(object)) {
            ++violations;
            lastViolation = std::string(what) + " " + std::to_string(object) +
                            " is named by a native list still recorded or in flight";
            return true;
        }
    return false;
}

void TraceDevice::Backend::submit(const std::shared_ptr<const detail::SubmissionRec>& rec) {
    // The full dependencies in what it is given (Oracle's; none under Derived), as a backend counts them.
    uint64_t fulls = 0;
    const auto count = [&](const std::vector<detail::Command>& cs) {
        for (const detail::Command& c : cs)
            if (c.kind == detail::Command::Barrier && c.barrier.full) ++fulls;  // by the Oracle's mark, never by value
    };
    for (const detail::SegmentRec& sg : rec->segments) {
        for (const auto& list : sg.lists) count(list);
        count(sg.end);
    }
    {
        std::lock_guard<std::mutex> l(m);
        if (dropNext) {  // testing: returns without taking it (DropSubmission)
            dropNext = false;
            return;
        }
        if (throwNext) {  // testing: throws before taking it (ThrowSubmission)
            throwNext = false;
            throw std::runtime_error("the trace device's submit threw (testing: ThrowSubmission)");
        }
        full += fulls;
        pending.push_back(rec);
        lastSubmitted.store(rec->serial, std::memory_order_relaxed);
        recs[rec->serial] = rec;
        for (const detail::SegmentRec& s : rec->segments)
            for (const auto& n : s.native)
                if (auto* tl = static_cast<TraceList*>(n.get())) activeLists.insert(tl), inFlight[rec->serial].push_back(tl);
        if (runner.joinable())
            madeAt[rec->serial] = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                               std::chrono::steady_clock::now().time_since_epoch())
                                               .count());
        if (failNext) failSerials.insert(rec->serial), failNext = false;
        if (loseNext) loseAt = rec->serial, loseAs = std::exchange(loseNext, nullptr);
        if (std::exchange(refuseNext, false))  // the queue refuses the batch: the process ends
            detail::deviceLost("trace", "RefuseSubmission", "trace", 0, rec->serial,
                               "the queue refused the batch (testing: armed)");
    }
    runCv.notify_all();
}

void TraceDevice::Backend::landed(Serial serial) {
    if (serial > ended.load()) ended.store(serial);
    for (auto it = parkedFrees.begin(); it != parkedFrees.end();) {  // Metal's park: released as its serial lands
        if (it->second.first > serial) {
            ++it;
            continue;
        }
        auto lv = live.find(it->first);
        if (lv != live.end()) release(it->first, lv->second.size, it->second.second, true);
        releasedParked.insert(it->first);
        it = parkedFrees.erase(it);
    }
    auto it = inFlight.find(serial);
    if (it == inFlight.end()) return;
    for (TraceList* tl : it->second) activeLists.erase(tl);
    inFlight.erase(it);
}

TraceDevice::~TraceDevice() = default;

std::unique_ptr<TraceDevice> TraceDevice::create(DeviceClass cls, const DeviceOptions& options) {
    return create(cls, factsFor(cls), options);
}

std::unique_ptr<TraceDevice> TraceDevice::create(DeviceClass cls, const DeviceFacts& facts, const DeviceOptions& options,
                                                 std::optional<uint64_t> systemBudget) {
    auto b = std::make_unique<Backend>();
    b->facts_ = openedFor(facts, options);
    b->systemBudget = systemBudget, b->tellsBudget = systemBudget.has_value();
    std::unique_ptr<TraceDevice> t(new TraceDevice);
    t->backend_ = b.get();
    std::string error;
    t->device_ = detail::makeDevice(std::move(b), options, &error, cls);
    if (!t->device_) return nullptr;
    return t;
}

std::unique_ptr<Device> TraceDevice::running(DeviceClass cls, const DeviceOptions& options, uint32_t latencyUs) {
    auto b = std::make_unique<Backend>();
    b->facts_ = openedFor(factsFor(cls), options);
    b->latencyUs = latencyUs;
    Backend* raw = b.get();
    std::string error;
    std::unique_ptr<Device> d = detail::makeDevice(std::move(b), options, &error, cls);
    if (d) raw->runner = std::thread([raw] { raw->run(); });
    return d;
}

std::vector<Serial> TraceDevice::pending() const {
    std::lock_guard<std::mutex> l(backend_->m);
    std::vector<Serial> out;
    for (auto& r : backend_->pending) out.push_back(r->serial);
    return out;
}

bool TraceDevice::complete(Serial serial, bool failed, const std::string& what) {
    Serial next = 0;
    {
        std::lock_guard<std::mutex> l(backend_->m);
        if (backend_->pending.empty()) return false;
        if (serial && serial != backend_->pending.front()->serial) return false;
        next = backend_->takeFront(failed);
    }
    backend_->finish(next, failed, what);
    return true;
}

bool TraceDevice::complete(Serial serial, std::vector<Incident> errors) {
    Serial next = 0;
    bool armed = false;
    {
        std::lock_guard<std::mutex> l(backend_->m);
        if (backend_->pending.empty()) return false;
        if (serial && serial != backend_->pending.front()->serial) return false;
        next = backend_->takeFront(armed);
    }
    if (armed) errors.push_back(Backend::verdictOf({}));
    backend_->core->backendFinished(next, errors, 0, 0, 0);
    return true;
}

void TraceDevice::completeAll() {
    while (complete()) {
    }
}

void TraceDevice::lose(const std::string& what) {
    detail::deviceLost("trace", "DeviceFault", "trace", 0, 0, what.c_str());
}

void TraceDevice::raise(const std::string& what) {
    Incident e;
    e.source = IncidentSource::Validation, e.domain = IncidentDomain::Validation;
    e.text = what;
    backend_->core->raise(std::move(e));
}

void TraceDevice::raiseUnscoped(const std::string& what) {
    Incident e;
    e.source = IncidentSource::Injected, e.domain = IncidentDomain::Layer;
    e.code = int64_t(LayerRule::Injected), e.codeName = layerRuleName(LayerRule::Injected);
    e.text = what;
    backend_->core->raiseUnscoped(std::move(e));
}

void TraceDevice::raiseAtClose(std::shared_ptr<AtClose> seen) { backend_->atClose = std::move(seen); }

std::span<std::byte> TraceDevice::bytes(Recording& r, uint32_t slot) { return backend_->core->slotBytes(r, slot); }

std::vector<std::shared_ptr<Surface>> TraceDevice::surfaces(Format format, uint32_t width, uint32_t height, uint32_t count) {
    std::vector<std::shared_ptr<Surface>> out;
    for (uint32_t i = 0; i < count; ++i) {
        PlaneDesc p;
        p.kind = SlotKind::Texture;
        p.texture.format = format;
        p.texture.width = width, p.texture.height = height;
        p.texture.usage = kTexSampled | kTexStorage | kTexColorTarget | kTexCopySrc | kTexCopyDst;
        out.push_back(surface({p}, "test surface " + std::to_string(i)).surface);
    }
    return out;
}

detail::SurfaceAnswer TraceDevice::surface(std::vector<PlaneDesc> planes, std::string label, Lineage retryOf) {
    return backend_->core->makeSurface(std::move(planes), std::move(label), retryOf);
}

detail::SurfaceAnswer TraceDevice::importSurface(uint64_t key, uint64_t bytes, std::vector<PlaneDesc> planes,
                                                 std::string label) {
    return backend_->core->importSurface({key, nullptr, bytes, std::move(planes), std::move(label)});
}
uint64_t TraceDevice::importedPlanes() const {
    std::lock_guard<std::mutex> l(backend_->m);
    return backend_->imported.size();
}
void TraceDevice::takeImports(bool on) {
    std::lock_guard<std::mutex> l(backend_->m);
    backend_->takesImports = on;
}

std::vector<Serial> TraceDevice::submitted() const {
    std::lock_guard<std::mutex> l(backend_->m);
    std::vector<Serial> out;
    for (auto& [serial, rec] : backend_->recs) out.push_back(serial);
    return out;
}

std::shared_ptr<const detail::SubmissionRec> TraceDevice::submission(Serial serial) const {
    std::lock_guard<std::mutex> l(backend_->m);
    auto it = backend_->recs.find(serial);
    return it == backend_->recs.end() ? nullptr : it->second;
}

uint64_t TraceDevice::liveAllocations() const {
    std::lock_guard<std::mutex> l(backend_->m);
    return backend_->live.size();
}

uint64_t TraceDevice::allocationsUnderLock(detail::MemKind kind) const {
    std::lock_guard<std::mutex> l(backend_->m);
    return backend_->madeUnderLock[size_t(kind)];
}

std::map<std::string, uint64_t> TraceDevice::commands() const {
    std::lock_guard<std::mutex> l(backend_->m);
    return backend_->commands;
}

std::vector<TraceDevice::IndexedDraw> TraceDevice::indexedDraws() const {
    std::lock_guard<std::mutex> l(backend_->m);
    return backend_->indexedDraws;
}
std::vector<TraceDevice::QueueHead> TraceDevice::queueHeads() const {
    std::lock_guard<std::mutex> l(backend_->m);
    return backend_->queueHeads;
}
std::vector<TraceDevice::QueueHead> TraceDevice::begins() const {
    std::lock_guard<std::mutex> l(backend_->m);
    return backend_->begins;
}

std::optional<ResidentUsage> TraceDevice::usageOf(const ResidentRange& range) const {
    std::lock_guard<std::mutex> l(backend_->m);
    auto it = backend_->live.find(range.location().buffer);  // the trace's buffer is its allocation id
    if (it == backend_->live.end()) return std::nullopt;
    if (it->second.kind == detail::MemKind::ResidentIndex) return ResidentUsage::Index;
    if (it->second.kind == detail::MemKind::Resident) return ResidentUsage::Bytes;
    return std::nullopt;
}

void TraceDevice::scriptFootprint(uint64_t bytes) { backend_->scriptedFootprint = bytes; }
std::vector<TraceDevice::TexturePlace> TraceDevice::texturePlaces() const {
    std::lock_guard<std::mutex> l(backend_->m);
    return backend_->texturePlaces;
}

void TraceDevice::watchDelivery(std::chrono::milliseconds bound, std::chrono::milliseconds every) {
    backend_->watchDelivery(bound, every);
}

uint64_t TraceDevice::freesUnderLock() const {
    std::lock_guard<std::mutex> l(backend_->m);
    return backend_->freedUnderLock;
}

uint64_t TraceDevice::nativeListsAlive() const {
    std::lock_guard<std::mutex> l(backend_->m);
    return backend_->listsAlive;
}

uint64_t TraceDevice::placedTextures() const {
    std::lock_guard<std::mutex> l(backend_->m);
    return backend_->placed.size();
}

TraceDevice::Sharing TraceDevice::sharing() const {
    std::lock_guard<std::mutex> l(backend_->m);
    return backend_->sharing;
}

uint64_t TraceDevice::lifetimeViolations() const {
    std::lock_guard<std::mutex> l(backend_->m);
    return backend_->violations;
}

std::string TraceDevice::lastLifetimeViolation() const {
    std::lock_guard<std::mutex> l(backend_->m);
    return backend_->lastViolation;
}

uint64_t TraceDevice::badFrees() const {
    std::lock_guard<std::mutex> l(backend_->m);
    return backend_->badFrees;
}

void TraceDevice::setValidationState(const ValidationState& v) {
    std::lock_guard<std::mutex> l(backend_->m);
    backend_->validation = v;
}

void TraceDevice::timestampChecks(bool held, bool refused) {
    std::lock_guard<std::mutex> l(backend_->m);
    backend_->timestampsHeld = held, backend_->timestampsRefused = refused;
}

void TraceDevice::refuseAllocationsAfter(uint64_t count) {
    std::lock_guard<std::mutex> l(backend_->m);
    backend_->allowed = count;
}

void TraceDevice::refuseTexturePlacementsAfter(uint64_t count) {
    std::lock_guard<std::mutex> l(backend_->m);
    backend_->placementsAllowed = count;
}

void TraceDevice::refusePassOpensAfter(uint64_t count, uint64_t refusals) {
    std::lock_guard<std::mutex> l(backend_->m);
    backend_->opensAllowed = count, backend_->opensRefused = refusals;
}

void TraceDevice::holdFrees(Serial until) {
    std::lock_guard<std::mutex> l(backend_->m);
    backend_->holdUntil = until;
}

void TraceDevice::parkFrees(Serial until) {
    std::lock_guard<std::mutex> l(backend_->m);
    backend_->holdUntil = until;
    backend_->parkMode = until != 0;
}

void TraceDevice::slowFrees(std::chrono::microseconds each) { backend_->freeTakesUs = each.count(); }

void TraceDevice::releasesCountedByCore(bool on) { backend_->coreCounts = on; }

uint64_t TraceDevice::heldFrees() const {
    std::lock_guard<std::mutex> l(backend_->m);
    return backend_->heldFrees;
}

void TraceDevice::capTableEntries(uint64_t count) {
    std::lock_guard<std::mutex> l(backend_->m);
    backend_->tableCap = count;
}

uint64_t TraceDevice::tableEntriesLive() const {
    std::lock_guard<std::mutex> l(backend_->m);
    return backend_->tableLive;
}

void TraceDevice::capMemory(uint64_t bytes) {
    std::lock_guard<std::mutex> l(backend_->m);
    backend_->cap = bytes;
}

void TraceDevice::memoryBudget(std::optional<uint64_t> bytes, uint64_t heap) {
    std::lock_guard<std::mutex> l(backend_->m);
    backend_->systemBudget = bytes, backend_->systemHeap = heap;
    backend_->tellsBudget = bytes.has_value();
}

uint64_t TraceDevice::budgetedBytes() const {
    std::lock_guard<std::mutex> l(backend_->m);
    return backend_->countedBytes();
}

void TraceDevice::onMemoryBudgetRead(std::function<void()> then) {
    std::lock_guard<std::mutex> l(backend_->m);
    backend_->budgetRead = std::move(then);
}

void TraceDevice::systemMemory(detail::SystemMemory level) { backend_->core->systemMemory(level); }

void TraceDevice::throwOnAllocate(uint64_t allocations) {
    std::lock_guard<std::mutex> l(backend_->m);
    backend_->throwAfter = allocations;
}

uint64_t TraceDevice::liveBytes() const {
    std::lock_guard<std::mutex> l(backend_->m);
    return backend_->liveBytes;
}

TraceDevice::FramePool TraceDevice::framePool() const {
    const detail::FramePoolStats s = backend_->core->framePool();
    return {s.chunks, s.bytes, s.idleChunks, s.idleBytes, s.made, s.freed, s.reused, s.limit, s.bound};
}

TraceDevice::Textures TraceDevice::textures() const {
    std::lock_guard<std::mutex> l(backend_->m);
    return {backend_->texturesLive, backend_->texturesMade, backend_->texturesReused};
}

uint64_t TraceDevice::allocationsMade() const {
    std::lock_guard<std::mutex> l(backend_->m);
    return backend_->made;
}

}  // namespace palladion::gpu::trace
