// The trace device (trace.h): a backend that records what it is given and runs nothing, over the layer's core.
#include "palladion/gpu/trace.h"

#include "../src/core.h"

#include <chrono>
#include <condition_variable>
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
    f.limits.timestampsPerSubmission = 256;
    f.limits.timestampsInFlight = 1024;
    f.limits.memoryBudget = uint64_t(8) << 30;
    f.timestamps = true;
    f.subgroupSize = 32;
    f.sampleCounts = 0b111;
    if (c == DeviceClass::AppleTile) {
        f.backend = Backend::Metal;
        f.adapter = "trace apple8";
        f.driver = "trace";
        f.apiVersion = 4;
        f.appleGpu = true;
        f.appleFamily = 8;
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
    bool runsNoKernel() const override { return true; }
    bool suspendsRenderPasses() const override { return true; }  // modelled: the core's checks are what it shows
    mutable std::mutex m;
    std::deque<std::shared_ptr<const detail::SubmissionRec>> pending;
    std::map<Serial, std::shared_ptr<const detail::SubmissionRec>> recs;
    // Memory: host bytes by allocation id. A freed allocation's id, address and bytes are reused by the next allocation
    // of the same size, as a real allocator recycles memory (the symbolic checker sees reuse through it).
    struct Mem {
        std::unique_ptr<std::byte[]> bytes;
        uint64_t size = 0;
    };
    std::map<uint64_t, Mem> live;
    std::multimap<uint64_t, std::pair<uint64_t, std::unique_ptr<std::byte[]>>> freed;  // size -> id, bytes
    uint64_t nextId = 0, made = 0;
    uint64_t nextTexture = 0, texturesLive = 0, texturesMade = 0, texturesReused = 0;
    uint64_t full = 0;  // full dependencies in what was submitted (Oracle's; none under Derived), as a backend counts
    uint64_t badFrees = 0;                 // frees of an id not live (unknown, or freed already)
    std::set<uint64_t> placed;             // textures placed and not unplaced
    uint64_t allowed = ~uint64_t(0);       // allocations still granted before the device refuses
    uint64_t cap = ~uint64_t(0);           // the device refuses an allocation that would take live bytes past it
    uint64_t liveBytes = 0;
    Serial holdUntil = 0;  // testing (holdFrees): frees answer this serial until it has ended
    uint64_t heldFrees = 0;
    uint64_t clock = 1000;
    // Armed failures (armNext): serials the device reports failed when they complete.
    bool failNext = false, loseNext = false, dropNext = false, throwNext = false;
    // Testing: every texture's footprint scripted to this many bytes (0: its bytes, textureBytes).
    std::atomic<uint64_t> scriptedFootprint{0};
    detail::TextureFootprint footprint(const TextureDesc& d) override {
        const uint64_t b = scriptedFootprint.load();
        return {b ? b : textureBytes(d), 1};
    }
    std::set<Serial> failSerials;
    Serial loseAt = 0;  // armed LoseDevice: the device is lost as this serial completes
    std::string loseWhat;  // the loss's text at loseAt (a submit that threw), else kInjectedLoss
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
    uint64_t freedUnderLock = 0;      // frees made by a thread holding a lock of the layer's
    std::shared_ptr<TraceDevice::AtClose> atClose;  // raiseAtClose
    // The device was lost (TraceDevice::lose), with its verdict: a submission made after is failed with it, never run.
    bool lost = false;
    std::string lostWhat;
    // After a loss nothing native goes before teardown: the lost submissions' records (their native lists in them)
    // are kept here, and frees answer kHeldUntilTeardown.
    std::deque<std::shared_ptr<const detail::SubmissionRec>> lostKeep;
    uint64_t destroyedAfterLoss = 0;  // memory freed or textures destroyed while `lost` (destroysAfterLoss)
    uint64_t violations = 0;
    std::string lastViolation;
    bool named(uint64_t object, const char* what);  // under m: counts a violation if an active list names `object`
    void landed(Serial serial);                     // under m: the submission's lists are no longer in flight
    std::unique_ptr<detail::NativeList> list(const detail::ListContext&) override;

    // The submissions it kept go first: their native lists leave the registry below while it is alive.
    ~Backend() override {
        pending.clear();
        recs.clear();
        lostKeep.clear();
        // A message at close reaches no core: the core is gone (Vulkan's backend reports it on its own).
        if (atClose) ++(core ? atClose->reachedCore : atClose->routedAway);
    }

    DeviceFacts facts() const override { return facts_; }

    bool armNext(Hook h) override {
        std::lock_guard<std::mutex> l(m);
        switch (h) {
            case Hook::FailSubmission: failNext = true; return true;
            case Hook::LoseDevice: loseNext = true; return true;
            case Hook::DropSubmission: dropNext = true; return true;
            case Hook::ThrowSubmission: throwNext = true; return true;
            case Hook::LoseCompletionSignal:  // nothing signals here: the test completes each submission
            case Hook::DropFeedback:
            case Hook::ThrowSubmissionAfterCommit: return false;  // Metal's
            case Hook::LoseDeviceUnknownResult:
            case Hook::RefuseSubmission:
            case Hook::LoseObservedEnd: return false;  // Vulkan's
        }
        return false;
    }
    // The device is lost (TraceDevice::lose, or an armed loss as a submission completes). Not under `m`.
    void loseNow(const std::string& what) {
        std::deque<std::shared_ptr<const detail::SubmissionRec>> gone;
        {
            std::lock_guard<std::mutex> l(m);
            lost = true, lostWhat = what;  // as it learns of it: what arrives after fails
            gone.swap(pending);
            for (auto& rec : gone) recs.erase(rec->serial);
            while (!inFlight.empty()) landed(inFlight.begin()->first);
        }
        core->backendLost(what);
        // The lost records, and the native lists in them, stay until teardown (as Vulkan's lost flights do).
        std::lock_guard<std::mutex> l(m);
        for (auto& rec : gone) lostKeep.push_back(std::move(rec));
    }
    static constexpr const char* kInjectedLoss = "the trace device was lost (testing: LoseDevice)";
    // Under the lock, at loseAt: the loss's text, once.
    std::string lossText() { return loseWhat.empty() ? std::string(kInjectedLoss) : std::exchange(loseWhat, {}); }
    // Under the lock: whether `serial` was armed to fail (and no longer is).
    bool takeFailure(Serial serial) { return failSerials.erase(serial) > 0; }
    void finish(Serial serial, bool failed, const std::string& what, uint64_t hostEndNs = 0) {
        std::string verdict = what;
        if (failed && verdict.empty()) {
            std::lock_guard<std::mutex> l(m);
            verdict = lost ? lostWhat : "the trace device failed it (armed)";
        }
        core->backendFinished(serial, failed, verdict, 0, 0, hostEndNs);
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
            const Serial next = pending.front()->serial;
            if (next == loseAt && !lost) {
                loseAt = 0;
                const std::string why = lossText();
                l.unlock();
                loseNow(why);
                l.lock();
                continue;
            }
            pending.pop_front();
            const bool failed = takeFailure(next);
            landed(next);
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
        if (allowed == 0) return false;
        const uint64_t size = bytes ? bytes : 1;
        if (liveBytes + size > cap) return false;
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
            mem.bytes = std::make_unique<std::byte[]>(size);
        }
        mem.size = size;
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

    // Under m: the serial a free answers while TraceDevice::holdFrees holds it (0: none).
    Serial held() {
        if (!holdUntil || ended.load() >= holdUntil) return 0;
        ++heldFrees;
        return holdUntil;
    }
    Serial free(const detail::Allocation& a) override {
        const bool underLock = detail::layerLocksHeld() > 0;
        std::lock_guard<std::mutex> l(m);
        if (lost) return detail::kHeldUntilTeardown;  // after a loss nothing is freed before teardown
        if (const Serial h = held()) return h;
        if (underLock) ++freedUnderLock;
        detail::countDriver(detail::DriverOp::Released, detail::DriverClass::Memory);
        named(a.id, "freed allocation");
        if (a.texture) named(a.texture, "freed texture");
        auto it = live.find(a.id);
        if (it == live.end()) {
            ++badFrees;
            return 0;
        }
        if (lost) ++destroyedAfterLoss;
        liveBytes -= it->second.size;
        freed.emplace(it->second.size, std::make_pair(a.id, std::move(it->second.bytes)));
        live.erase(it);
        return 0;
    }

    uint64_t fullBarriers() const override {
        std::lock_guard<std::mutex> l(m);
        return full;
    }

    void submit(const std::shared_ptr<const detail::SubmissionRec>& rec) override;
    void submitThrew(const std::shared_ptr<const detail::SubmissionRec>& rec, const std::string& what) override;

    void drain(Serial serial) override {
        for (;;) {
            Serial next = 0;
            bool failed = false;
            {
                std::lock_guard<std::mutex> l(m);
                if (pending.empty() || pending.front()->serial > serial) return;
                next = pending.front()->serial;
                pending.pop_front();
                failed = takeFailure(next);
                landed(next);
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
    // testkit::CacheStats: the creations that reached this backend (no cache: every one a miss, timed at nothing).
    CacheStats cacheStats() const override {
        CacheStats c;
        c.missBuilds = builds.load();
        return c;
    }
    std::atomic<uint64_t> builds{0};
    bool allocateTexture(detail::MemKind kind, const TextureDesc& d, detail::Allocation& out) override {
        if (!allocate(kind, textureBytes(d), out)) return false;
        out.texture = (out.id << 32) | 1;
        return true;
    }
    // A texture slot's object: made and destroyed as a driver's would be, so the core's calls are counted. Its id is
    // unique (several kept images may sit at one place in a chunk).
    uint64_t placeTexture(const detail::Allocation&, uint64_t, const TextureDesc&) override {
        std::lock_guard<std::mutex> l(m);
        detail::countDriver(detail::DriverOp::Made, detail::DriverClass::Texture);
        ++texturesLive, ++texturesMade;
        const uint64_t id = (uint64_t(1) << 62) | ++nextTexture;
        placed.insert(id);
        return id;
    }
    Serial unplaceTexture(uint64_t id) override {
        std::lock_guard<std::mutex> l(m);
        if (lost) return detail::kHeldUntilTeardown;  // after a loss nothing is unplaced before teardown
        if (const Serial h = held()) return h;
        detail::countDriver(detail::DriverOp::Released, detail::DriverClass::Texture);
        named(id, "unplaced texture");
        if (lost) ++destroyedAfterLoss;
        --texturesLive;
        placed.erase(id);
        return 0;
    }
    void reuseTexture(uint64_t) override {
        std::lock_guard<std::mutex> l(m);
        ++texturesReused;
    }
    uint64_t textureHandle(uint64_t texture, bool storage) override {
        return texture | (storage ? uint64_t(1) << 63 : 0);
    }
    uint64_t timestamp(Serial serial, uint32_t pass) override {
        std::lock_guard<std::mutex> l(m);
        if (timestampsRefused) return 0;
        return timestampsHeld ? kTimestampNotYet : (serial << 20) + pass + 1;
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
    explicit TraceList(TraceDevice::Backend* b) : b_(b) {}
    ~TraceList() override {
        std::lock_guard<std::mutex> l(b_->m);
        b_->activeLists.erase(this);
        --b_->listsAlive;
    }
    void open(const detail::PassOpen& po) override {
        std::lock_guard<std::mutex> l(b_->m);
        for (const detail::AttachmentView& a : po.attachments) note(a.slot);
        note(po.src), note(po.dst);
    }
    void dispatch(Pipeline&, const void* push, uint32_t pushBytes, uint32_t, uint32_t, uint32_t) override {
        notePush(push, pushBytes, nullptr);
    }
    void dispatchIndirect(Pipeline&, const void* push, uint32_t pushBytes, const detail::SlotView& args,
                          uint64_t) override {
        notePush(push, pushBytes, &args);
    }
    void draw(Pipeline&, const void* push, uint32_t pushBytes, uint32_t, uint32_t) override {
        notePush(push, pushBytes, nullptr);
    }
    void drawIndirect(Pipeline&, const void* push, uint32_t pushBytes, const detail::SlotView& args,
                      uint64_t) override {
        notePush(push, pushBytes, &args);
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
    std::set<uint64_t> refs;  // allocation ids and texture objects
};

std::unique_ptr<detail::NativeList> TraceDevice::Backend::list(const detail::ListContext&) {
    auto l = std::make_unique<TraceList>(this);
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
        if (loseNext) loseAt = rec->serial, loseNext = false;
        if (lost) failSerials.insert(rec->serial);  // made after the loss: it fails, and runs nothing
    }
    runCv.notify_all();
}

void TraceDevice::Backend::submitThrew(const std::shared_ptr<const detail::SubmissionRec>& rec, const std::string& what) {
    std::lock_guard<std::mutex> l(m);
    if (lastSubmitted.load(std::memory_order_relaxed) < rec->serial) {  // threw before taking it: taken now
        pending.push_back(rec);
        recs[rec->serial] = rec;
        lastSubmitted.store(rec->serial, std::memory_order_relaxed);
    }
    // Lost at the next completion, by the loss routine on the completion path (as an armed LoseDevice, but at the front
    // of what is outstanding): every submission outstanding, this one included, fails. Already lost, it fails.
    if (lost) failSerials.insert(rec->serial);
    else loseAt = pending.front()->serial, loseWhat = what;
}

void TraceDevice::Backend::landed(Serial serial) {
    if (serial > ended.load()) ended.store(serial);
    auto it = inFlight.find(serial);
    if (it == inFlight.end()) return;
    for (TraceList* tl : it->second) activeLists.erase(tl);
    inFlight.erase(it);
}

TraceDevice::~TraceDevice() = default;

std::unique_ptr<TraceDevice> TraceDevice::create(DeviceClass cls, const DeviceOptions& options) {
    return create(cls, factsFor(cls), options);
}

std::unique_ptr<TraceDevice> TraceDevice::create(DeviceClass cls, const DeviceFacts& facts, const DeviceOptions& options) {
    auto b = std::make_unique<Backend>();
    b->facts_ = facts;
    std::unique_ptr<TraceDevice> t(new TraceDevice);
    t->backend_ = b.get();
    std::string error;
    t->device_ = detail::makeDevice(std::move(b), options, &error, cls);
    if (!t->device_) return nullptr;
    return t;
}

std::unique_ptr<Device> TraceDevice::running(DeviceClass cls, const DeviceOptions& options, uint32_t latencyUs) {
    auto b = std::make_unique<Backend>();
    b->facts_ = factsFor(cls);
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
    bool lose = false;
    std::string why;
    {
        std::lock_guard<std::mutex> l(backend_->m);
        if (backend_->pending.empty()) return false;
        next = backend_->pending.front()->serial;
        if (serial && serial != next) return false;
        lose = next == backend_->loseAt && !backend_->lost;
        if (lose) backend_->loseAt = 0, why = backend_->lossText();
        else backend_->pending.pop_front();
        if (!lose) {
            failed |= backend_->takeFailure(next);
            backend_->landed(next);
        }
    }
    if (lose) backend_->loseNow(why);
    else backend_->finish(next, failed, what);
    return true;
}

void TraceDevice::completeAll() {
    while (complete()) {
    }
}

void TraceDevice::lose(const std::string& what) { backend_->loseNow(what); }

void TraceDevice::raise(const std::string& what) { backend_->core->raise(what); }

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
        out.push_back(surface({p}, "test surface " + std::to_string(i)));
    }
    return out;
}

std::shared_ptr<Surface> TraceDevice::surface(std::vector<PlaneDesc> planes, std::string label) {
    return backend_->core->makeSurface(std::move(planes), std::move(label));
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

void TraceDevice::scriptFootprint(uint64_t bytes) { backend_->scriptedFootprint = bytes; }

void TraceDevice::watchDelivery(std::chrono::milliseconds bound, std::chrono::milliseconds every) {
    backend_->watchDelivery(bound, every);
}

uint64_t TraceDevice::freesUnderLock() const {
    std::lock_guard<std::mutex> l(backend_->m);
    return backend_->freedUnderLock;
}

uint64_t TraceDevice::destroysAfterLoss() const {
    std::lock_guard<std::mutex> l(backend_->m);
    return backend_->destroyedAfterLoss;
}

uint64_t TraceDevice::nativeListsAlive() const {
    std::lock_guard<std::mutex> l(backend_->m);
    return backend_->listsAlive;
}

uint64_t TraceDevice::placedTextures() const {
    std::lock_guard<std::mutex> l(backend_->m);
    return backend_->placed.size();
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

void TraceDevice::holdFrees(Serial until) {
    std::lock_guard<std::mutex> l(backend_->m);
    backend_->holdUntil = until;
}

uint64_t TraceDevice::heldFrees() const {
    std::lock_guard<std::mutex> l(backend_->m);
    return backend_->heldFrees;
}

void TraceDevice::capMemory(uint64_t bytes) {
    std::lock_guard<std::mutex> l(backend_->m);
    backend_->cap = bytes;
}

uint64_t TraceDevice::liveBytes() const {
    std::lock_guard<std::mutex> l(backend_->m);
    return backend_->liveBytes;
}

TraceDevice::FramePool TraceDevice::framePool() const {
    const detail::FramePoolStats s = backend_->core->framePool();
    return {s.chunks, s.bytes, s.idleChunks, s.idleBytes, s.made, s.freed, s.reused, s.limit};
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
