// The GPU battery's harness (palladion/gpu/testkit.h).
#include "palladion/gpu/testkit.h"

#include "palladion/gpu/trace.h"

#include "../src/backends.h"
#include "../src/core.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <future>
#include <initializer_list>
#include <mutex>
#include <sstream>

namespace palladion::gpu::testkit {

namespace {
// A test binary's stdout is unbuffered from before main (nothing but tests links testkit): every line a case printed,
// a partial one included, is in a log redirected to a file or a pipe when the process aborts, in order with stderr's.
// Nothing in the layer flushes on its way down (watchdog.h, stallAbort).
[[maybe_unused]] const bool stdoutUnbuffered = std::setvbuf(stdout, nullptr, _IONBF, 0) == 0;

bool envOn(const char* name) {
    const char* v = std::getenv(name);
    return v && std::strcmp(v, "1") == 0;
}
}  // namespace

std::string executor() {
    if (const char* e = std::getenv("PALLADION_GPU_EXECUTOR"); e && *e) return e;
#ifdef __APPLE__
    return "metal";
#else
    return "vulkan";
#endif
}

bool appleGpu() {
    const std::string e = executor();
    return e == "metal" || e == "kosmickrisp" || e == "trace-apple";
}

bool runsKernels(const Device& d) { return !detail::backendOf(const_cast<Device&>(d)).runsNoKernel(); }

bool guards(const Device& d) { return detail::backendOf(const_cast<Device&>(d)).guards(); }

bool required() { return envOn("PALLADION_REQUIRE_GPU"); }

DeviceOptions options() {
    DeviceOptions o;
    const std::string e = executor();
    o.backend = e == "metal" ? Backend::Metal : Backend::Vulkan;
    if (e == "lavapipe") o.adapter = "llvmpipe";
    // The option is the layer's checks of the API on Vulkan, where only the guard (open, below) has it rewrite shaders. On
    // Metal it asks for the checks of shaders too, so there the API's alone are what the process's environment turned on.
    const bool vulkan = e == "vulkan" || e == "lavapipe" || e == "kosmickrisp";
    o.validation = !envOn("PALLADION_GPU_NO_VALIDATION") && (vulkan || !envOn("PALLADION_GPU_API_VALIDATION_ONLY"));
    return o;
}

// The process's device header, printed once, at the first device it opens: the device, driver and API version as the
// device itself reports them (DeviceFacts), so that every run's log names what it ran on, read in that run.
static void deviceHeader(const Device& d) {
    static std::once_flag once;
    std::call_once(once, [&] {
        const DeviceFacts f = d.facts();
        char api[32];
        if (f.backend == Backend::Metal)
            std::snprintf(api, sizeof api, "Metal %u", f.apiVersion);
        else
            std::snprintf(api, sizeof api, "Vulkan %u.%u.%u", (f.apiVersion >> 22) & 0x7Fu, (f.apiVersion >> 12) & 0x3FFu,
                          f.apiVersion & 0xFFFu);
        std::printf("[gpu-battery] %s: device %s, driver %s, api %s (as the device reports them)\n", executor().c_str(),
                    f.adapter.c_str(), f.driver.c_str(), api);
        std::fflush(stdout);
    });
}

std::unique_ptr<Device> open(DeviceOptions o, std::string* why) {
    const std::string e = executor();
    // Any battery's binary with a border no texture lies across (DeviceOptions::textureBorder), in MiB.
    if (const char* v = std::getenv("PALLADION_GPU_TEXTURE_BORDER_MB"); v && *v && !o.textureBorder)
        o.textureBorder = std::strtoull(v, nullptr, 10) << 20;
    if (e == "trace-apple" || e == "trace-vulkan") {
        if (std::string m = detail::mutationRefusal(o); !m.empty()) {
            if (why) *why = m;
            return nullptr;
        }
        auto t = trace::TraceDevice::running(e == "trace-apple" ? DeviceClass::AppleTile : DeviceClass::VulkanCore, o);
        if (t) deviceHeader(*t);
        return t;
    }
    const DeviceOptions base = options();
    if (!o.backend) o.backend = base.backend;
    if (o.adapter.empty()) o.adapter = base.adapter;
    // Any battery's binary in the guard mode, the engine's checks among them, over the devices it opens validated.
    if (o.validation && envOn("PALLADION_GPU_GUARD") && !envOn("PALLADION_GPU_API_VALIDATION_ONLY")) o.guard = true;
    std::string error;
    std::unique_ptr<Device> d = Device::create(o, &error);
    if (!d && why) *why = error;
    if (d) deviceHeader(*d);
    return d;
}

::testing::AssertionResult noErrors(const Device& d) {
    const uint64_t n = d.errorCount();
    if (n == 0) return ::testing::AssertionSuccess();
    return ::testing::AssertionFailure() << n << " backend or interface error(s) counted on the " << executor()
                                         << " device (the zero-error rule)";
}

std::string artifacts() {
    const char* root = std::getenv("PALLADION_GPU_ARTIFACTS");
    if (!root || !*root) return {};
    std::filesystem::path p = std::filesystem::path(root) / executor();
    std::error_code ec;
    std::filesystem::create_directories(p, ec);
    return ec ? std::string() : p.string();
}

std::string manifest(Device& d) {
    std::string m = detail::backendOf(d).manifest();
    // The class the device opened as, and the executor, beside the backend's own report.
    std::ostringstream o;
    o << "{\"executor\":\"" << executor() << "\",\"deviceClass\":\"" << className(d.deviceClass())
      << "\",\"timestamps\":" << (d.facts().timestamps ? "true" : "false") << ",\"float16\":{\"shaderFloat16\":"
      << (d.facts().shaderFloat16 ? "true" : "false") << ",\"roundingModeRTE\":"
      << (d.facts().roundingModeRTEFloat16 ? "true" : "false") << ",\"denormPreserve\":"
      << (d.facts().denormPreserveFloat16 ? "true" : "false") << "},\"backend\":" << m << "}";
    return o.str();
}

std::string exclusion(Device& d, const std::string& name) {
    const std::string m = detail::backendOf(d).manifest();
    const std::string head = "\"exclusions\":{";
    const size_t at = m.find(head);
    if (at == std::string::npos) return {};
    // The object's entries are "name":"reason" pairs, and no reason holds a quote or a brace.
    const size_t end = m.find('}', at + head.size());
    const std::string key = "\"" + name + "\":\"";
    const size_t k = m.find(key, at + head.size());
    if (k == std::string::npos || k > end) return {};
    const size_t from = k + key.size();
    return m.substr(from, m.find('"', from) - from);
}

void writeManifest(Device& d) {
    const std::string dir = artifacts();
    if (dir.empty()) return;
    // Named by the run's kind, as the device reports its validation, so one executor's runs do not overwrite each other.
    const ValidationState v = d.validationState();
    const char* kind = v.shader ? "shader-validation" : v.api ? "api-validation" : "no-validation";
    std::ofstream(dir + "/manifest-" + kind + ".json") << manifest(d) << "\n";
}

std::shared_ptr<Frame> admit(Device& d, const PassGraph& g) {
    const Reservation r = d.need(g);
    Admission a = d.admit(d.frameBudget(), r);
    // Another thread's admission may be making the chunk of the queue's memory this one is to share: until it has.
    while (!a.frame && a.refused.waits() && a.refused.obstacle() == RoomObstacle::Bound) {
        auto called = std::make_shared<std::promise<void>>();
        auto came = called->get_future();
        if (!d.frameBudget().whenRoom(a.refused.ticket(), [called] { called->set_value(); }) ||
            came.wait_for(std::chrono::seconds(10)) != std::future_status::ready)
            break;
        a = d.admit(d.frameBudget(), r);
    }
    if (!a.frame) ADD_FAILURE() << "a frame of " << r.total() << " bytes was not admitted: " << a.what;
    return a.frame;
}

std::string difference(const Captures& a, const Captures& b) {
    if (a.size() != b.size())
        return "the runs captured " + std::to_string(a.size()) + " and " + std::to_string(b.size()) + " slots";
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i].size() != b[i].size())
            return "capture " + std::to_string(i) + ": " + std::to_string(a[i].size()) + " and " +
                   std::to_string(b[i].size()) + " bytes";
        for (size_t k = 0; k < a[i].size(); ++k)
            if (a[i][k] != b[i][k]) {
                std::ostringstream o;
                o << "capture " << i << ", byte " << k << ": " << int(a[i][k]) << " and " << int(b[i][k]);
                return o.str();
            }
    }
    return {};
}

