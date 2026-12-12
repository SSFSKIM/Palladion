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
#include <thread>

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

struct TraceDevice::Backend final : detail::BackendImpl {
    DeviceFacts facts_;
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
    uint64_t clock = 1000;
    // Armed failures (armNext): serials the device reports failed when they complete.
    bool failNext = false;
    std::set<Serial> failSerials;
    // A running device (TraceDevice::running): a thread completes each submission, in order, `latencyUs` after it was
    // made at the earliest.
    std::thread runner;
    std::condition_variable runCv;
    bool stopping = false;
    uint32_t latencyUs = 0;
    std::map<Serial, uint64_t> madeAt;  // a running device's submissions: when made (steady clock, ns)

    DeviceFacts facts() const override { return facts_; }

    bool armNext(Hook h) override {
        if (h != Hook::FailSubmission) return false;
        std::lock_guard<std::mutex> l(m);
        failNext = true;
        return true;
    }
    // Under the lock: whether `serial` was armed to fail (and no longer is).
    bool takeFailure(Serial serial) { return failSerials.erase(serial) > 0; }
    void finish(Serial serial, bool failed, const std::string& what) {
        core->backendFinished(serial, failed, failed && what.empty() ? "the trace device failed it (armed)" : what);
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
            pending.pop_front();
            const bool failed = takeFailure(next);
            // When this device ended it: `latencyUs` after it was made (the runner may be late, inside a hook).
            uint64_t ended = 0;
            if (auto it = madeAt.find(next); it != madeAt.end()) ended = it->second + uint64_t(latencyUs) * 1000, madeAt.erase(it);
            l.unlock();
            if (ended) core->noteEnded(next, ended);
            finish(next, failed, {});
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
    }

    bool allocate(detail::MemKind, uint64_t bytes, detail::Allocation& out) override {
        std::lock_guard<std::mutex> l(m);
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
        detail::countDriver(detail::DriverOp::Made);
        out.id = id;
        out.buffer = id;
        out.address = id << 32;
        out.cpu = mem.bytes.get();
        out.bytes = bytes;
        live[id] = std::move(mem);
        return true;
    }

    void free(const detail::Allocation& a) override {
        std::lock_guard<std::mutex> l(m);
        detail::countDriver(detail::DriverOp::Released);
        auto it = live.find(a.id);
        if (it == live.end()) {
            ++badFrees;
            return;
        }
        liveBytes -= it->second.size;
        freed.emplace(it->second.size, std::make_pair(a.id, std::move(it->second.bytes)));
        live.erase(it);
    }

    uint64_t fullBarriers() const override {
        std::lock_guard<std::mutex> l(m);
        return full;
    }

    void submit(const std::shared_ptr<const detail::SubmissionRec>& rec) override {
        uint64_t fulls = 0;
        const auto count = [&](const std::vector<detail::Command>& cs) {
            for (const detail::Command& c : cs)
                if (c.kind == detail::Command::Barrier && c.barrier.dep.srcStages == detail::kStagesAll &&
                    (c.barrier.dep.dstStages & detail::kStagesAll) == detail::kStagesAll)
                    ++fulls;
        };
        for (const detail::SegmentRec& sg : rec->segments) {
            for (const auto& list : sg.lists) count(list);
            count(sg.end);
        }
        {
            std::lock_guard<std::mutex> l(m);
            full += fulls;
            pending.push_back(rec);
            recs[rec->serial] = rec;
            if (runner.joinable())
                madeAt[rec->serial] = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                                   std::chrono::steady_clock::now().time_since_epoch())
                                                   .count());
            if (failNext) failSerials.insert(rec->serial), failNext = false;
        }
        runCv.notify_all();
    }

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
            }
            finish(next, failed, {});
        }
    }

    std::shared_ptr<Pipeline> computePipeline(const ComputePipelineDesc& d, std::string&) override {
        return std::make_shared<TracePipeline>(d.module, d.label, groupThreadsOf(*d.module, d.entry));
    }
    std::shared_ptr<Pipeline> renderPipeline(const RenderPipelineDesc& d, std::string&) override {
        return std::make_shared<TracePipeline>(d.module, d.label);
    }
    bool allocateTexture(detail::MemKind kind, const TextureDesc& d, detail::Allocation& out) override {
        if (!allocate(kind, textureBytes(d), out)) return false;
        out.texture = (out.id << 32) | 1;
        return true;
    }
    // A texture slot's object: made and destroyed as a driver's would be, so the core's calls are counted. Its id is
    // unique (several kept images may sit at one place in a chunk).
    uint64_t placeTexture(const detail::Allocation&, uint64_t, const TextureDesc&) override {
        std::lock_guard<std::mutex> l(m);
        detail::countDriver(detail::DriverOp::Made);
        ++texturesLive, ++texturesMade;
        const uint64_t id = (uint64_t(1) << 62) | ++nextTexture;
        placed.insert(id);
        return id;
    }
    void unplaceTexture(uint64_t id) override {
        std::lock_guard<std::mutex> l(m);
        detail::countDriver(detail::DriverOp::Released);
        --texturesLive;
        placed.erase(id);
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
    {
        std::lock_guard<std::mutex> l(backend_->m);
        if (backend_->pending.empty()) return false;
        next = backend_->pending.front()->serial;
        if (serial && serial != next) return false;
        backend_->pending.pop_front();
        failed |= backend_->takeFailure(next);
    }
    backend_->finish(next, failed, what);
    return true;
}

void TraceDevice::completeAll() {
    while (complete()) {
    }
}

void TraceDevice::lose(const std::string& what) {
    {
        std::lock_guard<std::mutex> l(backend_->m);
        backend_->pending.clear();
    }
    backend_->core->backendLost(what);
}

void TraceDevice::raise(const std::string& what) { backend_->core->raise(what); }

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

uint64_t TraceDevice::placedTextures() const {
    std::lock_guard<std::mutex> l(backend_->m);
    return backend_->placed.size();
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
