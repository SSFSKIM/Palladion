// The trace device (trace.h): a backend that records what it is given and runs nothing, over the layer's core.
#include "palladion/gpu/trace.h"

#include "../src/core.h"

#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <set>
#include <mutex>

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
    uint64_t badFrees = 0;                 // frees of an id not live (unknown, or freed already)
    std::set<uint64_t> placed;             // textures placed and not unplaced
    uint64_t allowed = ~uint64_t(0);       // allocations still granted before the device refuses
    uint64_t clock = 1000;
    // Native lists still being recorded or in flight (submitted, not completed), and the frees and unplacings of an
    // object one of them names (lifetimeViolations).
    std::set<TraceList*> activeLists;
    std::map<Serial, std::vector<TraceList*>> inFlight;
    uint64_t violations = 0;
    std::string lastViolation;
    bool named(uint64_t object, const char* what);  // under m: counts a violation if an active list names `object`
    void landed(Serial serial);                     // under m: the submission's lists are no longer in flight
    std::unique_ptr<detail::NativeList> list(const detail::ListContext&) override;

    // The submissions it kept go first: their native lists leave the registry below while it is alive.
    ~Backend() override {
        pending.clear();
        recs.clear();
    }

    DeviceFacts facts() const override { return facts_; }

    bool allocate(detail::MemKind, uint64_t bytes, detail::Allocation& out) override {
        std::lock_guard<std::mutex> l(m);
        if (allowed == 0) return false;
        if (allowed != ~uint64_t(0)) --allowed;
        const uint64_t size = bytes ? bytes : 1;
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
        out.id = id;
        out.buffer = id;
        out.address = id << 32;
        out.cpu = mem.bytes.get();
        out.bytes = bytes;
        live[id] = std::move(mem);
        return true;
    }

    uint64_t placeTexture(const detail::Allocation& arena, uint64_t offset, const TextureDesc& d) override {
        const uint64_t id = detail::BackendImpl::placeTexture(arena, offset, d);
        std::lock_guard<std::mutex> l(m);
        placed.insert(id);
        return id;
    }
    void unplaceTexture(uint64_t id) override {
        std::lock_guard<std::mutex> l(m);
        named(id, "unplaced texture");
        placed.erase(id);
    }

    void free(const detail::Allocation& a) override {
        std::lock_guard<std::mutex> l(m);
        named(a.id, "freed allocation");
        if (a.texture) named(a.texture, "freed texture");
        auto it = live.find(a.id);
        if (it == live.end()) {
            ++badFrees;
            return;
        }
        freed.emplace(it->second.size, std::make_pair(a.id, std::move(it->second.bytes)));
        live.erase(it);
    }

    void submit(const std::shared_ptr<const detail::SubmissionRec>& rec) override;

    void drain(Serial serial) override {
        for (;;) {
            Serial next = 0;
            {
                std::lock_guard<std::mutex> l(m);
                if (pending.empty() || pending.front()->serial > serial) return;
                next = pending.front()->serial;
                pending.pop_front();
                landed(next);
            }
            core->backendFinished(next, false, {});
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
    std::lock_guard<std::mutex> l(m);
    pending.push_back(rec);
    recs[rec->serial] = rec;
    for (const detail::SegmentRec& s : rec->segments)
        for (const auto& n : s.native)
            if (auto* tl = static_cast<TraceList*>(n.get())) activeLists.insert(tl), inFlight[rec->serial].push_back(tl);
}

void TraceDevice::Backend::landed(Serial serial) {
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
        backend_->landed(next);
    }
    backend_->core->backendFinished(next, failed, what);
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
        while (!backend_->inFlight.empty()) backend_->landed(backend_->inFlight.begin()->first);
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

uint64_t TraceDevice::allocationsMade() const {
    std::lock_guard<std::mutex> l(backend_->m);
    return backend_->made;
}

}  // namespace palladion::gpu::trace