void drain(std::unique_ptr<Device>& d) {
    if (!d) return;
    try {
        d->wait(d->mark());
    } catch (const SubmissionFailed& e) {
        if (!::testing::Test::HasFailure()) ADD_FAILURE() << "the closing mark failed: " << e.what();
    }
}

namespace {
// A case that captured nothing, or a capture with no bytes, would make every comparison of it pass.
std::string emptyCapture(const Captures& c) {
    if (c.empty()) return "the case captured nothing";
    for (size_t i = 0; i < c.size(); ++i)
        if (c[i].empty()) return "capture " + std::to_string(i) + " is empty";
    return {};
}
// So would captures that hold only zeros (memory nothing wrote, on both devices).
bool allZero(const Captures& c) {
    for (const auto& x : c)
        for (uint8_t b : x)
            if (b) return false;
    return true;
}
}  // namespace

::testing::AssertionResult derivedEqualsOracle(const Case& run, DeviceOptions base) {
    Captures out[2];
    for (int i = 0; i < 2; ++i) {
        DeviceOptions o = base;
        o.sync = i == 0 ? SyncMode::Derived : SyncMode::Oracle;
        if (i == 1) o.queueMemory = false;  // each slot of the reference has its own memory
        std::string why;
        auto d = open(o, &why);
        Drained drained(d);
        if (!d) return ::testing::AssertionFailure() << "no device: " << why;
        out[i] = run(*d);
        if (auto r = noErrors(*d); !r) return r;
        if (const std::string e = emptyCapture(out[i]); !e.empty())
            return ::testing::AssertionFailure() << (i == 0 ? "Derived: " : "Oracle: ") << e;
        // A device that runs no kernel (the trace device: M3's flow cases) writes nothing for a capture to hold.
        if (runsKernels(*d) && allZero(out[i]))
            return ::testing::AssertionFailure() << (i == 0 ? "Derived" : "Oracle") << ": no captured byte is nonzero";
        if (i == 0 && fullBarriers(*d) != 0)
            return ::testing::AssertionFailure() << "the Derived device recorded " << fullBarriers(*d)
                                                 << " full dependencies";
        if (i == 1 && fullBarriers(*d) == 0)
            return ::testing::AssertionFailure() << "the Oracle device recorded no full dependency: it ran as Derived";
    }
    // A trace device runs no kernel: its bytes say nothing (the flow, the errors and the barriers above do).
    if (executor().rfind("trace-", 0) == 0) return ::testing::AssertionSuccess();
    if (const std::string diff = difference(out[0], out[1]); !diff.empty())
        return ::testing::AssertionFailure() << "Derived and Oracle differ: " << diff;
    return ::testing::AssertionSuccess();
}

::testing::AssertionResult poisonRuns(const Case& run, bool& equal, DeviceOptions base) {
    Captures out[2];
    const uint32_t patterns[2] = {0xDEADBEEFu, 0x13579BDFu};
    for (int i = 0; i < 2; ++i) {
        DeviceOptions o = base;
        o.poison = true;
        o.poisonPattern = patterns[i];
        std::string why;
        auto d = open(o, &why);
        Drained drained(d);
        if (!d) return ::testing::AssertionFailure() << "no device: " << why;
        out[i] = run(*d);
        if (auto r = noErrors(*d); !r) return r;
        if (const std::string e = emptyCapture(out[i]); !e.empty())
            return ::testing::AssertionFailure() << "pattern " << i << ": " << e;
    }
    equal = difference(out[0], out[1]).empty();
    return ::testing::AssertionSuccess();
}

std::string validationTag(const Device& d) {
    const ValidationState v = d.validationState();
    if (!v.on()) return "validation off";
    return std::string("validation ON (") + (v.api ? "api" : "") + (v.api && v.shader ? ", " : "") +
           (v.shader ? "shader" : "") + ": " + v.detail + ")";
}

::testing::AssertionResult unvalidated(const Device& d) {
    if (!d.validationState().on()) return ::testing::AssertionSuccess();
    return ::testing::AssertionFailure() << "a row measured without validation, on a device with " << validationTag(d)
                                         << ": refused";
}

HazardProof hazardProof(const DeviceOptions& options) {
    const detail::HazardRun r = detail::runHazardProof(options, [](const DeviceOptions& o, std::string* why) {
        return open(o, why);
    });
    HazardProof p;
    p.errors = r.errors;
    p.id = r.firstId;
    const ValidationState& v = r.validation;
    const std::string tag = !v.on() ? std::string("validation off")
                                    : std::string("validation ON (") + (v.api ? "api" : "") + (v.api && v.shader ? ", " : "") +
                                          (v.shader ? "shader" : "") + ": " + v.detail + ")";
    if (!r.opened) {
        p.what = "the proof's device did not open: " + r.openError;
    } else if (r.backend == Backend::Metal) {
        p.state = HazardProof::NoHazardTracking;
        p.what = "Metal 4's debug layer tracks no hazards; " + tag;
    } else if (!v.api) {
        p.what = "no API validation on the proof's device (" + tag + ")";
    } else if (r.errors == 0) {
        p.what = "validation counted no error on a fill and a copy with no dependency between them (" + tag +
                 "; synchronisation validation off?)";
    } else if (r.firstId.rfind("SYNC-HAZARD", 0) != 0) {
        p.what = "the error counted is not a synchronisation hazard (message id '" + r.firstId + "'): " + r.first;
    } else {
        p.state = HazardProof::Proven;
        p.what = r.first;
    }
    return p;
}

const char* hazardProofStateName(HazardProof::State s) {
    switch (s) {
        case HazardProof::Proven: return "proven";
        case HazardProof::NoHazardTracking: return "no hazard tracking";
        case HazardProof::NotProven: return "not proven";
    }
    return "?";
}

void observeDeviceEnds(Device& d) { detail::backendOf(d).observeDeviceEnds(); }
std::vector<int64_t> observerLateness(Device& d) { return detail::backendOf(d).observerLateness(); }

bool armNext(Device& d, Hook h) {
    using H = detail::BackendImpl::Hook;
    H to = H::DropFeedback;
    switch (h) {
        case Hook::FailSubmission: to = H::FailSubmission; break;
        case Hook::LoseCompletionSignal: to = H::LoseCompletionSignal; break;
        case Hook::DropFeedback: to = H::DropFeedback; break;
        case Hook::LoseDevice: to = H::LoseDevice; break;
        case Hook::LoseDeviceUnknownResult: to = H::LoseDeviceUnknownResult; break;
        case Hook::RefuseSubmission: to = H::RefuseSubmission; break;
        case Hook::LoseObservedEnd: to = H::LoseObservedEnd; break;
        case Hook::LoseCounterRead: to = H::LoseCounterRead; break;
        case Hook::PoolAllocatorBeforeItsCommandBuffers: to = H::PoolAllocatorBeforeItsCommandBuffers; break;
    }
    return detail::backendOf(d).armNext(to);
}

uint64_t fullBarriers(Device& d) { return detail::backendOf(d).fullBarriers(); }
uint64_t bufferAddress(Device& d, uint64_t buffer) { return detail::backendOf(d).bufferAddress(buffer); }

CacheStats pipelineCacheStats(Device& d) {
    const auto s = detail::backendOf(d).cacheStats();
    return {s.hits,       s.misses,     s.frontEnds,      s.frontEndNs,      s.hitBuilds,       s.hitBuildNs,
            s.missBuilds, s.missBuildNs, s.archiveLookups, s.archiveLookupNs, s.driverNs,        s.initialReported,
            s.initialAccepted, s.initialBytes, s.initialHeldBytes};
}

namespace {
detail::Core::ParkPoint parkPoint(Park p) {
    return p == Park::Submission ? detail::Core::ParkPoint::Submission
           : p == Park::Growth   ? detail::Core::ParkPoint::Growth
                                 : detail::Core::ParkPoint::PipelineCreate;
}
}  // namespace
void park(Device& d, Park p) { detail::coreOf(d).armPark(parkPoint(p)); }
bool parked(Device& d, Park p, uint32_t ms) { return detail::coreOf(d).waitParked(parkPoint(p), ms); }
void unpark(Device& d, Park p) { detail::coreOf(d).releasePark(parkPoint(p)); }

namespace {
constexpr Role kFramePath[] = {Role::Admitting, Role::Recording, Role::Committing, Role::Submitting, Role::Delivering};
uint64_t framePathSum(const uint64_t (&n)[kRoles]) {
    uint64_t sum = 0;
    for (Role r : kFramePath) sum += n[size_t(r)];
    return sum;
}
}  // namespace

const char* driverClassName(DriverClass c) {
    switch (c) {
        case DriverClass::Memory: return "memory";
        case DriverClass::Buffer: return "buffer";
        case DriverClass::Texture: return "texture";
        case DriverClass::TextureView: return "texture view";
        case DriverClass::CommandBuffer: return "command buffer";
        case DriverClass::CommandPool: return "command pool";
        case DriverClass::ArgumentTable: return "argument table";
        case DriverClass::ValidationArgumentTable: return "validation argument table";
        case DriverClass::PushChunk: return "push chunk";
        case DriverClass::QueryPool: return "query pool";
        case DriverClass::ResidencySet: return "residency set";
        case DriverClass::ValidationCommandBuffer: return "validation command buffer";
        case DriverClass::Structure: return "acceleration structure";
    }
    return "?";
}

uint64_t DriverCounts::onFramePath() const {
    return framePathSum(made) + framePathSum(released) + framePathSum(residency);
}
uint64_t DriverCounts::madeOnFramePath(DriverClass c) const { return framePathSum(madeOf[size_t(c)]); }
uint64_t DriverCounts::releasedOnFramePath(DriverClass c) const { return framePathSum(releasedOf[size_t(c)]); }
uint64_t DriverCounts::encodersOnFramePath() const { return framePathSum(encoders); }
uint64_t DriverCounts::onFramePathExcept(DriverClass c) const {
    return onFramePath() - madeOnFramePath(c) - releasedOnFramePath(c);
}
uint64_t DriverCounts::onFramePathExceptValidation() const {
    const DriverClass v = DriverClass::ValidationCommandBuffer;
    return onFramePathExcept(DriverClass::ValidationArgumentTable) - madeOnFramePath(v) - releasedOnFramePath(v);
}

std::string DriverCounts::describe() const {
    std::string out;
    auto add = [&](const char* role, const char* what, const char* cls, uint64_t n) {
        if (!n) return;
        out += (out.empty() ? "" : ", ") + std::string(role) + " " + what;
        if (cls) out += std::string(" ") + cls;
        out += " " + std::to_string(n);
    };
    for (size_t r = 0; r < kRoles; ++r) {
        const char* name = detail::roleName(detail::Role(r));
        for (size_t k = 0; k < kDriverClasses; ++k) {
            add(name, "made", driverClassName(DriverClass(k)), madeOf[k][r]);
            add(name, "released", driverClassName(DriverClass(k)), releasedOf[k][r]);
        }
        add(name, "residency", nullptr, residency[r]);
        add(name, "encoders", nullptr, encoders[r]);
    }
    return out.empty() ? "none" : out;
}

DriverCounts driverCounts() {
    const detail::DriverCounts c = detail::driverCounts();
    DriverCounts out;
    for (size_t r = 0; r < kRoles; ++r) {
        out.made[r] = c.made[r], out.released[r] = c.released[r], out.residency[r] = c.residency[r];
        out.encoders[r] = c.encoders[r];
        for (size_t k = 0; k < kDriverClasses; ++k)
            out.madeOf[k][r] = c.madeOf[k][r], out.releasedOf[k][r] = c.releasedOf[k][r];
    }
    return out;
}

void resetDriverCounts() { detail::resetDriverCounts(); }

Reclaim reclaim(Device& d) {
    const detail::ReclaimStats s = detail::coreOf(d).reclaimStats();
    Reclaim r;
    r.runs = s.runs, r.pressureFrees = s.pressureFrees, r.idleFrees = s.idleFrees, r.retired = s.retired;
    r.keptImages = s.keptImages, r.stagingBytes = s.stagingBytes, r.stagingIdleBytes = s.stagingIdleBytes;
    r.stagingMade = s.stagingMade, r.stagingReused = s.stagingReused, r.framesInFlight = s.framesInFlight;
    return r;
}

Instruments instruments() {
    const detail::Instruments s = detail::instruments();
    Instruments o;
    o.submits = s.submits, o.submitNs = s.submitNs, o.submitMaxNs = s.submitMaxNs, o.backendSubmitNs = s.backendSubmitNs;
    for (size_t r = 0; r < kRoles; ++r) o.lockWaits[r] = s.lockWaits[r], o.lockWaitNs[r] = s.lockWaitNs[r];
    o.delivered = s.delivered, o.finishToDeliveryNs = s.finishToDeliveryNs, o.endedOnHost = s.endedOnHost;
    o.finishToDeliveryMaxNs = s.finishToDeliveryMaxNs, o.delayedBehindEarlier = s.delayedBehindEarlier;
    o.heldBehindEarlierNs = s.heldBehindEarlierNs, o.heldBehindEarlierMaxNs = s.heldBehindEarlierMaxNs;
    o.hooks = s.hooks, o.hookNs = s.hookNs, o.hookMaxNs = s.hookMaxNs;
    o.admissions = s.admissions, o.admissionsWaited = s.admissionsWaited, o.walkVisits = s.walkVisits;
    o.ticketCalls = s.ticketCalls, o.waitsNothingScheduled = s.waitsNothingScheduled, o.batches = s.batches;
    o.loansDeclined = s.loansDeclined;
    o.recordLockWaits = s.recordLockWaits, o.recordLockWaitNs = s.recordLockWaitNs;
    o.submitLockWaits = s.submitLockWaits, o.submitLockWaitNs = s.submitLockWaitNs;
    o.lockHoldMaxNs = s.lockHoldMaxNs, o.holdsTimed = s.holdsTimed;
    static_assert(kMemoryKinds == detail::kMemKinds && size_t(MemoryKind::ProductTextures) == size_t(detail::MemKind::ProductTextures) &&
                  size_t(MemoryKind::Product) == size_t(detail::MemKind::Product) &&
                  size_t(MemoryKind::Staging) == size_t(detail::MemKind::Staging));
    for (size_t k = 0; k < kMemoryKinds; ++k) o.backendAllocs[k] = s.backendAllocs[k], o.backendFrees[k] = s.backendFrees[k];
    o.backendFreesOffReclaimThread = s.backendFreesOffReclaimThread;
    return o;
}

void resetInstruments() { detail::resetInstruments(); }
void timeLockHolds(bool on) { detail::timeLockHolds(on); }

FeedbackHold feedbackHold(Device& d) {
    const detail::FeedbackHold h = detail::backendOf(d).feedbackHold();
    return {h.count, h.ns, h.maxNs};
}

Residency residency(Device& d) {
    const detail::ResidencyStats s = detail::backendOf(d).residencyStats();
    return {s.commits, s.ns, s.maxNs, s.added, s.removed};
}

FramePool framePool(Device& d) {
    const detail::FramePoolStats s = detail::coreOf(d).framePool();
    return {s.chunks, s.bytes, s.idleChunks, s.idleBytes, s.made, s.freed, s.reused, s.limit, s.textureMade, s.textureFreed};
}

ProductMemory productMemory(Device& d, const Budget& budget) {
    const detail::ProductMemoryStats s = detail::coreOf(d).productMemory(budget);
    return {s.held, s.kept, s.leaving, s.charged, s.hold, s.past, s.chunks, s.chunkBytes, s.gapBytes, s.pending};
}

std::span<std::byte> slotBytes(Device& d, Recording& r, uint32_t slot) { return detail::coreOf(d).slotBytes(r, slot); }

void raise(Device& d, const std::string& what) { detail::coreOf(d).raise(what); }
void raiseUnscoped(Device& d, const std::string& what) {
    Incident e;
    e.source = IncidentSource::Injected, e.domain = IncidentDomain::Layer;
    e.code = int64_t(LayerRule::Injected), e.codeName = layerRuleName(LayerRule::Injected);
    e.text = what;
    detail::coreOf(d).raiseUnscoped(std::move(e));
}

std::vector<std::shared_ptr<Surface>> surfaces(Device& d, Format format, uint32_t width, uint32_t height, uint32_t count) {
    std::vector<std::shared_ptr<Surface>> out;
    for (uint32_t i = 0; i < count; ++i) {
        PlaneDesc p;
        p.kind = SlotKind::Texture;
        p.texture.format = format, p.texture.width = width, p.texture.height = height;
        p.texture.usage = kTexSampled | kTexStorage | kTexColorTarget | kTexCopySrc | kTexCopyDst;
        out.push_back(detail::coreOf(d).makeSurface({p}, "test surface " + std::to_string(i)).surface);
    }
    return out;
}

std::vector<std::pair<double, double>> commitTimes(Device& d, Serial s) { return detail::backendOf(d).commitTimes(s); }

uint64_t submissionTimingWork(Device& d) { return detail::backendOf(d).submissionTimingWork(); }
uint64_t removalsHeld(Device& d) { return detail::backendOf(d).removalsHeld(); }
uint64_t commandBuffersRecycledUncommitted(Device& d) {
    return detail::backendOf(d).commandBuffersRecycledUncommitted();
}
AllocatorRule allocatorRule(Device& d) {
    const auto c = detail::backendOf(d).allocatorRule();
    return {c.pooledWithLive, c.takenWithLive, c.waited, c.waiting};
}
bool holdCommandBuffers(Device& d, bool on) { return detail::backendOf(d).holdCommandBuffers(on); }

const VulkanObjects* vulkanObjects(Device& d) {
    static thread_local VulkanObjects v;
    const auto* h = static_cast<const detail::VulkanHandles*>(detail::backendOf(d).nativeHandles());
    if (!h) return nullptr;
    v = {h->instance, h->physicalDevice, h->device, h->queueFamily};
    return &v;
}

}  // namespace palladion::gpu::testkit

// The trap reporter (PALLADION_GPU_TRAP_REPORT=1; macOS and Linux): a test process that dies by SIGTRAP, SIGILL, SIGBUS
// or SIGSEGV prints, first, the faulting PC with its image and symbol, the instruction there (on arm64 a brk's
// immediate tells a pointer-authentication failure, 0xc470..0xc473, from a __builtin_trap or a libdispatch or
// libplatform client-bug trap, 0x1; on x86-64 ud2 or int3), on macOS every loaded image's crash-annotation message (the
// text such a trap leaves only in a crash report, which may not be written), the general registers (an allocator's trap
// holds the corrupted block's address in one), and the faulting thread's backtrace; with PALLADION_GPU_TRAP_HISTORY=1
// on macOS, the allocation and free stacks of each block a register points into; then the process ends by the same
// signal, its exit status unchanged. For a battery process that dies with no text (the gpu-indexed job's Metal trap on
// the mini, issue #515, wrote neither a line nor a crash report). Proven by pld_gpu_trap_report_test
// (trap_report_test.sh), with no GPU; the history by hand, `pld-gpu-trap-probe heap` (trap_probe.cpp).
#if defined(__APPLE__) || defined(__linux__)
#include <dlfcn.h>
#include <execinfo.h>
#include <pthread.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#if defined(__APPLE__)
#include <crt_externs.h>
#include <mach-o/dyld.h>
#include <mach-o/getsect.h>
#include <spawn.h>
#include <sys/ucontext.h>  // <ucontext.h> wants _XOPEN_SOURCE there
#else
#include <ucontext.h>
#endif

namespace {

// The general registers at the fault (a corrupted block's address, for one, is in one of them at an allocator's trap).
int faultingRegisters(void* context, uint64_t* out, int max) {
    if (!context) return 0;
    auto* uc = static_cast<ucontext_t*>(context);
    int n = 0;
#if defined(__APPLE__) && defined(__aarch64__)
    for (int i = 0; i < 29 && n < max; ++i) out[n++] = uc->uc_mcontext->__ss.__x[i];
#elif defined(__linux__) && defined(__aarch64__)
    for (int i = 0; i < 29 && n < max; ++i) out[n++] = uc->uc_mcontext.regs[i];
#elif defined(__linux__) && defined(__x86_64__)
    for (int r : {REG_RDI, REG_RSI, REG_RDX, REG_RCX, REG_R8, REG_R9, REG_RAX, REG_RBX, REG_R12, REG_R13, REG_R14,
                  REG_R15})
        if (n < max) out[n++] = uint64_t(uc->uc_mcontext.gregs[r]);
#else
    (void)uc, (void)out, (void)max;
#endif
    return n;
}

uint64_t faultingPc(void* context) {
    if (!context) return 0;
    auto* uc = static_cast<ucontext_t*>(context);
#if defined(__APPLE__) && defined(__aarch64__)
    return uc->uc_mcontext->__ss.__pc;
#elif defined(__APPLE__) && defined(__x86_64__)
    return uc->uc_mcontext->__ss.__rip;
#elif defined(__linux__) && defined(__aarch64__)
    return uc->uc_mcontext.pc;
#elif defined(__linux__) && defined(__x86_64__)
    return uint64_t(uc->uc_mcontext.gregs[REG_RIP]);
#else
    (void)uc;
    return 0;
#endif
}

bool trapHistory = false;    // PALLADION_GPU_TRAP_HISTORY=1 (macOS)
char trapMemgraph[512] = {};  // PALLADION_GPU_TRAP_MEMGRAPH (macOS)

void trapReport(int sig, siginfo_t* info, void* context) {
    // Nothing here allocates (strsignal does: its buffer would take the very block a corrupted heap's trap names).
    char line[512];
    auto say = [](const char* s) { (void)!write(2, s, std::strlen(s)); };
    const uint64_t pc = faultingPc(context);
    // si_code: an exception's (a brk is 0 on macOS, TRAP_BRKPT on Linux), or SI_USER for a signal another process or
    // raise() sent, when si_pid names the sender (it means nothing otherwise).
    char sender[64] = "an exception";
    if (info && info->si_code == SI_USER) std::snprintf(sender, sizeof sender, "sent by pid %d", int(info->si_pid));
    const char* name = sig == SIGTRAP ? "SIGTRAP" : sig == SIGILL ? "SIGILL" : sig == SIGBUS ? "SIGBUS" : "SIGSEGV";
    std::snprintf(line, sizeof line, "\n[trap-report] signal %d (%s), code 0x%x, %s (this pid %d), address %p, pc 0x%llx\n",
                  sig, name, info ? unsigned(info->si_code) : 0u, sender, int(getpid()), info ? info->si_addr : nullptr,
                  (unsigned long long)pc);
    say(line);
    Dl_info di{};
    if (pc && dladdr(reinterpret_cast<void*>(pc), &di)) {
        const uint64_t base = reinterpret_cast<uint64_t>(di.dli_sname && di.dli_saddr ? di.dli_saddr : di.dli_fbase);
        std::snprintf(line, sizeof line, "[trap-report] pc in %s (%s+0x%llx)\n", di.dli_fname ? di.dli_fname : "?",
                      di.dli_sname ? di.dli_sname : "?", (unsigned long long)(pc - base));
        say(line);
#if defined(__aarch64__)
        const uint32_t word = *reinterpret_cast<const uint32_t*>(pc);
        if ((word & 0xFFE0001Fu) == 0xD4200000u)
            std::snprintf(line, sizeof line, "[trap-report] instruction 0x%08x: brk #0x%x\n", word, (word >> 5) & 0xFFFFu);
        else
            std::snprintf(line, sizeof line, "[trap-report] instruction 0x%08x\n", word);
        say(line);
#elif defined(__x86_64__)
        const auto* b = reinterpret_cast<const uint8_t*>(pc);
        std::snprintf(line, sizeof line, "[trap-report] instruction bytes %02x %02x%s\n", b[0], b[1],
                      b[0] == 0x0F && b[1] == 0x0B ? ": ud2" : b[0] == 0xCC ? ": int3" : "");
        say(line);
#endif
    }
#if defined(__APPLE__)
    // Crash annotations (crashreporter_annotations_t in __DATA,__crash_info: a version, then the message, signature,
    // backtrace and message2 pointers).
    for (uint32_t i = 0, n = _dyld_image_count(); i < n; ++i) {
        unsigned long size = 0;
        const auto* h = reinterpret_cast<const struct mach_header_64*>(_dyld_get_image_header(i));
        const uint8_t* p = h ? getsectiondata(h, "__DATA", "__crash_info", &size) : nullptr;
        if (!p || size < 5 * sizeof(uint64_t)) continue;
        const uint64_t* a = reinterpret_cast<const uint64_t*>(p);
        for (int k : {1, 4}) {
            const char* m = reinterpret_cast<const char*>(a[k]);
            if (!m || !*m) continue;
            std::snprintf(line, sizeof line, "[trap-report] annotation of %s: %.400s\n", _dyld_get_image_name(i), m);
            say(line);
        }
    }
#endif
    uint64_t regs[32];
    const int nregs = faultingRegisters(context, regs, 32);
    for (int i = 0; i < nregs; i += 4) {
        int at = std::snprintf(line, sizeof line, "[trap-report] registers %2d..%2d:", i, std::min(i + 3, nregs - 1));
        for (int k = i; k < std::min(i + 4, nregs) && at < int(sizeof line); ++k)
            at += std::snprintf(line + at, sizeof line - size_t(at), " 0x%016llx", (unsigned long long)regs[k]);
        say(line), say("\n");
    }
    void* frames[128];
    const int depth = backtrace(frames, 128);
    say("[trap-report] the faulting thread's backtrace:\n");
    backtrace_symbols_fd(frames, depth, 2);
#if defined(__APPLE__)
    // PALLADION_GPU_TRAP_HISTORY=1, with MallocStackLoggingNoCompact=1 from the process's start (MallocStackLogging=1
    // is lite, live blocks only; =full drops a free that directly follows its block's allocation; and either one set
    // overrides NoCompact): before it dies, malloc_history on this process for the registers that hold heap addresses
    // (the allocation and free stacks of the block an allocator's trap names), then, with
    // PALLADION_GPU_TRAP_MEMGRAPH=<file or directory>, a memgraph with the whole stack history (leaks
    // -fullStackHistory), which malloc_history reads later for any address (the stack log itself, left on disk by a
    // trap, no tool reads once the process is gone). By posix_spawn, not fork: fork runs libmalloc's atfork handler,
    // which takes the zone locks a trap inside malloc may hold. The tools get the environment without Malloc* and
    // DYLD_INSERT_LIBRARIES, their output goes to stderr, and each is killed after a bound so a stuck one cannot hold
    // the process past its job's timeout.
    auto run = [&](const char* tool, char* const argv[], int seconds) {
        static char* env[1024];
        int n = 0;
        for (char** e = *_NSGetEnviron(); *e && n < 1023; ++e)
            if (std::strncmp(*e, "Malloc", 6) != 0 && std::strncmp(*e, "DYLD_INSERT_LIBRARIES=", 22) != 0)
                env[n++] = *e;
        env[n] = nullptr;
        pid_t child = 0;
        if (posix_spawn(&child, tool, nullptr, nullptr, argv, env) != 0) {
            say("[trap-report] could not start the tool\n");
            return;
        }
        int status = 0;
        for (int tick = 0; tick < seconds * 10; ++tick) {
            if (waitpid(child, &status, WNOHANG) == child) return;
            const timespec tenth{0, 100000000};
            nanosleep(&tenth, nullptr);
        }
        kill(child, SIGKILL);
        waitpid(child, &status, 0);
        say("[trap-report] the tool ran past its bound, killed\n");
    };
    if (trapHistory) {
        dup2(2, 1);  // the tools' stdout, inherited: this process's last output, so its own stdout no longer matters
        char pidText[16];
        std::snprintf(pidText, sizeof pidText, "%d", int(getpid()));
        // One malloc_history over every register that may hold a heap address (not an image's, not this thread's stack,
        // above the zero page's 4 GB, below the 47-bit top, 16-byte aligned): it prints each containing block's
        // allocation and free stacks with the block's range, which the registers lines map back to a register.
        char addrs[29][24];
        char* argv[34] = {const_cast<char*>("malloc_history"), pidText, const_cast<char*>("-fullStacks")};
        int argc = 3;
        const auto stackTop = uint64_t(reinterpret_cast<uintptr_t>(pthread_get_stackaddr_np(pthread_self())));
        const uint64_t stackBottom = stackTop - pthread_get_stacksize_np(pthread_self());
        say("[trap-report] malloc_history of registers");
        for (int i = 0; i < nregs && argc < 32; ++i) {
            bool seen = false;
            for (int k = 0; k < i; ++k) seen |= regs[k] == regs[i];
            Dl_info image{};
            if (seen || regs[i] < (uint64_t(1) << 32) || regs[i] >= (uint64_t(1) << 47) || regs[i] % 16 ||
                (regs[i] >= stackBottom && regs[i] < stackTop) || dladdr(reinterpret_cast<void*>(regs[i]), &image))
                continue;
            std::snprintf(addrs[argc - 3], sizeof addrs[0], "0x%llx", (unsigned long long)regs[i]);
            std::snprintf(line, sizeof line, " %d", i);
            say(line);
            argv[argc] = addrs[argc - 3];
            ++argc;
        }
        argv[argc] = nullptr;
        say(argc > 3 ? "\n" : ": none looks like a heap address\n");
        if (argc > 3) run("/usr/bin/malloc_history", argv, 180);
        if (trapMemgraph[0]) {
            std::snprintf(line, sizeof line, "[trap-report] leaks -outputGraph %s -fullStackHistory %s\n", trapMemgraph,
                          pidText);
            say(line);
            char* argv[] = {const_cast<char*>("leaks"), const_cast<char*>("-outputGraph"), trapMemgraph,
                            const_cast<char*>("-fullStackHistory"), pidText, nullptr};
            run("/usr/bin/leaks", argv, 240);
        }
    }
#endif
    say("[trap-report] end\n");
    // The default action back, the signal unblocked and raised: the process ends by it here, with its status.
    signal(sig, SIG_DFL);
    sigset_t only;
    sigemptyset(&only);
    sigaddset(&only, sig);
    pthread_sigmask(SIG_UNBLOCK, &only, nullptr);
    raise(sig);
}

struct TrapReport {
    TrapReport() {
        const char* v = std::getenv("PALLADION_GPU_TRAP_REPORT");
        if (!v || std::strcmp(v, "1") != 0) return;
        static char stack[1 << 16];  // the main thread's: a fault of an overflowed stack still reports
        stack_t ss{};
        ss.ss_sp = stack, ss.ss_size = sizeof stack;
        sigaltstack(&ss, nullptr);
        struct sigaction sa{};
        sa.sa_sigaction = trapReport;
        sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
        sigemptyset(&sa.sa_mask);
        for (int s : {SIGTRAP, SIGILL, SIGBUS, SIGSEGV}) sigaction(s, &sa, nullptr);
        const char* h = std::getenv("PALLADION_GPU_TRAP_HISTORY");
        trapHistory = h && std::strcmp(h, "1") == 0;
        if (const char* g = std::getenv("PALLADION_GPU_TRAP_MEMGRAPH"))
            std::snprintf(trapMemgraph, sizeof trapMemgraph, "%s", g);
        std::fprintf(stderr, "[trap-report] armed for SIGTRAP, SIGILL, SIGBUS, SIGSEGV%s\n",
                     trapHistory ? ", with malloc_history" : "");
    }
} trapReportArmed;

}  // namespace
#endif
